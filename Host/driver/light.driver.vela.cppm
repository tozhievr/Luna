// RFC-0004, sections 4 and 5. Standalone x86-64 Vela images.
export module light.driver.vela;
import std;
import light.driver.options;
import lunalint.text;

namespace light::driver::detail
{
    bool package_id(std::string_view id)
    {
        if (id.size() < 3 || id.size() > 127 || !id.contains('.'))
        {
            return false;
        }
        unsigned length = 0;
        for (char c : id)
        {
            if (c == '.' && length)
            {
                length = 0;
                continue;
            }
            if (!(c >= 'a' && c <= 'z')
                && !(length && (c == '-' || (c >= '0' && c <= '9'))))
            {
                return false;
            }
            if (++length > 31)
            {
                return false;
            }
        }
        return length != 0;
    }

    bool decode_digest(std::string_view hex, std::uint8_t* bytes)
    {
        if (hex.size() != 64)
        {
            return false;
        }
        for (unsigned i = 0; i < 32; ++i)
        {
            auto start = hex.data() + 2 * i;
            auto r     = std::from_chars(start, start + 2, bytes[i], 16);
            if (r.ec != std::errc{} || r.ptr != start + 2)
            {
                return false;
            }
        }
        return true;
    }

    export bool link_vela(
        DriverOptions const&      opts,
        cg::Module&               module,
        cg::CompileOptions const& options,
        cg::ByteBuffer&           out,
        cg::Diag&                 diag
    )
    {
        auto error = [&](std::string_view what)
        {
            cg::diag_error_msg(&diag, std::format("Vela: {}", what));
            return false;
        };
        if (opts.image_base || !opts.libraries.empty() || !opts.dlls.empty())
        {
            return error("fixed bases and external libraries are unsupported");
        }
        if (!package_id(opts.vela_package))
        {
            return error("invalid package id");
        }
        std::array<std::uint8_t, 32> publisher{};
        if (!decode_digest(opts.vela_publisher, publisher.data()))
        {
            return error("publisher must be 64 hexadecimal digits");
        }
        for (auto const& fn : module.funcs)
        {
            if (!fn || module.symbol_name(fn->symbol) != opts.entry)
            {
                continue;
            }
            if (fn->variadic || fn->ret_type != cg::Type::I32
                || (fn->param_count
                    && (fn->param_count != 1
                        || fn->value_type(0) != cg::Type::Ptr)))
            {
                return error(
                    "entry must return i32 and take zero arguments or a launch "
                    "pointer"
                );
            }
        }
        // Only objects containing absolute address slots need writable storage
        // for startup relocation. String literals and code remain R and RX.
        for (auto const& rel : module.relocs)
        {
            if (rel.pc32) continue;
            auto& owner = module.symbols.at(rel.owner);
            if (owner.section == cg::DataSec::RO)
                owner.section = cg::DataSec::RW;
        }
        auto mc = cg::detail::compile_to_mc(module, options, &diag);
        if (!mc)
        {
            return false;
        }
        using S = cg::SectionId;
        if (!mc->sections[std::size_t(S::Tls)].empty())
        {
            return error("TLS is unsupported");
        }
        std::vector<std::uint32_t> slots;
        auto& data = mc->sections[std::size_t(S::Data)];
        for (auto const& reloc : mc->relocs)
        {
            if (reloc.kind == cg::RelocKind::Pc32 || reloc.kind == cg::RelocKind::Plt32)
                continue;
            if (reloc.kind != cg::RelocKind::Abs64 ||
                reloc.section != std::uint8_t(S::Data) ||
                std::uint64_t(reloc.offset) + 8 > data.size())
                return error("absolute relocation outside initialized data");
            slots.push_back(reloc.offset);
        }
        auto& code = mc->sections[std::size_t(S::Text)].raw();
        // NPABI passes (number, a0, a1, a2) in RDI, RSI, RDX, RCX.
        // NextOS consumes RAX, RDI, RSI, RDX and clobbers RCX and R11.
        for (auto& Symbol : mc->symbols)
        {
            if (Symbol.section != cg::section_undefined
                || mc->names.get(Symbol.name) != "__luna_nextos_syscall")
                continue;
            constexpr std::uint8_t Gate[] = {
                0x48, 0x89, 0xf8, 0x48, 0x89, 0xf7,
                0x48, 0x89, 0xd6, 0x48, 0x89, 0xca,
                0x0f, 0x05, 0xc3
            };
            Symbol.section = std::uint8_t(S::Text);
            Symbol.is_function = true;
            Symbol.offset = static_cast<std::uint32_t>(code.size());
            Symbol.size = sizeof(Gate);
            code.insert(code.end(), std::begin(Gate), std::end(Gate));
        }
        auto stub = code.size();
        if (!slots.empty())
        {
            std::ranges::sort(slots);
            for (std::size_t i = 1; i < slots.size(); ++i)
                if (slots[i] - slots[i - 1] < 8)
                    return error("overlapping address slots");
            if (stub + 14ull * slots.size() + 5 > 0x7fffffff)
                return error("startup exceeds rel32 range");
            code.resize(stub + 14 * slots.size() + 5);
        }

        std::array<cg::MCModule const*, 1> units{mc.get()};
        cg::LinkOptions                    link{};
        cg::detail::Linker                 linker{units, link, &diag};
        linker.merge_sections();
        if (!linker.collect_definitions())
        {
            return false;
        }
        std::uint32_t m = 0, sym = 0;
        if (!linker.find_entry(opts.entry, m, sym)
            || !mc->symbols[sym].is_function
            || mc->symbols[sym].section != std::uint8_t(S::Text)
            || mc->symbols[sym].offset
                   >= mc->sections[std::size_t(S::Text)].size())
        {
            return error("entry function not found in RX");
        }

        constexpr std::array order{S::Text, S::RoData, S::Data, S::Bss};
        std::uint64_t        page = opts.vela_page;
        if (page != 4096 && page != 16'384)
        {
            return error("page size must be 4096 or 16384");
        }
        auto& b = out.raw();
        b.assign(page, 0);
        auto put =
            [&](std::size_t offset, std::uint64_t value, unsigned width = 8)
        {
            for (unsigned i = 0; i < width; ++i)
            {
                b[offset + i] = std::uint8_t(value >> (8 * i));
            }
        };
        std::uint64_t span  = page;
        unsigned      count = 0;
        for (unsigned k = 0; k < order.size(); ++k)
        {
            auto idx  = std::size_t(order[k]);
            auto size = linker.merged_size[idx];
            if (!size)
            {
                continue;
            }
            if (linker.merged_align[idx] > page)
            {
                return error("section alignment exceeds page");
            }
            auto len = (size + page - 1) & ~(page - 1);
            if (span + len > (1ull << 33))
            {
                return error("image exceeds 8 GiB");
            }
            auto map        = 192 + count++ * 40;
            linker.rva[idx] = span;
            put(map, span);
            put(map + 24, len);
            put(map + 32, k + 1, 1);
            if (order[k] != S::Bss)
            {
                put(map + 8, b.size());
                put(map + 16, len);
                b.resize(b.size() + len, k == 0 ? 0xcc : 0);
            }
            span += len;
        }
        if (!linker.apply_relocs(0))
        {
            return false;
        }
        for (auto section : {S::Text, S::RoData, S::Data})
        {
            auto idx   = std::size_t(section);
            auto bytes = linker.merged[idx].view();
            if (!bytes.empty())
            {
                std::ranges::copy(bytes, b.begin() + linker.rva[idx]);
            }
        }

        std::memcpy(b.data(), "VELA\r\n\x1a\n", 8);
        put(8, 1, 2);
        put(12, 160, 2);
        put(14, 1, 1);
        put(15, 1, 1);
        put(16, std::countr_zero(page), 1);
        put(17, 1, 1);
        put(18, 1, 2);
        put(24, b.size());
        put(32, span);
        auto entry = linker.symbol_rva(m, sym);
        if (!slots.empty())
        {
            // Preserve launch registers and stack. Each store is idempotent.
            auto start = linker.rva[std::size_t(S::Text)] + stub;
            auto ip = start;
            auto disp = [&](std::uint64_t target)
            {
                auto delta = std::int64_t(target) - std::int64_t(ip + 4);
                if (!std::in_range<std::int32_t>(delta)) return false;
                put(ip, std::uint32_t(delta), 4);
                ip += 4;
                return true;
            };
            for (auto offset : slots)
            {
                auto slot = linker.rva[std::size_t(S::Data)] + offset;
                std::uint64_t target = 0;
                for (unsigned i = 0; i < 8; ++i)
                    target |= std::uint64_t(b[slot + i]) << (i * 8);
                if (target < page || target > span)
                    return error("address initializer outside image");
                put(ip, 0x058d48, 3); // lea rax,[rip+target]
                ip += 3;
                if (!disp(target)) return error("address out of reach");
                put(ip, 0x058948, 3); // mov [rip+slot],rax
                ip += 3;
                if (!disp(slot)) return error("slot out of reach");
            }
            b[ip++] = 0xe9;
            if (!disp(entry)) return error("entry out of reach");
            entry = start;
        }
        put(40, entry);
        put(48, 160);
        put(128, 1, 4);
        put(136, 65'536);
        put(144, page);
        put(160, 1, 2);
        put(162, 1, 2);
        put(164, 40, 4);
        put(168, 192);
        put(176, count);
        put(184, 40 * count);
        std::string identity("NextOS.Module.1");
        identity.push_back(0);
        identity.append(
            reinterpret_cast<char const*>(publisher.data()),
            publisher.size()
        );
        identity += opts.vela_package;
        identity.push_back(0);
        identity += "main";
        decode_digest(lunalint::text::sha256_hex(identity), b.data() + 64);
        std::string_view image(
            reinterpret_cast<char const*>(b.data()),
            b.size()
        );
        return decode_digest(lunalint::text::sha256_hex(image), b.data() + 96);
    }
}  // namespace light::driver::detail
