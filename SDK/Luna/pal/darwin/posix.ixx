/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import pal.darwin.config;

extern "C"
{
    void* mmap(void* addr, unsigned long long length, int prot, int flags, int fd, long long offset) noexcept;
    int mprotect(void* addr, unsigned long long len, int prot) noexcept;
    int munmap(void* addr, unsigned long long length) noexcept;
    void* malloc(unsigned long long size) noexcept;
    void* realloc(void* ptr, unsigned long long size) noexcept;
    void free(void* ptr) noexcept;
    int* __error() noexcept;
    int pthread_threadid_np(unsigned long long thread, unsigned long long* thread_id) noexcept;
    int os_sync_wait_on_address(void* addr, unsigned long long value, unsigned long long size, unsigned flags) noexcept;
    int os_sync_wait_on_address_with_timeout(void* addr, unsigned long long value, unsigned long long size, unsigned flags, unsigned clockid, unsigned long long timeout_ns) noexcept;
    int os_sync_wake_by_address_any(void* addr, unsigned long long size, unsigned flags) noexcept;
    int os_sync_wake_by_address_all(void* addr, unsigned long long size, unsigned flags) noexcept;
    int sched_yield() noexcept;
    int nanosleep(void const* req, void* rem) noexcept;
    int pthread_create(
        unsigned long long* thread,
        void const* attr,
        void* (*start_routine)(void*),
        void* arg
    ) noexcept;
    int pthread_join(unsigned long long thread, void** retval) noexcept;
    int pthread_detach(unsigned long long thread) noexcept;
    int pthread_key_create(unsigned int* key, void (*destructor)(void*)) noexcept;
    int pthread_key_delete(unsigned int key) noexcept;
    void* pthread_getspecific(unsigned int key) noexcept;
    int pthread_setspecific(unsigned int key, void const* value) noexcept;
    long sysconf(int name) noexcept;
    int clock_gettime(int clk_id, void* tp) noexcept;
    long time(long* tloc) noexcept;
    void* localtime_r(long const* timep, void* result) noexcept;
    int getentropy(void* buf, unsigned long long buflen) noexcept;
    int open(char const* pathname, int flags, unsigned int mode) noexcept;
    long read(int fd, void* buf, unsigned long long count) noexcept;
    long write(int fd, void const* buf, unsigned long long count) noexcept;
    long pread(int fd, void* buf, unsigned long long count, long long offset) noexcept;
    long pwrite(int fd, void const* buf, unsigned long long count, long long offset) noexcept;
    long long lseek(int fd, long long offset, int whence) noexcept;
    int fsync(int fd) noexcept;
    int close(int fd) noexcept;
    int stat(char const* pathname, void* statbuf) noexcept;
    int fstat(int fd, void* statbuf) noexcept;
    int mkdir(char const* pathname, unsigned int mode) noexcept;
    int unlink(char const* pathname) noexcept;
    int rmdir(char const* pathname) noexcept;
    int rename(char const* oldpath, char const* newpath) noexcept;
    void* opendir(char const* name) noexcept;
    void* readdir(void* dirp) noexcept;
    int closedir(void* dirp) noexcept;
    char* getcwd(char* buf, unsigned long long size) noexcept;
    char* getenv(char const* name) noexcept;
    int getpid() noexcept;
    void _exit(int status) noexcept;
    void abort() noexcept;
    int backtrace(void** buffer, int size) noexcept;
    void* dlopen(char const* filename, int flags) noexcept;
    void* dlsym(void* handle, char const* symbol) noexcept;
    int dlclose(void* handle) noexcept;
}

namespace luna::pal::posix::detail
{
    inline constexpr unsigned k_os_sync_none = 0u;

    struct timespec_s
    {
        i64 tv_sec = 0;
        i64 tv_nsec = 0;
    };

    struct thread_ctx
    {
        thread_entry_fn fn = nullptr;
        void* arg = nullptr;
    };

    inline auto thread_trampoline(void* raw) noexcept -> void*
    {
        auto* ctx = static_cast<thread_ctx*>(raw);
        if (ctx)
        {
            thread_entry_fn fn = ctx->fn;
            void* arg = ctx->arg;
            ::free(ctx);
            if (fn)
            {
                fn(arg);
            }
        }
        return nullptr;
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

    inline auto map_errno(int err) noexcept -> pal_status
    {
        switch (err)
        {
            case 0: return pal_status::ok;
            case 1: return pal_status::access_denied;
            case 2: return pal_status::not_found;
            case 9: return pal_status::bad_handle;
            case 11: return pal_status::would_block;
            case 12: return pal_status::no_memory;
            case 13: return pal_status::access_denied;
            case 17: return pal_status::already_exists;
            case 22: return pal_status::invalid_arg;
            case 38: return pal_status::not_supported;
            case 39: return pal_status::not_empty;
            case 110: return pal_status::timed_out;
            default: return pal_status::io_error;
        }
    }

    inline auto last_errno() noexcept -> pal_status
    {
        int* p = ::__error();
        return p ? map_errno(*p) : pal_status::io_error;
    }

    inline auto map_prot(page_prot prot) noexcept -> int
    {
        int flags = 0;
        u32 p = static_cast<u32>(prot);
        if ((p & 1u) != 0u)
        {
            flags |= 1;
        }
        if ((p & 2u) != 0u)
        {
            flags |= 2;
        }
        if ((p & 4u) != 0u)
        {
            flags |= 4;
        }
        return flags;
    }

    inline auto fd_to_handle(int fd) noexcept -> void*
    {
        if (fd < 0)
        {
            return nullptr;
        }
        return reinterpret_cast<void*>(static_cast<uptr>(static_cast<u64>(fd) + 1ull));
    }

    inline auto handle_to_fd(void* h) noexcept -> int
    {
        if (!h)
        {
            return -1;
        }
        return static_cast<int>(reinterpret_cast<uptr>(h) - 1ull);
    }

    struct ring_queue
    {
        io_op* slots[128];
        usize head = 0u;
        usize tail = 0u;
        u32 lock = 0u;
        u32 seq = 0u;
    };

    inline void spin_lock(u32& mtx) noexcept
    {
        while (__atomic_exchange_n(&mtx, 1u, __ATOMIC_ACQUIRE) != 0u)
        {
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
        }
    }

    inline void spin_unlock(u32& mtx) noexcept
    {
        __atomic_store_n(&mtx, 0u, __ATOMIC_RELEASE);
    }

    inline uptr g_term_handler = 0ull;
}

export namespace luna::pal::posix
{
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
        usize aligned = (bytes + 4095u) & ~static_cast<usize>(4095u);
        void* p = ::mmap(nullptr, aligned, detail::map_prot(prot), 0x1002, -1, 0);
        if (p == reinterpret_cast<void*>(~static_cast<uptr>(0)) || !p)
        {
            out.status = detail::last_errno();
            return out;
        }
        out.base = p;
        out.size = aligned;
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
        if (::mprotect(addr, bytes, detail::map_prot(prot)) != 0)
        {
            return detail::last_errno();
        }
        return pal_status::ok;
    }

    [[nodiscard]] inline auto free_pages(void* addr, usize bytes = 0u) noexcept -> pal_status
    {
        if (!addr)
        {
            return pal_status::ok;
        }
        usize sz = bytes == 0u ? config::page_size : bytes;
        if (::munmap(addr, sz) != 0)
        {
            return detail::last_errno();
        }
        return pal_status::ok;
    }

    [[nodiscard]] inline auto heap_alloc(usize bytes, usize align = 16u) noexcept -> void*
    {
        usize req = bytes == 0u ? 1u : bytes;
        if (align <= 16u)
        {
            return ::malloc(req);
        }
        usize total = req + align + sizeof(void*);
        void* raw = ::malloc(total);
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
            return ::realloc(ptr, new_bytes == 0u ? 1u : new_bytes);
        }
        void* next = heap_alloc(new_bytes, align);
        if (!next)
        {
            return nullptr;
        }
        auto* d = static_cast<u8*>(next);
        auto const* s = static_cast<u8 const*>(ptr);
        for (usize i = 0u; i < new_bytes; ++i)
        {
            d[i] = s[i];
        }
        ::free(reinterpret_cast<void**>(ptr)[-1]);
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
            ::free(ptr);
        }
        else
        {
            ::free(reinterpret_cast<void**>(ptr)[-1]);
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
        detail::timespec_s ts;
        u64 ts_ptr = 0ull;
        if (timeout_ns != config::infinite_timeout)
        {
            ts.tv_sec = static_cast<i64>(timeout_ns / 1000000000ull);
            ts.tv_nsec = static_cast<i64>(timeout_ns % 1000000000ull);
            ts_ptr = reinterpret_cast<uptr>(&ts);
        }
        int rc = 0;
        if (timeout_ns != config::infinite_timeout)
        {
            rc = ::os_sync_wait_on_address_with_timeout(
                addr, expected, sizeof(unsigned int), detail::k_os_sync_none, 0u, timeout_ns);
        }
        else
        {
            rc = ::os_sync_wait_on_address(addr, expected, sizeof(unsigned int), detail::k_os_sync_none);
        }
        (void)ts_ptr;
        (void)ts;
        if (rc == 0)
        {
            return pal_status::ok;
        }
        int* errp = ::__error();
        int err = errp ? *errp : 0;
        if (err == 11)
        {
            return pal_status::ok;
        }
        if (err == 60 || err == 110)
        {
            return pal_status::timed_out;
        }
        return detail::map_errno(err);
    }

    inline void futex_wake_one(unsigned int* addr) noexcept
    {
        if (!addr)
        {
            return;
        }
        (void)::os_sync_wake_by_address_any(addr, sizeof(unsigned int), detail::k_os_sync_none);
    }

    inline void futex_wake_all(unsigned int* addr) noexcept
    {
        if (!addr)
        {
            return;
        }
        (void)::os_sync_wake_by_address_all(addr, sizeof(unsigned int), detail::k_os_sync_none);
    }

    inline void cpu_pause() noexcept
    {
        __atomic_thread_fence(__ATOMIC_RELAXED);
    }

    [[nodiscard]] inline auto thread_id() noexcept -> u64
    {
        unsigned long long tid = 0;
        if (::pthread_threadid_np(0, &tid) != 0) return 0;
        return tid;
    }

    inline void thread_yield() noexcept
    {
        (void)::sched_yield();
    }

    inline void sleep_ns(unsigned long long ns) noexcept
    {
        detail::timespec_s req;
        req.tv_sec = static_cast<i64>(ns / 1000000000ull);
        req.tv_nsec = static_cast<i64>(ns % 1000000000ull);
        (void)::nanosleep(&req, nullptr);
    }

    [[nodiscard]] inline auto thread_spawn(
        thread_entry_fn fn,
        void* arg,
        usize /*stack_bytes*/ = 0u
    ) noexcept -> thread_handle
    {
        thread_handle out;
        if (!fn)
        {
            return out;
        }
        auto* ctx = static_cast<detail::thread_ctx*>(::malloc(sizeof(detail::thread_ctx)));
        if (!ctx)
        {
            return out;
        }
        ctx->fn = fn;
        ctx->arg = arg;
        u64 tid = 0ull;
        if (::pthread_create(&tid, nullptr, detail::thread_trampoline, ctx) != 0)
        {
            ::free(ctx);
            return out;
        }
        out.handle = reinterpret_cast<void*>(static_cast<uptr>(tid));
        out.id = tid;
        return out;
    }

    [[nodiscard]] inline auto thread_join(thread_handle& th) noexcept -> pal_status
    {
        if (!th.handle)
        {
            return pal_status::bad_handle;
        }
        u64 tid = reinterpret_cast<uptr>(th.handle);
        int rc = ::pthread_join(tid, nullptr);
        th.handle = nullptr;
        th.id = 0ull;
        return rc == 0 ? pal_status::ok : detail::map_errno(rc);
    }

    [[nodiscard]] inline auto thread_detach(thread_handle& th) noexcept -> pal_status
    {
        if (!th.handle)
        {
            return pal_status::bad_handle;
        }
        u64 tid = reinterpret_cast<uptr>(th.handle);
        int rc = ::pthread_detach(tid);
        th.handle = nullptr;
        th.id = 0ull;
        return rc == 0 ? pal_status::ok : detail::map_errno(rc);
    }

    [[nodiscard]] inline auto hardware_concurrency() noexcept -> u32
    {
        long n = ::sysconf(58);
        return n > 0l ? static_cast<u32>(n) : 1u;
    }

    [[nodiscard]] inline auto tls_alloc(tls_slot& out) noexcept -> pal_status
    {
        u32 key = 0u;
        int rc = ::pthread_key_create(&key, nullptr);
        if (rc != 0)
        {
            return detail::map_errno(rc);
        }
        out.index = key;
        return pal_status::ok;
    }

    [[nodiscard]] inline auto tls_free(tls_slot slot) noexcept -> pal_status
    {
        if (!slot.valid())
        {
            return pal_status::invalid_arg;
        }
        int rc = ::pthread_key_delete(slot.index);
        return rc == 0 ? pal_status::ok : detail::map_errno(rc);
    }

    [[nodiscard]] inline auto tls_get(tls_slot slot) noexcept -> void*
    {
        if (!slot.valid())
        {
            return nullptr;
        }
        return ::pthread_getspecific(slot.index);
    }

    [[nodiscard]] inline auto tls_set(tls_slot slot, void* value) noexcept -> pal_status
    {
        if (!slot.valid())
        {
            return pal_status::invalid_arg;
        }
        int rc = ::pthread_setspecific(slot.index, value);
        return rc == 0 ? pal_status::ok : detail::map_errno(rc);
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
            auto* mem = static_cast<detail::ring_queue*>(::malloc(sizeof(detail::ring_queue)));
            if (!mem)
            {
                return pal_status::no_memory;
            }
            mem->head = 0u;
            mem->tail = 0u;
            mem->lock = 0u;
            mem->seq = 0u;
            for (usize i = 0u; i < 128u; ++i)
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
                ::free(ring_);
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
            usize next = (r->tail + 1u) & 127u;
            if (next == r->head)
            {
                detail::spin_unlock(r->lock);
                return pal_status::would_block;
            }
            r->slots[r->tail] = op;
            r->tail = next;
            __atomic_add_fetch(&r->seq, 1u, __ATOMIC_RELEASE);
            detail::spin_unlock(r->lock);
            futex_wake_one(&r->seq);
            return pal_status::ok;
        }

        [[nodiscard]] pal_status poll_one(
            io_op*& out_op,
            u64 timeout_ns = 0ull
        ) noexcept
        {
            out_op = nullptr;
            if (!ring_)
            {
                return pal_status::bad_handle;
            }
            auto* r = static_cast<detail::ring_queue*>(ring_);
            for (;;)
            {
                detail::spin_lock(r->lock);
                if (r->head != r->tail)
                {
                    out_op = r->slots[r->head];
                    r->head = (r->head + 1u) & 127u;
                    detail::spin_unlock(r->lock);
                    if (out_op && out_op->callback)
                    {
                        out_op->callback(out_op->context, out_op->status, out_op->bytes);
                    }
                    return pal_status::ok;
                }
                u32 seen = __atomic_load_n(&r->seq, __ATOMIC_ACQUIRE);
                detail::spin_unlock(r->lock);
                if (timeout_ns == 0ull)
                {
                    return pal_status::timed_out;
                }
                pal_status wst = futex_wait(&r->seq, seen, timeout_ns);
                if (wst == pal_status::timed_out)
                {
                    return pal_status::timed_out;
                }
            }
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
        detail::timespec_s ts;
        if (::clock_gettime(6, &ts) != 0)
        {
            return 0;
        }
        return ts.tv_sec * 1000000000ll + ts.tv_nsec;
    }

    [[nodiscard]] inline auto system_now_ns() noexcept -> i64
    {
        detail::timespec_s ts;
        if (::clock_gettime(0, &ts) != 0)
        {
            return 0;
        }
        return ts.tv_sec * 1000000000ll + ts.tv_nsec;
    }

    [[nodiscard]] inline auto high_res_now_ns() noexcept -> i64
    {
        detail::timespec_s ts;
        if (::clock_gettime(8, &ts) == 0)
        {
            return ts.tv_sec * 1000000000ll + ts.tv_nsec;
        }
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
        u64 off = 0ull;
        while (off < len)
        {
            u64 rem = len - off;
            u64 chunk = rem > 256ull ? 256ull : rem;
            if (::getentropy(out + off, chunk) != 0)
            {
                return detail::last_errno();
            }
            off += chunk;
        }
        return pal_status::ok;
    }

    [[nodiscard]] inline auto local_utc_offset_sec() noexcept -> i32
    {
        long now = ::time(nullptr);
        u8 tm_buf[64];
        for (u32 i = 0u; i < 64u; ++i)
        {
            tm_buf[i] = 0u;
        }
        if (!::localtime_r(&now, tm_buf))
        {
            return 0;
        }
        return static_cast<i32>(*reinterpret_cast<long const*>(tm_buf + 40));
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
        long n = ::write(1, data, len);
        return n > 0l ? static_cast<u64>(n) : 0ull;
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
        long n = ::write(2, data, len);
        return n > 0l ? static_cast<u64>(n) : 0ull;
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
        long n = ::read(0, dst, cap);
        return n > 0l ? static_cast<u64>(n) : 0ull;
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
        int oflags = 0;
        if (flags.read && flags.write)
        {
            oflags = 2;
        }
        else if (flags.write)
        {
            oflags = 1;
        }
        if (flags.create)
        {
            oflags |= 0x200;
        }
        if (flags.create_new)
        {
            oflags |= 0xa00;
        }
        if (flags.truncate)
        {
            oflags |= 0x400;
        }
        if (flags.append)
        {
            oflags |= 0x8;
        }
        if (flags.directory)
        {
            oflags |= 0x100000;
        }
        int fd = ::open(path, oflags, 0644u);
        if (fd < 0)
        {
            return detail::last_errno();
        }
        out.handle = detail::fd_to_handle(fd);
        return pal_status::ok;
    }

    [[nodiscard]] inline auto read_file(
        file_handle fh,
        void* dst,
        u64 len,
        u64& bytes_read
    ) noexcept -> pal_status
    {
        bytes_read = 0ull;
        int fd = detail::handle_to_fd(fh.handle);
        if (fd < 0)
        {
            return pal_status::bad_handle;
        }
        long n = ::read(fd, dst, len);
        if (n < 0l)
        {
            return detail::last_errno();
        }
        bytes_read = static_cast<u64>(n);
        return pal_status::ok;
    }

    [[nodiscard]] inline auto write_file(
        file_handle fh,
        void const* src,
        u64 len,
        u64& bytes_written
    ) noexcept -> pal_status
    {
        bytes_written = 0ull;
        int fd = detail::handle_to_fd(fh.handle);
        if (fd < 0)
        {
            return pal_status::bad_handle;
        }
        long n = ::write(fd, src, len);
        if (n < 0l)
        {
            return detail::last_errno();
        }
        bytes_written = static_cast<u64>(n);
        return pal_status::ok;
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
        int fd = detail::handle_to_fd(fh.handle);
        if (fd < 0)
        {
            return pal_status::bad_handle;
        }
        long n = ::pread(fd, dst, len, static_cast<i64>(offset));
        if (n < 0l)
        {
            return detail::last_errno();
        }
        bytes_read = static_cast<u64>(n);
        return pal_status::ok;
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
        int fd = detail::handle_to_fd(fh.handle);
        if (fd < 0)
        {
            return pal_status::bad_handle;
        }
        long n = ::pwrite(fd, src, len, static_cast<i64>(offset));
        if (n < 0l)
        {
            return detail::last_errno();
        }
        bytes_written = static_cast<u64>(n);
        return pal_status::ok;
    }

    [[nodiscard]] inline auto seek_file(
        file_handle fh,
        i64 offset,
        seek_origin origin,
        u64& new_pos
    ) noexcept -> pal_status
    {
        new_pos = 0ull;
        int fd = detail::handle_to_fd(fh.handle);
        if (fd < 0)
        {
            return pal_status::bad_handle;
        }
        int whence = static_cast<int>(origin);
        i64 pos = ::lseek(fd, offset, whence);
        if (pos < 0)
        {
            return detail::last_errno();
        }
        new_pos = static_cast<u64>(pos);
        return pal_status::ok;
    }

    [[nodiscard]] inline auto flush_file(file_handle fh) noexcept -> pal_status
    {
        int fd = detail::handle_to_fd(fh.handle);
        if (fd < 0)
        {
            return pal_status::bad_handle;
        }
        return ::fsync(fd) == 0 ? pal_status::ok : detail::last_errno();
    }

    [[nodiscard]] inline auto close_file(file_handle& fh) noexcept -> pal_status
    {
        int fd = detail::handle_to_fd(fh.handle);
        if (fd < 0)
        {
            return pal_status::ok;
        }
        int rc = ::close(fd);
        fh.handle = nullptr;
        return rc == 0 ? pal_status::ok : detail::last_errno();
    }

    [[nodiscard]] inline auto file_size(
        file_handle fh,
        u64& out_size
    ) noexcept -> pal_status
    {
        out_size = 0ull;
        int fd = detail::handle_to_fd(fh.handle);
        if (fd < 0)
        {
            return pal_status::bad_handle;
        }
        u8 st_buf[144];
        for (u32 i = 0u; i < 144u; ++i)
        {
            st_buf[i] = 0u;
        }
        if (::fstat(fd, st_buf) != 0)
        {
            return detail::last_errno();
        }
        i64 sz = *reinterpret_cast<i64 const*>(st_buf + 48);
        out_size = sz >= 0 ? static_cast<u64>(sz) : 0ull;
        return pal_status::ok;
    }

    [[nodiscard]] inline auto stat_path(
        char const* path,
        file_stat& out
    ) noexcept -> pal_status
    {
        out = file_stat();
        if (!path || path[0] == 0)
        {
            return pal_status::invalid_arg;
        }
        u8 st_buf[144];
        for (u32 i = 0u; i < 144u; ++i)
        {
            st_buf[i] = 0u;
        }
        if (::stat(path, st_buf) != 0)
        {
            return detail::last_errno();
        }
        u32 mode = *reinterpret_cast<u32 const*>(st_buf + 24);
        i64 sz = *reinterpret_cast<i64 const*>(st_buf + 48);
        i64 asec = *reinterpret_cast<i64 const*>(st_buf + 72);
        i64 ansec = *reinterpret_cast<i64 const*>(st_buf + 80);
        i64 msec = *reinterpret_cast<i64 const*>(st_buf + 88);
        i64 mnsec = *reinterpret_cast<i64 const*>(st_buf + 96);
        i64 csec = *reinterpret_cast<i64 const*>(st_buf + 104);
        i64 cnsec = *reinterpret_cast<i64 const*>(st_buf + 112);
        out.exists = true;
        out.mode = mode;
        out.size = sz >= 0 ? static_cast<u64>(sz) : 0ull;
        out.atime_ns = asec * 1000000000ll + ansec;
        out.mtime_ns = msec * 1000000000ll + mnsec;
        out.ctime_ns = csec * 1000000000ll + cnsec;
        u32 fmt = mode & 0170000u;
        if (fmt == 0040000u)
        {
            out.kind = file_kind::directory;
        }
        else if (fmt == 0100000u)
        {
            out.kind = file_kind::regular;
        }
        else if (fmt == 0120000u)
        {
            out.kind = file_kind::symlink;
        }
        else
        {
            out.kind = file_kind::other;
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
        return ::mkdir(path, 0755u) == 0 ? pal_status::ok : detail::last_errno();
    }

    [[nodiscard]] inline auto remove_path(char const* path) noexcept -> pal_status
    {
        if (!path || path[0] == 0)
        {
            return pal_status::invalid_arg;
        }
        if (::unlink(path) == 0)
        {
            return pal_status::ok;
        }
        if (::rmdir(path) == 0)
        {
            return pal_status::ok;
        }
        return detail::last_errno();
    }

    [[nodiscard]] inline auto rename_path(
        char const* old_path,
        char const* new_path
    ) noexcept -> pal_status
    {
        if (!old_path || !new_path)
        {
            return pal_status::invalid_arg;
        }
        return ::rename(old_path, new_path) == 0 ? pal_status::ok : detail::last_errno();
    }

    [[nodiscard]] inline auto list_dir(
        char const* path,
        dir_visitor_fn visitor,
        void* ctx
    ) noexcept -> pal_status
    {
        if (!path || !visitor)
        {
            return pal_status::invalid_arg;
        }
        void* dir = ::opendir(path);
        if (!dir)
        {
            return detail::last_errno();
        }
        for (;;)
        {
            void* raw = ::readdir(dir);
            if (!raw)
            {
                break;
            }
            auto const* p = static_cast<u8 const*>(raw);
            u8 d_type = p[18];
            auto const* name = reinterpret_cast<char const*>(p + 19);
            usize nlen = detail::cstr_len(name);
            bool is_dot = nlen == 1u && name[0] == '.';
            bool is_ddot = nlen == 2u && name[0] == '.' && name[1] == '.';
            if (is_dot || is_ddot || nlen >= 260u)
            {
                continue;
            }
            dir_entry ent;
            ent.name_len = static_cast<u32>(nlen);
            for (usize i = 0u; i <= nlen; ++i)
            {
                ent.name[i] = name[i];
            }
            if (d_type == 4u)
            {
                ent.kind = file_kind::directory;
            }
            else if (d_type == 8u)
            {
                ent.kind = file_kind::regular;
            }
            else if (d_type == 10u)
            {
                ent.kind = file_kind::symlink;
            }
            if (!visitor(ent, ctx))
            {
                break;
            }
        }
        (void)::closedir(dir);
        return pal_status::ok;
    }

    [[nodiscard]] inline auto current_path(
        char* dst,
        u64 cap,
        u64& out_len
    ) noexcept -> pal_status
    {
        out_len = 0ull;
        if (!dst || cap == 0ull)
        {
            return pal_status::buffer_too_small;
        }
        if (!::getcwd(dst, cap))
        {
            return detail::last_errno();
        }
        out_len = detail::cstr_len(dst);
        return pal_status::ok;
    }

    [[nodiscard]] inline auto temp_path(
        char* dst,
        u64 cap,
        u64& out_len
    ) noexcept -> pal_status
    {
        char const* tmp = ::getenv("TMPDIR");
        if (!tmp || tmp[0] == 0)
        {
            tmp = "/tmp";
        }
        u64 len = detail::cstr_len(tmp);
        out_len = len;
        if (!dst || cap <= len)
        {
            return pal_status::buffer_too_small;
        }
        (void)copy_bytes(dst, tmp, len + 1ull);
        return pal_status::ok;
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
        char const* val = ::getenv(name);
        if (!val)
        {
            return pal_status::not_found;
        }
        u64 len = detail::cstr_len(val);
        out_len = len;
        if (!dst || cap <= len)
        {
            return pal_status::buffer_too_small;
        }
        (void)copy_bytes(dst, val, len + 1ull);
        return pal_status::ok;
    }

    [[nodiscard]] inline auto process_id() noexcept -> u32
    {
        return static_cast<u32>(::getpid());
    }

    inline void process_exit(i32 code) noexcept
    {
        ::_exit(code);
        for (;;)
        {
            cpu_pause();
        }
    }

    inline void process_abort() noexcept
    {
        ::abort();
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
            &detail::g_term_handler,
            reinterpret_cast<uptr>(fn),
            __ATOMIC_ACQ_REL
        );
        return reinterpret_cast<terminate_fn>(prev);
    }

    [[nodiscard]] inline auto get_terminate_handler() noexcept -> terminate_fn
    {
        uptr cur = __atomic_load_n(&detail::g_term_handler, __ATOMIC_ACQUIRE);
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
        void** frames,
        u32 max_frames,
        u32 skip = 0u
    ) noexcept -> u32
    {
        if (!frames || max_frames == 0u)
        {
            return 0u;
        }
        void* tmp[64];
        u32 cap = max_frames + skip + 1u;
        if (cap > 64u)
        {
            cap = 64u;
        }
        int total = ::backtrace(tmp, static_cast<int>(cap));
        if (total <= 0)
        {
            return 0u;
        }
        u32 u_total = static_cast<u32>(total);
        u32 start = skip + 1u;
        if (start >= u_total)
        {
            return 0u;
        }
        u32 out_n = u_total - start;
        if (out_n > max_frames)
        {
            out_n = max_frames;
        }
        for (u32 i = 0u; i < out_n; ++i)
        {
            frames[i] = tmp[start + i];
        }
        return out_n;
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

        [[nodiscard]] pal_status load(char const* path) noexcept
        {
            unload();
            if (!path || path[0] == 0)
            {
                return pal_status::invalid_arg;
            }
            handle_ = ::dlopen(path, 2);
            return handle_ ? pal_status::ok : pal_status::not_found;
        }

        [[nodiscard]] void* symbol(char const* name) const noexcept
        {
            if (!handle_ || !name || name[0] == 0)
            {
                return nullptr;
            }
            return ::dlsym(handle_, name);
        }

        template <typename fn_t>
        [[nodiscard]] fn_t symbol_as(char const* name) const noexcept
        {
            return reinterpret_cast<fn_t>(symbol(name));
        }

        void unload() noexcept
        {
            if (handle_)
            {
                (void)::dlclose(handle_);
                handle_ = nullptr;
            }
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
}
