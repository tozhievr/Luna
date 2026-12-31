/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import pal.config;

export namespace luna::pal::winnt
{
    inline constexpr i32 nt_pending = 0x103;
    inline constexpr i32 nt_timeout = 0x102;
    inline constexpr i32 nt_no_more_files = static_cast<i32>(0x80000006u);
    inline constexpr i32 nt_eof = static_cast<i32>(0xc0000011u);
    inline constexpr i32 nt_unsupported = static_cast<i32>(0xc00000bbu);
    inline constexpr i32 nt_invalid = static_cast<i32>(0xc000000du);
    inline constexpr i32 nt_no_memory = static_cast<i32>(0xc0000017u);
    inline constexpr i32 nt_too_small = static_cast<i32>(0xc0000023u);
    inline constexpr i64 unix_epoch_diff = 116444736000000000ll;

    struct unicode_str
    {
        u16 length = 0;
        u16 capacity = 0;
        char16_t* buffer = nullptr;
    };

    struct ansi_str
    {
        u16 length = 0;
        u16 capacity = 0;
        char* buffer = nullptr;
    };

    struct obj_attrs
    {
        u32 length = 48u;
        void* root = nullptr;
        unicode_str* name = nullptr;
        u32 flags = 0u;
        void* security = nullptr;
        void* qos = nullptr;
    };

    struct io_status_blk
    {
        i64 status = 0;
        u64 info = 0;
    };

    struct file_basic_info
    {
        i64 creation = 0;
        i64 access = 0;
        i64 write = 0;
        i64 change = 0;
        u32 attributes = 0u;
        u32 padding = 0u;
    };

    struct file_std_info
    {
        i64 allocation = 0;
        i64 end = 0;
        u32 links = 0u;
        u8 deleted = 0u;
        u8 directory = 0u;
        u16 padding = 0u;
    };

    struct file_net_open_info
    {
        i64 creation = 0;
        i64 access = 0;
        i64 write = 0;
        i64 change = 0;
        i64 allocation = 0;
        i64 end = 0;
        u32 attributes = 0u;
        u32 padding = 0u;
    };

    static_assert(sizeof(unicode_str) == 16 && sizeof(ansi_str) == 16);
    static_assert(sizeof(obj_attrs) == 48 && sizeof(io_status_blk) == 16);
    static_assert(sizeof(file_basic_info) == 40 && sizeof(file_std_info) == 24);
    static_assert(sizeof(file_net_open_info) == 56);

    [[nodiscard]] inline auto peb() noexcept -> u8*
    {
        u8* value = nullptr;
        __asm__ volatile("movq %%gs:0x60, %0" : "=r"(value));
        return value;
    }

    [[nodiscard]] inline auto teb_thread_id() noexcept -> u64
    {
        u64 value = 0;
        __asm__ volatile("movq %%gs:0x48, %0" : "=r"(value));
        return value;
    }

    [[nodiscard]] inline auto teb_process_id() noexcept -> u64
    {
        u64 value = 0;
        __asm__ volatile("movq %%gs:0x40, %0" : "=r"(value));
        return value;
    }

    inline void cpu_pause() noexcept
    {
        __asm__ volatile("pause" : : : "memory");
    }

    [[nodiscard]] inline auto current_process() noexcept -> void*
    {
        return reinterpret_cast<void*>(~static_cast<uptr>(0));
    }

    [[nodiscard]] inline auto map_nt_status(i32 st) noexcept -> pal_status
    {
        if (st >= 0)
        {
            return pal_status::ok;
        }
        u32 u = static_cast<u32>(st);
        if (u == 0xc000000du)
        {
            return pal_status::invalid_arg;
        }
        if (u == 0xc0000017u || u == 0xc000009au)
        {
            return pal_status::no_memory;
        }
        if (u == 0xc0000034u || u == 0xc000000fu || u == 0xc000003au)
        {
            return pal_status::not_found;
        }
        if (u == 0xc0000022u)
        {
            return pal_status::access_denied;
        }
        if (u == 0xc0000035u)
        {
            return pal_status::already_exists;
        }
        if (u == 0xc0000008u)
        {
            return pal_status::bad_handle;
        }
        if (u == 0xc0000023u || u == 0x80000005u)
        {
            return pal_status::buffer_too_small;
        }
        if (u == 0xc0000101u)
        {
            return pal_status::not_empty;
        }
        if (u == 0xc0000011u)
        {
            return pal_status::eof;
        }
        if (u == 0xc00000bbu)
        {
            return pal_status::not_supported;
        }
        return pal_status::io_error;
    }

    [[nodiscard]] inline auto nt_to_unix_ns(i64 nt_time) noexcept -> i64
    {
        if (nt_time <= unix_epoch_diff)
        {
            return 0;
        }
        return (nt_time - unix_epoch_diff) * 100ll;
    }
}

namespace luna::pal::winnt::detail
{
    template <typename val_t>
    [[nodiscard]] inline auto read_le(u8 const* p) noexcept -> val_t
    {
        u64 acc = 0;
        for (usize i = 0; i < sizeof(val_t); ++i)
        {
            acc |= static_cast<u64>(p[i]) << (i * 8u);
        }
        return static_cast<val_t>(acc);
    }

    [[nodiscard]] inline auto in_range(u64 off, u64 cnt, u64 total) noexcept -> bool
    {
        return off <= total && cnt <= total - off;
    }

    [[nodiscard]] inline auto cstr_len(char const* s) noexcept -> usize
    {
        usize n = 0;
        if (!s)
        {
            return 0;
        }
        while (s[n] != 0)
        {
            ++n;
        }
        return n;
    }

    [[nodiscard]] inline auto ascii_lower(char c) noexcept -> char
    {
        if (c >= 'A' && c <= 'Z')
        {
            return static_cast<char>(c + 32);
        }
        return c;
    }

    [[nodiscard]] inline auto find_ldr_base(char const* target_dll) noexcept -> void*
    {
        auto* proc = peb();
        if (!proc || !target_dll)
        {
            return nullptr;
        }
        auto* ldr = *reinterpret_cast<u8**>(proc + 0x18);
        if (!ldr)
        {
            return nullptr;
        }
        usize target_len = cstr_len(target_dll);
        auto* head = ldr + 0x20;
        auto* link = *reinterpret_cast<u8**>(head);
        for (u32 n = 0; link && link != head && n < 1024u; ++n)
        {
            auto* entry = link - 0x10;
            auto const* uname = reinterpret_cast<unicode_str const*>(entry + 0x58);
            bool match = uname->buffer != nullptr
                && static_cast<usize>(uname->length) == target_len * 2u;
            for (usize i = 0; match && i < target_len; ++i)
            {
                u16 ch = static_cast<u16>(uname->buffer[i]);
                if (ch >= static_cast<u16>('A') && ch <= static_cast<u16>('Z'))
                {
                    ch = static_cast<u16>(ch + 32u);
                }
                char exp_c = ascii_lower(target_dll[i]);
                match = ch == static_cast<u16>(static_cast<u8>(exp_c));
            }
            if (match)
            {
                return *reinterpret_cast<void**>(entry + 0x30);
            }
            link = *reinterpret_cast<u8**>(link);
        }
        return nullptr;
    }

    [[nodiscard]] inline auto resolve_pe_export(
        u8* image,
        u64 mapped_size,
        char const* name
    ) noexcept -> void*
    {
        if (!image || !name || !in_range(0, 64, mapped_size)
            || read_le<u16>(image) != 0x5a4du)
        {
            return nullptr;
        }
        u32 const pe = read_le<u32>(image + 60);
        if (!in_range(pe, 264, mapped_size))
        {
            return nullptr;
        }
        auto const* hdr = image + pe;
        if (read_le<u32>(hdr) != 0x4550u
            || read_le<u16>(hdr + 4) != 0x8664u
            || read_le<u16>(hdr + 20) < 240u
            || read_le<u16>(hdr + 24) != 0x20bu
            || read_le<u32>(hdr + 132) < 1u)
        {
            return nullptr;
        }
        u32 const img_size = read_le<u32>(hdr + 80);
        if (img_size > mapped_size || !in_range(pe, 264, img_size))
        {
            return nullptr;
        }
        u32 const exp_start = read_le<u32>(hdr + 136);
        u32 const exp_len = read_le<u32>(hdr + 140);
        if (exp_start == 0u || exp_len < 40u || !in_range(exp_start, exp_len, img_size))
        {
            return nullptr;
        }
        auto const* exports = image + exp_start;
        u32 const num_funcs = read_le<u32>(exports + 20);
        u32 const num_names = read_le<u32>(exports + 24);
        u32 const addr_rva = read_le<u32>(exports + 28);
        u32 const name_rva = read_le<u32>(exports + 32);
        u32 const ord_rva = read_le<u32>(exports + 36);
        if (!in_range(addr_rva, static_cast<u64>(num_funcs) * 4u, img_size)
            || !in_range(name_rva, static_cast<u64>(num_names) * 4u, img_size)
            || !in_range(ord_rva, static_cast<u64>(num_names) * 2u, img_size))
        {
            return nullptr;
        }
        u16 const sec_count = read_le<u16>(hdr + 6);
        u64 const sec_start = static_cast<u64>(pe) + 24u + read_le<u16>(hdr + 20);
        if (sec_count == 0u || sec_count > 96u
            || !in_range(sec_start, static_cast<u64>(sec_count) * 40u, img_size))
        {
            return nullptr;
        }
        for (u32 i = 0; i < num_names; ++i)
        {
            u32 const str_rva = read_le<u32>(image + name_rva + static_cast<u64>(i) * 4u);
            bool match = false;
            for (u32 j = 0; j < 256u; ++j)
            {
                if (!in_range(static_cast<u64>(str_rva) + j, 1, img_size)
                    || image[static_cast<u64>(str_rva) + j] != static_cast<u8>(name[j]))
                {
                    break;
                }
                if (name[j] == 0)
                {
                    match = true;
                    break;
                }
            }
            if (!match)
            {
                continue;
            }
            u16 const ordinal = read_le<u16>(image + ord_rva + static_cast<u64>(i) * 2u);
            if (ordinal >= num_funcs)
            {
                return nullptr;
            }
            u32 const rva = read_le<u32>(image + addr_rva + static_cast<u64>(ordinal) * 4u);
            if (rva == 0u || !in_range(rva, 1, img_size)
                || (rva >= exp_start && static_cast<u64>(rva) < static_cast<u64>(exp_start) + exp_len))
            {
                return nullptr;
            }
            for (u16 sec = 0; sec < sec_count; ++sec)
            {
                auto const* s = image + sec_start + static_cast<u64>(sec) * 40u;
                u32 const base = read_le<u32>(s + 12);
                u32 const ext = read_le<u32>(s + 8);
                if ((read_le<u32>(s + 36) & 0x20000000u) != 0u
                    && rva >= base
                    && static_cast<u64>(rva) - base < ext)
                {
                    return image + rva;
                }
            }
            return nullptr;
        }
        return nullptr;
    }

    [[nodiscard]] inline auto resolve_nt_uncached(char const* name) noexcept -> void*
    {
        auto* base = static_cast<u8*>(find_ldr_base("ntdll.dll"));
        if (!base)
        {
            return nullptr;
        }
        u32 const pe = read_le<u32>(base + 60);
        return resolve_pe_export(base, read_le<u32>(base + pe + 80), name);
    }

    struct export_slot
    {
        uptr address = 0ull;
        char name[64];

        constexpr export_slot() noexcept
        {
            for (u32 i = 0; i < 64u; ++i)
            {
                name[i] = 0;
            }
        }
    };

    inline export_slot nt_slots[128];
    inline u32 nt_slot_lock = 0u;

    inline void lock_u32(u32& mtx) noexcept
    {
        u32 spins = 0u;
        for (;;)
        {
            u32 prev = __atomic_exchange_n(&mtx, 1u, __ATOMIC_ACQUIRE);
            if (prev == 0u)
            {
                return;
            }
            cpu_pause();
            ++spins;
            if (spins == 64u)
            {
                spins = 0u;
            }
        }
    }

    inline void unlock_u32(u32& mtx) noexcept
    {
        __atomic_store_n(&mtx, 0u, __ATOMIC_RELEASE);
    }

    [[nodiscard]] inline auto resolve_nt_cached(char const* name) noexcept -> void*
    {
        if (!name)
        {
            return nullptr;
        }
        u32 hash = 2166136261u;
        usize len = 0;
        while (name[len] != 0 && len < 63u)
        {
            hash = (hash ^ static_cast<u8>(name[len])) * 16777619u;
            ++len;
        }
        if (name[len] != 0)
        {
            return resolve_nt_uncached(name);
        }
        for (usize probe = 0; probe < 128u; ++probe)
        {
            auto& slot = nt_slots[(hash + probe) & 127u];
            uptr raw_addr = __atomic_load_n(&slot.address, __ATOMIC_ACQUIRE);
            if (raw_addr != 0ull)
            {
                usize i = 0;
                while (i < len && slot.name[i] == name[i])
                {
                    ++i;
                }
                if (i == len && slot.name[i] == 0)
                {
                    return reinterpret_cast<void*>(raw_addr);
                }
                continue;
            }
            lock_u32(nt_slot_lock);
            if (slot.address == 0ull)
            {
                void* addr = resolve_nt_uncached(name);
                if (addr)
                {
                    for (usize i = 0; i <= len; ++i)
                    {
                        slot.name[i] = name[i];
                    }
                    __atomic_store_n(
                        &slot.address,
                        reinterpret_cast<uptr>(addr),
                        __ATOMIC_RELEASE
                    );
                }
                unlock_u32(nt_slot_lock);
                return addr;
            }
            unlock_u32(nt_slot_lock);
            --probe;
        }
        return resolve_nt_uncached(name);
    }

    template <typename fn_t>
    [[nodiscard]] inline auto nt_fn(char const* name) noexcept -> fn_t
    {
        return reinterpret_cast<fn_t>(resolve_nt_cached(name));
    }

    [[nodiscard]] inline auto ldr_proc_addr(void* mod, char const* name) noexcept -> void*
    {
        if (!mod || !name || name[0] == 0)
        {
            return nullptr;
        }
        usize len = cstr_len(name);
        if (len >= 65534u)
        {
            return nullptr;
        }
        ansi_str astr;
        astr.length = static_cast<u16>(len);
        astr.capacity = static_cast<u16>(len + 1u);
        astr.buffer = const_cast<char*>(name);
        using get_proc_t = i32 (*)(void*, ansi_str*, u32, void**);
        auto fn = nt_fn<get_proc_t>("LdrGetProcedureAddress");
        if (!fn)
        {
            return nullptr;
        }
        void* out = nullptr;
        if (fn(mod, &astr, 0u, &out) < 0)
        {
            return nullptr;
        }
        return out;
    }

    [[nodiscard]] inline auto ldr_load_ascii(char const* dll_utf8) noexcept -> void*
    {
        if (!dll_utf8 || dll_utf8[0] == 0)
        {
            return nullptr;
        }
        if (void* existing = find_ldr_base(dll_utf8))
        {
            return existing;
        }
        usize len = cstr_len(dll_utf8);
        if (len >= 511u)
        {
            return nullptr;
        }
        char16_t wide[512];
        for (usize i = 0; i <= len; ++i)
        {
            wide[i] = static_cast<char16_t>(static_cast<u8>(dll_utf8[i]));
        }
        unicode_str ustr;
        ustr.length = static_cast<u16>(len * 2u);
        ustr.capacity = static_cast<u16>((len + 1u) * 2u);
        ustr.buffer = wide;
        using load_dll_t = i32 (*)(char16_t const*, u32*, unicode_str*, void**);
        auto fn = nt_fn<load_dll_t>("LdrLoadDll");
        if (!fn)
        {
            return nullptr;
        }
        void* mod = nullptr;
        if (fn(nullptr, nullptr, &ustr, &mod) < 0)
        {
            return nullptr;
        }
        return mod;
    }

    template <typename fn_t>
    [[nodiscard]] inline auto k32_fn(char const* name) noexcept -> fn_t
    {
        void* k32 = find_ldr_base("kernel32.dll");
        if (!k32)
        {
            k32 = ldr_load_ascii("kernel32.dll");
        }
        return reinterpret_cast<fn_t>(ldr_proc_addr(k32, name));
    }

    inline auto nt_close(void* handle) noexcept -> i32
    {
        using close_t = i32 (*)(void*);
        auto fn = nt_fn<close_t>("NtClose");
        return fn ? fn(handle) : nt_unsupported;
    }

    inline auto nt_wait(void* handle, i64 const* timeout) noexcept -> i32
    {
        using wait_t = i32 (*)(void*, u8, i64 const*);
        auto fn = nt_fn<wait_t>("NtWaitForSingleObject");
        return fn ? fn(handle, 0u, timeout) : nt_unsupported;
    }

    [[nodiscard]] inline auto process_heap() noexcept -> void*
    {
        auto* p = peb();
        return p ? *reinterpret_cast<void**>(p + 0x30) : nullptr;
    }

    [[nodiscard]] inline auto raw_heap_alloc(usize bytes) noexcept -> void*
    {
        using alloc_t = void* (*)(void*, u32, usize);
        auto fn = nt_fn<alloc_t>("RtlAllocateHeap");
        void* heap = process_heap();
        return (fn && heap) ? fn(heap, 0u, bytes == 0u ? 1u : bytes) : nullptr;
    }

    [[nodiscard]] inline auto raw_heap_realloc(void* ptr, usize bytes) noexcept -> void*
    {
        using realloc_t = void* (*)(void*, u32, void*, usize);
        auto fn = nt_fn<realloc_t>("RtlReAllocateHeap");
        void* heap = process_heap();
        return (fn && heap) ? fn(heap, 0u, ptr, bytes == 0u ? 1u : bytes) : nullptr;
    }

    inline void raw_heap_free(void* ptr) noexcept
    {
        if (!ptr)
        {
            return;
        }
        using free_t = u8 (*)(void*, u32, void*);
        auto fn = nt_fn<free_t>("RtlFreeHeap");
        void* heap = process_heap();
        if (fn && heap)
        {
            (void)fn(heap, 0u, ptr);
        }
    }

    [[nodiscard]] inline auto utf8_to_nt_path(
        char const* path_utf8,
        unicode_str& out_nt
    ) noexcept -> i32
    {
        using conv_t = i32 (*)(char16_t*, u32, u32*, char const*, u32);
        using dos_to_nt_t = i32 (*)(char16_t const*, unicode_str*, char16_t**, void*);
        auto conv = nt_fn<conv_t>("RtlUTF8ToUnicodeN");
        auto to_nt = nt_fn<dos_to_nt_t>("RtlDosPathNameToNtPathName_U_WithStatus");
        if (!conv || !to_nt)
        {
            return nt_unsupported;
        }
        usize len = cstr_len(path_utf8);
        if (len == 0u || len >= 32767u)
        {
            return nt_invalid;
        }
        auto* wide = static_cast<char16_t*>(raw_heap_alloc((len + 1u) * 2u));
        if (!wide)
        {
            return nt_no_memory;
        }
        u32 bytes = 0u;
        i32 st = conv(wide, static_cast<u32>(len * 2u), &bytes, path_utf8, static_cast<u32>(len));
        if (st != 0)
        {
            raw_heap_free(wide);
            return st < 0 ? st : nt_invalid;
        }
        wide[bytes / 2u] = 0;
        st = to_nt(wide, &out_nt, nullptr, nullptr);
        raw_heap_free(wide);
        return st;
    }

    inline void free_nt_path(unicode_str& s) noexcept
    {
        using free_t = void (*)(unicode_str*);
        auto fn = nt_fn<free_t>("RtlFreeUnicodeString");
        if (fn && s.buffer)
        {
            fn(&s);
        }
        s.buffer = nullptr;
        s.length = 0;
        s.capacity = 0;
    }

    [[nodiscard]] inline auto u16_to_utf8(
        char16_t const* src,
        u32 src_bytes,
        char* dst,
        u64 cap,
        u64& out_len
    ) noexcept -> pal_status
    {
        out_len = 0;
        using conv_t = i32 (*)(char*, u32, u32*, char16_t const*, u32);
        auto conv = nt_fn<conv_t>("RtlUnicodeToUTF8N");
        if (!conv)
        {
            return pal_status::not_supported;
        }
        u32 needed = 0u;
        i32 st = conv(nullptr, 0u, &needed, src, src_bytes);
        if (st < 0)
        {
            return map_nt_status(st);
        }
        out_len = needed;
        if (!dst || cap <= needed)
        {
            return pal_status::buffer_too_small;
        }
        st = conv(dst, needed, &needed, src, src_bytes);
        if (st < 0)
        {
            return map_nt_status(st);
        }
        dst[needed] = 0;
        out_len = needed;
        return pal_status::ok;
    }

    [[nodiscard]] inline auto map_prot_flags(page_prot prot) noexcept -> u32
    {
        switch (prot)
        {
            case page_prot::no_access: return 0x01u;
            case page_prot::read_only: return 0x02u;
            case page_prot::read_write: return 0x04u;
            case page_prot::read_exec: return 0x20u;
            case page_prot::read_write_exec: return 0x40u;
        }
        return 0x04u;
    }

    [[nodiscard]] inline auto query_file_info(
        void* handle,
        void* buf,
        u32 len,
        u32 info_class
    ) noexcept -> i32
    {
        using query_t = i32 (*)(void*, io_status_blk*, void*, u32, u32);
        auto fn = nt_fn<query_t>("NtQueryInformationFile");
        if (!fn)
        {
            return nt_unsupported;
        }
        io_status_blk io;
        i32 st = fn(handle, &io, buf, len, info_class);
        if (st == nt_pending)
        {
            (void)nt_wait(handle, nullptr);
            st = static_cast<i32>(io.status);
        }
        return st;
    }

    struct thread_trampoline_ctx
    {
        thread_entry_fn fn = nullptr;
        void* arg = nullptr;
    };

    struct thread_basic_info
    {
        i64 exit_status = 0;
        void* teb = nullptr;
        u64 pid = 0;
        u64 tid = 0;
        u64 affinity = 0;
        i32 prio = 0;
        i32 base_prio = 0;
    };

    struct client_id_info
    {
        void* unique_process = nullptr;
        void* unique_thread = nullptr;
    };

    struct tz_info_data
    {
        i32 bias = 0;
        u8 body[168];

        constexpr tz_info_data() noexcept
        {
            for (u32 i = 0; i < 168u; ++i)
            {
                body[i] = 0u;
            }
        }
    };

    inline auto thread_trampoline(void* raw) noexcept -> i32
    {
        auto* ctx = static_cast<thread_trampoline_ctx*>(raw);
        if (ctx)
        {
            thread_entry_fn fn = ctx->fn;
            void* arg = ctx->arg;
            raw_heap_free(ctx);
            if (fn)
            {
                fn(arg);
            }
        }
        return 0;
    }
}

export namespace luna::pal::winnt
{
    [[nodiscard]] inline auto resolve_nt_function(char const* name) noexcept -> void*
    {
        return detail::resolve_nt_cached(name);
    }

    [[nodiscard]] inline auto resolve_k32_function(char const* name) noexcept -> void*
    {
        void* mod = detail::find_ldr_base("kernel32.dll");
        if (!mod)
        {
            mod = detail::ldr_load_ascii("kernel32.dll");
        }
        return detail::ldr_proc_addr(mod, name);
    }

    [[nodiscard]] inline auto alloc_pages(
        usize bytes,
        page_prot prot = page_prot::read_write
    ) noexcept -> mem_region
    {
        mem_region out;
        if (bytes == 0u)
        {
            out.status = pal_status::invalid_arg;
            return out;
        }
        using alloc_t = i32 (*)(void*, void**, usize, usize*, u32, u32);
        auto fn = detail::nt_fn<alloc_t>("NtAllocateVirtualMemory");
        if (!fn)
        {
            out.status = pal_status::not_supported;
            return out;
        }
        usize sz = bytes;
        i32 st = fn(
            current_process(),
            &out.base,
            0u,
            &sz,
            0x3000u,
            detail::map_prot_flags(prot)
        );
        if (st < 0)
        {
            out.base = nullptr;
            out.size = 0;
            out.status = map_nt_status(st);
            return out;
        }
        out.size = sz;
        out.status = pal_status::ok;
        return out;
    }

    [[nodiscard]] inline auto protect_pages(
        void* addr,
        usize bytes,
        page_prot prot
    ) noexcept -> pal_status
    {
        if (!addr || bytes == 0u)
        {
            return pal_status::invalid_arg;
        }
        using prot_t = i32 (*)(void*, void**, usize*, u32, u32*);
        auto fn = detail::nt_fn<prot_t>("NtProtectVirtualMemory");
        if (!fn)
        {
            return pal_status::not_supported;
        }
        void* base = addr;
        usize sz = bytes;
        u32 old_prot = 0u;
        i32 st = fn(current_process(), &base, &sz, detail::map_prot_flags(prot), &old_prot);
        return map_nt_status(st);
    }

    [[nodiscard]] inline auto free_pages(void* addr, usize /*bytes*/ = 0u) noexcept -> pal_status
    {
        if (!addr)
        {
            return pal_status::ok;
        }
        using free_t = i32 (*)(void*, void**, usize*, u32);
        auto fn = detail::nt_fn<free_t>("NtFreeVirtualMemory");
        if (!fn)
        {
            return pal_status::not_supported;
        }
        void* base = addr;
        usize sz = 0u;
        return map_nt_status(fn(current_process(), &base, &sz, 0x8000u));
    }

    [[nodiscard]] inline auto heap_alloc(usize bytes, usize align = 16u) noexcept -> void*
    {
        if (align <= 16u)
        {
            return detail::raw_heap_alloc(bytes);
        }
        usize total = bytes + align + sizeof(void*);
        void* raw = detail::raw_heap_alloc(total);
        if (!raw)
        {
            return nullptr;
        }
        uptr addr = reinterpret_cast<uptr>(raw) + sizeof(void*);
        uptr aligned = (addr + (align - 1u)) & ~(align - 1u);
        reinterpret_cast<void**>(aligned)[-1] = raw;
        return reinterpret_cast<void*>(aligned);
    }

    [[nodiscard]] inline auto heap_realloc(
        void* ptr,
        usize new_bytes,
        usize align = 16u
    ) noexcept -> void*
    {
        if (!ptr)
        {
            return heap_alloc(new_bytes, align);
        }
        if (align <= 16u)
        {
            return detail::raw_heap_realloc(ptr, new_bytes);
        }
        void* next = heap_alloc(new_bytes, align);
        if (!next)
        {
            return nullptr;
        }
        auto* dst = static_cast<u8*>(next);
        auto const* src = static_cast<u8 const*>(ptr);
        for (usize i = 0; i < new_bytes; ++i)
        {
            dst[i] = src[i];
        }
        detail::raw_heap_free(reinterpret_cast<void**>(ptr)[-1]);
        return next;
    }

    inline void heap_free(void* ptr, usize align = 16u) noexcept
    {
        if (!ptr)
        {
            return;
        }
        if (align <= 16u)
        {
            detail::raw_heap_free(ptr);
        }
        else
        {
            detail::raw_heap_free(reinterpret_cast<void**>(ptr)[-1]);
        }
    }

    inline auto fast_fill_bytes(void* dst, u8 val, usize len) noexcept -> void*
    {
        auto* p = static_cast<u8*>(dst);
        usize i = 0;
        u64 word = static_cast<u64>(val) * 0x0101010101010101ull;
        while (i + 8u <= len)
        {
            *reinterpret_cast<u64*>(p + i) = word;
            i += 8u;
        }
        while (i < len)
        {
            p[i] = val;
            ++i;
        }
        return dst;
    }

    inline auto fast_copy_bytes(void* dst, void const* src, usize len) noexcept -> void*
    {
        auto* d = static_cast<u8*>(dst);
        auto const* s = static_cast<u8 const*>(src);
        usize i = 0;
        while (i + 8u <= len)
        {
            *reinterpret_cast<u64*>(d + i) = *reinterpret_cast<u64 const*>(s + i);
            i += 8u;
        }
        while (i < len)
        {
            d[i] = s[i];
            ++i;
        }
        return dst;
    }

    inline auto fast_move_bytes(void* dst, void const* src, usize len) noexcept -> void*
    {
        if (len == 0u || dst == src)
        {
            return dst;
        }
        auto* d = static_cast<u8*>(dst);
        auto const* s = static_cast<u8 const*>(src);
        if (reinterpret_cast<uptr>(d) < reinterpret_cast<uptr>(s))
        {
            return fast_copy_bytes(dst, src, len);
        }
        usize i = len;
        while (i >= 8u)
        {
            i -= 8u;
            *reinterpret_cast<u64*>(d + i) = *reinterpret_cast<u64 const*>(s + i);
        }
        while (i > 0u)
        {
            --i;
            d[i] = s[i];
        }
        return dst;
    }

    [[nodiscard]] inline auto fast_compare_bytes(
        void const* lhs,
        void const* rhs,
        usize len
    ) noexcept -> i32
    {
        auto const* a = static_cast<u8 const*>(lhs);
        auto const* b = static_cast<u8 const*>(rhs);
        usize i = 0;
        while (i + 8u <= len)
        {
            if (*reinterpret_cast<u64 const*>(a + i) != *reinterpret_cast<u64 const*>(b + i))
            {
                break;
            }
            i += 8u;
        }
        while (i < len)
        {
            if (a[i] != b[i])
            {
                return a[i] < b[i] ? -1 : 1;
            }
            ++i;
        }
        return 0;
    }

    [[nodiscard]] inline auto futex_wait(
        u32* addr,
        u32 expected,
        u64 timeout_ns = config::infinite_timeout
    ) noexcept -> pal_status
    {
        if (!addr)
        {
            return pal_status::invalid_arg;
        }
        using wait_addr_t = i32 (*)(void*, void*, usize, i64 const*);
        auto fn = detail::nt_fn<wait_addr_t>("RtlWaitOnAddress");
        if (!fn)
        {
            return pal_status::not_supported;
        }
        i64 nt_to = 0;
        i64 const* p_to = nullptr;
        if (timeout_ns != config::infinite_timeout)
        {
            i64 ticks = static_cast<i64>(timeout_ns / 100ull);
            if (ticks == 0 && timeout_ns > 0ull)
            {
                ticks = 1;
            }
            nt_to = -ticks;
            p_to = &nt_to;
        }
        u32 cmp = expected;
        i32 st = fn(addr, &cmp, sizeof(u32), p_to);
        if (st == nt_timeout)
        {
            return pal_status::timed_out;
        }
        return map_nt_status(st);
    }

    inline void futex_wake_one(u32* addr) noexcept
    {
        if (!addr)
        {
            return;
        }
        using wake_t = void (*)(void*);
        auto fn = detail::nt_fn<wake_t>("RtlWakeAddressSingle");
        if (fn)
        {
            fn(addr);
        }
    }

    inline void futex_wake_all(u32* addr) noexcept
    {
        if (!addr)
        {
            return;
        }
        using wake_t = void (*)(void*);
        auto fn = detail::nt_fn<wake_t>("RtlWakeAddressAll");
        if (fn)
        {
            fn(addr);
        }
    }

    [[nodiscard]] inline auto thread_id() noexcept -> u64
    {
        return teb_thread_id();
    }

    inline void thread_yield() noexcept
    {
        using yield_t = i32 (*)();
        auto fn = detail::nt_fn<yield_t>("NtYieldExecution");
        if (fn)
        {
            (void)fn();
        }
    }

    inline void sleep_ns(u64 ns) noexcept
    {
        using delay_t = i32 (*)(u8, i64 const*);
        auto fn = detail::nt_fn<delay_t>("NtDelayExecution");
        if (!fn)
        {
            return;
        }
        i64 ticks = static_cast<i64>(ns / 100ull);
        if (ticks == 0 && ns > 0ull)
        {
            ticks = 1;
        }
        i64 interval = -ticks;
        (void)fn(0u, &interval);
    }

    [[nodiscard]] inline auto thread_spawn(
        thread_entry_fn fn,
        void* arg,
        usize stack_bytes = 0u
    ) noexcept -> thread_handle
    {
        thread_handle out;
        if (!fn)
        {
            return out;
        }
        auto* ctx = static_cast<detail::thread_trampoline_ctx*>(
            detail::raw_heap_alloc(sizeof(detail::thread_trampoline_ctx))
        );
        if (!ctx)
        {
            return out;
        }
        ctx->fn = fn;
        ctx->arg = arg;
        using create_t = i32 (*)(
            void**, u32, obj_attrs*, void*,
            i32 (*)(void*), void*, u32, usize, usize, usize, void*
        );
        auto create_fn = detail::nt_fn<create_t>("NtCreateThreadEx");
        if (create_fn)
        {
            void* handle = nullptr;
            i32 st = create_fn(
                &handle,
                0x1fffffu,
                nullptr,
                current_process(),
                detail::thread_trampoline,
                ctx,
                0u,
                0u,
                stack_bytes,
                stack_bytes,
                nullptr
            );
            if (st >= 0 && handle)
            {
                out.handle = handle;
                detail::thread_basic_info tbi;
                using query_t = i32 (*)(void*, u32, void*, u32, u32*);
                auto qfn = detail::nt_fn<query_t>("NtQueryInformationThread");
                if (qfn && qfn(handle, 0u, &tbi, sizeof(tbi), nullptr) >= 0)
                {
                    out.id = tbi.tid;
                }
                return out;
            }
        }
        using rtl_thread_t = i32 (*)(
            void*, void*, u8, u32, usize, usize,
            i32 (*)(void*), void*, void**, detail::client_id_info*
        );
        auto rtl_fn = detail::nt_fn<rtl_thread_t>("RtlCreateUserThread");
        if (rtl_fn)
        {
            void* handle = nullptr;
            detail::client_id_info cid;
            i32 st = rtl_fn(
                current_process(),
                nullptr,
                0u,
                0u,
                stack_bytes,
                stack_bytes,
                detail::thread_trampoline,
                ctx,
                &handle,
                &cid
            );
            if (st >= 0 && handle)
            {
                out.handle = handle;
                out.id = reinterpret_cast<u64>(cid.unique_thread);
                return out;
            }
        }
        detail::raw_heap_free(ctx);
        return out;
    }

    [[nodiscard]] inline auto thread_join(thread_handle& th) noexcept -> pal_status
    {
        if (!th.handle)
        {
            return pal_status::bad_handle;
        }
        i32 st = detail::nt_wait(th.handle, nullptr);
        (void)detail::nt_close(th.handle);
        th.handle = nullptr;
        th.id = 0;
        return map_nt_status(st);
    }

    [[nodiscard]] inline auto thread_detach(thread_handle& th) noexcept -> pal_status
    {
        if (!th.handle)
        {
            return pal_status::bad_handle;
        }
        i32 st = detail::nt_close(th.handle);
        th.handle = nullptr;
        th.id = 0;
        return map_nt_status(st);
    }

    [[nodiscard]] inline auto hardware_concurrency() noexcept -> u32
    {
        auto* p = peb();
        if (!p)
        {
            return 1u;
        }
        u32 n = *reinterpret_cast<u32 const*>(p + 0xb8);
        return n > 0u ? n : 1u;
    }

    [[nodiscard]] inline auto tls_alloc(tls_slot& out) noexcept -> pal_status
    {
        using tls_alloc_t = u32 (*)();
        auto fn = detail::k32_fn<tls_alloc_t>("TlsAlloc");
        if (!fn)
        {
            return pal_status::not_supported;
        }
        u32 idx = fn();
        if (idx == ~0u)
        {
            return pal_status::no_memory;
        }
        out.index = idx;
        return pal_status::ok;
    }

    [[nodiscard]] inline auto tls_free(tls_slot slot) noexcept -> pal_status
    {
        if (!slot.valid())
        {
            return pal_status::invalid_arg;
        }
        using tls_free_t = i32 (*)(u32);
        auto fn = detail::k32_fn<tls_free_t>("TlsFree");
        if (!fn)
        {
            return pal_status::not_supported;
        }
        return fn(slot.index) != 0 ? pal_status::ok : pal_status::invalid_arg;
    }

    [[nodiscard]] inline auto tls_get(tls_slot slot) noexcept -> void*
    {
        if (!slot.valid())
        {
            return nullptr;
        }
        using tls_get_t = void* (*)(u32);
        auto fn = detail::k32_fn<tls_get_t>("TlsGetValue");
        return fn ? fn(slot.index) : nullptr;
    }

    [[nodiscard]] inline auto tls_set(tls_slot slot, void* value) noexcept -> pal_status
    {
        if (!slot.valid())
        {
            return pal_status::invalid_arg;
        }
        using tls_set_t = i32 (*)(u32, void*);
        auto fn = detail::k32_fn<tls_set_t>("TlsSetValue");
        if (!fn)
        {
            return pal_status::not_supported;
        }
        return fn(slot.index, value) != 0 ? pal_status::ok : pal_status::invalid_arg;
    }

    [[nodiscard]] inline auto iocp_create(void*& port, u32 concurrency = 0u) noexcept -> pal_status
    {
        port = nullptr;
        using create_t = i32 (*)(void**, u32, obj_attrs*, u32);
        auto fn = detail::nt_fn<create_t>("NtCreateIoCompletion");
        if (!fn)
        {
            return pal_status::not_supported;
        }
        return map_nt_status(fn(&port, 0x1f0003u, nullptr, concurrency));
    }

    inline void iocp_destroy(void*& port) noexcept
    {
        if (port)
        {
            (void)detail::nt_close(port);
            port = nullptr;
        }
    }

    [[nodiscard]] inline auto iocp_submit(void* port, io_op* op) noexcept -> pal_status
    {
        if (!port || !op)
        {
            return pal_status::invalid_arg;
        }
        using set_t = i32 (*)(void*, void*, void*, i32, usize);
        auto fn = detail::nt_fn<set_t>("NtSetIoCompletion");
        if (!fn)
        {
            return pal_status::not_supported;
        }
        return map_nt_status(fn(port, reinterpret_cast<void*>(1), op, 0, 0u));
    }

    [[nodiscard]] inline auto iocp_poll(
        void* port,
        io_op*& out_op,
        u64 timeout_ns = 0ull
    ) noexcept -> pal_status
    {
        out_op = nullptr;
        if (!port)
        {
            return pal_status::bad_handle;
        }
        using rem_t = i32 (*)(void*, void**, void**, io_status_blk*, i64 const*);
        auto fn = detail::nt_fn<rem_t>("NtRemoveIoCompletion");
        if (!fn)
        {
            return pal_status::not_supported;
        }
        i64 nt_to = 0;
        i64 const* p_to = nullptr;
        if (timeout_ns != config::infinite_timeout)
        {
            i64 ticks = static_cast<i64>(timeout_ns / 100ull);
            nt_to = -ticks;
            p_to = &nt_to;
        }
        void* key = nullptr;
        void* ctx = nullptr;
        io_status_blk io;
        i32 st = fn(port, &key, &ctx, &io, p_to);
        if (st == nt_timeout)
        {
            return pal_status::timed_out;
        }
        if (st < 0)
        {
            return map_nt_status(st);
        }
        out_op = static_cast<io_op*>(ctx);
        if (out_op && out_op->callback)
        {
            out_op->callback(out_op->context, out_op->status, out_op->bytes);
        }
        return pal_status::ok;
    }

    [[nodiscard]] inline auto steady_now_ns() noexcept -> i64
    {
        using qpc_t = i32 (*)(i64*, i64*);
        auto fn = detail::nt_fn<qpc_t>("NtQueryPerformanceCounter");
        if (!fn)
        {
            return 0;
        }
        i64 counter = 0;
        i64 freq = 1;
        if (fn(&counter, &freq) < 0 || freq <= 0)
        {
            return 0;
        }
        return (counter / freq) * 1000000000ll
            + ((counter % freq) * 1000000000ll) / freq;
    }

    [[nodiscard]] inline auto system_now_ns() noexcept -> i64
    {
        using sys_t = i32 (*)(i64*);
        auto fn = detail::nt_fn<sys_t>("NtQuerySystemTime");
        if (!fn)
        {
            return 0;
        }
        i64 ticks = 0;
        if (fn(&ticks) < 0)
        {
            return 0;
        }
        return nt_to_unix_ns(ticks);
    }

    [[nodiscard]] inline auto high_res_now_ns() noexcept -> i64
    {
        return steady_now_ns();
    }

    [[nodiscard]] inline auto entropy_bytes(void* dst, u64 len) noexcept -> pal_status
    {
        if (!dst && len > 0ull)
        {
            return pal_status::invalid_arg;
        }
        if (len == 0ull)
        {
            return pal_status::ok;
        }
        void* bcrypt = detail::ldr_load_ascii("bcrypt.dll");
        if (bcrypt)
        {
            using gen_t = i32 (*)(void*, u8*, u32, u32);
            auto fn = reinterpret_cast<gen_t>(detail::ldr_proc_addr(bcrypt, "BCryptGenRandom"));
            if (fn)
            {
                auto* out = static_cast<u8*>(dst);
                u64 off = 0ull;
                while (off < len)
                {
                    u64 rem = len - off;
                    u32 chunk = rem > 0x7ffffffful ? 0x7fffffffu : static_cast<u32>(rem);
                    i32 st = fn(nullptr, out + off, chunk, 2u);
                    if (st < 0)
                    {
                        return map_nt_status(st);
                    }
                    off += chunk;
                }
                return pal_status::ok;
            }
        }
        void* cryptbase = detail::ldr_load_ascii("cryptbase.dll");
        if (cryptbase)
        {
            using rtl_gen_t = u8 (*)(void*, u32);
            auto fn = reinterpret_cast<rtl_gen_t>(
                detail::ldr_proc_addr(cryptbase, "SystemFunction036")
            );
            if (fn)
            {
                auto* out = static_cast<u8*>(dst);
                u64 off = 0ull;
                while (off < len)
                {
                    u64 rem = len - off;
                    u32 chunk = rem > 0x7ffffffful ? 0x7fffffffu : static_cast<u32>(rem);
                    if (fn(out + off, chunk) == 0u)
                    {
                        return pal_status::io_error;
                    }
                    off += chunk;
                }
                return pal_status::ok;
            }
        }
        return pal_status::not_supported;
    }

    [[nodiscard]] inline auto local_utc_offset_sec() noexcept -> i32
    {
        detail::tz_info_data info;
        using get_tz_t = u32 (*)(detail::tz_info_data*);
        auto k32_tz = detail::k32_fn<get_tz_t>("GetTimeZoneInformation");
        if (k32_tz)
        {
            u32 id = k32_tz(&info);
            if (id != ~0u)
            {
                i32 extra = 0;
                if (id == 1u)
                {
                    extra = *reinterpret_cast<i32 const*>(info.body + 80);
                }
                else if (id == 2u)
                {
                    extra = *reinterpret_cast<i32 const*>(info.body + 164);
                }
                return -(info.bias + extra) * 60;
            }
        }
        using rtl_tz_t = i32 (*)(detail::tz_info_data*);
        auto rtl_tz = detail::nt_fn<rtl_tz_t>("RtlQueryTimeZoneInformation");
        if (rtl_tz && rtl_tz(&info) >= 0)
        {
            return -info.bias * 60;
        }
        return 0;
    }

    [[nodiscard]] inline auto console_handle(u32 std_index) noexcept -> void*
    {
        auto* p = peb();
        if (!p)
        {
            return nullptr;
        }
        auto* params = *reinterpret_cast<u8**>(p + 0x20);
        if (!params)
        {
            return nullptr;
        }
        if (std_index == 0u)
        {
            return *reinterpret_cast<void**>(params + 0x20);
        }
        if (std_index == 1u)
        {
            return *reinterpret_cast<void**>(params + 0x28);
        }
        if (std_index == 2u)
        {
            return *reinterpret_cast<void**>(params + 0x30);
        }
        return nullptr;
    }

    [[nodiscard]] inline auto read_file_sync(
        void* handle,
        void* dst,
        u64 len,
        i64 const* byte_offset,
        u64& bytes_read
    ) noexcept -> pal_status
    {
        bytes_read = 0ull;
        if (!handle)
        {
            return pal_status::bad_handle;
        }
        if (!dst && len > 0ull)
        {
            return pal_status::invalid_arg;
        }
        if (len == 0ull)
        {
            return pal_status::ok;
        }
        using read_t = i32 (*)(void*, void*, void*, void*, io_status_blk*, void*, u32, i64 const*, u32*);
        auto fn = detail::nt_fn<read_t>("NtReadFile");
        if (!fn)
        {
            return pal_status::not_supported;
        }
        u32 chunk = len > 0xffffffffull ? 0xffffffffu : static_cast<u32>(len);
        io_status_blk io;
        i32 st = fn(handle, nullptr, nullptr, nullptr, &io, dst, chunk, byte_offset, nullptr);
        if (st == nt_pending)
        {
            (void)detail::nt_wait(handle, nullptr);
            st = static_cast<i32>(io.status);
        }
        if (st == nt_eof)
        {
            bytes_read = 0ull;
            return pal_status::ok;
        }
        if (st >= 0)
        {
            bytes_read = io.info;
            return pal_status::ok;
        }
        return map_nt_status(st);
    }

    [[nodiscard]] inline auto write_file_sync(
        void* handle,
        void const* src,
        u64 len,
        i64 const* byte_offset,
        u64& bytes_written
    ) noexcept -> pal_status
    {
        bytes_written = 0ull;
        if (!handle)
        {
            return pal_status::bad_handle;
        }
        if (!src && len > 0ull)
        {
            return pal_status::invalid_arg;
        }
        if (len == 0ull)
        {
            return pal_status::ok;
        }
        using write_t = i32 (*)(void*, void*, void*, void*, io_status_blk*, void const*, u32, i64 const*, u32*);
        auto fn = detail::nt_fn<write_t>("NtWriteFile");
        if (!fn)
        {
            return pal_status::not_supported;
        }
        u32 chunk = len > 0xffffffffull ? 0xffffffffu : static_cast<u32>(len);
        io_status_blk io;
        i32 st = fn(handle, nullptr, nullptr, nullptr, &io, src, chunk, byte_offset, nullptr);
        if (st == nt_pending)
        {
            (void)detail::nt_wait(handle, nullptr);
            st = static_cast<i32>(io.status);
        }
        if (st >= 0)
        {
            bytes_written = io.info;
            return pal_status::ok;
        }
        return map_nt_status(st);
    }

    inline auto console_write(u32 std_index, void const* data, u64 len) noexcept -> u64
    {
        void* h = console_handle(std_index);
        if (!h || !data || len == 0ull)
        {
            return 0ull;
        }
        u64 written = 0ull;
        (void)write_file_sync(h, data, len, nullptr, written);
        return written;
    }

    inline auto console_read(void* dst, u64 cap) noexcept -> u64
    {
        void* h = console_handle(0u);
        if (!h || !dst || cap == 0ull)
        {
            return 0ull;
        }
        u64 got = 0ull;
        (void)read_file_sync(h, dst, cap, nullptr, got);
        return got;
    }

    [[nodiscard]] inline auto open_file(
        char const* path,
        open_flags flags,
        file_handle& out
    ) noexcept -> pal_status
    {
        out.handle = nullptr;
        if (!path || path[0] == 0)
        {
            return pal_status::invalid_arg;
        }
        unicode_str nt_path;
        i32 st = detail::utf8_to_nt_path(path, nt_path);
        if (st < 0)
        {
            return map_nt_status(st);
        }
        u32 access = 0x00100080u;
        if (flags.read)
        {
            access |= 0x00000001u;
        }
        if (flags.write)
        {
            access |= flags.append ? 0x00000004u : 0x00000002u;
        }
        u32 disp = 1u;
        if (flags.create_new)
        {
            disp = 2u;
        }
        else if (flags.create && flags.truncate)
        {
            disp = 5u;
        }
        else if (flags.create)
        {
            disp = 3u;
        }
        else if (flags.truncate)
        {
            disp = 4u;
        }
        u32 opts = 0x00000020u | (flags.directory ? 0x00000001u : 0x00000040u);
        obj_attrs oa;
        oa.length = sizeof(obj_attrs);
        oa.name = &nt_path;
        oa.flags = 0x40u;
        io_status_blk io;
        using create_t = i32 (*)(
            void**, u32, obj_attrs*, io_status_blk*,
            i64*, u32, u32, u32, u32, void*, u32
        );
        auto fn = detail::nt_fn<create_t>("NtCreateFile");
        if (!fn)
        {
            detail::free_nt_path(nt_path);
            return pal_status::not_supported;
        }
        void* handle = nullptr;
        st = fn(&handle, access, &oa, &io, nullptr, 0x80u, 7u, disp, opts, nullptr, 0u);
        detail::free_nt_path(nt_path);
        if (st < 0)
        {
            return map_nt_status(st);
        }
        out.handle = handle;
        return pal_status::ok;
    }

    [[nodiscard]] inline auto read_file(
        file_handle fh,
        void* dst,
        u64 len,
        u64& bytes_read
    ) noexcept -> pal_status
    {
        return read_file_sync(fh.handle, dst, len, nullptr, bytes_read);
    }

    [[nodiscard]] inline auto write_file(
        file_handle fh,
        void const* src,
        u64 len,
        u64& bytes_written
    ) noexcept -> pal_status
    {
        return write_file_sync(fh.handle, src, len, nullptr, bytes_written);
    }

    [[nodiscard]] inline auto read_file_at(
        file_handle fh,
        u64 offset,
        void* dst,
        u64 len,
        u64& bytes_read
    ) noexcept -> pal_status
    {
        i64 off = static_cast<i64>(offset);
        return read_file_sync(fh.handle, dst, len, &off, bytes_read);
    }

    [[nodiscard]] inline auto write_file_at(
        file_handle fh,
        u64 offset,
        void const* src,
        u64 len,
        u64& bytes_written
    ) noexcept -> pal_status
    {
        i64 off = static_cast<i64>(offset);
        return write_file_sync(fh.handle, src, len, &off, bytes_written);
    }

    [[nodiscard]] inline auto seek_file(
        file_handle fh,
        i64 offset,
        seek_origin origin,
        u64& new_pos
    ) noexcept -> pal_status
    {
        new_pos = 0ull;
        if (!fh.valid())
        {
            return pal_status::bad_handle;
        }
        i64 target = offset;
        if (origin == seek_origin::current)
        {
            i64 cur = 0;
            i32 st = detail::query_file_info(fh.handle, &cur, sizeof(cur), 14u);
            if (st < 0)
            {
                return map_nt_status(st);
            }
            target = cur + offset;
        }
        else if (origin == seek_origin::end)
        {
            file_std_info info;
            i32 st = detail::query_file_info(fh.handle, &info, sizeof(info), 5u);
            if (st < 0)
            {
                return map_nt_status(st);
            }
            target = info.end + offset;
        }
        if (target < 0)
        {
            return pal_status::invalid_arg;
        }
        using set_t = i32 (*)(void*, io_status_blk*, void*, u32, u32);
        auto fn = detail::nt_fn<set_t>("NtSetInformationFile");
        if (!fn)
        {
            return pal_status::not_supported;
        }
        io_status_blk io;
        i32 st = fn(fh.handle, &io, &target, sizeof(target), 14u);
        if (st < 0)
        {
            return map_nt_status(st);
        }
        new_pos = static_cast<u64>(target);
        return pal_status::ok;
    }

    [[nodiscard]] inline auto flush_file(file_handle fh) noexcept -> pal_status
    {
        if (!fh.valid())
        {
            return pal_status::bad_handle;
        }
        using flush_t = i32 (*)(void*, io_status_blk*);
        auto fn = detail::nt_fn<flush_t>("NtFlushBuffersFile");
        if (!fn)
        {
            return pal_status::not_supported;
        }
        io_status_blk io;
        i32 st = fn(fh.handle, &io);
        if (st == nt_pending)
        {
            (void)detail::nt_wait(fh.handle, nullptr);
            st = static_cast<i32>(io.status);
        }
        return map_nt_status(st);
    }

    [[nodiscard]] inline auto close_file(file_handle& fh) noexcept -> pal_status
    {
        if (!fh.valid())
        {
            return pal_status::ok;
        }
        i32 st = detail::nt_close(fh.handle);
        fh.handle = nullptr;
        return map_nt_status(st);
    }

    [[nodiscard]] inline auto file_size(file_handle fh, u64& out_size) noexcept -> pal_status
    {
        out_size = 0ull;
        if (!fh.valid())
        {
            return pal_status::bad_handle;
        }
        file_std_info info;
        i32 st = detail::query_file_info(fh.handle, &info, sizeof(info), 5u);
        if (st < 0)
        {
            return map_nt_status(st);
        }
        out_size = info.end >= 0 ? static_cast<u64>(info.end) : 0ull;
        return pal_status::ok;
    }

    [[nodiscard]] inline auto stat_path(char const* path, file_stat& out) noexcept -> pal_status
    {
        out = file_stat();
        if (!path || path[0] == 0)
        {
            return pal_status::invalid_arg;
        }
        unicode_str nt_path;
        i32 st = detail::utf8_to_nt_path(path, nt_path);
        if (st < 0)
        {
            return map_nt_status(st);
        }
        obj_attrs oa;
        oa.length = sizeof(obj_attrs);
        oa.name = &nt_path;
        oa.flags = 0x40u;
        file_net_open_info info;
        using query_attr_t = i32 (*)(obj_attrs*, file_net_open_info*);
        auto fn = detail::nt_fn<query_attr_t>("NtQueryFullAttributesFile");
        if (!fn)
        {
            detail::free_nt_path(nt_path);
            return pal_status::not_supported;
        }
        st = fn(&oa, &info);
        detail::free_nt_path(nt_path);
        if (st < 0)
        {
            return map_nt_status(st);
        }
        out.exists = true;
        out.size = info.end >= 0 ? static_cast<u64>(info.end) : 0ull;
        out.ctime_ns = nt_to_unix_ns(info.creation);
        out.atime_ns = nt_to_unix_ns(info.access);
        out.mtime_ns = nt_to_unix_ns(info.write);
        out.mode = info.attributes;
        if ((info.attributes & 0x400u) != 0u)
        {
            out.kind = file_kind::symlink;
        }
        else if ((info.attributes & 0x10u) != 0u)
        {
            out.kind = file_kind::directory;
        }
        else
        {
            out.kind = file_kind::regular;
        }
        return pal_status::ok;
    }

    [[nodiscard]] inline auto exists(char const* path) noexcept -> bool
    {
        file_stat st;
        return stat_path(path, st) == pal_status::ok;
    }

    [[nodiscard]] inline auto is_dir(char const* path) noexcept -> bool
    {
        file_stat st;
        return stat_path(path, st) == pal_status::ok && st.kind == file_kind::directory;
    }

    [[nodiscard]] inline auto is_file(char const* path) noexcept -> bool
    {
        file_stat st;
        return stat_path(path, st) == pal_status::ok && st.kind == file_kind::regular;
    }

    [[nodiscard]] inline auto create_dir(char const* path) noexcept -> pal_status
    {
        if (!path || path[0] == 0)
        {
            return pal_status::invalid_arg;
        }
        unicode_str nt_path;
        i32 st = detail::utf8_to_nt_path(path, nt_path);
        if (st < 0)
        {
            return map_nt_status(st);
        }
        obj_attrs oa;
        oa.length = sizeof(obj_attrs);
        oa.name = &nt_path;
        oa.flags = 0x40u;
        io_status_blk io;
        using create_t = i32 (*)(
            void**, u32, obj_attrs*, io_status_blk*,
            i64*, u32, u32, u32, u32, void*, u32
        );
        auto fn = detail::nt_fn<create_t>("NtCreateFile");
        if (!fn)
        {
            detail::free_nt_path(nt_path);
            return pal_status::not_supported;
        }
        void* handle = nullptr;
        st = fn(&handle, 0x100001u, &oa, &io, nullptr, 0x10u, 7u, 2u, 0x21u, nullptr, 0u);
        detail::free_nt_path(nt_path);
        if (st >= 0 && handle)
        {
            (void)detail::nt_close(handle);
        }
        return map_nt_status(st);
    }

    [[nodiscard]] inline auto remove_path(char const* path) noexcept -> pal_status
    {
        if (!path || path[0] == 0)
        {
            return pal_status::invalid_arg;
        }
        unicode_str nt_path;
        i32 st = detail::utf8_to_nt_path(path, nt_path);
        if (st < 0)
        {
            return map_nt_status(st);
        }
        obj_attrs oa;
        oa.length = sizeof(obj_attrs);
        oa.name = &nt_path;
        oa.flags = 0x40u;
        io_status_blk io;
        using open_t = i32 (*)(void**, u32, obj_attrs*, io_status_blk*, u32, u32);
        using set_t = i32 (*)(void*, io_status_blk*, void*, u32, u32);
        auto open_fn = detail::nt_fn<open_t>("NtOpenFile");
        auto set_fn = detail::nt_fn<set_t>("NtSetInformationFile");
        if (!open_fn || !set_fn)
        {
            detail::free_nt_path(nt_path);
            return pal_status::not_supported;
        }
        void* handle = nullptr;
        st = open_fn(&handle, 0x110000u, &oa, &io, 7u, 0x20u);
        detail::free_nt_path(nt_path);
        if (st < 0)
        {
            return map_nt_status(st);
        }
        u8 disp = 1u;
        st = set_fn(handle, &io, &disp, 1u, 13u);
        (void)detail::nt_close(handle);
        return map_nt_status(st);
    }

    [[nodiscard]] inline auto rename_path(
        char const* old_path,
        char const* new_path
    ) noexcept -> pal_status
    {
        if (!old_path || old_path[0] == 0 || !new_path || new_path[0] == 0)
        {
            return pal_status::invalid_arg;
        }
        unicode_str nt_old;
        unicode_str nt_new;
        i32 st = detail::utf8_to_nt_path(old_path, nt_old);
        if (st < 0)
        {
            return map_nt_status(st);
        }
        st = detail::utf8_to_nt_path(new_path, nt_new);
        if (st < 0)
        {
            detail::free_nt_path(nt_old);
            return map_nt_status(st);
        }
        obj_attrs oa;
        oa.length = sizeof(obj_attrs);
        oa.name = &nt_old;
        oa.flags = 0x40u;
        io_status_blk io;
        using open_t = i32 (*)(void**, u32, obj_attrs*, io_status_blk*, u32, u32);
        using set_t = i32 (*)(void*, io_status_blk*, void*, u32, u32);
        auto open_fn = detail::nt_fn<open_t>("NtOpenFile");
        auto set_fn = detail::nt_fn<set_t>("NtSetInformationFile");
        if (!open_fn || !set_fn)
        {
            detail::free_nt_path(nt_old);
            detail::free_nt_path(nt_new);
            return pal_status::not_supported;
        }
        void* handle = nullptr;
        st = open_fn(&handle, 0x110000u, &oa, &io, 7u, 0x20u);
        detail::free_nt_path(nt_old);
        if (st < 0)
        {
            detail::free_nt_path(nt_new);
            return map_nt_status(st);
        }
        usize info_sz = 20u + nt_new.length;
        auto* buf = static_cast<u8*>(detail::raw_heap_alloc(info_sz));
        if (!buf)
        {
            (void)detail::nt_close(handle);
            detail::free_nt_path(nt_new);
            return pal_status::no_memory;
        }
        (void)fast_fill_bytes(buf, 0u, 20u);
        buf[0] = 1u;
        *reinterpret_cast<u32*>(buf + 16) = nt_new.length;
        (void)fast_copy_bytes(buf + 20, nt_new.buffer, nt_new.length);
        detail::free_nt_path(nt_new);
        st = set_fn(handle, &io, buf, static_cast<u32>(info_sz), 10u);
        detail::raw_heap_free(buf);
        (void)detail::nt_close(handle);
        return map_nt_status(st);
    }

    [[nodiscard]] inline auto list_dir(
        char const* path,
        dir_visitor_fn visitor,
        void* ctx
    ) noexcept -> pal_status
    {
        if (!path || path[0] == 0 || !visitor)
        {
            return pal_status::invalid_arg;
        }
        unicode_str nt_path;
        i32 st = detail::utf8_to_nt_path(path, nt_path);
        if (st < 0)
        {
            return map_nt_status(st);
        }
        obj_attrs oa;
        oa.length = sizeof(obj_attrs);
        oa.name = &nt_path;
        oa.flags = 0x40u;
        io_status_blk io;
        using open_t = i32 (*)(void**, u32, obj_attrs*, io_status_blk*, u32, u32);
        using qdir_t = i32 (*)(
            void*, void*, void*, void*, io_status_blk*,
            void*, u32, u32, u8, unicode_str*, u8
        );
        auto open_fn = detail::nt_fn<open_t>("NtOpenFile");
        auto qdir_fn = detail::nt_fn<qdir_t>("NtQueryDirectoryFile");
        if (!open_fn || !qdir_fn)
        {
            detail::free_nt_path(nt_path);
            return pal_status::not_supported;
        }
        void* handle = nullptr;
        st = open_fn(&handle, 0x100001u, &oa, &io, 7u, 0x21u);
        detail::free_nt_path(nt_path);
        if (st < 0)
        {
            return map_nt_status(st);
        }
        constexpr u32 k_buf_sz = 16384u;
        auto* buf = static_cast<u8*>(detail::raw_heap_alloc(k_buf_sz));
        if (!buf)
        {
            (void)detail::nt_close(handle);
            return pal_status::no_memory;
        }
        u8 restart = 1u;
        bool stop = false;
        pal_status res = pal_status::ok;
        while (!stop)
        {
            st = qdir_fn(
                handle, nullptr, nullptr, nullptr, &io,
                buf, k_buf_sz, 1u, 0u, nullptr, restart
            );
            restart = 0u;
            if (st == nt_no_more_files)
            {
                break;
            }
            if (st < 0)
            {
                res = map_nt_status(st);
                break;
            }
            u32 off = 0u;
            for (;;)
            {
                u32 next_off = detail::read_le<u32>(buf + off);
                i64 eof_sz = detail::read_le<i64>(buf + off + 0x28);
                u32 attrs = detail::read_le<u32>(buf + off + 0x38);
                u32 fn_bytes = detail::read_le<u32>(buf + off + 0x3c);
                auto const* fn_u16 = reinterpret_cast<char16_t const*>(buf + off + 0x40);
                dir_entry ent;
                u64 utf8_len = 0ull;
                if (detail::u16_to_utf8(fn_u16, fn_bytes, ent.name, 260ull, utf8_len) == pal_status::ok)
                {
                    bool is_dot = utf8_len == 1ull && ent.name[0] == '.';
                    bool is_ddot = utf8_len == 2ull && ent.name[0] == '.' && ent.name[1] == '.';
                    if (!is_dot && !is_ddot)
                    {
                        ent.name_len = static_cast<u32>(utf8_len);
                        ent.size = eof_sz >= 0 ? static_cast<u64>(eof_sz) : 0ull;
                        ent.kind = (attrs & 0x10u) != 0u ? file_kind::directory : file_kind::regular;
                        if (!visitor(ent, ctx))
                        {
                            stop = true;
                            break;
                        }
                    }
                }
                if (next_off == 0u)
                {
                    break;
                }
                off += next_off;
            }
        }
        detail::raw_heap_free(buf);
        (void)detail::nt_close(handle);
        return res;
    }

    [[nodiscard]] inline auto current_path(
        char* dst,
        u64 cap,
        u64& out_len
    ) noexcept -> pal_status
    {
        out_len = 0ull;
        using cur_t = u32 (*)(u32, char16_t*);
        auto fn = detail::nt_fn<cur_t>("RtlGetCurrentDirectory_U");
        if (!fn)
        {
            return pal_status::not_supported;
        }
        char16_t wide[1024];
        for (u32 i = 0; i < 1024u; ++i)
        {
            wide[i] = 0;
        }
        u32 bytes = fn(sizeof(wide), wide);
        if (bytes == 0u || bytes > sizeof(wide))
        {
            return pal_status::io_error;
        }
        return detail::u16_to_utf8(wide, bytes, dst, cap, out_len);
    }

    [[nodiscard]] inline auto env_get(
        char const* name,
        char* dst,
        u64 cap,
        u64& out_len
    ) noexcept -> pal_status
    {
        out_len = 0ull;
        if (!name || name[0] == 0)
        {
            return pal_status::invalid_arg;
        }
        using utf8_to_u16_t = i32 (*)(char16_t*, u32, u32*, char const*, u32);
        using qenv_t = i32 (*)(void*, unicode_str*, unicode_str*);
        auto conv = detail::nt_fn<utf8_to_u16_t>("RtlUTF8ToUnicodeN");
        auto qenv = detail::nt_fn<qenv_t>("RtlQueryEnvironmentVariable_U");
        if (!conv || !qenv)
        {
            return pal_status::not_supported;
        }
        usize nlen = detail::cstr_len(name);
        if (nlen >= 512u)
        {
            return pal_status::invalid_arg;
        }
        char16_t wname[512];
        u32 wbytes = 0u;
        i32 st = conv(wname, sizeof(wname), &wbytes, name, static_cast<u32>(nlen));
        if (st < 0)
        {
            return map_nt_status(st);
        }
        unicode_str un_name;
        un_name.length = static_cast<u16>(wbytes);
        un_name.capacity = static_cast<u16>(sizeof(wname));
        un_name.buffer = wname;
        char16_t wval[2048];
        unicode_str un_val;
        un_val.length = 0u;
        un_val.capacity = static_cast<u16>(sizeof(wval));
        un_val.buffer = wval;
        st = qenv(nullptr, &un_name, &un_val);
        if (st == nt_too_small)
        {
            out_len = static_cast<u64>(un_val.length);
            return pal_status::buffer_too_small;
        }
        if (st < 0)
        {
            return map_nt_status(st);
        }
        return detail::u16_to_utf8(wval, un_val.length, dst, cap, out_len);
    }

    [[nodiscard]] inline auto temp_path(
        char* dst,
        u64 cap,
        u64& out_len
    ) noexcept -> pal_status
    {
        out_len = 0ull;
        using tmp_t = u32 (*)(u32, char16_t*);
        auto fn = detail::k32_fn<tmp_t>("GetTempPathW");
        if (fn)
        {
            char16_t wide[512];
            for (u32 i = 0; i < 512u; ++i)
            {
                wide[i] = 0;
            }
            u32 chars = fn(512u, wide);
            if (chars > 0u && chars < 512u)
            {
                return detail::u16_to_utf8(wide, chars * 2u, dst, cap, out_len);
            }
        }
        if (env_get("TMP", dst, cap, out_len) == pal_status::ok)
        {
            return pal_status::ok;
        }
        return env_get("TEMP", dst, cap, out_len);
    }

    [[nodiscard]] inline auto process_id() noexcept -> u32
    {
        return static_cast<u32>(teb_process_id());
    }

    inline void process_exit(i32 code) noexcept
    {
        using term_t = i32 (*)(void*, i32);
        auto fn = detail::nt_fn<term_t>("NtTerminateProcess");
        if (fn)
        {
            (void)fn(current_process(), code);
        }
        for (;;)
        {
            cpu_pause();
        }
    }

    inline void process_abort() noexcept
    {
        __builtin_debugtrap();
        process_exit(-1);
    }

    [[nodiscard]] inline auto is_debugger_present() noexcept -> bool
    {
        auto* p = peb();
        return p ? (p[2] != 0u) : false;
    }

    inline void debug_break() noexcept
    {
        __builtin_debugtrap();
    }

    [[nodiscard]] inline auto capture_stacktrace(
        void** frames,
        u32 max_frames,
        u32 skip = 0u
    ) noexcept -> u32
    {
        if (!frames || max_frames == 0u)
        {
            return 0u;
        }
        using trace_t = u16 (*)(u32, u32, void**, u32*);
        auto fn = detail::nt_fn<trace_t>("RtlCaptureStackBackTrace");
        if (!fn)
        {
            return 0u;
        }
        return static_cast<u32>(fn(skip + 1u, max_frames, frames, nullptr));
    }

    [[nodiscard]] inline auto native_load(
        char const* path_utf8,
        void*& out_handle
    ) noexcept -> pal_status
    {
        out_handle = nullptr;
        if (!path_utf8 || path_utf8[0] == 0)
        {
            return pal_status::invalid_arg;
        }
        using utf8_to_u16_t = i32 (*)(char16_t*, u32, u32*, char const*, u32);
        using load_t = i32 (*)(char16_t const*, u32*, unicode_str*, void**);
        auto conv = detail::nt_fn<utf8_to_u16_t>("RtlUTF8ToUnicodeN");
        auto load = detail::nt_fn<load_t>("LdrLoadDll");
        if (!conv || !load)
        {
            return pal_status::not_supported;
        }
        usize len = detail::cstr_len(path_utf8);
        if (len >= 512u)
        {
            return pal_status::invalid_arg;
        }
        char16_t wide[512];
        u32 wbytes = 0u;
        i32 st = conv(wide, sizeof(wide) - 2u, &wbytes, path_utf8, static_cast<u32>(len));
        if (st < 0)
        {
            return map_nt_status(st);
        }
        wide[wbytes / 2u] = 0;
        unicode_str ustr;
        ustr.length = static_cast<u16>(wbytes);
        ustr.capacity = static_cast<u16>(wbytes + 2u);
        ustr.buffer = wide;
        void* mod = nullptr;
        st = load(nullptr, nullptr, &ustr, &mod);
        if (st < 0 || !mod)
        {
            return map_nt_status(st < 0 ? st : nt_invalid);
        }
        out_handle = mod;
        return pal_status::ok;
    }

    [[nodiscard]] inline auto native_symbol(
        void* handle,
        char const* name
    ) noexcept -> void*
    {
        return detail::ldr_proc_addr(handle, name);
    }

    inline void native_unload(void*& handle) noexcept
    {
        if (!handle)
        {
            return;
        }
        using unload_t = i32 (*)(void*);
        auto fn = detail::nt_fn<unload_t>("LdrUnloadDll");
        if (fn)
        {
            (void)fn(handle);
        }
        handle = nullptr;
    }
}
