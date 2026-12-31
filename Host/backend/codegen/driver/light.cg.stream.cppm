export module light.cg.stream;

import std;
import light.cg.base;
import light.cg.ir;
import light.cg.ir.verify;
import light.cg.opt;
import light.cg.mc;
import light.cg.x64;
import light.cg.x64.archdb;
import light.cg.x64.emit;

export namespace light::codegen
{
    struct StreamCodegenOptions
    {
        bool           is_sysv     = false;  // false = Win64, true = SysV AMD64
        x64::CpuTarget cpu         = x64::CpuTarget::Generic;
        std::uint32_t  opt_level   = 2;
        bool           verify      = true;
        bool           optimize_ir = true;
        std::uint32_t  threads     = 0;  // 0 = hardware_concurrency
    };

    struct StreamUnitResult
    {
        std::uint64_t             unit_id = 0;
        std::unique_ptr<MCModule> mc;
        std::vector<std::string>  errors;
        bool                      ok = false;
    };

    // Merge multiple independently compiled MCModules into a single unified
    // MCModule. Global symbols with matching names are unified (extern
    // declarations resolve to definitions across units); local symbols are kept
    // isolated per unit.
    [[nodiscard]] inline std::unique_ptr<MCModule> merge_mc_modules(
        std::span<MCModule const* const> units,
        Diag*                            diag = nullptr
    )
    {
        auto merged = std::make_unique<MCModule>();
        std::unordered_map<std::string, std::uint32_t> global_syms;

        for (std::size_t u = 0; u < units.size(); ++u)
        {
            MCModule const* src = units[u];
            if (src == nullptr)
            {
                continue;
            }

            // 1. Append sections with preserved alignment and record base
            // offsets.
            std::array<std::uint32_t, mc_section_count> sec_base{};
            for (std::size_t s = 0; s < mc_section_count; ++s)
            {
                auto const    sec_id = static_cast<SectionId>(s);
                std::uint32_t align =
                    std::max<std::uint32_t>(1u, src->alignment[s]);
                sec_base[s] = merged->align_section(sec_id, align);
                if (sec_id == SectionId::Bss)
                {
                    merged->bss_size += src->bss_size;
                }
                else if (!src->sections[s].empty())
                {
                    merged->sections[s].push_bytes(
                        src->sections[s].data(),
                        src->sections[s].size()
                    );
                }
            }

            // 2. Map symbols from this unit into merged MCModule.
            std::vector<std::uint32_t> sym_map(src->symbols.size(), invalid_id);
            for (std::uint32_t i = 0; i < src->symbols.size(); ++i)
            {
                MCSymbol const&  sinfo = src->symbols[i];
                std::string_view sname = src->symbol_name(i);

                if (sinfo.binding == Binding::Local)
                {
                    std::string scoped = std::format(".u{}_{}", u, sname);
                    std::uint32_t const dst_id =
                        merged->add_symbol(scoped, Binding::Local);
                    sym_map[i] = dst_id;
                    if (sinfo.section != section_undefined)
                    {
                        merged->define_symbol(
                            dst_id,
                            static_cast<SectionId>(sinfo.section),
                            sec_base[sinfo.section] + sinfo.offset,
                            sinfo.size,
                            sinfo.is_function
                        );
                    }
                    else
                    {
                        merged->symbols[dst_id].is_function = sinfo.is_function;
                    }
                }
                else
                {
                    std::string   key(sname);
                    auto          it     = global_syms.find(key);
                    std::uint32_t dst_id = invalid_id;
                    if (it == global_syms.end())
                    {
                        dst_id = merged->add_symbol(sname, sinfo.binding);
                        global_syms.emplace(std::move(key), dst_id);
                    }
                    else
                    {
                        dst_id = it->second;
                    }
                    sym_map[i] = dst_id;

                    if (sinfo.section != section_undefined)
                    {
                        MCSymbol& existing = merged->symbols[dst_id];
                        if (existing.section != section_undefined)
                        {
                            if (sinfo.binding == Binding::Global
                                && existing.binding == Binding::Global)
                            {
                                diag_error_msg(
                                    diag,
                                    std::format(
                                        "duplicate global symbol '{}' during "
                                        "streaming merge",
                                        sname
                                    )
                                );
                                return nullptr;
                            }
                            if (existing.binding == Binding::Weak
                                && sinfo.binding == Binding::Global)
                            {
                                existing.binding = Binding::Global;
                                merged->define_symbol(
                                    dst_id,
                                    static_cast<SectionId>(sinfo.section),
                                    sec_base[sinfo.section] + sinfo.offset,
                                    sinfo.size,
                                    sinfo.is_function
                                );
                            }
                        }
                        else
                        {
                            if (sinfo.binding == Binding::Global)
                            {
                                existing.binding = Binding::Global;
                            }
                            merged->define_symbol(
                                dst_id,
                                static_cast<SectionId>(sinfo.section),
                                sec_base[sinfo.section] + sinfo.offset,
                                sinfo.size,
                                sinfo.is_function
                            );
                        }
                    }
                    else if (sinfo.is_function)
                    {
                        merged->symbols[dst_id].is_function = true;
                    }
                }
            }

            // 3. Remap relocations into merged section offsets and symbol IDs.
            merged->relocs.reserve(merged->relocs.size() + src->relocs.size());
            for (auto const& rel : src->relocs)
            {
                if (rel.symbol >= sym_map.size()
                    || sym_map[rel.symbol] == invalid_id)
                {
                    diag_error_msg(
                        diag,
                        "invalid relocation symbol index during streaming merge"
                    );
                    return nullptr;
                }
                merged->add_reloc(
                    static_cast<SectionId>(rel.section),
                    sec_base[rel.section] + rel.offset,
                    sym_map[rel.symbol],
                    rel.kind,
                    rel.addend
                );
            }
        }

        return merged;
    }

    // Incremental / parallel streaming machine-code generator.
    // Translation units or module partitions can be submitted as soon as they
    // finish lowering; each unit is optimized, instruction-selected, register-
    // allocated, scheduled, and encoded concurrently, then deterministically
    // merged into a single MCModule on finalize().
    class StreamingCodegen
    {
      public:

        explicit StreamingCodegen(StreamCodegenOptions options = {})
            : options_(options)
        {
            if (options_.threads == 0u)
            {
                std::uint32_t const hw = std::thread::hardware_concurrency();
                options_.threads       = hw > 0u ? hw : 1u;
            }
        }

        StreamingCodegen(StreamingCodegen const&)            = delete;
        StreamingCodegen& operator=(StreamingCodegen const&) = delete;

        void submit_unit(std::uint64_t unit_id, std::unique_ptr<Module> module)
        {
            auto const opts = options_;
            auto task = [unit_id,
                         opts,
                         mod = std::move(module)]() mutable -> StreamUnitResult
            {
                StreamUnitResult res{};
                res.unit_id = unit_id;
                if (!mod)
                {
                    res.errors.emplace_back(
                        "null module submitted to StreamingCodegen"
                    );
                    return res;
                }

                Diag local_diag{};
                auto to_opt = [](std::uint32_t lvl) noexcept -> OptLevel
                {
                    if (lvl == 0u)
                    {
                        return OptLevel::O0;
                    }
                    if (lvl == 1u)
                    {
                        return OptLevel::O1;
                    }
                    if (lvl == 2u)
                    {
                        return OptLevel::O2;
                    }
                    return OptLevel::O3;
                };

                if (opts.optimize_ir && opts.opt_level > 0u)
                {
                    if (!optimize_module(
                            *mod,
                            to_opt(opts.opt_level),
                            opts.cpu
                        ))
                    {
                        res.errors.emplace_back(
                            "IR optimizer failed in streaming unit"
                        );
                        return res;
                    }
                }
                if (opts.verify && !verify_module(*mod, &local_diag))
                {
                    res.errors.emplace_back(
                        std::format(
                            "IR verification failed in streaming unit {} ({} "
                            "errors)",
                            unit_id,
                            local_diag.error_count
                        )
                    );
                    return res;
                }

                auto            mc = std::make_unique<MCModule>();
                x64::X64Context ctx{};
                ctx.module = mod.get();
                ctx.mc     = mc.get();
                ctx.options.abi =
                    opts.is_sysv ? &x64::abi_sysv : &x64::abi_win64;
                ctx.options.cpu       = opts.cpu;
                ctx.options.opt_level = opts.opt_level;
                ctx.diag              = &local_diag;

                if (!mc->import_module(*mod) || !x64::compile_module(ctx))
                {
                    res.errors.emplace_back(
                        std::format(
                            "x86-64 code generation failed in streaming unit "
                            "{}",
                            unit_id
                        )
                    );
                    return res;
                }

                res.mc = std::move(mc);
                res.ok = true;
                return res;
            };

            std::launch const policy = (options_.threads > 1u)
                                           ? std::launch::async
                                           : std::launch::deferred;
            futures_.push_back(std::async(policy, std::move(task)));
        }

        [[nodiscard]] std::size_t units_submitted() const noexcept
        {
            return futures_.size();
        }

        [[nodiscard]] std::unique_ptr<MCModule> finalize(Diag* diag = nullptr)
        {
            std::vector<StreamUnitResult> results;
            results.reserve(futures_.size());
            bool all_ok = true;

            for (auto& fut : futures_)
            {
                StreamUnitResult r = fut.get();
                if (!r.ok)
                {
                    all_ok = false;
                    for (auto const& err : r.errors)
                    {
                        diag_error_msg(diag, err);
                    }
                }
                results.push_back(std::move(r));
            }
            futures_.clear();

            if (!all_ok)
            {
                return nullptr;
            }

            // Deterministic ordering by unit_id regardless of thread completion
            // order.
            std::ranges::sort(
                results,
                [](StreamUnitResult const& a, StreamUnitResult const& b)
                {
                    return a.unit_id < b.unit_id;
                }
            );

            std::vector<MCModule const*> ptrs;
            ptrs.reserve(results.size());
            for (auto const& r : results)
            {
                ptrs.push_back(r.mc.get());
            }

            return merge_mc_modules(ptrs, diag);
        }

      private:

        StreamCodegenOptions                       options_{};
        std::vector<std::future<StreamUnitResult>> futures_;
    };

}  // namespace light::codegen
