/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import NextOS.ABI.Async;
export import NextOS.ABI.Types;

// The Vela linker supplies this NPABI gate for the current process.
extern "C" unsigned long long __luna_nextos_syscall(unsigned long long,
    unsigned long long, unsigned long long, unsigned long long);

export namespace luna::pal
{
    // Exclusive queue for a single-threaded command with one pending operation.
    // A mismatched completion invalidates the queue for the rest of the run.
    struct ProcessQueue
    {
        const next::abi::StartupInfo* startup = nullptr;
        next::abi::OpId sequence{};
        bool failed = false;

        auto Capability(next::abi::CapType type) const -> next::abi::CapHandle
        {
            if (!startup || startup->ncaps > 16) return 0;
            for (unsigned i = 0; i < startup->ncaps; ++i)
            {
                if (startup->caps[i].type == type) return startup->caps[i].handle;
            }
            return 0;
        }

        auto Yield() noexcept -> void
        {
            (void)__luna_nextos_syscall(static_cast<next::abi::u64>(next::abi::Syscall::Yield),
                                        0, 0, 0);
        }

        auto Submit(next::abi::OpCode code, next::abi::CapHandle handle,
                    next::abi::u64 first, next::abi::u64 second = 0,
                    next::abi::u64 third = 0, next::abi::u64 fourth = 0,
                    next::abi::u16 flags = 0, next::abi::Completion* result = nullptr) -> next::abi::i64
        {
            if (failed || !handle) return -1;
            next::abi::AsyncOp op{};
            op.id = ++sequence;
            op.opcode = code;
            op.object = handle;
            op.arg0 = first;
            op.arg1 = second;
            op.arg2 = third;
            op.arg3 = fourth;
            op.flags = flags;
            next::abi::Completion reply{};
            if (__luna_nextos_syscall(static_cast<next::abi::u64>(next::abi::Syscall::Submit),
                    reinterpret_cast<next::abi::u64>(&op), 1, 0) != 1)
            {
                return -1;
            }
            if (__luna_nextos_syscall(static_cast<next::abi::u64>(next::abi::Syscall::Wait),
                    reinterpret_cast<next::abi::u64>(&reply), 1, 0) != 1
                || reply.id != op.id || reply.size != sizeof(next::abi::Completion))
            {
                failed = true;
                return -1;
            }
            if (result) *result = reply;
            return reply.result;
        }

        // Reports are optional. A kernel predating this operation still
        // runs the batch. Completion is always determined by process exit.
        auto Progress(next::abi::u32 completed, next::abi::u32 total) noexcept -> void
        {
            auto log = Capability(next::abi::CapType::Stdout);
            if (log && total && completed <= total)
                (void)Submit(next::abi::OpCode::TaskProgress, log, completed, total);
        }

        // Each FsWrite commits a CoW transaction. Submit a full transfer
        // when possible and reduce the request under memory pressure.
        // Only confirmed bytes advance the cursor, including short writes.
        auto WriteAll(next::abi::CapHandle files, next::abi::u64 file,
                      const unsigned char* data, next::abi::u32 size) -> bool
        {
            next::abi::u32 offset = 0;
            next::abi::u32 limit = next::abi::kFileTransferBytes;
            while (offset < size)
            {
                auto count = size - offset;
                if (count > limit) count = limit;
                auto wrote = Submit(next::abi::OpCode::FsWrite, files, file,
                    reinterpret_cast<next::abi::u64>(data + offset), count);
                if (wrote == static_cast<next::abi::i64>(next::abi::Status::NoMemory) && count > 4096)
                {
                    limit = count / 2;
                    continue;
                }
                if (wrote <= 0 || static_cast<next::abi::u64>(wrote) > count) return false;
                offset += static_cast<next::abi::u32>(wrote);
            }
            return true;
        }

        auto Exit(int status) -> int
        {
            (void)__luna_nextos_syscall(static_cast<next::abi::u64>(next::abi::Syscall::Exit),
                static_cast<next::abi::u64>(status), 0, 0);
            return status;
        }
    };
}
