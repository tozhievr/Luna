module;

#ifdef _WIN32
extern "C"
{
    __declspec(dllimport) void* LoadLibraryA(
        char const* lpLibFileName
    ) noexcept;
    __declspec(dllimport) void* GetProcAddress(
        void*       hModule,
        char const* lpProcName
    ) noexcept;
    __declspec(dllimport) int           FreeLibrary(void* hLibModule) noexcept;
    __declspec(dllimport) unsigned long GetModuleFileNameA(
        void*         hModule,
        char*         lpFilename,
        unsigned long nSize
    ) noexcept;
}

#else
#include <dlfcn.h>
#endif

export module light.driver.plugins;

import std;

export namespace light::driver::plugins
{

    inline constexpr std::uint32_t kI18nAbiVersion = 1u;

    struct LintFinding
    {
        std::string file;  // unit the finding belongs to
        std::string rule_id;
        int         severity = 1;  // 0=Note, 1=Warning, 2=Error
        std::size_t line     = 1;  // 1-based
        std::size_t col      = 1;  // 1-based
        std::size_t end_col  = 2;  // 1-based exclusive
        std::string message;
        std::string fix_title;
        std::string fix_replacement;
        std::size_t byte_begin = 0,
                    byte_end   = 0;  // half-open UTF-8 range in the input
    };

    namespace detail
    {


        [[nodiscard]] inline std::filesystem::path current_exe_dir()
        {
#ifndef _WIN32
            std::error_code ec;
            auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
            return ec ? std::filesystem::current_path() : exe.parent_path();
#else
            char          buf[1024]{};
            unsigned long n = ::GetModuleFileNameA(
                nullptr,
                buf,
                static_cast<unsigned long>(sizeof(buf))
            );
            if (n == 0 || n >= sizeof(buf))
            {
                return std::filesystem::current_path();
            }
            return std::filesystem::path(std::string_view(buf, n))
                .parent_path();
#endif
        }

#ifdef _WIN32
        inline constexpr auto open_library = &::LoadLibraryA;
        inline constexpr auto close_library = &::FreeLibrary;
        inline constexpr auto lookup = &::GetProcAddress;
#else
        inline void* open_library(char const* path) { return ::dlopen(path, RTLD_NOW | RTLD_LOCAL); }
        inline constexpr auto close_library = &::dlclose;
        inline constexpr auto lookup = &::dlsym;
#endif
    }  // namespace detail

    // ─── Dynamic I18n Language Pack Plugin (lunac_i18n_<lang>.dll) ──────────

    class I18nPlugin final
    {
        using AbiVerFn    = std::uint32_t (*)();
        using LangCodeFn  = char const* (*)();
        using SeverityFn  = char const* (*)(int);
        using PluralFn    = char const* (*)(std::size_t, int);
        using UiFn        = char const* (*)(char const*);
        using TranslateFn = std::size_t (*)(char const*, char*, std::size_t);

        void*       handle_{nullptr};
        LangCodeFn  lang_fn_{nullptr};
        SeverityFn  sev_fn_{nullptr};
        PluralFn    plural_fn_{nullptr};
        UiFn        ui_fn_{nullptr};
        TranslateFn translate_fn_{nullptr};
        std::string loaded_path_;

      public:

        I18nPlugin()                             = default;
        I18nPlugin(I18nPlugin const&)            = delete;
        I18nPlugin& operator=(I18nPlugin const&) = delete;

        I18nPlugin(I18nPlugin&& o) noexcept
            : handle_(std::exchange(o.handle_, nullptr))
            , lang_fn_(std::exchange(o.lang_fn_, nullptr))
            , sev_fn_(std::exchange(o.sev_fn_, nullptr))
            , plural_fn_(std::exchange(o.plural_fn_, nullptr))
            , ui_fn_(std::exchange(o.ui_fn_, nullptr))
            , translate_fn_(std::exchange(o.translate_fn_, nullptr))
            , loaded_path_(std::move(o.loaded_path_))
        {}

        ~I18nPlugin()
        {
            unload();
        }

        void unload() noexcept
        {
            if (handle_)
            {
                detail::close_library(handle_);
                handle_ = nullptr;
            }
            lang_fn_      = nullptr;
            sev_fn_       = nullptr;
            plural_fn_    = nullptr;
            ui_fn_        = nullptr;
            translate_fn_ = nullptr;
            loaded_path_.clear();
        }

        [[nodiscard]] bool load(std::filesystem::path const& dll_path)
        {
            unload();
            std::string path_str = dll_path.string();
            void*       h        = detail::open_library(path_str.c_str());
            if (!h)
            {
                return false;
            }

            auto abi_fn = reinterpret_cast<AbiVerFn>(
                detail::lookup(h, "lunac_i18n_abi_version")
            );
            if (!abi_fn || abi_fn() != kI18nAbiVersion)
            {
                detail::close_library(h);
                return false;
            }

            auto lang_fn = reinterpret_cast<LangCodeFn>(
                detail::lookup(h, "lunac_i18n_lang_code")
            );
            auto sev_fn = reinterpret_cast<SeverityFn>(
                detail::lookup(h, "lunac_i18n_severity")
            );
            auto plural_fn = reinterpret_cast<PluralFn>(
                detail::lookup(h, "lunac_i18n_plural")
            );
            auto ui_fn =
                reinterpret_cast<UiFn>(detail::lookup(h, "lunac_i18n_ui"));
            auto translate_fn = reinterpret_cast<TranslateFn>(
                detail::lookup(h, "lunac_i18n_translate")
            );

            if (!lang_fn || !sev_fn || !plural_fn || !ui_fn || !translate_fn)
            {
                detail::close_library(h);
                return false;
            }

            handle_       = h;
            lang_fn_      = lang_fn;
            sev_fn_       = sev_fn;
            plural_fn_    = plural_fn;
            ui_fn_        = ui_fn;
            translate_fn_ = translate_fn;
            loaded_path_  = std::move(path_str);
            return true;
        }

        [[nodiscard]] bool is_loaded() const noexcept
        {
            return handle_ != nullptr;
        }

        [[nodiscard]] std::string_view loaded_path() const noexcept
        {
            return loaded_path_;
        }

        [[nodiscard]] std::string_view lang_code() const noexcept
        {
            return lang_fn_ ? std::string_view(lang_fn_()) : std::string_view{};
        }

        [[nodiscard]] char const* severity(int sev) const noexcept
        {
            return sev_fn_ ? sev_fn_(sev) : "error";
        }

        [[nodiscard]] char const* plural(std::size_t n, int kind) const noexcept
        {
            return plural_fn_ ? plural_fn_(n, kind) : "";
        }

        [[nodiscard]] char const* ui(char const* key) const noexcept
        {
            return ui_fn_ ? ui_fn_(key) : key;
        }

        [[nodiscard]] std::string translate(std::string_view src) const
        {
            if (!translate_fn_)
            {
                return std::string(src);
            }
            std::string in(src);
            std::string buf(src.size() * 4 + 256, '\0');
            std::size_t n = translate_fn_(in.c_str(), buf.data(), buf.size());
            buf.resize(n);
            return buf;
        }
    };

    // ─── Plugin Registry (Auto-Discovery of DLLs) ───────────────────────────

    class PluginRegistry final
    {
        std::vector<std::filesystem::path> search_dirs_;
        I18nPlugin                         i18n_;

        [[nodiscard]] std::optional<std::filesystem::path> find_dll(
            std::string_view dll_name
        ) const
        {
            for (auto const& dir : search_dirs_)
            {
                auto            cand = dir / dll_name;
                std::error_code ec;
                if (std::filesystem::exists(cand, ec))
                {
                    return cand;
                }
            }
            return std::nullopt;
        }

      public:

        explicit PluginRegistry(std::string_view extra_dir = {})
        {
            if (!extra_dir.empty())
            {
                search_dirs_.emplace_back(extra_dir);
            }
            search_dirs_.push_back(detail::current_exe_dir());
            search_dirs_.push_back(
                std::filesystem::current_path() / ".build" / "gelly" / "bin"
            );
            search_dirs_.push_back(std::filesystem::current_path());
        }

        bool load_i18n(std::string_view lang_code)
        {
#ifdef _WIN32
            std::string name = std::format("lunac_i18n_{}.dll", lang_code);
#else
            std::string name = std::format("lunac_i18n_{}.so", lang_code);
#endif
            if (auto p = find_dll(name))
            {
                return i18n_.load(*p);
            }
            return false;
        }

        [[nodiscard]] I18nPlugin const& i18n() const noexcept
        {
            return i18n_;
        }
    };

}  // namespace light::driver::plugins
