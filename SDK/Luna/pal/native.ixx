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
}
