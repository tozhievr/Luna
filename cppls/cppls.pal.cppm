module;

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#elif defined(__linux__)
#include <sys/mman.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <sys/prctl.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#endif

// RFC-0001 §5.3: Platform Abstraction Layer. All OS-specific code lives here.
// Windows 11 is implemented. NextOS v5 APIs are still "to be clarified"
// (RFC §22 Q2): every NextOS entry point returns Errc::Unsupported so callers
// degrade (polling instead of events, no kill-on-close) per RFC §21.
export module cppls.pal;

import std;

export namespace cppls::pal
{

    enum class Errc
    {
        Ok,
        Unsupported,
        NotFound,
        Io,
        Timeout,
        Limit
    };

    struct Error
    {
        Errc        code = Errc::Ok;
        std::string message;

        explicit operator bool() const noexcept
        {
            return code != Errc::Ok;
        }
    };

    template <class T>
    struct Result
    {
        std::optional<T> value;
        Error            error;

        explicit operator bool() const noexcept
        {
            return value.has_value();
        }

        T& operator*() noexcept
        {
            return *value;
        }

        T const& operator*() const noexcept
        {
            return *value;
        }

        T* operator->() noexcept
        {
            return &*value;
        }

        T const* operator->() const noexcept
        {
            return &*value;
        }
    };

    [[nodiscard]] constexpr bool is_windows() noexcept
    {
#ifdef _WIN32
        return true;
#else
        return false;
#endif
    }

    // ── Paths and URIs (§5.3: drive letter in URI, case-insensitivity)
    // ────────

    namespace detail
    {
        [[nodiscard]] inline int hexv(char c) noexcept
        {
            if (c >= '0' && c <= '9')
            {
                return c - '0';
            }
            if (c >= 'a' && c <= 'f')
            {
                return c - 'a' + 10;
            }
            if (c >= 'A' && c <= 'F')
            {
                return c - 'A' + 10;
            }
            return -1;
        }
    }  // namespace detail

    [[nodiscard]] inline std::string percent_decode(std::string_view s)
    {
        std::string out;
        for (std::size_t i = 0; i < s.size(); ++i)
        {
            if (s[i] == '%' && i + 2 < s.size())
            {
                int h = detail::hexv(s[i + 1]), l = detail::hexv(s[i + 2]);
                if (h >= 0 && l >= 0)
                {
                    out += static_cast<char>(h * 16 + l);
                    i += 2;
                    continue;
                }
            }
            out += s[i];
        }
        return out;
    }

    [[nodiscard]] inline std::string percent_encode_path(std::string_view s)
    {
        static constexpr char hex[] = "0123456789ABCDEF";
        std::string           out;
        for (unsigned char c : s)
        {
            bool keep = std::isalnum(c) || c == '-' || c == '.' || c == '_'
                        || c == '~' || c == '/';
            if (keep)
            {
                out += static_cast<char>(c);
            }
            else
            {
                out += '%';
                out += hex[c >> 4];
                out += hex[c & 15];
            }
        }
        return out;
    }

    // file:///c%3A/dir/a.cpp  ->  C:\dir\a.cpp   (Windows);  /dir/a.cpp
    // (others)
    [[nodiscard]] inline std::optional<std::string> uri_to_path(
        std::string_view uri
    )
    {
        constexpr std::string_view scheme = "file://";
        if (!uri.starts_with(scheme))
        {
            return std::nullopt;
        }
        uri.remove_prefix(scheme.size());
        if (uri.starts_with("localhost/"))
        {
            uri.remove_prefix(9);
        }
        else if (!uri.starts_with("/"))
        {
            // UNC authority: file://server/share/x  ->  \\server\share\x
            auto slash = uri.find('/');
            if (slash == std::string_view::npos)
            {
                return std::nullopt;
            }
            std::string p = "\\\\" + percent_decode(uri);
            std::replace(p.begin(), p.end(), '/', '\\');
            return p;
        }
        std::string p = percent_decode(uri);
        if (p.size() >= 3 && p[0] == '/'
            && std::isalpha(static_cast<unsigned char>(p[1])) && p[2] == ':')
        {
            p.erase(0, 1);
            p[0] = static_cast<char>(
                std::toupper(static_cast<unsigned char>(p[0]))
            );
            std::replace(p.begin(), p.end(), '/', '\\');
        }
        return p;
    }

    // C:\dir\a.cpp -> file:///c%3A/dir/a.cpp (the form VS Code / Cursor send).
    [[nodiscard]] inline std::string path_to_uri(std::string_view path)
    {
        std::string p(path);
        std::replace(p.begin(), p.end(), '\\', '/');
        if (p.size() >= 2 && std::isalpha(static_cast<unsigned char>(p[0]))
            && p[1] == ':')
        {
            std::string enc;
            enc += static_cast<char>(
                std::tolower(static_cast<unsigned char>(p[0]))
            );
            enc += "%3A";
            enc += percent_encode_path(std::string_view(p).substr(2));
            return "file:///" + enc;
        }
        if (p.starts_with("//"))
        {
            return "file:" + percent_encode_path(p);
        }
        if (!p.starts_with("/"))
        {
            p = "/" + p;
        }
        return "file://" + percent_encode_path(p);
    }

    // Windows paths are case-insensitive: canonical key for maps.
    [[nodiscard]] inline std::string path_key(std::string_view path)
    {
        std::string k(path);
        if (is_windows() || (path.size() >= 3 && path[1] == ':'
                             && (path[2] == '/' || path[2] == '\\')))
        {
            for (auto& c : k)
            {
                if (c == '/')
                {
                    c = '\\';
                }
                c = static_cast<char>(
                    std::tolower(static_cast<unsigned char>(c))
                );
            }
        }
        return k;
    }

    namespace detail
    {
        [[nodiscard]] inline std::filesystem::path fs_path(
            std::string_view utf8
        )
        {
            return std::filesystem::path(
                std::u8string(
                    reinterpret_cast<char8_t const*>(utf8.data()),
                    utf8.size()
                )
            );
        }

        [[nodiscard]] inline std::string fs_utf8(std::filesystem::path const& p)
        {
            auto u = p.u8string();
            return std::string(
                reinterpret_cast<char const*>(u.data()),
                u.size()
            );
        }
    }  // namespace detail

    // ── Content-addressed file storage (§5.1, §8.2, §10) ─────────────────────

    class MappedFile
    {
      public:

        MappedFile() = default;

        MappedFile(MappedFile&& o) noexcept
        {
            swap(o);
        }

        MappedFile& operator=(MappedFile&& o) noexcept
        {
            if (this != &o)
            {
                close();
                swap(o);
            }
            return *this;
        }

        MappedFile(MappedFile const&)            = delete;
        MappedFile& operator=(MappedFile const&) = delete;

        ~MappedFile()
        {
            close();
        }

        // Opened with FILE_SHARE_DELETE so an atomic replace is never blocked
        // by a live mapping.
        [[nodiscard]] static Result<MappedFile> open_read(
            std::string const& path
        )
        {
            Result<MappedFile> r;
#ifdef _WIN32
            int wl =
                MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
            std::wstring w(static_cast<std::size_t>(wl), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, w.data(), wl);
            HANDLE f = CreateFileW(
                w.c_str(),
                GENERIC_READ,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL,
                nullptr
            );
            if (f == INVALID_HANDLE_VALUE)
            {
                r.error = {
                    GetLastError() == ERROR_FILE_NOT_FOUND ? Errc::NotFound
                                                           : Errc::Io,
                    "open failed: " + path
                };
                return r;
            }
            LARGE_INTEGER sz{};
            if (!GetFileSizeEx(f, &sz))
            {
                CloseHandle(f);
                r.error = {Errc::Io, "size failed"};
                return r;
            }
            MappedFile m;
            m.size_ = static_cast<std::size_t>(sz.QuadPart);
            if (m.size_ == 0)
            {
                CloseHandle(f);
                r.value = std::move(m);
                return r;
            }
            HANDLE map =
                CreateFileMappingW(f, nullptr, PAGE_READONLY, 0, 0, nullptr);
            CloseHandle(f);
            if (!map)
            {
                r.error = {Errc::Io, "CreateFileMapping failed"};
                return r;
            }
            void* view = MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0);
            CloseHandle(map);
            if (!view)
            {
                r.error = {Errc::Io, "MapViewOfFile failed"};
                return r;
            }
            m.data_ = static_cast<std::byte const*>(view);
            r.value = std::move(m);
#elif defined(__linux__)
            int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
            if (fd < 0)
            {
                r.error = {errno == ENOENT ? Errc::NotFound : Errc::Io, "open failed"};
                return r;
            }
            struct stat st{};
            if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode))
            {
                ::close(fd);
                r.error = {Errc::Io, "expected a regular file"};
                return r;
            }
            MappedFile m;
            m.size_ = st.st_size;
            auto view = m.size_ ? ::mmap(nullptr, m.size_, PROT_READ, MAP_PRIVATE, fd, 0) : nullptr;
            ::close(fd);
            if (view == MAP_FAILED)
            {
                r.error = {Errc::Io, "mmap failed"};
                return r;
            }
            m.data_ = static_cast<std::byte const*>(view);
            r.value = std::move(m);
#else
            (void)path;
            r.error = {
                Errc::Unsupported,
                "NextOS v5 mmap: to be clarified (RFC 22 Q2)"
            };
#endif
            return r;
        }

        [[nodiscard]] std::span<std::byte const> bytes() const noexcept
        {
            return {data_, size_};
        }

        [[nodiscard]] std::string_view text() const noexcept
        {
            return {reinterpret_cast<char const*>(data_), size_};
        }

        [[nodiscard]] std::size_t size() const noexcept
        {
            return size_;
        }

        void close() noexcept
        {
#ifdef _WIN32
            if (data_)
            {
                UnmapViewOfFile(data_);
            }
#elif defined(__linux__)
            if (data_) ::munmap(const_cast<std::byte*>(data_), size_);
#endif
            data_ = nullptr;
            size_ = 0;
        }

      private:

        void swap(MappedFile& o) noexcept
        {
            std::swap(data_, o.data_);
            std::swap(size_, o.size_);
        }

        std::byte const* data_ = nullptr;
        std::size_t      size_ = 0;
    };

    // Write to a temp file in the same directory, then atomically replace.
    [[nodiscard]] inline Error publish_atomic(
        std::string const&         path,
        std::span<std::byte const> bytes
    )
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        fs::path        target = detail::fs_path(path);
        fs::create_directories(target.parent_path(), ec);
        static std::atomic<std::uint64_t> counter{0};
        fs::path                          tmp = target;
        tmp += std::format(
            ".tmp{}-{}",
            counter.fetch_add(1),
            std::chrono::steady_clock::now().time_since_epoch().count()
        );
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            if (!f)
            {
                return {Errc::Io, "cannot create temp file"};
            }
            f.write(
                reinterpret_cast<char const*>(bytes.data()),
                static_cast<std::streamsize>(bytes.size())
            );
            f.flush();
            if (!f)
            {
                fs::remove(tmp, ec);
                return {Errc::Io, "write failed"};
            }
        }
#ifdef _WIN32
        if (!MoveFileExW(
                tmp.c_str(),
                target.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH
            ))
        {
            fs::remove(tmp, ec);
            return {
                Errc::Io,
                std::format("MoveFileEx failed: {}", GetLastError())
            };
        }
#else
        fs::rename(tmp, target, ec);
        if (ec)
        {
            fs::remove(tmp, ec);
            return {Errc::Io, "rename failed"};
        }
#endif
        return {};
    }

    // Child workers speak a binary protocol on stdin/stdout: disable CRLF
    // translation.
    inline void set_stdio_binary() noexcept
    {
#ifdef _WIN32
        _setmode(_fileno(stdin), _O_BINARY);
        _setmode(_fileno(stdout), _O_BINARY);
#endif
    }

    // ── System info ──────────────────────────────────────────────────────────

    [[nodiscard]] inline std::uint32_t cpu_count() noexcept
    {
        auto n = std::thread::hardware_concurrency();
        return n ? n : 2;
    }

    [[nodiscard]] inline std::string cache_dir()
    {
#ifdef _WIN32
        char  buf[MAX_PATH * 2];
        DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", buf, sizeof buf);
        if (n > 0 && n < sizeof buf)
        {
            return std::string(buf, n);
        }
        return ".";
#else
        return ".cache";
#endif
    }

    // Background indexing runs at low priority (§5.1) and EcoQoS (§5.3).
    inline Error set_background_priority() noexcept
    {
#ifdef _WIN32
        HANDLE h = GetCurrentProcess();
        if (!SetPriorityClass(h, BELOW_NORMAL_PRIORITY_CLASS))
        {
            return {Errc::Io, "SetPriorityClass failed"};
        }
        PROCESS_POWER_THROTTLING_STATE st{};
        st.Version     = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        st.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
        st.StateMask   = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
        SetProcessInformation(
            h,
            ProcessPowerThrottling,
            &st,
            sizeof st
        );  // best effort
        return {};
#else
        return {Errc::Unsupported, "NextOS v5 scheduler: to be clarified"};
#endif
    }

    // ── Child processes (§5.1, §14): pipes + Job Object limits ───────────────

    struct JobLimits
    {
        std::uint64_t memory_bytes  = 0;  // 0 = unlimited
        bool          kill_on_close = true;
    };

    class Process
    {
      public:

        Process() = default;

        Process(Process&& o) noexcept
        {
            swap(o);
        }

        Process& operator=(Process&& o) noexcept
        {
            if (this != &o)
            {
                terminate();
                swap(o);
            }
            return *this;
        }

        Process(Process const&)            = delete;
        Process& operator=(Process const&) = delete;

        ~Process()
        {
            terminate();
        }

        // `argv0` is the executable path; stdin/stdout are bound to anonymous
        // pipes.
        [[nodiscard]] static Result<Process> spawn(
            std::string const&              exe,
            std::vector<std::string> const& args,
            JobLimits                       limits = {}
        )
        {
            Result<Process> r;
#ifdef _WIN32
            SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
            HANDLE              in_r = nullptr, in_w = nullptr, out_r = nullptr,
                                out_w = nullptr;
            if (!CreatePipe(&in_r, &in_w, &sa, 1 << 16)
                || !CreatePipe(&out_r, &out_w, &sa, 1 << 16))
            {
                r.error = {Errc::Io, "CreatePipe failed"};
                return r;
            }
            SetHandleInformation(in_w, HANDLE_FLAG_INHERIT, 0);
            SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);

            std::string cmd = "\"" + exe + "\"";
            for (auto const& a : args)
            {
                cmd += " \"" + a + "\"";
            }
            STARTUPINFOA si{};
            si.cb         = sizeof si;
            si.dwFlags    = STARTF_USESTDHANDLES;
            si.hStdInput  = in_r;
            si.hStdOutput = out_w;
            si.hStdError  = GetStdHandle(STD_ERROR_HANDLE);
            PROCESS_INFORMATION pi{};
            BOOL                ok = CreateProcessA(
                nullptr,
                cmd.data(),
                nullptr,
                nullptr,
                TRUE,
                CREATE_SUSPENDED | CREATE_NO_WINDOW | CREATE_BREAKAWAY_FROM_JOB,
                nullptr,
                nullptr,
                &si,
                &pi
            );
            if (!ok)  // parent may be in a job that forbids breakaway
            {
                ok = CreateProcessA(
                    nullptr,
                    cmd.data(),
                    nullptr,
                    nullptr,
                    TRUE,
                    CREATE_SUSPENDED | CREATE_NO_WINDOW,
                    nullptr,
                    nullptr,
                    &si,
                    &pi
                );
            }
            CloseHandle(in_r);
            CloseHandle(out_w);
            if (!ok)
            {
                CloseHandle(in_w);
                CloseHandle(out_r);
                r.error = {
                    Errc::NotFound,
                    std::format(
                        "CreateProcess failed ({}): {}",
                        GetLastError(),
                        exe
                    )
                };
                return r;
            }
            Process p;
            p.proc_ = pi.hProcess;
            p.in_   = in_w;
            p.out_  = out_r;
            p.job_  = CreateJobObjectW(nullptr, nullptr);
            if (p.job_)
            {
                JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
                if (limits.kill_on_close)
                {
                    li.BasicLimitInformation.LimitFlags |=
                        JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                }
                if (limits.memory_bytes)
                {
                    li.BasicLimitInformation.LimitFlags |=
                        JOB_OBJECT_LIMIT_PROCESS_MEMORY;
                    li.ProcessMemoryLimit =
                        static_cast<SIZE_T>(limits.memory_bytes);
                }
                SetInformationJobObject(
                    p.job_,
                    JobObjectExtendedLimitInformation,
                    &li,
                    sizeof li
                );
                AssignProcessToJobObject(p.job_, pi.hProcess);
            }
            ResumeThread(pi.hThread);
            CloseHandle(pi.hThread);
            r.value = std::move(p);
#elif defined(__linux__)
            std::vector<char*> argv{const_cast<char*>(exe.c_str())};
            for (auto const& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
            argv.push_back(nullptr);
            int input[2], output[2];
            if (::pipe2(input, O_CLOEXEC))
            {
                r.error = {Errc::Io, "input pipe failed"};
                return r;
            }
            if (::pipe2(output, O_CLOEXEC))
            {
                ::close(input[0]);
                ::close(input[1]);
                r.error = {Errc::Io, "output pipe failed"};
                return r;
            }
            auto parent = ::getpid();
            pid_t pid = ::fork();
            if (!pid)
            {
                if (limits.kill_on_close &&
                    (::prctl(PR_SET_PDEATHSIG, SIGKILL) || ::getppid() != parent))
                    ::_exit(126);
                if (::dup2(input[0], STDIN_FILENO) < 0 ||
                    ::dup2(output[1], STDOUT_FILENO) < 0) ::_exit(126);
                if (limits.memory_bytes)
                {
                    struct rlimit limit{limits.memory_bytes, limits.memory_bytes};
                    if (::setrlimit(RLIMIT_AS, &limit)) ::_exit(126);
                }
                ::execv(exe.c_str(), argv.data());
                ::_exit(127);
            }
            ::close(input[0]);
            ::close(output[1]);
            if (pid < 0)
            {
                ::close(input[1]);
                ::close(output[0]);
                r.error = {Errc::Io, "fork failed"};
                return r;
            }
            Process child;
            child.pid_ = pid;
            child.in_ = input[1];
            child.out_ = output[0];
            r.value = std::move(child);
#else
            (void)exe;
            (void)args;
            (void)limits;
            r.error = {
                Errc::Unsupported,
                "NextOS v5 capability model: to be clarified"
            };
#endif
            return r;
        }

        // Blocking write of the whole buffer.
        [[nodiscard]] bool write(std::span<std::byte const> b)
        {
#ifdef _WIN32
            std::size_t done = 0;
            while (done < b.size())
            {
                DWORD w = 0;
                if (!WriteFile(
                        in_,
                        b.data() + done,
                        static_cast<DWORD>(
                            std::min<std::size_t>(b.size() - done, 1u << 20)
                        ),
                        &w,
                        nullptr
                    ))
                {
                    return false;
                }
                done += w;
            }
            return true;
#elif defined(__linux__)
            // Do not terminate the front process if a worker dies mid-write.
            sigset_t mask, previous;
            ::sigemptyset(&mask);
            ::sigaddset(&mask, SIGPIPE);
            if (::pthread_sigmask(SIG_BLOCK, &mask, &previous)) return false;
            bool ok = true;
            while (!b.empty())
            {
                auto n = ::write(in_, b.data(), b.size());
                if (n < 0 && errno == EINTR) continue;
                if (n <= 0)
                {
                    if (errno == EPIPE && !::sigismember(&previous, SIGPIPE))
                    {
                        timespec timeout{};
                        ::sigtimedwait(&mask, nullptr, &timeout);
                    }
                    ok = false;
                    break;
                }
                b = b.subspan(n);
            }
            ::pthread_sigmask(SIG_SETMASK, &previous, nullptr);
            return ok;
#else
            (void) b;
            return false;
#endif
        }

        // Blocking read of exactly b.size() bytes; false on EOF/error (worker
        // died).
        [[nodiscard]] bool read_exact(std::span<std::byte> b)
        {
#ifdef _WIN32
            std::size_t done = 0;
            while (done < b.size())
            {
                DWORD n = 0;
                if (!ReadFile(
                        out_,
                        b.data() + done,
                        static_cast<DWORD>(
                            std::min<std::size_t>(b.size() - done, 1u << 20)
                        ),
                        &n,
                        nullptr
                    )
                    || n == 0)
                {
                    return false;
                }
                done += n;
            }
            return true;
#elif defined(__linux__)
            while (!b.empty())
            {
                auto n = ::read(out_, b.data(), b.size());
                if (n < 0 && errno == EINTR) continue;
                if (n <= 0) return false;
                b = b.subspan(n);
            }
            return true;
#else
            (void) b;
            return false;
#endif
        }

        void kill() noexcept
        {
#ifdef _WIN32
            if (proc_)
            {
                TerminateProcess(proc_, 0xDEAD);
            }
#elif defined(__linux__)
            if (pid_ > 0) ::kill(pid_, SIGKILL);
#endif
        }

        [[nodiscard]] bool alive() const noexcept
        {
#ifdef _WIN32
            return proc_ && WaitForSingleObject(proc_, 0) == WAIT_TIMEOUT;
#elif defined(__linux__)
            siginfo_t info{};
            return pid_ > 0 && ::waitid(P_PID, pid_, &info, WEXITED | WNOHANG | WNOWAIT) == 0 && !info.si_pid;
#else
            return false;
#endif
        }

        // Waits up to `ms` and returns the exit code if the process ended.
        [[nodiscard]] std::optional<std::uint32_t> wait(
            std::uint32_t ms
        ) noexcept
        {
#ifdef _WIN32
            if (!proc_)
            {
                return std::nullopt;
            }
            if (WaitForSingleObject(proc_, ms) != WAIT_OBJECT_0)
            {
                return std::nullopt;
            }
            DWORD code = 0;
            GetExitCodeProcess(proc_, &code);
            return code;
#elif defined(__linux__)
            auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
            while (pid_ > 0)
            {
                int status = 0;
                auto pid = ::waitpid(pid_, &status, WNOHANG);
                if (pid > 0)
                {
                    pid_ = -1;
                    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
                }
                if ((pid < 0 && errno != EINTR) || std::chrono::steady_clock::now() >= deadline) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            return std::nullopt;
#else
            (void)ms;
            return std::nullopt;
#endif
        }

        void terminate() noexcept
        {
#ifdef _WIN32
            if (proc_)
            {
                TerminateProcess(proc_, 1);
                WaitForSingleObject(proc_, 2000);
            }
            close_handles();
#elif defined(__linux__)
            kill();
            if (pid_ > 0)
                while (::waitpid(pid_, nullptr, 0) < 0 && errno == EINTR) {}
            if (in_ >= 0) ::close(in_);
            if (out_ >= 0) ::close(out_);
            pid_ = in_ = out_ = -1;
#endif
        }

        [[nodiscard]] explicit operator bool() const noexcept
        {
            return valid();
        }

        [[nodiscard]] bool valid() const noexcept
        {
#ifdef _WIN32
            return proc_ != nullptr;
#elif defined(__linux__)
            return pid_ > 0;
#else
            return false;
#endif
        }

      private:

#ifdef _WIN32
        void close_handles() noexcept
        {
            if (in_)
            {
                CloseHandle(in_);
                in_ = nullptr;
            }
            if (out_)
            {
                CloseHandle(out_);
                out_ = nullptr;
            }
            if (proc_)
            {
                CloseHandle(proc_);
                proc_ = nullptr;
            }
            if (job_)
            {
                CloseHandle(job_);
                job_ = nullptr;
            }  // kill-on-close
        }

        void swap(Process& o) noexcept
        {
            std::swap(proc_, o.proc_);
            std::swap(in_, o.in_);
            std::swap(out_, o.out_);
            std::swap(job_, o.job_);
        }

        HANDLE proc_ = nullptr, in_ = nullptr, out_ = nullptr, job_ = nullptr;
#elif defined(__linux__)
        pid_t pid_ = -1;
        int in_ = -1, out_ = -1;
        void swap(Process& o) noexcept
        {
            std::swap(pid_, o.pid_);
            std::swap(in_, o.in_);
            std::swap(out_, o.out_);
        }
#else
        void swap(Process&) noexcept
        {}
#endif
    };

    // ── File watching (§10.3)
    // ─────────────────────────────────────────────────

    struct FileEvent
    {
        enum class Kind
        {
            Created,
            Changed,
            Deleted,
            Renamed
        } kind = Kind::Changed;
        std::string path;
    };

    class FileWatcher
    {
      public:

        using Callback = std::function<void(FileEvent const&)>;

        FileWatcher()                              = default;
        FileWatcher(FileWatcher const&)            = delete;
        FileWatcher& operator=(FileWatcher const&) = delete;

        ~FileWatcher()
        {
            stop();
        }

        // Recursive watch; events delivered on a private thread.
        [[nodiscard]] Error start(std::string const& dir, Callback cb)
        {
#ifdef _WIN32
            stop();
            std::wstring w = detail::fs_path(dir).wstring();
            dir_           = CreateFileW(
                w.c_str(),
                FILE_LIST_DIRECTORY,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr,
                OPEN_EXISTING,
                FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
                nullptr
            );
            if (dir_ == INVALID_HANDLE_VALUE)
            {
                dir_ = nullptr;
                return {Errc::NotFound, "cannot open directory: " + dir};
            }
            stop_ev_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            root_    = dir;
            cb_      = std::move(cb);
            thread_  = std::thread(
                [this]
                {
                    loop();
                }
            );
            return {};
#else
            (void)dir;
            (void)cb;
            return {
                Errc::Unsupported,
                "NextOS v5 file watching: use polling fallback (RFC 21)"
            };
#endif
        }

        void stop() noexcept
        {
#ifdef _WIN32
            if (stop_ev_)
            {
                SetEvent(stop_ev_);
            }
            if (thread_.joinable())
            {
                thread_.join();
            }
            if (dir_)
            {
                CloseHandle(dir_);
                dir_ = nullptr;
            }
            if (stop_ev_)
            {
                CloseHandle(stop_ev_);
                stop_ev_ = nullptr;
            }
#endif
        }

      private:

#ifdef _WIN32
        void loop()
        {
            alignas(DWORD) std::byte buf[1 << 16];
            HANDLE io_ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            for (;;)
            {
                OVERLAPPED ov{};
                ov.hEvent = io_ev;
                ResetEvent(io_ev);
                if (!ReadDirectoryChangesW(
                        dir_,
                        buf,
                        sizeof buf,
                        TRUE,
                        FILE_NOTIFY_CHANGE_FILE_NAME
                            | FILE_NOTIFY_CHANGE_DIR_NAME
                            | FILE_NOTIFY_CHANGE_LAST_WRITE
                            | FILE_NOTIFY_CHANGE_SIZE,
                        nullptr,
                        &ov,
                        nullptr
                    ))
                {
                    break;
                }
                HANDLE hs[2] = {io_ev, stop_ev_};
                DWORD  w     = WaitForMultipleObjects(2, hs, FALSE, INFINITE);
                if (w != WAIT_OBJECT_0)
                {
                    CancelIoEx(dir_, &ov);
                    break;
                }
                DWORD got = 0;
                if (!GetOverlappedResult(dir_, &ov, &got, FALSE))
                {
                    break;
                }
                if (got == 0)
                {  // overflow: tell the owner to rescan via mtime+size (§10.3)
                    cb_(FileEvent{FileEvent::Kind::Changed, root_});
                    continue;
                }
                std::size_t off = 0;
                for (;;)
                {
                    auto* fi =
                        reinterpret_cast<FILE_NOTIFY_INFORMATION*>(buf + off);
                    std::wstring name(
                        fi->FileName,
                        fi->FileNameLength / sizeof(wchar_t)
                    );
                    FileEvent ev;
                    ev.path = detail::fs_utf8(
                        detail::fs_path(root_) / std::filesystem::path(name)
                    );
                    switch (fi->Action)
                    {
                        case FILE_ACTION_ADDED:
                            ev.kind = FileEvent::Kind::Created;
                            break;
                        case FILE_ACTION_REMOVED:
                            ev.kind = FileEvent::Kind::Deleted;
                            break;
                        case FILE_ACTION_RENAMED_OLD_NAME:
                            ev.kind = FileEvent::Kind::Deleted;
                            break;
                        case FILE_ACTION_RENAMED_NEW_NAME:
                            ev.kind = FileEvent::Kind::Created;
                            break;
                        default:
                            ev.kind = FileEvent::Kind::Changed;
                            break;
                    }
                    try
                    {
                        cb_(ev);
                    }
                    catch (...)
                    {}
                    if (fi->NextEntryOffset == 0)
                    {
                        break;
                    }
                    off += fi->NextEntryOffset;
                }
            }
            CloseHandle(io_ev);
        }

        HANDLE      dir_ = nullptr, stop_ev_ = nullptr;
        std::thread thread_;
        std::string root_;
        Callback    cb_;
#endif
    };

}  // namespace cppls::pal
