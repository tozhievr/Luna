/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import pal.types;

export namespace luna::pal
{
    enum class pal_status : i32
    {
        ok = 0,
        invalid_arg = -1,
        no_memory = -2,
        not_found = -3,
        access_denied = -4,
        already_exists = -5,
        would_block = -6,
        timed_out = -7,
        not_supported = -8,
        io_error = -9,
        bad_handle = -10,
        buffer_too_small = -11,
        not_empty = -12,
        eof = -13,
        unknown = -14
    };

    [[nodiscard]] constexpr auto pal_ok(pal_status s) noexcept -> bool
    {
        return s == pal_status::ok;
    }

    enum class page_prot : u32
    {
        no_access = 0u,
        read_only = 1u,
        read_write = 2u,
        read_exec = 4u,
        read_write_exec = 7u
    };

    struct mem_region
    {
        void* base = nullptr;
        usize size = 0;
        pal_status status = pal_status::ok;

        [[nodiscard]] constexpr auto valid() const noexcept -> bool
        {
            return base != nullptr && status == pal_status::ok;
        }
    };

    struct open_flags
    {
        bool read = true;
        bool write = false;
        bool create = false;
        bool create_new = false;
        bool truncate = false;
        bool append = false;
        bool directory = false;
    };

    enum class seek_origin : u32
    {
        begin = 0u,
        current = 1u,
        end = 2u
    };

    enum class file_kind : u8
    {
        unknown = 0u,
        regular = 1u,
        directory = 2u,
        symlink = 3u,
        other = 4u
    };

    struct file_handle
    {
        void* handle = nullptr;

        [[nodiscard]] constexpr auto valid() const noexcept -> bool
        {
            return handle != nullptr;
        }
    };

    struct file_stat
    {
        u64 size = 0;
        i64 mtime_ns = 0;
        i64 ctime_ns = 0;
        i64 atime_ns = 0;
        file_kind kind = file_kind::unknown;
        u32 mode = 0;
        bool exists = false;
    };

    struct dir_entry
    {
        char name[260];
        u32 name_len = 0;
        file_kind kind = file_kind::unknown;
        u64 size = 0;

        constexpr dir_entry() noexcept
        {
            for (u32 i = 0; i < 260u; ++i)
            {
                name[i] = 0;
            }
        }
    };

    using dir_visitor_fn = bool (*)(dir_entry const& entry, void* ctx) noexcept;

    struct thread_handle
    {
        void* handle = nullptr;
        u64 id = 0;

        [[nodiscard]] constexpr auto valid() const noexcept -> bool
        {
            return handle != nullptr;
        }
    };

    using thread_entry_fn = void (*)(void* arg) noexcept;

    struct tls_slot
    {
        u32 index = ~0u;

        [[nodiscard]] constexpr auto valid() const noexcept -> bool
        {
            return index != ~0u;
        }
    };

    using io_callback_fn = void (*)(void* ctx, pal_status st, u64 bytes) noexcept;

    struct io_op
    {
        io_callback_fn callback = nullptr;
        void* context = nullptr;
        u64 user_tag = 0;
        pal_status status = pal_status::ok;
        u64 bytes = 0;
        void* internal = nullptr;
        io_op* next = nullptr;
    };

    using terminate_fn = void (*)() noexcept;
}

export namespace luna::pal::config
{
    enum class target_os : u8
    {
        windows = 0u,
        linux = 1u,
        nextos = 2u,
        macos = 4u,
        unknown = 3u
    };

    enum class target_arch : u8
    {
        x86_64 = 0u,
        aarch64 = 1u,
        unknown = 2u
    };

    enum class target_abi : u8
    {
        win64 = 0u,
        sysv64 = 1u,
        nextos_cap = 2u,
        unknown = 3u
    };

    enum class isa_level : u8
    {
        scalar = 0u,
        sse2 = 1u,
        avx2 = 2u,
        avx512 = 3u
    };

    enum class isa_feature : u32
    {
        none = 0u,
        sse2 = 1u << 0u,
        avx2 = 1u << 1u,
        fma = 1u << 2u,
        avx512f = 1u << 3u,
        avx512bw = 1u << 4u,
        avx512vnni = 1u << 5u,
        bmi1 = 1u << 6u,
        bmi2 = 1u << 7u,
        popcnt = 1u << 8u,
        sse3 = 1u << 9u,
        ssse3 = 1u << 10u,
        sse41 = 1u << 11u,
        sse42 = 1u << 12u,
        avx = 1u << 13u,
        avx512dq = 1u << 14u,
        avx512cd = 1u << 15u,
        avx512vl = 1u << 16u
    };

    inline constexpr target_os current_os =
        __luna_platform_type() == 1 ? target_os::windows :
        __luna_platform_type() == 6 ? target_os::nextos :
        __luna_platform_type() == 3 ? target_os::macos : target_os::linux;
    inline constexpr target_arch current_arch = target_arch::x86_64;
    inline constexpr target_abi current_abi =
        current_os == target_os::nextos ? target_abi::nextos_cap :
        current_os == target_os::windows ? target_abi::win64 : target_abi::sysv64;

    inline constexpr bool is_windows = (current_os == target_os::windows);
    inline constexpr bool is_linux = (current_os == target_os::linux);
    inline constexpr bool is_nextos = (current_os == target_os::nextos);
    inline constexpr bool is_macos = (current_os == target_os::macos);
    inline constexpr bool is_posix = is_linux || is_macos;
    inline constexpr bool is_x86_64 = (current_arch == target_arch::x86_64);
    inline constexpr bool is_little_endian = (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__);

    // Native emits instructions directly and cannot expand GNU asm templates.
    inline constexpr bool has_inline_asm = false;
    inline constexpr u32 isa_mask = __luna_isa_mask();
    inline constexpr u32 integer_vector_bits = __luna_vector_bits();
    inline constexpr u32 real_vector_bits = __luna_real_vector_bits();
    inline constexpr bool has_sse2 = (isa_mask & static_cast<u32>(isa_feature::sse2)) != 0u;
    inline constexpr bool has_sse3 = (isa_mask & static_cast<u32>(isa_feature::sse3)) != 0u;
    inline constexpr bool has_ssse3 = (isa_mask & static_cast<u32>(isa_feature::ssse3)) != 0u;
    inline constexpr bool has_sse41 = (isa_mask & static_cast<u32>(isa_feature::sse41)) != 0u;
    inline constexpr bool has_sse42 = (isa_mask & static_cast<u32>(isa_feature::sse42)) != 0u;
    inline constexpr bool has_popcnt = (isa_mask & static_cast<u32>(isa_feature::popcnt)) != 0u;
    inline constexpr bool has_avx = (isa_mask & static_cast<u32>(isa_feature::avx)) != 0u;
    inline constexpr bool has_fma = (isa_mask & static_cast<u32>(isa_feature::fma)) != 0u;
    inline constexpr bool has_avx2 = (isa_mask & static_cast<u32>(isa_feature::avx2)) != 0u;
    inline constexpr bool has_bmi1 = (isa_mask & static_cast<u32>(isa_feature::bmi1)) != 0u;
    inline constexpr bool has_bmi2 = (isa_mask & static_cast<u32>(isa_feature::bmi2)) != 0u;
    inline constexpr bool has_avx512f = (isa_mask & static_cast<u32>(isa_feature::avx512f)) != 0u;
    inline constexpr bool has_avx512dq = (isa_mask & static_cast<u32>(isa_feature::avx512dq)) != 0u;
    inline constexpr bool has_avx512cd = (isa_mask & static_cast<u32>(isa_feature::avx512cd)) != 0u;
    inline constexpr bool has_avx512bw = (isa_mask & static_cast<u32>(isa_feature::avx512bw)) != 0u;
    inline constexpr bool has_avx512vl = (isa_mask & static_cast<u32>(isa_feature::avx512vl)) != 0u;
    inline constexpr bool has_avx512vnni = (isa_mask & static_cast<u32>(isa_feature::avx512vnni)) != 0u;

    inline constexpr isa_level active_isa =
        (has_avx512f && has_avx512bw) ? isa_level::avx512
        : (has_avx2 ? isa_level::avx2 : (has_sse2 ? isa_level::sse2 : isa_level::scalar));

    [[nodiscard]] constexpr auto is_feature_enabled(isa_feature feat) noexcept -> bool
    {
        u32 bit = static_cast<u32>(feat);
        return (isa_mask & bit) == bit;
    }

    inline constexpr usize pointer_size = sizeof(void*);
    inline constexpr usize wchar_size = sizeof(wchar_t);
    inline constexpr usize max_align = 16ull;
    inline constexpr usize page_size = 4096ull;
    inline constexpr usize alloc_granularity = is_windows ? 65536ull : 4096ull;
    inline constexpr usize cache_line_size = 64ull;
    inline constexpr u64 infinite_timeout = ~0ull;
}
