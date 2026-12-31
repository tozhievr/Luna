export module light.cg;

import std;
export import light.cg.base;
export import light.cg.ir;
export import light.cg.ir.verify;
export import light.cg.ir.text;
export import light.cg.ir.interp;
export import light.cg.mem2reg;
export import light.cg.inline_pass;
export import light.cg.loop;
export import light.cg.scev;
export import light.cg.peval;
export import light.cg.analysis;
export import light.cg.opt;
export import light.cg.mc;
export import light.cg.x64.archdb;
export import light.cg.x64;
export import light.cg.x64.enc;
export import light.cg.x64.isel;
export import light.cg.x64.ra;
export import light.cg.x64.ra_color;
export import light.cg.x64.peephole;
export import light.cg.x64.frame;
export import light.cg.x64.sched;
export import light.cg.x64.emit;
export import light.cg.stream;
export import light.cg.obj;
export import light.cg.obj.read;
export import light.cg.link;
export import light.cg.lto;
export import light.cg.platform;
import light.npabi;

export namespace light::codegen
{
    enum class TargetOS : std::uint8_t
    {
        Windows,
        Linux,
        Baremetal,
    };

    enum class ObjFormat : std::uint8_t
    {
        Default,
        Coff,
        Elf64,
    };

#if defined(__linux__)
    inline constexpr TargetOS host_os = TargetOS::Linux;
#else
    inline constexpr TargetOS host_os = TargetOS::Windows;
#endif

    struct CompileOptions
    {
        TargetOS       os           = host_os;
        ObjFormat      format       = ObjFormat::Default;
        x64::CpuTarget cpu          = x64::CpuTarget::Generic;
        std::uint32_t  opt_level    = 1;
        bool           verify       = true;
        bool           optimize_ir  = true;
        bool           use_sysv_abi = false;
        bool           no_red_zone  = false;
    };

    [[nodiscard]] constexpr OptLevel to_opt_level(std::uint32_t level) noexcept
    {
        if (level == 0)
        {
            return OptLevel::O0;
        }
        if (level == 1)
        {
            return OptLevel::O1;
        }
        if (level == 2)
        {
            return OptLevel::O2;
        }
        return OptLevel::O3;
    }

    [[nodiscard]] constexpr CompileOptions default_options() noexcept
    {
        return CompileOptions{};
    }

    enum class ImageKind : std::uint8_t
    {
        PE,
        Flat,
    };

    struct ImageOptions
    {
        ImageKind                         kind          = ImageKind::PE;
        std::string_view                  entry         = {};
        std::uint64_t                     image_base    = 0;
        bool                              gui_subsystem = false;
        bool                              include_bss   = false;
        std::span<std::string_view const> dlls          = {};
        std::string_view                  dll_directory = {};
        std::span<std::string_view const> libraries     = {};
    };

    struct JitHost
    {
        void* user                                          = nullptr;
        void* (*resolve)(void* user, std::string_view name) = nullptr;
    };

    class JitImage
    {
      public:

        JitImage() = default;

        ~JitImage()
        {
            reset();
        }

        JitImage(JitImage const&)            = delete;
        JitImage& operator=(JitImage const&) = delete;

        JitImage(JitImage&& other) noexcept
            : memory_(std::exchange(other.memory_, nullptr))
            , size_(std::exchange(other.size_, 0))
            , base_(other.base_)
            , mc_(std::move(other.mc_))
            , symbol_address_(std::move(other.symbol_address_))
        {}

        JitImage& operator=(JitImage&& other) noexcept
        {
            if (this != &other)
            {
                reset();
                memory_         = std::exchange(other.memory_, nullptr);
                size_           = std::exchange(other.size_, 0);
                base_           = other.base_;
                mc_             = std::move(other.mc_);
                symbol_address_ = std::move(other.symbol_address_);
            }
            return *this;
        }

        void reset() noexcept
        {
            if (memory_ != nullptr)
            {
                platform_free_executable(memory_, size_);
                memory_ = nullptr;
                size_   = 0;
            }
            symbol_address_.clear();
            mc_.reset();
        }

        [[nodiscard]] void* symbol(std::string_view name) const noexcept
        {
            if (!mc_)
            {
                return nullptr;
            }
            for (std::size_t i = 0; i < mc_->symbols.size(); ++i)
            {
                if (mc_->symbols[i].section != section_undefined
                    && mc_->symbol_name(static_cast<std::uint32_t>(i)) == name)
                {
                    return reinterpret_cast<void*>(
                        static_cast<std::uintptr_t>(symbol_address_[i])
                    );
                }
            }
            return nullptr;
        }

        [[nodiscard]] std::size_t code_size() const noexcept
        {
            return mc_ ? mc_->sections[static_cast<std::size_t>(
                                           SectionId::Text
                                       )]
                             .size()
                       : 0u;
        }

      private:

        friend std::unique_ptr<JitImage> jit_create(
            Module&               module,
            CompileOptions const& options,
            JitHost const*        host,
            Diag*                 diag
        );

        std::uint8_t*                               memory_ = nullptr;
        std::size_t                                 size_   = 0;
        std::array<std::uint8_t*, mc_section_count> base_{};
        std::unique_ptr<MCModule>                   mc_;
        std::vector<std::uint64_t>                  symbol_address_;
    };

    namespace detail
    {
        [[nodiscard]] constexpr x64::ABI const* abi_for(
            CompileOptions const& options
        ) noexcept
        {
            return (options.os == TargetOS::Linux || options.use_sysv_abi)
                       ? &x64::abi_sysv
                       : &x64::abi_win64;
        }

        [[nodiscard]] inline std::unique_ptr<MCModule> compile_to_mc(
            Module&               module,
            CompileOptions const& options,
            Diag*                 diag
        )
        {
            if (options.optimize_ir && options.opt_level > 0)
            {
                if (!optimize_module(
                        module,
                        to_opt_level(options.opt_level),
                        options.cpu
                    ))
                {
                    diag_error_msg(
                        diag,
                        "IR optimizer failed",
                        DiagCode::BackendInvalidIr
                    );
                    return nullptr;
                }
            }
            if (options.verify && !verify_module(module, diag))
            {
                return nullptr;
            }
            auto mc        = std::make_unique<MCModule>();
            mc->npabi_info = light::npabi::MakeInfo(
                (options.os == TargetOS::Linux || options.use_sysv_abi)
                    ? light::npabi::Profile::SysV64
                    : light::npabi::Profile::WinX64
            );
            mc->has_npabi_info = true;
            x64::X64Context ctx{};
            ctx.module              = &module;
            ctx.mc                  = mc.get();
            ctx.options.abi         = abi_for(options);
            ctx.options.cpu         = options.cpu;
            ctx.options.opt_level   = options.opt_level;
            ctx.options.no_red_zone = options.no_red_zone;
            ctx.diag                = diag;
            if (!mc->import_module(module) || !x64::compile_module(ctx))
            {
                if (diag == nullptr || diag->error_count == 0)
                {
                    diag_error_msg(
                        diag,
                        "code generation failed",
                        DiagCode::BackendInstructionSelectionFailed
                    );
                }
                return nullptr;
            }
            return mc;
        }
    }  // namespace detail

    inline bool compile_to_object(
        Module&               module,
        CompileOptions const& options,
        ByteBuffer&           out,
        Diag*                 diag = nullptr
    )
    {
        auto mc = detail::compile_to_mc(module, options, diag);
        if (!mc)
        {
            return false;
        }
        ObjFormat fmt = options.format;
        if (fmt == ObjFormat::Default)
        {
            fmt = (options.os == TargetOS::Windows) ? ObjFormat::Coff
                                                    : ObjFormat::Elf64;
        }
        return (fmt == ObjFormat::Coff)
                   ? write_coff(*mc, ObjMachine::X86_64, out, diag)
                   : write_elf64(*mc, ObjMachine::X86_64, out, diag);
    }

    inline bool compile_to_asm(
        Module&               module,
        CompileOptions const& options,
        ByteBuffer&           out,
        Diag*                 diag = nullptr
    )
    {
        if (options.optimize_ir && options.opt_level > 0)
        {
            (void)optimize_module(
                module,
                to_opt_level(options.opt_level),
                options.cpu
            );
        }
        if (options.verify && !verify_module(module, diag))
        {
            return false;
        }
        MCModule mc;
        if (!mc.import_module(module))
        {
            return false;
        }
        x64::X64Context ctx{};
        ctx.module            = &module;
        ctx.mc                = &mc;
        ctx.options.abi       = detail::abi_for(options);
        ctx.options.cpu       = options.cpu;
        ctx.options.opt_level = options.opt_level;
        ctx.diag              = diag;
        for (auto const& fn : module.funcs)
        {
            x64::MFunc machine;
            if (!x64::select(ctx, *fn, machine))
            {
                return false;
            }
            bool const ra_ok = (options.opt_level >= 2)
                                   ? x64::allocate_graph_coloring(ctx, machine)
                                   : x64::allocate(ctx, machine);
            if (!ra_ok || !x64::lower_frame(ctx, machine))
            {
                return false;
            }
            if (options.opt_level >= 2)
            {
                x64::schedule_function(machine, options.opt_level, options.cpu);
            }
            if (options.opt_level >= 1)
            {
                x64::peephole_optimize(machine, options.opt_level, options.cpu);
            }
            if (!x64::print(machine, module, out))
            {
                return false;
            }
        }
        return true;
    }

    inline bool link_image(
        std::span<Module* const> modules,
        CompileOptions const&    options,
        ImageOptions const&      image,
        ByteBuffer&              out,
        Diag*                    diag = nullptr
    )
    {
        constexpr std::string_view library_entry = "__libc_mainCRTStartup";

        std::vector<std::unique_ptr<MCModule>> mcs;
        mcs.reserve(modules.size());
        for (Module* mod : modules)
        {
            auto mc = detail::compile_to_mc(*mod, options, diag);
            if (!mc)
            {
                return false;
            }
            mcs.push_back(std::move(mc));
        }

        std::vector<ObjArchive> archives;
        archives.reserve(image.libraries.size());
        for (std::string_view lib_path : image.libraries)
        {
            auto bytes =
                detail::read_binary_file(std::filesystem::path(lib_path));
            if (bytes.empty())
            {
                diag_emit(
                    diag,
                    DiagCode::LinkerMissingLibrary,
                    std::format("cannot read library '{}'", lib_path),
                    lib_path
                );
                return false;
            }
            ObjArchive arch;
            if (!archive_load(bytes, lib_path, arch, diag))
            {
                return false;
            }
            archives.push_back(std::move(arch));
        }

        LinkOptions link{};
        link.format =
            (image.kind == ImageKind::PE) ? LinkFormat::PE : LinkFormat::Flat;
        link.entry            = image.entry;
        link.image_base       = image.image_base;
        link.gui_subsystem    = image.gui_subsystem;
        link.flat_include_bss = image.include_bss;
        link.dll_directory    = image.dll_directory;

        std::vector<MCModule const*> base_ptrs;
        base_ptrs.reserve(mcs.size());
        for (auto const& mc : mcs)
        {
            base_ptrs.push_back(mc.get());
        }

        std::vector<MCModule const*> selected;
        if (!archives.empty())
        {
            if (link.entry.empty() && image.kind == ImageKind::PE)
            {
                for (auto const& a : archives)
                {
                    for (auto const& m : a.members)
                    {
                        for (std::size_t s = 0; s < m->symbols.size(); ++s)
                        {
                            if (m->symbols[s].section != section_undefined
                                && m->symbol_name(static_cast<std::uint32_t>(s))
                                       == library_entry)
                            {
                                link.entry = library_entry;
                                break;
                            }
                        }
                        if (!link.entry.empty())
                        {
                            break;
                        }
                    }
                    if (!link.entry.empty())
                    {
                        break;
                    }
                }
            }
            if (!archives_select(
                    base_ptrs,
                    archives,
                    link.entry.empty() ? std::string_view("main") : link.entry,
                    selected
                ))
            {
                return false;
            }
        }

        std::vector<MCModule const*> all = base_ptrs;
        all.insert(all.end(), selected.begin(), selected.end());

        std::vector<std::string_view> dlls(
            image.dlls.begin(),
            image.dlls.end()
        );
        std::vector<std::string_view> hint_names;
        std::vector<std::uint32_t>    hint_dlls;
        for (auto const& a : archives)
        {
            std::vector<std::uint32_t> remap(a.dlls.size(), 0u);
            for (std::size_t i = 0; i < a.dlls.size(); ++i)
            {
                std::size_t slot = 0;
                while (slot < dlls.size() && dlls[slot] != a.dlls[i])
                {
                    ++slot;
                }
                if (slot == dlls.size())
                {
                    dlls.push_back(a.dlls[i]);
                }
                remap[i] = static_cast<std::uint32_t>(slot);
            }
            for (std::size_t i = 0; i < a.import_names.size(); ++i)
            {
                hint_names.push_back(a.import_names[i]);
                hint_dlls.push_back(remap[a.import_dll[i]]);
            }
        }
        link.dlls       = dlls;
        link.hint_names = hint_names;
        link.hint_dlls  = hint_dlls;
        return link_modules(all, link, out, diag);
    }

    [[nodiscard]] inline std::unique_ptr<JitImage> jit_create(
        Module&               module,
        CompileOptions const& options,
        JitHost const*        host = nullptr,
        Diag*                 diag = nullptr
    )
    {
        constexpr std::uint32_t jit_stub_size = 16u;
        if (options.os != host_os || !platform_jit_available())
        {
            diag_emit(
                diag,
                DiagCode::TargetUnsupportedFeature,
                "JIT requires a matching Windows or Linux x64 host",
                "jit"
            );
            return nullptr;
        }
        auto mc = detail::compile_to_mc(module, options, diag);
        if (!mc)
        {
            return nullptr;
        }

        auto                       jit = std::make_unique<JitImage>();
        std::vector<std::uint32_t> stub_index(mc->symbols.size(), invalid_id);
        std::uint32_t              stub_count = 0;

        for (auto const& reloc : mc->relocs)
        {
            if (reloc.kind != RelocKind::Abs64
                && mc->symbols[reloc.symbol].section == section_undefined
                && (reloc.kind == RelocKind::Plt32
                    || mc->symbols[reloc.symbol].is_function)
                && stub_index[reloc.symbol] == invalid_id)
            {
                stub_index[reloc.symbol] = stub_count++;
            }
        }

        std::array<std::size_t, mc_section_count> offsets{};
        std::size_t                               total = 0;
        for (std::size_t id = 0; id < mc_section_count; ++id)
        {
            std::size_t const sz =
                (id == static_cast<std::size_t>(SectionId::Bss))
                    ? mc->bss_size
                    : mc->sections[id].size();
            total       = (total + 63u) & ~std::size_t{63u};
            offsets[id] = total;
            total += sz;
            if (id == static_cast<std::size_t>(SectionId::Text))
            {
                total = (total + 15u) & ~std::size_t{15u};
                total += static_cast<std::size_t>(stub_count) * jit_stub_size;
                // Keep writable data off the executable pages.
                total = (total + 4095u) & ~std::size_t{4095u};
            }
        }
        total      = (total + 4095u) & ~std::size_t{4095u};
        jit->size_ = (total == 0) ? 4096u : total;
        jit->memory_ =
            static_cast<std::uint8_t*>(platform_alloc_executable(jit->size_));
        if (jit->memory_ == nullptr)
        {
            diag_error_msg(diag, "cannot allocate executable memory");
            return nullptr;
        }
        std::memset(jit->memory_, 0, jit->size_);

        for (std::size_t id = 0; id < mc_section_count; ++id)
        {
            jit->base_[id] = jit->memory_ + offsets[id];
            if (id != static_cast<std::size_t>(SectionId::Bss)
                && !mc->sections[id].empty())
            {
                std::memcpy(
                    jit->base_[id],
                    mc->sections[id].data(),
                    mc->sections[id].size()
                );
            }
        }

        constexpr auto sec_text = static_cast<std::size_t>(SectionId::Text);
        std::uint8_t* const stub_base =
            jit->base_[sec_text]
            + ((mc->sections[sec_text].size() + 15u) & ~std::size_t{15u});

        jit->symbol_address_.assign(mc->symbols.size(), 0ull);
        for (std::size_t i = 0; i < mc->symbols.size(); ++i)
        {
            MCSymbol const& sym = mc->symbols[i];
            if (sym.section != section_undefined)
            {
                jit->symbol_address_[i] = reinterpret_cast<std::uintptr_t>(
                    jit->base_[sym.section] + sym.offset
                );
            }
            else
            {
                void* addr = nullptr;
                if (host != nullptr && host->resolve != nullptr)
                {
                    addr = host->resolve(
                        host->user,
                        mc->symbol_name(static_cast<std::uint32_t>(i))
                    );
                }
                if (addr == nullptr)
                {
                    addr = platform_resolve_symbol(
                        mc->symbol_name(static_cast<std::uint32_t>(i))
                    );
                }
                jit->symbol_address_[i] =
                    reinterpret_cast<std::uintptr_t>(addr);
            }
        }

        for (auto const& reloc : mc->relocs)
        {
            std::uint8_t* const place =
                jit->base_[reloc.section] + reloc.offset;
            std::uint64_t target = jit->symbol_address_[reloc.symbol];
            if (target == 0)
            {
                std::string_view const sym_name = mc->symbol_name(reloc.symbol);
                diag_emit(
                    diag,
                    DiagCode::LinkerUndefinedSymbol,
                    std::format("unresolved symbol {}", sym_name),
                    sym_name
                );
                return nullptr;
            }
            if (reloc.kind == RelocKind::Abs64)
            {
                std::uint64_t const val =
                    target + static_cast<std::uint64_t>(reloc.addend);
                std::memcpy(place, &val, 8);
            }
            else
            {
                if (stub_index[reloc.symbol] != invalid_id)
                {
                    std::uint8_t* const stub =
                        stub_base
                        + static_cast<std::size_t>(stub_index[reloc.symbol])
                              * jit_stub_size;
                    stub[0] = 0x48;
                    stub[1] = 0xB8;
                    std::memcpy(stub + 2, &target, 8);
                    stub[10] = 0xFF;
                    stub[11] = 0xE0;
                    target   = reinterpret_cast<std::uintptr_t>(stub);
                }
                std::int64_t const delta =
                    static_cast<std::int64_t>(
                        target + static_cast<std::uint64_t>(reloc.addend)
                    )
                    - static_cast<std::int64_t>(
                        reinterpret_cast<std::uintptr_t>(place)
                    );
                auto const narrow = static_cast<std::int32_t>(delta);
                if (delta != narrow)
                {
                    diag_emit(
                        diag,
                        DiagCode::BackendRelocationOverflow,
                        std::format(
                            "relocation to {} is out of range",
                            mc->symbol_name(reloc.symbol)
                        )
                    );
                    return nullptr;
                }
                std::memcpy(place, &narrow, 4);
            }
        }

        if (!platform_publish_code(jit->memory_, offsets[static_cast<std::size_t>(SectionId::Data)]))
        {
            diag_error_msg(diag, "cannot protect JIT code pages");
            return nullptr;
        }
        jit->mc_ = std::move(mc);
        return jit;
    }

    // ---- Streaming / Deferred LTO Driver Helpers ----------------------------

    inline bool lto_compile_to_object(
        LtoSession const&     session,
        LtoOptions const&     lto_options,
        CompileOptions const& compile_options,
        ByteBuffer&           out,
        Diag*                 diag = nullptr
    )
    {
        auto merged = session.materialize_merged(lto_options, diag);
        if (!merged)
        {
            return false;
        }
        CompileOptions opt = compile_options;
        opt.optimize_ir =
            false;  // already optimized during LTO materialization
        return compile_to_object(*merged, opt, out, diag);
    }

    inline bool lto_link_image(
        LtoSession const&     session,
        LtoOptions const&     lto_options,
        CompileOptions const& compile_options,
        ImageOptions const&   image,
        ByteBuffer&           out,
        Diag*                 diag = nullptr
    )
    {
        auto merged = session.materialize_merged(lto_options, diag);
        if (!merged)
        {
            return false;
        }
        CompileOptions opt = compile_options;
        opt.optimize_ir    = false;
        std::array<Module*, 1> mods{merged.get()};
        return link_image(mods, opt, image, out, diag);
    }

    [[nodiscard]] inline std::unique_ptr<JitImage> lto_jit_create(
        LtoSession const&     session,
        LtoOptions const&     lto_options,
        CompileOptions const& compile_options,
        JitHost const*        host = nullptr,
        Diag*                 diag = nullptr
    )
    {
        auto merged = session.materialize_merged(lto_options, diag);
        if (!merged)
        {
            return nullptr;
        }
        CompileOptions opt = compile_options;
        opt.optimize_ir    = false;
        return jit_create(*merged, opt, host, diag);
    }

}  // namespace light::codegen
