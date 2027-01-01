/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import pal.config;

export namespace luna::pal::nextos
{
    namespace vela
    {
        inline constexpr u32 abi_version = 1u;
        inline constexpr u32 page_size_4k = 4096u;
        inline constexpr u32 page_size_16k = 16384u;
        inline constexpr u32 max_gate_payload = 4096u;
        inline constexpr u32 max_pending_gate_ops = 64u;
        inline constexpr u32 max_launch_args = 256u;
        inline constexpr u32 max_launch_args_bytes = 65536u;

        namespace private_fs
        {
            inline constexpr char root[] = "/";
            inline constexpr char app_dir[] = "/App";
            inline constexpr char data_dir[] = "/Data";
            inline constexpr char documents_dir[] = "/Documents";
            inline constexpr char library_dir[] = "/Library";
            inline constexpr char config_dir[] = "/Library/Config";
            inline constexpr char state_dir[] = "/Library/State";
            inline constexpr char logs_dir[] = "/Library/Logs";
            inline constexpr char cache_dir[] = "/Cache";
            inline constexpr char temporary_dir[] = "/Temporary";
            inline constexpr char links_dir[] = "/Links";
            inline constexpr char initial_cwd[] = "/Data";
            inline constexpr char home_dir[] = "/";
        }

        namespace right
        {
            inline constexpr u64 none = 0ull;
            inline constexpr u64 stat = 1ull << 0u;
            inline constexpr u64 read = 1ull << 1u;
            inline constexpr u64 write = 1ull << 2u;
            inline constexpr u64 truncate = 1ull << 3u;
            inline constexpr u64 list = 1ull << 4u;
            inline constexpr u64 traverse = 1ull << 5u;
            inline constexpr u64 create = 1ull << 6u;
            inline constexpr u64 remove = 1ull << 7u;
            inline constexpr u64 rename = 1ull << 8u;
            inline constexpr u64 connect = 1ull << 9u;
            inline constexpr u64 capture = 1ull << 10u;
            inline constexpr u64 play = 1ull << 11u;
            inline constexpr u64 call = 1ull << 12u;
            inline constexpr u64 valid_mask = (1ull << 13u) - 1ull;
        }

        enum class import_mode : u32
        {
            isolated = 1u,
            direct = 2u
        };

        enum class cap_lifetime : u32
        {
            once = 1u,
            session = 2u,
            persistent = 3u
        };

        enum class gate_op : u16
        {
            request_consent = 1u,
            activate_grant = 2u,
            revoke_grant = 3u,
            close_handle = 4u,
            cancel_request = 5u,
            poll_completion = 6u,
            list_grants = 7u
        };

        enum class gate_status : u32
        {
            accepted = 0u,
            invalid_block = 1u,
            queue_busy = 2u,
            unknown_op = 3u
        };

        enum class completion_status : u32
        {
            ok = 0u,
            e_denied = 1u,
            e_cancelled = 2u,
            e_revoked = 3u,
            e_expired = 4u,
            e_stale = 5u,
            e_noent = 6u,
            e_scope = 7u,
            e_offline = 8u,
            e_busy = 9u,
            e_policy = 10u
        };

        enum class call_status : u32
        {
            ok = 0u,
            e_buffer = 1u,
            e_input = 2u,
            e_state = 3u,
            e_cancelled = 4u,
            e_fault = 5u,
            e_stack = 6u,
            e_budget = 7u,
            e_busy = 8u,
            e_scope = 9u
        };

        enum class loader_error : u32
        {
            ok = 0u,
            e_format_version = 1u,
            e_bounds = 2u,
            e_required = 3u,
            e_layout = 4u,
            e_identity = 5u,
            e_target = 6u,
            e_import = 7u,
            e_contract = 8u,
            e_graph = 9u,
            e_domain_unavailable = 10u,
            e_quota = 11u,
            e_private_offline = 12u,
            e_revoked_build = 13u,
            e_nospace = 14u,
            e_policy = 15u,
            e_io = 16u
        };

        struct launch_v1
        {
            u32 size = 96u;
            u32 abi = 1u;
            u64 module_base = 0ull;
            u64 imports = 0ull;
            u32 nimports = 0u;
            u32 nrequests = 0u;
            u64 os_gate = 0ull;
            u64 start_id = 0ull;
            u64 args = 0ull;
            u64 args_len = 0ull;
            u64 private_max = 0ull;
            u64 cache_max = 0ull;
            u64 call_max = 0ull;
            u64 zero = 0ull;
        };
        static_assert(sizeof(launch_v1) == 96u);

        struct import_slot_v1
        {
            u64 invoke = 0ull;
            u64 window_bytes = 0ull;
            u64 descriptor = 0ull;
            u32 mode = 1u;
            u32 zero = 0u;
        };
        static_assert(sizeof(import_slot_v1) == 32u);

        struct call_v1
        {
            u32 size = 96u;
            u32 flags = 0u;
            u64 window = 0ull;
            u64 window_len = 0ull;
            u64 input = 0ull;
            u64 input_len = 0ull;
            u64 output = 0ull;
            u64 output_cap = 0ull;
            u64 written = 0ull;
            u64 required = 0ull;
            u64 deadline_ns = 0ull;
            u64 state_epoch = 0ull;
            u64 zero = 0ull;
        };
        static_assert(sizeof(call_v1) == 96u);

        struct frame_v1
        {
            u32 size = 128u;
            u32 abi = 1u;
            u64 imports = 0ull;
            u32 nimports = 0u;
            u32 zero = 0u;
            u64 state = 0ull;
            u64 state_len = 0ull;
            u64 scratch = 0ull;
            u64 scratch_len = 0ull;
            u64 child = 0ull;
            u64 child_len = 0ull;
            u64 input = 0ull;
            u64 input_len = 0ull;
            u64 output = 0ull;
            u64 output_cap = 0ull;
            u64 written = 0ull;
            u64 required = 0ull;
            u64 state_epoch = 0ull;
        };
        static_assert(sizeof(frame_v1) == 128u);

        struct gate_request_v1
        {
            u32 size = 32u;
            u16 op = 0u;
            u16 version = 1u;
            u64 cookie = 0ull;
            u64 payload_ptr = 0ull;
            u32 payload_len = 0u;
            u32 zero = 0u;
        };
        static_assert(sizeof(gate_request_v1) == 32u);

        struct completion_v1
        {
            u64 cookie = 0ull;
            u32 status = 0u;
            u32 slot = 0u;
            u8 grant_id[16];
            u64 value = 0ull;
            u64 effective_mask = 0ull;

            constexpr completion_v1() noexcept
            {
                for (u32 i = 0u; i < 16u; ++i)
                {
                    grant_id[i] = 0u;
                }
            }
        };
        static_assert(sizeof(completion_v1) == 48u);

        struct gate_op1_consent
        {
            u32 slot = 0u;
            u32 life = 0u;
            u64 mask = 0ull;
            u64 gesture = 0ull;
        };
        static_assert(sizeof(gate_op1_consent) == 24u);

        struct gate_op2_activate
        {
            u8 grant_id[16];
            u64 mask = 0ull;
        };
        static_assert(sizeof(gate_op2_activate) == 24u);

        struct gate_op3_revoke
        {
            u8 grant_id[16];
        };
        static_assert(sizeof(gate_op3_revoke) == 16u);

        struct gate_op4_close_handle
        {
            u64 handle = 0ull;
        };
        static_assert(sizeof(gate_op4_close_handle) == 8u);

        struct gate_op7_list
        {
            u32 slot = 0u;
            u32 zero = 0u;
            u64 cursor = 0ull;
        };
        static_assert(sizeof(gate_op7_list) == 16u);

        using os_gate_fn = u32 (*)(gate_request_v1*) noexcept;
        using stdin_fn = u64 (*)(void*, u64) noexcept;
        using stdout_fn = u64 (*)(void const*, u64) noexcept;
        using ray_invoke_fn = u32 (*)(call_v1*) noexcept;
    }

    namespace cap_right
    {
        inline constexpr u32 none = 0u;
        inline constexpr u32 read = 1u << 0u;
        inline constexpr u32 write = 1u << 1u;
        inline constexpr u32 exec = 1u << 2u;
        inline constexpr u32 map = 1u << 3u;
        inline constexpr u32 send = 1u << 4u;
        inline constexpr u32 recv = 1u << 5u;
        inline constexpr u32 derive = 1u << 6u;
        inline constexpr u32 rw = read | write;
        inline constexpr u32 rw_map = read | write | map | derive;
        inline constexpr u32 ipc = send | recv | derive;
    }

    struct cap_t
    {
        u64 handle = 0ull;
        u32 rights = cap_right::none;

        [[nodiscard]] constexpr auto valid() const noexcept -> bool
        {
            return handle != 0ull;
        }

        [[nodiscard]] constexpr auto can(u32 req) const noexcept -> bool
        {
            return valid() && ((rights & req) == req);
        }
    };

    struct vmo_cap
    {
        cap_t cap;
        usize size = 0u;
        page_prot prot = page_prot::read_write;

        [[nodiscard]] constexpr auto valid() const noexcept -> bool
        {
            return cap.valid() && size > 0u;
        }
    };
}

namespace luna::pal::nextos::detail
{
    inline constexpr usize k_max_vmos = 128u;
    inline constexpr usize k_vmo_pool_bytes = 4u * 1024u * 1024u;
    inline constexpr usize k_max_tls_slots = 64u;
    inline constexpr usize k_max_threads = 64u;
    inline constexpr usize k_max_vfs_nodes = 128u;
    inline constexpr usize k_max_open_files = 64u;
    inline constexpr usize k_max_env_vars = 32u;
    inline constexpr usize k_ring_cap = 128u;

    struct vmo_slot
    {
        bool in_use = false;
        u64 handle = 0ull;
        usize offset = 0u;
        usize size = 0u;
        page_prot prot = page_prot::read_write;
    };

    struct heap_hdr
    {
        usize size = 0u;
        u32 magic = 0x4e584850u;
        u32 free_flag = 0u;
        void* raw_ptr = nullptr;
    };

    struct fiber_slot
    {
        bool active = false;
        bool finished = false;
        u64 id = 0ull;
        thread_entry_fn fn = nullptr;
        void* arg = nullptr;
    };

    struct vfs_node
    {
        bool in_use = false;
        u64 inode = 0ull;
        file_kind kind = file_kind::regular;
        char path[260];
        u32 path_len = 0u;
        u8* data = nullptr;
        usize size = 0u;
        usize cap = 0u;
        i64 mtime_ns = 0;

        constexpr vfs_node() noexcept
        {
            for (u32 i = 0u; i < 260u; ++i)
            {
                path[i] = 0;
            }
        }
    };

    struct open_desc
    {
        bool in_use = false;
        u64 inode = 0ull;
        u64 cursor = 0ull;
        open_flags flags;
    };

    struct env_entry
    {
        bool in_use = false;
        char key[64];
        char val[256];

        constexpr env_entry() noexcept
        {
            for (u32 i = 0u; i < 64u; ++i)
            {
                key[i] = 0;
            }
            for (u32 i = 0u; i < 256u; ++i)
            {
                val[i] = 0;
            }
        }
    };

    struct kernel_state
    {
        alignas(64) u8 pool[k_vmo_pool_bytes];
        usize bump_offset = 0u;
        u64 next_handle = 1ull;
        vmo_slot vmos[k_max_vmos];
        u64 mono_ns = 1000000ull;
        u64 epoch_ns = 1700000000000000000ll;
        u64 prng_state = 0x9e3779b97f4a7c15ull;
        bool tls_used[k_max_tls_slots];
        void* tls_values[k_max_tls_slots];
        fiber_slot threads[k_max_threads];
        u64 current_tid = 1ull;
        u64 next_tid = 2ull;
        vfs_node vfs_nodes[k_max_vfs_nodes];
        u64 next_inode = 1ull;
        open_desc open_files[k_max_open_files];
        env_entry envs[k_max_env_vars];
        char cwd[260];
        u32 cwd_len = 1u;
        u8 stdout_buf[4096];
        usize stdout_len = 0u;
        u8 stderr_buf[4096];
        usize stderr_len = 0u;
        uptr term_handler = 0ull;
        vela::launch_v1 launch;
        bool has_launch = false;
        vela::os_gate_fn gate_override = nullptr;
        vela::stdin_fn stdin_reader = nullptr;
        vela::stdout_fn stdout_writer = nullptr;
        vela::completion_v1 pending_completions[vela::max_pending_gate_ops];
        bool pending_used[vela::max_pending_gate_ops];
        u32 lock = 0u;
        bool initialized = false;
    };

    inline kernel_state g_kernel;

    inline void spin_lock(u32& mtx) noexcept
    {
        while (__atomic_exchange_n(&mtx, 1u, __ATOMIC_ACQUIRE) != 0u)
        {
            __builtin_ia32_pause();
        }
    }

    inline void spin_unlock(u32& mtx) noexcept
    {
        __atomic_store_n(&mtx, 0u, __ATOMIC_RELEASE);
    }

    inline auto cstr_len(char const* s) noexcept -> usize
    {
        usize n = 0u;
        if (!s)
        {
            return 0u;
        }
        while (s[n] != 0)
        {
            ++n;
        }
        return n;
    }

    inline auto cstr_eq(char const* a, char const* b) noexcept -> bool
    {
        if (!a || !b)
        {
            return false;
        }
        usize i = 0u;
        while (a[i] != 0 && b[i] != 0)
        {
            if (a[i] != b[i])
            {
                return false;
            }
            ++i;
        }
        return a[i] == b[i];
    }

    inline void ensure_init() noexcept
    {
        if (__atomic_load_n(&g_kernel.initialized, __ATOMIC_ACQUIRE))
        {
            return;
        }
        spin_lock(g_kernel.lock);
        if (!g_kernel.initialized)
        {
            for (usize i = 0u; i < k_max_tls_slots; ++i)
            {
                g_kernel.tls_used[i] = false;
                g_kernel.tls_values[i] = nullptr;
            }
            for (u32 i = 0u; i < 260u; ++i)
            {
                g_kernel.cwd[i] = 0;
            }
            for (usize i = 0u; i < vela::max_pending_gate_ops; ++i)
            {
                g_kernel.pending_used[i] = false;
            }
            auto add_init_dir = [](usize idx, char const* p) noexcept
            {
                usize len = cstr_len(p);
                auto& node = g_kernel.vfs_nodes[idx];
                node.in_use = true;
                node.inode = g_kernel.next_inode++;
                node.kind = file_kind::directory;
                node.path_len = static_cast<u32>(len);
                for (usize j = 0u; j <= len; ++j)
                {
                    node.path[j] = p[j];
                }
            };
            add_init_dir(0u, vela::private_fs::root);
            add_init_dir(1u, vela::private_fs::app_dir);
            add_init_dir(2u, vela::private_fs::data_dir);
            add_init_dir(3u, vela::private_fs::documents_dir);
            add_init_dir(4u, vela::private_fs::library_dir);
            add_init_dir(5u, vela::private_fs::config_dir);
            add_init_dir(6u, vela::private_fs::state_dir);
            add_init_dir(7u, vela::private_fs::logs_dir);
            add_init_dir(8u, vela::private_fs::cache_dir);
            add_init_dir(9u, vela::private_fs::temporary_dir);
            add_init_dir(10u, vela::private_fs::links_dir);
            char const* init_cwd = vela::private_fs::initial_cwd;
            usize cwd_len = cstr_len(init_cwd);
            for (usize j = 0u; j <= cwd_len; ++j)
            {
                g_kernel.cwd[j] = init_cwd[j];
            }
            g_kernel.cwd_len = static_cast<u32>(cwd_len);
            __atomic_store_n(&g_kernel.initialized, true, __ATOMIC_RELEASE);
        }
        spin_unlock(g_kernel.lock);
    }

    inline auto pool_alloc_bytes(usize bytes) noexcept -> u8*
    {
        usize aligned = (bytes + 63u) & ~static_cast<usize>(63u);
        if (aligned == 0u)
        {
            aligned = 64u;
        }
        if (g_kernel.bump_offset + aligned > k_vmo_pool_bytes)
        {
            return nullptr;
        }
        u8* p = g_kernel.pool + g_kernel.bump_offset;
        g_kernel.bump_offset += aligned;
        return p;
    }

    inline auto find_vfs_node(char const* path) noexcept -> vfs_node*
    {
        if (!path || path[0] == 0)
        {
            return nullptr;
        }
        for (usize i = 0u; i < k_max_vfs_nodes; ++i)
        {
            if (g_kernel.vfs_nodes[i].in_use && cstr_eq(g_kernel.vfs_nodes[i].path, path))
            {
                return &g_kernel.vfs_nodes[i];
            }
        }
        return nullptr;
    }

    inline auto find_vfs_inode(u64 inode) noexcept -> vfs_node*
    {
        for (usize i = 0u; i < k_max_vfs_nodes; ++i)
        {
            if (g_kernel.vfs_nodes[i].in_use && g_kernel.vfs_nodes[i].inode == inode)
            {
                return &g_kernel.vfs_nodes[i];
            }
        }
        return nullptr;
    }

    struct ring_queue
    {
        io_op* slots[k_ring_cap];
        usize head = 0u;
        usize tail = 0u;
        u32 lock = 0u;
    };
}

export namespace luna::pal::nextos
{
    [[nodiscard]] inline auto vela_path_allowed(char const* path) noexcept -> bool;

    [[nodiscard]] inline auto vmo_create(
        usize bytes,
        u32 rights = cap_right::rw_map,
        page_prot prot = page_prot::read_write
    ) noexcept -> vmo_cap
    {
        detail::ensure_init();
        vmo_cap out;
        usize aligned = bytes == 0u ? config::page_size : ((bytes + 4095u) & ~static_cast<usize>(4095u));
        detail::spin_lock(detail::g_kernel.lock);
        if (detail::g_kernel.bump_offset + aligned <= detail::k_vmo_pool_bytes)
        {
            for (usize i = 0u; i < detail::k_max_vmos; ++i)
            {
                if (!detail::g_kernel.vmos[i].in_use)
                {
                    u64 h = detail::g_kernel.next_handle++;
                    detail::g_kernel.vmos[i].in_use = true;
                    detail::g_kernel.vmos[i].handle = h;
                    detail::g_kernel.vmos[i].offset = detail::g_kernel.bump_offset;
                    detail::g_kernel.vmos[i].size = aligned;
                    detail::g_kernel.vmos[i].prot = prot;
                    detail::g_kernel.bump_offset += aligned;
                    out.cap.handle = h;
                    out.cap.rights = rights;
                    out.size = aligned;
                    out.prot = prot;
                    break;
                }
            }
        }
        detail::spin_unlock(detail::g_kernel.lock);
        return out;
    }

    [[nodiscard]] inline auto vmo_derive(vmo_cap parent, u32 subset_rights) noexcept -> vmo_cap
    {
        vmo_cap out;
        if (!parent.valid() || !parent.cap.can(cap_right::derive))
        {
            return out;
        }
        out.cap.handle = parent.cap.handle;
        out.cap.rights = parent.cap.rights & subset_rights;
        out.size = parent.size;
        out.prot = parent.prot;
        return out;
    }

    [[nodiscard]] inline auto vmo_map(
        vmo_cap vmo,
        u32 required = cap_right::rw_map
    ) noexcept -> void*
    {
        if (!vmo.valid() || !vmo.cap.can(required))
        {
            return nullptr;
        }
        void* addr = nullptr;
        detail::spin_lock(detail::g_kernel.lock);
        for (usize i = 0u; i < detail::k_max_vmos; ++i)
        {
            if (detail::g_kernel.vmos[i].in_use
                && detail::g_kernel.vmos[i].handle == vmo.cap.handle)
            {
                addr = detail::g_kernel.pool + detail::g_kernel.vmos[i].offset;
                break;
            }
        }
        detail::spin_unlock(detail::g_kernel.lock);
        return addr;
    }

    [[nodiscard]] inline auto alloc_pages(
        usize bytes,
        page_prot prot = page_prot::read_write
    ) noexcept -> mem_region
    {
        mem_region reg;
        if (bytes == 0u)
        {
            reg.status = pal_status::invalid_arg;
            return reg;
        }
        vmo_cap vmo = vmo_create(bytes, cap_right::rw_map, prot);
        if (!vmo.valid())
        {
            reg.status = pal_status::no_memory;
            return reg;
        }
        void* p = vmo_map(vmo, cap_right::map);
        if (!p)
        {
            reg.status = pal_status::access_denied;
            return reg;
        }
        for (usize i = 0u; i < vmo.size; ++i)
        {
            static_cast<u8*>(p)[i] = 0u;
        }
        reg.base = p;
        reg.size = vmo.size;
        reg.status = pal_status::ok;
        return reg;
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
        uptr target = reinterpret_cast<uptr>(addr);
        uptr pool_beg = reinterpret_cast<uptr>(detail::g_kernel.pool);
        if (target < pool_beg || target >= pool_beg + detail::k_vmo_pool_bytes)
        {
            return pal_status::invalid_arg;
        }
        usize rel = static_cast<usize>(target - pool_beg);
        detail::spin_lock(detail::g_kernel.lock);
        for (usize i = 0u; i < detail::k_max_vmos; ++i)
        {
            auto& slot = detail::g_kernel.vmos[i];
            if (slot.in_use && rel >= slot.offset && rel < slot.offset + slot.size)
            {
                slot.prot = prot;
                detail::spin_unlock(detail::g_kernel.lock);
                return pal_status::ok;
            }
        }
        detail::spin_unlock(detail::g_kernel.lock);
        return pal_status::not_found;
    }

    [[nodiscard]] inline auto free_pages(void* addr, usize /*bytes*/ = 0u) noexcept -> pal_status
    {
        if (!addr)
        {
            return pal_status::ok;
        }
        uptr target = reinterpret_cast<uptr>(addr);
        uptr pool_beg = reinterpret_cast<uptr>(detail::g_kernel.pool);
        if (target < pool_beg || target >= pool_beg + detail::k_vmo_pool_bytes)
        {
            return pal_status::invalid_arg;
        }
        usize rel = static_cast<usize>(target - pool_beg);
        detail::spin_lock(detail::g_kernel.lock);
        for (usize i = 0u; i < detail::k_max_vmos; ++i)
        {
            auto& slot = detail::g_kernel.vmos[i];
            if (slot.in_use && slot.offset == rel)
            {
                slot.in_use = false;
                detail::spin_unlock(detail::g_kernel.lock);
                return pal_status::ok;
            }
        }
        detail::spin_unlock(detail::g_kernel.lock);
        return pal_status::not_found;
    }

    [[nodiscard]] inline auto heap_alloc(usize bytes, usize align = 16u) noexcept -> void*
    {
        detail::ensure_init();
        usize eff_align = align < 16u ? 16u : align;
        usize req = bytes == 0u ? 1u : bytes;
        usize total = sizeof(detail::heap_hdr) + eff_align + req;
        detail::spin_lock(detail::g_kernel.lock);
        u8* raw = detail::pool_alloc_bytes(total);
        detail::spin_unlock(detail::g_kernel.lock);
        if (!raw)
        {
            return nullptr;
        }
        uptr base = reinterpret_cast<uptr>(raw) + sizeof(detail::heap_hdr);
        uptr aligned = (base + (eff_align - 1u)) & ~(eff_align - 1u);
        auto* hdr = reinterpret_cast<detail::heap_hdr*>(aligned - sizeof(detail::heap_hdr));
        hdr->size = req;
        hdr->magic = 0x4e584850u;
        hdr->free_flag = 0u;
        hdr->raw_ptr = raw;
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
        auto* hdr = reinterpret_cast<detail::heap_hdr*>(
            reinterpret_cast<uptr>(ptr) - sizeof(detail::heap_hdr)
        );
        if (hdr->magic != 0x4e584850u)
        {
            return nullptr;
        }
        if (new_bytes <= hdr->size)
        {
            hdr->size = new_bytes;
            return ptr;
        }
        void* next = heap_alloc(new_bytes, align);
        if (!next)
        {
            return nullptr;
        }
        auto* d = static_cast<u8*>(next);
        auto const* s = static_cast<u8 const*>(ptr);
        for (usize i = 0u; i < hdr->size; ++i)
        {
            d[i] = s[i];
        }
        hdr->free_flag = 1u;
        return next;
    }

    inline void heap_free(void* ptr, usize /*align*/ = 16u) noexcept
    {
        if (!ptr)
        {
            return;
        }
        auto* hdr = reinterpret_cast<detail::heap_hdr*>(
            reinterpret_cast<uptr>(ptr) - sizeof(detail::heap_hdr)
        );
        if (hdr->magic == 0x4e584850u)
        {
            hdr->free_flag = 1u;
        }
    }

    constexpr auto fill_bytes_n(u8* dst, u8 val, usize len) noexcept -> u8*
    {
        for (usize i = 0u; i < len; ++i)
        {
            dst[i] = val;
        }
        return dst;
    }

    constexpr auto copy_bytes_n(u8* dst, u8 const* src, usize len) noexcept -> u8*
    {
        for (usize i = 0u; i < len; ++i)
        {
            dst[i] = src[i];
        }
        return dst;
    }

    constexpr auto move_bytes_n(u8* dst, u8 const* src, usize len) noexcept -> u8*
    {
        if (dst == src || len == 0u)
        {
            return dst;
        }
        if (dst < src)
        {
            for (usize i = 0u; i < len; ++i)
            {
                dst[i] = src[i];
            }
        }
        else
        {
            for (usize i = len; i > 0u; --i)
            {
                dst[i - 1u] = src[i - 1u];
            }
        }
        return dst;
    }

    [[nodiscard]] constexpr auto compare_bytes_n(
        u8 const* lhs,
        u8 const* rhs,
        usize len
    ) noexcept -> i32
    {
        for (usize i = 0u; i < len; ++i)
        {
            if (lhs[i] != rhs[i])
            {
                return lhs[i] < rhs[i] ? -1 : 1;
            }
        }
        return 0;
    }

    constexpr auto fill_bytes(void* dst, u8 val, usize len) noexcept -> void*
    {
        return fill_bytes_n(static_cast<u8*>(dst), val, len);
    }

    constexpr auto copy_bytes(void* dst, void const* src, usize len) noexcept -> void*
    {
        return copy_bytes_n(static_cast<u8*>(dst), static_cast<u8 const*>(src), len);
    }

    constexpr auto move_bytes(void* dst, void const* src, usize len) noexcept -> void*
    {
        return move_bytes_n(static_cast<u8*>(dst), static_cast<u8 const*>(src), len);
    }

    [[nodiscard]] constexpr auto compare_bytes(
        void const* lhs,
        void const* rhs,
        usize len
    ) noexcept -> i32
    {
        return compare_bytes_n(static_cast<u8 const*>(lhs), static_cast<u8 const*>(rhs), len);
    }

    inline void cpu_pause() noexcept
    {
        __builtin_ia32_pause();
    }

    [[nodiscard]] inline auto thread_id() noexcept -> u64
    {
        return __atomic_load_n(&detail::g_kernel.current_tid, __ATOMIC_RELAXED);
    }

    inline void thread_yield() noexcept
    {
        __atomic_add_fetch(&detail::g_kernel.mono_ns, 1000ull, __ATOMIC_RELAXED);
    }

    inline void sleep_ns(unsigned long long ns) noexcept
    {
        __atomic_add_fetch(&detail::g_kernel.mono_ns, ns, __ATOMIC_RELAXED);
    }

    [[nodiscard]] inline auto futex_wait(
        unsigned int* addr,
        unsigned int expected,
        unsigned long long timeout_ns = config::infinite_timeout
    ) noexcept -> pal_status
    {
        if (!addr)
        {
            return pal_status::invalid_arg;
        }
        if (__atomic_load_n(addr, __ATOMIC_ACQUIRE) != expected)
        {
            return pal_status::ok;
        }
        if (timeout_ns == 0ull)
        {
            return pal_status::timed_out;
        }
        thread_yield();
        if (__atomic_load_n(addr, __ATOMIC_ACQUIRE) != expected)
        {
            return pal_status::ok;
        }
        return pal_status::timed_out;
    }

    inline void futex_wake_one(unsigned int* /*addr*/) noexcept
    {
    }

    inline void futex_wake_all(unsigned int* /*addr*/) noexcept
    {
    }

    [[nodiscard]] inline auto thread_spawn(
        thread_entry_fn fn,
        void* arg,
        usize /*stack_bytes*/ = 0u
    ) noexcept -> thread_handle
    {
        detail::ensure_init();
        thread_handle th;
        if (!fn)
        {
            return th;
        }
        detail::spin_lock(detail::g_kernel.lock);
        for (usize i = 0u; i < detail::k_max_threads; ++i)
        {
            auto& slot = detail::g_kernel.threads[i];
            if (!slot.active)
            {
                slot.active = true;
                slot.finished = false;
                slot.id = detail::g_kernel.next_tid++;
                slot.fn = fn;
                slot.arg = arg;
                th.handle = &slot;
                th.id = slot.id;
                break;
            }
        }
        detail::spin_unlock(detail::g_kernel.lock);
        return th;
    }

    [[nodiscard]] inline auto thread_join(thread_handle& th) noexcept -> pal_status
    {
        if (!th.handle)
        {
            return pal_status::bad_handle;
        }
        auto* slot = static_cast<detail::fiber_slot*>(th.handle);
        if (!slot->finished && slot->fn)
        {
            u64 saved = detail::g_kernel.current_tid;
            detail::g_kernel.current_tid = slot->id;
            slot->fn(slot->arg);
            detail::g_kernel.current_tid = saved;
            slot->finished = true;
        }
        slot->active = false;
        th.handle = nullptr;
        th.id = 0ull;
        return pal_status::ok;
    }

    [[nodiscard]] inline auto thread_detach(thread_handle& th) noexcept -> pal_status
    {
        if (!th.handle)
        {
            return pal_status::bad_handle;
        }
        auto* slot = static_cast<detail::fiber_slot*>(th.handle);
        if (!slot->finished && slot->fn)
        {
            u64 saved = detail::g_kernel.current_tid;
            detail::g_kernel.current_tid = slot->id;
            slot->fn(slot->arg);
            detail::g_kernel.current_tid = saved;
            slot->finished = true;
        }
        slot->active = false;
        th.handle = nullptr;
        th.id = 0ull;
        return pal_status::ok;
    }

    [[nodiscard]] inline auto hardware_concurrency() noexcept -> u32
    {
        return 1u;
    }

    [[nodiscard]] inline auto tls_alloc(tls_slot& out) noexcept -> pal_status
    {
        detail::ensure_init();
        detail::spin_lock(detail::g_kernel.lock);
        for (u32 i = 0u; i < static_cast<u32>(detail::k_max_tls_slots); ++i)
        {
            if (!detail::g_kernel.tls_used[i])
            {
                detail::g_kernel.tls_used[i] = true;
                detail::g_kernel.tls_values[i] = nullptr;
                out.index = i;
                detail::spin_unlock(detail::g_kernel.lock);
                return pal_status::ok;
            }
        }
        detail::spin_unlock(detail::g_kernel.lock);
        return pal_status::no_memory;
    }

    [[nodiscard]] inline auto tls_free(tls_slot slot) noexcept -> pal_status
    {
        if (!slot.valid() || slot.index >= detail::k_max_tls_slots)
        {
            return pal_status::invalid_arg;
        }
        detail::spin_lock(detail::g_kernel.lock);
        detail::g_kernel.tls_used[slot.index] = false;
        detail::g_kernel.tls_values[slot.index] = nullptr;
        detail::spin_unlock(detail::g_kernel.lock);
        return pal_status::ok;
    }

    [[nodiscard]] inline auto tls_get(tls_slot slot) noexcept -> void*
    {
        if (!slot.valid() || slot.index >= detail::k_max_tls_slots)
        {
            return nullptr;
        }
        return detail::g_kernel.tls_values[slot.index];
    }

    [[nodiscard]] inline auto tls_set(tls_slot slot, void* value) noexcept -> pal_status
    {
        if (!slot.valid() || slot.index >= detail::k_max_tls_slots)
        {
            return pal_status::invalid_arg;
        }
        detail::g_kernel.tls_values[slot.index] = value;
        return pal_status::ok;
    }

    class io_queue
    {
      public:

        io_queue() noexcept = default;
        io_queue(io_queue const&) = delete;
        io_queue& operator=(io_queue const&) = delete;

        io_queue(io_queue&& other) noexcept
            : ring_(other.ring_)
        {
            other.ring_ = nullptr;
        }

        io_queue& operator=(io_queue&& other) noexcept
        {
            if (this != &other)
            {
                destroy();
                ring_ = other.ring_;
                other.ring_ = nullptr;
            }
            return *this;
        }

        ~io_queue() noexcept
        {
            destroy();
        }

        [[nodiscard]] pal_status create(u32 /*concurrency*/ = 0u) noexcept
        {
            if (ring_)
            {
                return pal_status::ok;
            }
            auto* mem = static_cast<detail::ring_queue*>(
                heap_alloc(sizeof(detail::ring_queue), 16u)
            );
            if (!mem)
            {
                return pal_status::no_memory;
            }
            mem->head = 0u;
            mem->tail = 0u;
            mem->lock = 0u;
            for (usize i = 0u; i < detail::k_ring_cap; ++i)
            {
                mem->slots[i] = nullptr;
            }
            ring_ = mem;
            return pal_status::ok;
        }

        void destroy() noexcept
        {
            if (ring_)
            {
                heap_free(ring_, 16u);
                ring_ = nullptr;
            }
        }

        [[nodiscard]] bool valid() const noexcept
        {
            return ring_ != nullptr;
        }

        [[nodiscard]] pal_status submit(io_op* op) noexcept
        {
            if (!ring_)
            {
                return pal_status::bad_handle;
            }
            if (!op)
            {
                return pal_status::invalid_arg;
            }
            auto* r = static_cast<detail::ring_queue*>(ring_);
            detail::spin_lock(r->lock);
            usize next = (r->tail + 1u) & (detail::k_ring_cap - 1u);
            if (next == r->head)
            {
                detail::spin_unlock(r->lock);
                return pal_status::would_block;
            }
            r->slots[r->tail] = op;
            r->tail = next;
            detail::spin_unlock(r->lock);
            return pal_status::ok;
        }

        [[nodiscard]] pal_status poll_one(
            io_op*& out_op,
            u64 /*timeout_ns*/ = 0ull
        ) noexcept
        {
            out_op = nullptr;
            if (!ring_)
            {
                return pal_status::bad_handle;
            }
            auto* r = static_cast<detail::ring_queue*>(ring_);
            detail::spin_lock(r->lock);
            if (r->head == r->tail)
            {
                detail::spin_unlock(r->lock);
                return pal_status::timed_out;
            }
            out_op = r->slots[r->head];
            r->head = (r->head + 1u) & (detail::k_ring_cap - 1u);
            detail::spin_unlock(r->lock);
            if (out_op && out_op->callback)
            {
                out_op->callback(out_op->context, out_op->status, out_op->bytes);
            }
            return pal_status::ok;
        }

        u64 drain(u64 max_items = 0ull) noexcept
        {
            u64 count = 0ull;
            while (max_items == 0ull || count < max_items)
            {
                io_op* op = nullptr;
                if (poll_one(op, 0ull) != pal_status::ok)
                {
                    break;
                }
                ++count;
            }
            return count;
        }

        [[nodiscard]] void* native_handle() const noexcept
        {
            return ring_;
        }

      private:

        void* ring_ = nullptr;
    };

    [[nodiscard]] inline auto steady_now_ns() noexcept -> i64
    {
        u64 v = __atomic_add_fetch(&detail::g_kernel.mono_ns, 100ull, __ATOMIC_RELAXED);
        return static_cast<i64>(v);
    }

    [[nodiscard]] inline auto system_now_ns() noexcept -> i64
    {
        u64 base = __atomic_load_n(&detail::g_kernel.epoch_ns, __ATOMIC_RELAXED);
        return static_cast<i64>(base) + steady_now_ns();
    }

    [[nodiscard]] inline auto high_res_now_ns() noexcept -> i64
    {
        return steady_now_ns();
    }

    [[nodiscard]] inline auto entropy_bytes(
        void* dst,
        unsigned long long len
    ) noexcept -> pal_status
    {
        if (!dst && len > 0ull)
        {
            return pal_status::invalid_arg;
        }
        auto* out = static_cast<u8*>(dst);
        detail::spin_lock(detail::g_kernel.lock);
        u64 z = detail::g_kernel.prng_state + detail::g_kernel.mono_ns;
        for (u64 i = 0ull; i < len; ++i)
        {
            z += 0x9e3779b97f4a7c15ull;
            u64 x = z;
            x = (x ^ (x >> 30u)) * 0xbf58476d1ce4e5b9ull;
            x = (x ^ (x >> 27u)) * 0x94d049bb133111ebull;
            x = x ^ (x >> 31u);
            out[i] = static_cast<u8>(x & 0xffull);
        }
        detail::g_kernel.prng_state = z;
        detail::spin_unlock(detail::g_kernel.lock);
        return pal_status::ok;
    }

    [[nodiscard]] inline auto local_utc_offset_sec() noexcept -> i32
    {
        return 0;
    }

    // The Vela consent gate has no console opcode. Startup code installs
    // the console handlers for this process. An absent reader denotes EOF.
    inline void vela_set_stdin_handler(vela::stdin_fn reader) noexcept
    {
        detail::spin_lock(detail::g_kernel.lock);
        detail::g_kernel.stdin_reader = reader;
        detail::spin_unlock(detail::g_kernel.lock);
    }

    inline void vela_set_stdout_handler(vela::stdout_fn writer) noexcept
    {
        detail::spin_lock(detail::g_kernel.lock);
        detail::g_kernel.stdout_writer = writer;
        detail::spin_unlock(detail::g_kernel.lock);
    }

    inline auto console_write_stdout(
        void const* data,
        unsigned long long len
    ) noexcept -> unsigned long long
    {
        if (!data || len == 0ull)
        {
            return 0ull;
        }
        auto const* src = static_cast<u8 const*>(data);
        detail::spin_lock(detail::g_kernel.lock);
        auto writer = detail::g_kernel.stdout_writer;
        if (writer)
        {
            detail::spin_unlock(detail::g_kernel.lock);
            return writer(data, len);
        }
        u64 n = 0ull;
        while (n < len && detail::g_kernel.stdout_len < 4096u)
        {
            detail::g_kernel.stdout_buf[detail::g_kernel.stdout_len++] = src[n++];
        }
        detail::spin_unlock(detail::g_kernel.lock);
        return n;
    }

    inline auto console_write_stderr(
        void const* data,
        unsigned long long len
    ) noexcept -> unsigned long long
    {
        if (!data || len == 0ull)
        {
            return 0ull;
        }
        auto const* src = static_cast<u8 const*>(data);
        detail::spin_lock(detail::g_kernel.lock);
        u64 n = 0ull;
        while (n < len && detail::g_kernel.stderr_len < 4096u)
        {
            detail::g_kernel.stderr_buf[detail::g_kernel.stderr_len++] = src[n++];
        }
        detail::spin_unlock(detail::g_kernel.lock);
        return n;
    }

    inline auto console_read_stdin(
        void* dst,
        unsigned long long cap
    ) noexcept -> unsigned long long
    {
        if (!dst || cap == 0ull)
        {
            return 0ull;
        }
        detail::spin_lock(detail::g_kernel.lock);
        auto reader = detail::g_kernel.stdin_reader;
        detail::spin_unlock(detail::g_kernel.lock);
        // The reader may itself perform console I/O.
        if (!reader)
        {
            return 0ull;
        }
        u64 count = reader(dst, cap);
        return count <= cap ? count : 0ull;
    }

    [[nodiscard]] inline auto open_file(
        char const* path,
        open_flags flags,
        file_handle& out
    ) noexcept -> pal_status
    {
        detail::ensure_init();
        out.handle = nullptr;
        usize plen = detail::cstr_len(path);
        if (plen == 0u || plen >= 260u)
        {
            return pal_status::invalid_arg;
        }
        if (!vela_path_allowed(path))
        {
            return pal_status::not_found;
        }
        detail::spin_lock(detail::g_kernel.lock);
        auto* node = detail::find_vfs_node(path);
        if (node && flags.create_new)
        {
            detail::spin_unlock(detail::g_kernel.lock);
            return pal_status::already_exists;
        }
        if (!node)
        {
            if (!flags.create && !flags.create_new)
            {
                detail::spin_unlock(detail::g_kernel.lock);
                return pal_status::not_found;
            }
            for (usize i = 0u; i < detail::k_max_vfs_nodes; ++i)
            {
                if (!detail::g_kernel.vfs_nodes[i].in_use)
                {
                    node = &detail::g_kernel.vfs_nodes[i];
                    node->in_use = true;
                    node->inode = detail::g_kernel.next_inode++;
                    node->kind = flags.directory ? file_kind::directory : file_kind::regular;
                    node->path_len = static_cast<u32>(plen);
                    for (usize j = 0u; j <= plen; ++j)
                    {
                        node->path[j] = path[j];
                    }
                    node->data = nullptr;
                    node->size = 0u;
                    node->cap = 0u;
                    node->mtime_ns = static_cast<i64>(detail::g_kernel.mono_ns);
                    break;
                }
            }
            if (!node)
            {
                detail::spin_unlock(detail::g_kernel.lock);
                return pal_status::no_memory;
            }
        }
        else if (flags.truncate && flags.write && node->kind == file_kind::regular)
        {
            node->size = 0u;
        }
        for (usize i = 0u; i < detail::k_max_open_files; ++i)
        {
            auto& od = detail::g_kernel.open_files[i];
            if (!od.in_use)
            {
                od.in_use = true;
                od.inode = node->inode;
                od.cursor = flags.append ? node->size : 0ull;
                od.flags = flags;
                out.handle = &od;
                detail::spin_unlock(detail::g_kernel.lock);
                return pal_status::ok;
            }
        }
        detail::spin_unlock(detail::g_kernel.lock);
        return pal_status::no_memory;
    }

    [[nodiscard]] inline auto read_file_at(
        file_handle fh,
        u64 offset,
        void* dst,
        u64 len,
        u64& bytes_read
    ) noexcept -> pal_status
    {
        bytes_read = 0ull;
        if (!fh.valid())
        {
            return pal_status::bad_handle;
        }
        if (!dst && len > 0ull)
        {
            return pal_status::invalid_arg;
        }
        auto* od = static_cast<detail::open_desc*>(fh.handle);
        if (!od->in_use)
        {
            return pal_status::bad_handle;
        }
        if (!od->flags.read)
        {
            return pal_status::access_denied;
        }
        detail::spin_lock(detail::g_kernel.lock);
        auto* node = detail::find_vfs_inode(od->inode);
        if (!node)
        {
            detail::spin_unlock(detail::g_kernel.lock);
            return pal_status::not_found;
        }
        if (offset >= node->size)
        {
            detail::spin_unlock(detail::g_kernel.lock);
            return pal_status::ok;
        }
        u64 avail = node->size - offset;
        u64 n = len < avail ? len : avail;
        (void)copy_bytes(dst, node->data + offset, n);
        bytes_read = n;
        detail::spin_unlock(detail::g_kernel.lock);
        return pal_status::ok;
    }

    [[nodiscard]] inline auto read_file(
        file_handle fh,
        void* dst,
        u64 len,
        u64& bytes_read
    ) noexcept -> pal_status
    {
        if (!fh.valid())
        {
            bytes_read = 0ull;
            return pal_status::bad_handle;
        }
        auto* od = static_cast<detail::open_desc*>(fh.handle);
        pal_status st = read_file_at(fh, od->cursor, dst, len, bytes_read);
        if (st == pal_status::ok)
        {
            od->cursor += bytes_read;
        }
        return st;
    }

    [[nodiscard]] inline auto write_file_at(
        file_handle fh,
        u64 offset,
        void const* src,
        u64 len,
        u64& bytes_written
    ) noexcept -> pal_status
    {
        bytes_written = 0ull;
        if (!fh.valid())
        {
            return pal_status::bad_handle;
        }
        if (!src && len > 0ull)
        {
            return pal_status::invalid_arg;
        }
        auto* od = static_cast<detail::open_desc*>(fh.handle);
        if (!od->in_use)
        {
            return pal_status::bad_handle;
        }
        if (!od->flags.write)
        {
            return pal_status::access_denied;
        }
        detail::spin_lock(detail::g_kernel.lock);
        auto* node = detail::find_vfs_inode(od->inode);
        if (!node)
        {
            detail::spin_unlock(detail::g_kernel.lock);
            return pal_status::not_found;
        }
        usize end_pos = static_cast<usize>(offset + len);
        if (end_pos > node->cap)
        {
            usize new_cap = node->cap == 0u ? 256u : node->cap;
            while (new_cap < end_pos)
            {
                new_cap *= 2u;
            }
            u8* new_buf = detail::pool_alloc_bytes(new_cap);
            if (!new_buf)
            {
                detail::spin_unlock(detail::g_kernel.lock);
                return pal_status::no_memory;
            }
            if (node->data && node->size > 0u)
            {
                (void)copy_bytes(new_buf, node->data, node->size);
            }
            node->data = new_buf;
            node->cap = new_cap;
        }
        if (offset > node->size)
        {
            (void)fill_bytes(node->data + node->size, 0u, offset - node->size);
        }
        (void)copy_bytes(node->data + offset, src, len);
        if (end_pos > node->size)
        {
            node->size = end_pos;
        }
        node->mtime_ns = static_cast<i64>(detail::g_kernel.mono_ns);
        bytes_written = len;
        detail::spin_unlock(detail::g_kernel.lock);
        return pal_status::ok;
    }

    [[nodiscard]] inline auto write_file(
        file_handle fh,
        void const* src,
        u64 len,
        u64& bytes_written
    ) noexcept -> pal_status
    {
        if (!fh.valid())
        {
            bytes_written = 0ull;
            return pal_status::bad_handle;
        }
        auto* od = static_cast<detail::open_desc*>(fh.handle);
        u64 off = od->cursor;
        if (od->flags.append)
        {
            auto* node = detail::find_vfs_inode(od->inode);
            if (node)
            {
                off = node->size;
            }
        }
        pal_status st = write_file_at(fh, off, src, len, bytes_written);
        if (st == pal_status::ok)
        {
            od->cursor = off + bytes_written;
        }
        return st;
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
        auto* od = static_cast<detail::open_desc*>(fh.handle);
        if (!od->in_use)
        {
            return pal_status::bad_handle;
        }
        i64 base = 0;
        if (origin == seek_origin::current)
        {
            base = static_cast<i64>(od->cursor);
        }
        else if (origin == seek_origin::end)
        {
            auto* node = detail::find_vfs_inode(od->inode);
            base = node ? static_cast<i64>(node->size) : 0;
        }
        if (base + offset < 0)
        {
            return pal_status::invalid_arg;
        }
        od->cursor = static_cast<u64>(base + offset);
        new_pos = od->cursor;
        return pal_status::ok;
    }

    [[nodiscard]] inline auto flush_file(file_handle fh) noexcept -> pal_status
    {
        return fh.valid() ? pal_status::ok : pal_status::bad_handle;
    }

    [[nodiscard]] inline auto close_file(file_handle& fh) noexcept -> pal_status
    {
        if (!fh.valid())
        {
            return pal_status::ok;
        }
        auto* od = static_cast<detail::open_desc*>(fh.handle);
        od->in_use = false;
        od->inode = 0ull;
        od->cursor = 0ull;
        fh.handle = nullptr;
        return pal_status::ok;
    }

    [[nodiscard]] inline auto file_size(
        file_handle fh,
        u64& out_size
    ) noexcept -> pal_status
    {
        out_size = 0ull;
        if (!fh.valid())
        {
            return pal_status::bad_handle;
        }
        auto* od = static_cast<detail::open_desc*>(fh.handle);
        auto* node = detail::find_vfs_inode(od->inode);
        if (!node)
        {
            return pal_status::not_found;
        }
        out_size = node->size;
        return pal_status::ok;
    }

    [[nodiscard]] inline auto stat_path(
        char const* path,
        file_stat& out
    ) noexcept -> pal_status
    {
        detail::ensure_init();
        out = file_stat();
        if (!vela_path_allowed(path))
        {
            return pal_status::not_found;
        }
        detail::spin_lock(detail::g_kernel.lock);
        auto* node = detail::find_vfs_node(path);
        if (!node)
        {
            detail::spin_unlock(detail::g_kernel.lock);
            return pal_status::not_found;
        }
        out.exists = true;
        out.size = node->size;
        out.kind = node->kind;
        out.mtime_ns = node->mtime_ns;
        out.ctime_ns = node->mtime_ns;
        out.atime_ns = node->mtime_ns;
        out.mode = node->kind == file_kind::directory ? 0755u : 0644u;
        detail::spin_unlock(detail::g_kernel.lock);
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
        detail::ensure_init();
        usize plen = detail::cstr_len(path);
        if (plen == 0u || plen >= 260u)
        {
            return pal_status::invalid_arg;
        }
        if (!vela_path_allowed(path))
        {
            return pal_status::not_found;
        }
        detail::spin_lock(detail::g_kernel.lock);
        if (detail::find_vfs_node(path))
        {
            detail::spin_unlock(detail::g_kernel.lock);
            return pal_status::already_exists;
        }
        for (usize i = 0u; i < detail::k_max_vfs_nodes; ++i)
        {
            if (!detail::g_kernel.vfs_nodes[i].in_use)
            {
                auto& node = detail::g_kernel.vfs_nodes[i];
                node.in_use = true;
                node.inode = detail::g_kernel.next_inode++;
                node.kind = file_kind::directory;
                node.path_len = static_cast<u32>(plen);
                for (usize j = 0u; j <= plen; ++j)
                {
                    node.path[j] = path[j];
                }
                node.size = 0u;
                node.cap = 0u;
                node.data = nullptr;
                detail::spin_unlock(detail::g_kernel.lock);
                return pal_status::ok;
            }
        }
        detail::spin_unlock(detail::g_kernel.lock);
        return pal_status::no_memory;
    }

    [[nodiscard]] inline auto remove_path(char const* path) noexcept -> pal_status
    {
        detail::ensure_init();
        if (!vela_path_allowed(path))
        {
            return pal_status::not_found;
        }
        detail::spin_lock(detail::g_kernel.lock);
        auto* node = detail::find_vfs_node(path);
        if (!node)
        {
            detail::spin_unlock(detail::g_kernel.lock);
            return pal_status::not_found;
        }
        node->in_use = false;
        node->inode = 0ull;
        detail::spin_unlock(detail::g_kernel.lock);
        return pal_status::ok;
    }

    [[nodiscard]] inline auto rename_path(
        char const* old_path,
        char const* new_path
    ) noexcept -> pal_status
    {
        detail::ensure_init();
        usize nlen = detail::cstr_len(new_path);
        if (nlen == 0u || nlen >= 260u)
        {
            return pal_status::invalid_arg;
        }
        if (!vela_path_allowed(old_path) || !vela_path_allowed(new_path))
        {
            return pal_status::not_found;
        }
        detail::spin_lock(detail::g_kernel.lock);
        auto* src = detail::find_vfs_node(old_path);
        if (!src)
        {
            detail::spin_unlock(detail::g_kernel.lock);
            return pal_status::not_found;
        }
        if (auto* dst = detail::find_vfs_node(new_path))
        {
            dst->in_use = false;
        }
        src->path_len = static_cast<u32>(nlen);
        for (usize j = 0u; j <= nlen; ++j)
        {
            src->path[j] = new_path[j];
        }
        detail::spin_unlock(detail::g_kernel.lock);
        return pal_status::ok;
    }

    [[nodiscard]] inline auto list_dir(
        char const* path,
        dir_visitor_fn visitor,
        void* ctx
    ) noexcept -> pal_status
    {
        detail::ensure_init();
        if (!path || !visitor)
        {
            return pal_status::invalid_arg;
        }
        if (!vela_path_allowed(path))
        {
            return pal_status::not_found;
        }
        usize plen = detail::cstr_len(path);
        detail::spin_lock(detail::g_kernel.lock);
        for (usize i = 0u; i < detail::k_max_vfs_nodes; ++i)
        {
            auto const& node = detail::g_kernel.vfs_nodes[i];
            if (!node.in_use || node.path_len <= plen)
            {
                continue;
            }
            bool prefix_ok = true;
            for (usize j = 0u; j < plen; ++j)
            {
                if (node.path[j] != path[j])
                {
                    prefix_ok = false;
                    break;
                }
            }
            if (!prefix_ok)
            {
                continue;
            }
            usize start = plen;
            if (node.path[start] == '/')
            {
                ++start;
            }
            bool direct = true;
            for (usize j = start; j < node.path_len; ++j)
            {
                if (node.path[j] == '/')
                {
                    direct = false;
                    break;
                }
            }
            if (!direct || start >= node.path_len)
            {
                continue;
            }
            dir_entry ent;
            u32 len = node.path_len - static_cast<u32>(start);
            for (u32 j = 0u; j < len; ++j)
            {
                ent.name[j] = node.path[start + j];
            }
            ent.name[len] = 0;
            ent.name_len = len;
            ent.kind = node.kind;
            ent.size = node.size;
            if (!visitor(ent, ctx))
            {
                break;
            }
        }
        detail::spin_unlock(detail::g_kernel.lock);
        return pal_status::ok;
    }

    [[nodiscard]] inline auto current_path(
        char* dst,
        u64 cap,
        u64& out_len
    ) noexcept -> pal_status
    {
        detail::ensure_init();
        out_len = detail::g_kernel.cwd_len;
        if (!dst || cap <= out_len)
        {
            return pal_status::buffer_too_small;
        }
        (void)copy_bytes(dst, detail::g_kernel.cwd, out_len + 1ull);
        return pal_status::ok;
    }

    [[nodiscard]] inline auto temp_path(
        char* dst,
        u64 cap,
        u64& out_len
    ) noexcept -> pal_status
    {
        char const* src = vela::private_fs::temporary_dir;
        usize len = detail::cstr_len(src);
        out_len = static_cast<u64>(len);
        if (!dst || cap <= out_len)
        {
            return pal_status::buffer_too_small;
        }
        (void)copy_bytes(dst, src, len + 1u);
        return pal_status::ok;
    }

    [[nodiscard]] inline auto env_get(
        char const* name,
        char* dst,
        u64 cap,
        u64& out_len
    ) noexcept -> pal_status
    {
        detail::ensure_init();
        out_len = 0ull;
        if (!name || name[0] == 0)
        {
            return pal_status::invalid_arg;
        }
        detail::spin_lock(detail::g_kernel.lock);
        for (usize i = 0u; i < detail::k_max_env_vars; ++i)
        {
            auto const& e = detail::g_kernel.envs[i];
            if (e.in_use && detail::cstr_eq(e.key, name))
            {
                u64 vlen = detail::cstr_len(e.val);
                out_len = vlen;
                if (!dst || cap <= vlen)
                {
                    detail::spin_unlock(detail::g_kernel.lock);
                    return pal_status::buffer_too_small;
                }
                (void)copy_bytes(dst, e.val, vlen + 1ull);
                detail::spin_unlock(detail::g_kernel.lock);
                return pal_status::ok;
            }
        }
        detail::spin_unlock(detail::g_kernel.lock);
        return pal_status::not_found;
    }

    [[nodiscard]] inline auto process_id() noexcept -> u32
    {
        return 1u;
    }

    inline void process_exit(i32 /*code*/) noexcept
    {
        __builtin_debugtrap();
        for (;;)
        {
            cpu_pause();
        }
    }

    inline void process_abort() noexcept
    {
        __builtin_debugtrap();
        for (;;)
        {
            cpu_pause();
        }
    }

    [[nodiscard]] inline auto is_debugger_present() noexcept -> bool
    {
        return false;
    }

    inline void debug_break() noexcept
    {
        __builtin_debugtrap();
    }

    inline auto set_terminate_handler(terminate_fn fn) noexcept -> terminate_fn
    {
        uptr prev = __atomic_exchange_n(
            &detail::g_kernel.term_handler,
            reinterpret_cast<uptr>(fn),
            __ATOMIC_ACQ_REL
        );
        return reinterpret_cast<terminate_fn>(prev);
    }

    [[nodiscard]] inline auto get_terminate_handler() noexcept -> terminate_fn
    {
        uptr cur = __atomic_load_n(&detail::g_kernel.term_handler, __ATOMIC_ACQUIRE);
        return reinterpret_cast<terminate_fn>(cur);
    }

    inline void terminate_now() noexcept
    {
        terminate_fn fn = get_terminate_handler();
        if (fn)
        {
            fn();
        }
        process_abort();
    }

    [[nodiscard]] inline auto capture_stacktrace(
        void** /*frames*/,
        u32 /*max_frames*/,
        u32 /*skip*/ = 0u
    ) noexcept -> u32
    {
        return 0u;
    }

    class native_library
    {
      public:

        native_library() noexcept = default;
        native_library(native_library const&) = delete;
        native_library& operator=(native_library const&) = delete;

        native_library(native_library&& other) noexcept
            : handle_(other.handle_)
        {
            other.handle_ = nullptr;
        }

        native_library& operator=(native_library&& other) noexcept
        {
            if (this != &other)
            {
                unload();
                handle_ = other.handle_;
                other.handle_ = nullptr;
            }
            return *this;
        }

        ~native_library() noexcept
        {
            unload();
        }

        [[nodiscard]] pal_status load(char const* /*path*/) noexcept
        {
            return pal_status::not_supported;
        }

        [[nodiscard]] void* symbol(char const* /*name*/) const noexcept
        {
            return nullptr;
        }

        template <typename fn_t>
        [[nodiscard]] fn_t symbol_as(char const* name) const noexcept
        {
            return reinterpret_cast<fn_t>(symbol(name));
        }

        void unload() noexcept
        {
            handle_ = nullptr;
        }

        [[nodiscard]] bool valid() const noexcept
        {
            return handle_ != nullptr;
        }

        [[nodiscard]] void* native_handle() const noexcept
        {
            return handle_;
        }

      private:

        void* handle_ = nullptr;
    };

    [[nodiscard]] inline auto vela_path_allowed(char const* path) noexcept -> bool
    {
        if (!path || path[0] != '/')
        {
            return false;
        }
        usize n = detail::cstr_len(path);
        if (n >= 6u && path[1] == 'U' && path[2] == 's' && path[3] == 'e'
            && path[4] == 'r' && path[5] == 's'
            && (n == 6u || path[6] == '/'))
        {
            return false;
        }
        usize i = 0u;
        while (i < n)
        {
            if (path[i] == '/')
            {
                if (i + 2u < n && path[i + 1u] == '.' && path[i + 2u] == '.'
                    && (i + 3u == n || path[i + 3u] == '/'))
                {
                    return false;
                }
            }
            ++i;
        }
        return true;
    }

    [[nodiscard]] inline auto vela_bootstrap(vela::launch_v1 const* info) noexcept -> vela::loader_error
    {
        detail::ensure_init();
        if (!info || info->size != sizeof(vela::launch_v1) || info->abi != vela::abi_version)
        {
            return vela::loader_error::e_format_version;
        }
        if (info->zero != 0ull || info->args_len > vela::max_launch_args_bytes)
        {
            return vela::loader_error::e_bounds;
        }
        if (info->nimports > 0u && info->imports == 0ull)
        {
            return vela::loader_error::e_bounds;
        }
        detail::spin_lock(detail::g_kernel.lock);
        detail::g_kernel.launch = *info;
        detail::g_kernel.has_launch = true;
        detail::spin_unlock(detail::g_kernel.lock);
        return vela::loader_error::ok;
    }

    [[nodiscard]] inline auto vela_launch_info() noexcept -> vela::launch_v1 const*
    {
        detail::ensure_init();
        return detail::g_kernel.has_launch ? &detail::g_kernel.launch : nullptr;
    }

    inline void vela_set_gate_handler(vela::os_gate_fn fn) noexcept
    {
        detail::ensure_init();
        detail::spin_lock(detail::g_kernel.lock);
        detail::g_kernel.gate_override = fn;
        detail::spin_unlock(detail::g_kernel.lock);
    }

    [[nodiscard]] inline auto vela_import_slot(u32 index) noexcept -> vela::import_slot_v1 const*
    {
        detail::ensure_init();
        if (!detail::g_kernel.has_launch || index >= detail::g_kernel.launch.nimports
            || detail::g_kernel.launch.imports == 0ull)
        {
            return nullptr;
        }
        auto const* slots = reinterpret_cast<vela::import_slot_v1 const*>(
            detail::g_kernel.launch.imports
        );
        return &slots[index];
    }

    [[nodiscard]] inline auto vela_invoke(u32 index, vela::call_v1* call) noexcept -> vela::call_status
    {
        auto slot = vela_import_slot(index);
        if (!slot || !slot->invoke)
            return vela::call_status::e_scope;
        if (!call || call->size != sizeof(vela::call_v1) || call->flags || call->zero
            || call->written || call->required)
            return vela::call_status::e_input;
        if (!call->window || call->window_len < slot->window_bytes)
            return vela::call_status::e_buffer;
        auto invoke = reinterpret_cast<vela::ray_invoke_fn>(slot->invoke);
        return static_cast<vela::call_status>(invoke(call));
    }

    [[nodiscard]] inline auto vela_gate_call(vela::gate_request_v1* req) noexcept -> vela::gate_status
    {
        detail::ensure_init();
        if (!req || req->size != sizeof(vela::gate_request_v1) || req->version != 1u
            || req->zero != 0u || req->payload_len > vela::max_gate_payload)
        {
            return vela::gate_status::invalid_block;
        }
        if (req->payload_len > 0u && req->payload_ptr == 0ull)
        {
            return vela::gate_status::invalid_block;
        }
        if (req->op < 1u || req->op > 7u)
        {
            return vela::gate_status::unknown_op;
        }
        vela::os_gate_fn fn = detail::g_kernel.gate_override;
        if (!fn && detail::g_kernel.has_launch && detail::g_kernel.launch.os_gate != 0ull)
        {
            fn = reinterpret_cast<vela::os_gate_fn>(detail::g_kernel.launch.os_gate);
        }
        if (fn)
        {
            return static_cast<vela::gate_status>(fn(req));
        }
        // Host/unit-test mock path for RFC-0004 §8.2 op 1..7.
        detail::spin_lock(detail::g_kernel.lock);
        auto enqueue = [&](u32 slot, vela::completion_status st) noexcept -> vela::gate_status
        {
            for (usize i = 0u; i < vela::max_pending_gate_ops; ++i)
            {
                if (!detail::g_kernel.pending_used[i])
                {
                    vela::completion_v1 c;
                    c.cookie = req->cookie;
                    c.status = static_cast<u32>(st);
                    c.slot = slot;
                    detail::g_kernel.pending_completions[i] = c;
                    detail::g_kernel.pending_used[i] = true;
                    return vela::gate_status::accepted;
                }
            }
            return vela::gate_status::queue_busy;
        };
        vela::gate_status rc = vela::gate_status::invalid_block;
        switch (static_cast<vela::gate_op>(req->op))
        {
            case vela::gate_op::request_consent:
                if (req->payload_len == sizeof(vela::gate_op1_consent))
                {
                    auto const* p = reinterpret_cast<vela::gate_op1_consent const*>(req->payload_ptr);
                    rc = enqueue(p->slot, vela::completion_status::e_denied);
                }
                break;
            case vela::gate_op::activate_grant:
                if (req->payload_len == sizeof(vela::gate_op2_activate))
                {
                    rc = enqueue(0u, vela::completion_status::e_noent);
                }
                break;
            case vela::gate_op::revoke_grant:
                if (req->payload_len == sizeof(vela::gate_op3_revoke))
                {
                    rc = enqueue(0u, vela::completion_status::ok);
                }
                break;
            case vela::gate_op::close_handle:
                if (req->payload_len == sizeof(vela::gate_op4_close_handle))
                {
                    rc = enqueue(0u, vela::completion_status::ok);
                }
                break;
            case vela::gate_op::cancel_request:
                if (req->payload_len == 0u)
                {
                    for (usize i = 0u; i < vela::max_pending_gate_ops; ++i)
                    {
                        if (detail::g_kernel.pending_used[i]
                            && detail::g_kernel.pending_completions[i].cookie == req->cookie)
                        {
                            detail::g_kernel.pending_completions[i].status =
                                static_cast<u32>(vela::completion_status::e_cancelled);
                            break;
                        }
                    }
                    rc = vela::gate_status::accepted;
                }
                break;
            case vela::gate_op::poll_completion:
                if (req->payload_len == sizeof(vela::completion_v1))
                {
                    rc = vela::gate_status::queue_busy;
                    for (usize i = 0u; i < vela::max_pending_gate_ops; ++i)
                    {
                        if (detail::g_kernel.pending_used[i]
                            && detail::g_kernel.pending_completions[i].cookie == req->cookie)
                        {
                            auto* out = reinterpret_cast<vela::completion_v1*>(req->payload_ptr);
                            *out = detail::g_kernel.pending_completions[i];
                            detail::g_kernel.pending_used[i] = false;
                            rc = vela::gate_status::accepted;
                            break;
                        }
                    }
                }
                break;
            case vela::gate_op::list_grants:
                if (req->payload_len == sizeof(vela::gate_op7_list))
                {
                    auto const* p = reinterpret_cast<vela::gate_op7_list const*>(req->payload_ptr);
                    rc = enqueue(p->slot, vela::completion_status::e_noent);
                }
                break;
        }
        detail::spin_unlock(detail::g_kernel.lock);
        return rc;
    }

    [[nodiscard]] inline auto vela_quota_private_max() noexcept -> u64
    {
        return detail::g_kernel.has_launch ? detail::g_kernel.launch.private_max : detail::k_vmo_pool_bytes;
    }

    [[nodiscard]] inline auto vela_quota_cache_max() noexcept -> u64
    {
        return detail::g_kernel.has_launch ? detail::g_kernel.launch.cache_max : detail::k_vmo_pool_bytes;
    }

    [[nodiscard]] inline auto vela_quota_call_max() noexcept -> u64
    {
        return detail::g_kernel.has_launch ? detail::g_kernel.launch.call_max : detail::k_vmo_pool_bytes;
    }
}
