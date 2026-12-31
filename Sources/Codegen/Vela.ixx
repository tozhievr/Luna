/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Codegen.LocalSymbols;
import Core.WorkspaceBudget;
import NextOS.ABI.Async;
import Vela.Wire;
import Vela.Crypto;
import Vela.JCS;

export namespace luna::skarn
{
    auto ValidAppId(Text id) noexcept -> bool
    {
        return !id.empty() && next::vela::jcs::is_valid_app_id(
            next::vela::StrView{&id[0], id.size()});
    }

    struct VelaProgram
    {
        static constexpr unsigned page = next::vela::kPage4K;
        LocalSymbols symbols;
        unsigned entry = 0;
        unsigned root = none;
        unsigned order[LocalSymbols::capacity];
        unsigned emitted = 0;
        // Pending rel32 words only live until final relocation. Reserve
        // the low bits for an offset in the output workspace.
        static constexpr unsigned linkShift = 22;
        static constexpr unsigned linkMask = (1u << linkShift) - 1;
        static_assert(WorkspaceBudget::codeBytes <= linkMask);
        static_assert(LocalSymbols::capacity <= (1u << (32 - linkShift)));

        auto Begin(Encoder& code, Writer& output) noexcept -> void
        {
            symbols.Reset();
            entry = 0;
            root = none;
            emitted = 0;
            code.out = output;
            code.out.size = page;
        }

        auto Append(Encoder& code, const Function& function,
                    const LowerDriver& driver) noexcept -> Error
        {
            if (code.out.bytes.size() < 2 * page) return Error::Limit;
            auto address = code.out.size;
            auto status = code.Encode(function, driver);
            if (status != Error::Ok) return status;
            if (code.out.full || code.out.size <= address) return Error::Limit;
            auto& current = symbols.items[symbols.current];
            current.address = address;
            current.length = code.out.size - address;
            if (emitted == LocalSymbols::capacity || code.out.size > linkMask) return Error::Limit;
            order[emitted++] = symbols.current;
            if (Equal(current.name, text("main"))) root = symbols.current;

            // Until final layout each rel32 slot stores a target index and
            // the previous call site in this function. Only calls actually
            // emitted by the encoder participate in reachability.
            for (unsigned i = 0; i < function.calls; ++i)
            {
                auto offset = code.calls[i];
                if (offset == none) continue;
                if (offset <= address || offset > code.out.size || code.out.size - offset < 4)
                {
                    return Error::InvalidMachine;
                }
                code.Patch(offset, (symbols.targets[i] << linkShift) | current.pending);
                current.pending = offset;
            }
            return Error::Ok;
        }

        auto Resolve(Encoder& code) noexcept -> Error
        {
            if (root >= symbols.count) return Error::Unsupported;
            auto data = reinterpret_cast<next::vela::u8*>(&code.out.bytes[0]);
            for (unsigned i = 0; i < symbols.count; ++i)
            {
                const auto& item = symbols.items[i];
                if (item.used && !item.address)
                    return symbols.Reject(text("missing definition for "), item.name);
            }

            // Mark a symbol when queued so recursive edges cannot enqueue
            // it twice. The entry stub is the only external caller.
            unsigned queue[LocalSymbols::capacity];
            queue[0] = root;
            unsigned count = 1;
            symbols.items[root].destination = 1;
            for (unsigned i = 0; i < count; ++i)
            {
                const auto& caller = symbols.items[queue[i]];
                unsigned offset = caller.pending;
                unsigned remaining = call_limit;
                while (offset)
                {
                    if (!remaining-- || offset <= caller.address || offset + 4 > caller.address + caller.length)
                        return Error::InvalidMachine;
                    auto link = next::vela::rd_u32_le(data + offset);
                    unsigned target = link >> linkShift;
                    if (target >= symbols.count) return Error::InvalidMachine;
                    if (!symbols.items[target].destination)
                    {
                        symbols.items[target].destination = 1;
                        queue[count++] = target;
                    }
                    offset = link & linkMask;
                }
            }

            // Definition order can differ from declaration order. Preserve
            // emission order so every move is either in place or leftward.
            unsigned end = page;
            for (unsigned i = 0; i < emitted; ++i)
            {
                auto& item = symbols.items[order[i]];
                if (!item.destination) continue;
                item.destination = end;
                end += item.length;
            }
            for (unsigned i = 0; i < emitted; ++i)
            {
                const auto& item = symbols.items[order[i]];
                if (!item.destination) continue;
                unsigned offset = item.pending;
                while (offset)
                {
                    auto link = next::vela::rd_u32_le(data + offset);
                    unsigned nextInstruction = item.destination + (offset - item.address) + 4;
                    code.Patch(offset, symbols.items[link >> linkShift].destination - nextInstruction);
                    offset = link & linkMask;
                }
                if (item.address != item.destination)
                {
                    for (unsigned j = 0; j < item.length; ++j)
                        data[item.destination + j] = data[item.address + j];
                }
            }
            entry = symbols.items[root].destination;
            code.out.size = end;
            return Error::Ok;
        }
    };

    // The process stack has the alignment of a function entry, but no
    // caller. Call main with an aligned stack, then tail-call the NPABI gate.
    auto ProcessEntry(Encoder& code, unsigned mainAddress) noexcept -> void
    {
        code.Little(0x08ec8348, 4); // sub rsp, 8
        code.Byte(0xe8);
        code.Little(mainAddress - (code.out.size + 4), 4);
        code.Little(0x08c48348, 4); // add rsp, 8
        code.Little(0xf06348, 3);   // movsxd rsi, eax
        code.Byte(0xbf);
        code.Little(static_cast<unsigned>(next::abi::Syscall::Exit), 4);
        code.Little(0xc931d231, 4); // xor edx, edx / xor ecx, ecx

        // Same four-argument gate as __luna_nextos_syscall.
        code.Little(0xf78948f88948ull, 6); // mov rax, rdi / mov rdi, rsi
        code.Little(0xca8948d68948ull, 6);
        code.Little(0xc3050f, 3);
    }

    auto WriteVela(Encoder& code, const VelaProgram& program,
                   Writer& output, Text appId) noexcept -> Error
    {
        if (!program.entry || !ValidAppId(appId)) return Error::Unsupported;
        constexpr unsigned page = next::vela::kPage4K;
        unsigned start = code.out.size;
        ProcessEntry(code, program.entry);
        if (code.out.full) return Error::Limit;
        unsigned length = (code.out.size + page - 1) & ~(page - 1);
        if (length > output.bytes.size()) return Error::Limit;

        auto data = reinterpret_cast<next::vela::u8*>(&output.bytes[0]);
        for (unsigned i = 0; i < page; ++i) data[i] = 0;
        for (unsigned i = code.out.size; i < length; ++i) data[i] = 0;

        next::vela::VelaHeader header{};
        for (unsigned i = 0; i < 8; ++i) header.magic[i] = next::vela::kVelaMagic[i];
        header.major = next::vela::kFormatMajor;
        header.header_bytes = next::vela::kVelaHeaderBytes;
        header.kind = static_cast<next::vela::u8>(next::vela::ImageKind::Vela);
        header.isa = static_cast<next::vela::u8>(next::vela::Isa::X86_64);
        header.page_shift = next::vela::kPageShift4K;
        header.abi = next::vela::kAbiV1;
        header.dir_count = 1;
        header.file_bytes = length;
        header.span = length;
        header.entry = start;
        header.dir_fo = next::vela::kVelaHeaderBytes;
        header.api_major = 1;
        header.stack_bytes = next::vela::kMinVelaStackBytes;
        header.hot_end = page;

        // Use an explicit development identity for unpackaged compiler
        // output. This does not sign or authorize the module for installation.
        next::vela::Digest32 publisher{};
        header.module_id = next::vela::crypto::derive_module_id(publisher,
            next::vela::StrView{&appId[0], appId.size()},
            next::vela::StrView{"main", 4});
        next::vela::MutByteSlice image{data, length};
        if (!next::vela::encode_vela_header(header, image)) return Error::Limit;

        auto directory = data + next::vela::kVelaHeaderBytes;
        next::vela::wr_u16_le(directory, static_cast<next::vela::u16>(next::vela::DirType::Map));
        next::vela::wr_u16_le(directory + 2, next::vela::kDirFlagRequired);
        next::vela::wr_u32_le(directory + 4, next::vela::kMapEntryBytes);
        next::vela::wr_u64_le(directory + 8, next::vela::kVelaHeaderBytes + next::vela::kDirEntryBytes);
        next::vela::wr_u64_le(directory + 16, 1);
        next::vela::wr_u64_le(directory + 24, next::vela::kMapEntryBytes);
        auto mapping = directory + next::vela::kDirEntryBytes;
        next::vela::wr_u64_le(mapping, page);
        next::vela::wr_u64_le(mapping + 8, page);
        next::vela::wr_u64_le(mapping + 16, length - page);
        next::vela::wr_u64_le(mapping + 24, length - page);
        mapping[32] = static_cast<next::vela::u8>(next::vela::MapClass::Rx);

        // The build ID covers the entire padded file with its own field zero.
        header.build_id = next::vela::crypto::sha256(image.as_const());
        if (!next::vela::encode_vela_header(header, image)) return Error::Limit;
        output.size = length;
        return Error::Ok;
    }
}
