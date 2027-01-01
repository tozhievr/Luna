/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

import pal.config;

// Native executables have no libc. The x86-64 drivers bind these declarations
// to the system calls of the target machine.
export namespace luna::pal::native
{
    extern "C" long luna_mmap(void*, usize, long, long, long, long);
    extern "C" long luna_mprotect(void*, usize, long);
    extern "C" long luna_munmap(void*, usize);
    extern "C" long luna_thread(void*, u32*);
    extern "C" long luna_futex(u32*, long, u32, const void*, u32*, u32);
    extern "C" long luna_gettid();
    extern "C" long luna_yield();

    inline auto protection(page_prot prot) noexcept -> long
    {
        if (prot == page_prot::read_write) return 3;
        if (prot == page_prot::read_exec) return 5;
        return static_cast<long>(prot);
    }

    inline auto alloc_pages(usize bytes, page_prot prot) noexcept -> mem_region
    {
        mem_region out;
        if (!bytes || bytes > ~usize(0) - 4095u)
        {
            out.status = pal_status::invalid_arg;
            return out;
        }
        usize size = (bytes + 4095u) & ~usize(4095);
        long flags = __luna_platform_type() == 3 ? 0x1002 : 0x22;
        long address = luna_mmap(nullptr, size, protection(prot), flags, -1, 0);
        if (address < 0)
        {
            out.status = pal_status::no_memory;
            return out;
        }
        out.base = reinterpret_cast<void*>(address);
        out.size = size;
        out.status = pal_status::ok;
        return out;
    }

    inline auto protect_pages(void* addr, usize bytes, page_prot prot) noexcept -> pal_status
    {
        if (!addr || !bytes) return pal_status::invalid_arg;
        if (luna_mprotect(addr, bytes, protection(prot)) != 0) return pal_status::access_denied;
        return pal_status::ok;
    }

    inline auto free_pages(void* addr, usize bytes) noexcept -> pal_status
    {
        if (addr && luna_munmap(addr, bytes ? bytes : 4096u) != 0)
            return pal_status::invalid_arg;
        return pal_status::ok;
    }

    // Remember both the original mapping and the requested size so that a
    // change of alignment never loses the mapping base or reads past the end.
    struct allocation
    {
        void* base;
        usize size;
        usize requested;
    };

    inline auto heap_alloc(usize bytes, usize align) noexcept -> void*
    {
        if (!align || (align & (align - 1u))) return nullptr;
        if (align < 16u) align = 16u;
        if (!bytes) bytes = 1;
        if (bytes > ~usize(0) - sizeof(allocation) - align) return nullptr;
        auto region = alloc_pages(bytes + sizeof(allocation) + align - 1u, page_prot::read_write);
        if (!region.base) return nullptr;
        uptr first = reinterpret_cast<uptr>(region.base) + sizeof(allocation);
        uptr start = (first + align - 1u) & ~(align - 1u);
        auto* meta = reinterpret_cast<allocation*>(start - sizeof(allocation));
        meta->base = region.base;
        meta->size = region.size;
        meta->requested = bytes;
        return reinterpret_cast<void*>(start);
    }

    inline void heap_free(void* address) noexcept
    {
        if (!address) return;
        auto* meta = static_cast<allocation*>(address) - 1;
        luna_munmap(meta->base, meta->size);
    }

    inline auto heap_realloc(void* address, usize bytes, usize align) noexcept -> void*
    {
        if (!address) return heap_alloc(bytes, align);
        if (!bytes)
        {
            heap_free(address);
            return nullptr;
        }
        auto* meta = static_cast<allocation*>(address) - 1;
        void* result = heap_alloc(bytes, align);
        if (!result) return nullptr;
        usize count = bytes < meta->requested ? bytes : meta->requested;
        auto* dst = static_cast<u8*>(result);
        auto* src = static_cast<u8*>(address);
        for (usize i = 0; i < count; ++i) dst[i] = src[i];
        heap_free(address);
        return result;
    }

    struct thread_state
    {
        u32 tid;
        usize size;
    };

    inline auto thread_spawn(thread_entry_fn fn, void* arg, usize bytes) noexcept -> thread_handle
    {
        thread_handle th{};
        if (!fn || bytes > ~usize(0) - 12288u) return th;
        if (!bytes) bytes = 1024u * 1024u;
        if (bytes < 16384u) bytes = 16384u;
        auto region = alloc_pages(bytes + 8192u, page_prot::read_write);
        if (!region.base) return th;
        auto* state = static_cast<thread_state*>(region.base);
        state->size = region.size;
        auto* guard = static_cast<u8*>(region.base) + 4096u;
        if (luna_mprotect(guard, 4096u, 0) != 0)
        {
            luna_munmap(region.base, region.size);
            return th;
        }
        auto* stack = reinterpret_cast<uptr*>(static_cast<u8*>(region.base) + region.size) - 2;
        stack[0] = reinterpret_cast<uptr>(fn);
        stack[1] = reinterpret_cast<uptr>(arg);
        long tid = luna_thread(stack, &state->tid);
        if (tid < 0)
        {
            luna_munmap(region.base, region.size);
            return th;
        }
        th.handle = state;
        th.id = static_cast<u64>(tid);
        return th;
    }

    inline auto thread_join(thread_handle& th) noexcept -> pal_status
    {
        if (!th.handle || th.id == static_cast<u64>(luna_gettid())) return pal_status::invalid_arg;
        auto* state = static_cast<thread_state*>(th.handle);
        for (;;)
        {
            u32 tid = __atomic_load_n(&state->tid, __ATOMIC_ACQUIRE);
            if (!tid) break;
            // The kernel wakes this shared futex after the thread has exited.
            long result = luna_futex(&state->tid, 0, tid, nullptr, nullptr, 0);
            if (result < 0 && result != -4 && result != -11) return pal_status::io_error;
        }
        if (luna_munmap(state, state->size) != 0) return pal_status::io_error;
        th.handle = nullptr;
        th.id = 0;
        return pal_status::ok;
    }
}
