/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import pal;
import std.types;
import std.traits;
import std.utility;
import std.limits;
import std.exception;
import std.memory;
import std.vocab;
import std.functional;
import std.iterator;
import std.ranges;
import std.algorithm;
import std.collections.string;
import std.collections.sequence;
import std.chrono;
import std.text;

namespace luna::fs_detail
{
    [[nodiscard]] constexpr auto is_sep(char c) noexcept -> bool
    {
        if constexpr (luna::pal::config::is_windows)
        {
            return c == '/' || c == '\\';
        }
        else
        {
            return c == '/';
        }
    }

    [[nodiscard]] inline auto pal_status_to_ec(luna::pal::pal_status st) noexcept -> std::error_code
    {
        switch (st)
        {
            case luna::pal::pal_status::ok:
                return std::error_code();
            case luna::pal::pal_status::invalid_arg:
                return std::make_error_code(std::errc::invalid_argument);
            case luna::pal::pal_status::no_memory:
                return std::make_error_code(std::errc::not_enough_memory);
            case luna::pal::pal_status::not_found:
                return std::make_error_code(std::errc::no_such_file_or_directory);
            case luna::pal::pal_status::access_denied:
                return std::make_error_code(std::errc::permission_denied);
            case luna::pal::pal_status::already_exists:
                return std::make_error_code(std::errc::file_exists);
            case luna::pal::pal_status::not_empty:
                return std::make_error_code(std::errc::directory_not_empty);
            default:
                return std::make_error_code(std::errc::io_error);
        }
    }

    [[nodiscard]] constexpr auto root_len(std::string_view s) noexcept -> std::size_t
    {
        std::size_t const n = s.size();
        if constexpr (luna::pal::config::is_windows)
        {
            if (n >= 2u && is_sep(s[0]) && is_sep(s[1]))
            {
                std::size_t idx = 2u;
                while (idx < n && !is_sep(s[idx]))
                {
                    ++idx;
                }
                if (idx < n && is_sep(s[idx]))
                {
                    ++idx;
                    while (idx < n && !is_sep(s[idx]))
                    {
                        ++idx;
                    }
                    if (idx < n && is_sep(s[idx]))
                    {
                        ++idx;
                    }
                }
                return idx;
            }
            if (n >= 2u && s[1] == ':')
            {
                return (n >= 3u && is_sep(s[2])) ? 3u : 2u;
            }
        }
        return (n >= 1u && is_sep(s[0])) ? 1u : 0u;
    }
}

export namespace std::filesystem
{
    enum class file_type : signed char
    {
        none = 0,
        not_found = -1,
        regular = 1,
        directory = 2,
        symlink = 3,
        block = 4,
        character = 5,
        fifo = 6,
        socket = 7,
        unknown = 8
    };

    enum class perms : unsigned int
    {
        none = 0u,
        owner_read = 0400u,
        owner_write = 0200u,
        owner_exec = 0100u,
        owner_all = 0700u,
        group_read = 040u,
        group_write = 020u,
        group_exec = 010u,
        group_all = 070u,
        others_read = 04u,
        others_write = 02u,
        others_exec = 01u,
        others_all = 07u,
        all = 0777u,
        set_uid = 04000u,
        set_gid = 02000u,
        sticky_bit = 01000u,
        mask = 07777u,
        unknown = 0xFFFFu
    };

    [[nodiscard]] constexpr auto operator|(perms a, perms b) noexcept -> perms
    {
        return static_cast<perms>(static_cast<unsigned int>(a) | static_cast<unsigned int>(b));
    }

    [[nodiscard]] constexpr auto operator&(perms a, perms b) noexcept -> perms
    {
        return static_cast<perms>(static_cast<unsigned int>(a) & static_cast<unsigned int>(b));
    }

    [[nodiscard]] constexpr auto operator^(perms a, perms b) noexcept -> perms
    {
        return static_cast<perms>(static_cast<unsigned int>(a) ^ static_cast<unsigned int>(b));
    }

    [[nodiscard]] constexpr auto operator~(perms a) noexcept -> perms
    {
        return static_cast<perms>(~static_cast<unsigned int>(a));
    }

    constexpr auto operator|=(perms& a, perms b) noexcept -> perms&
    {
        a = a | b;
        return a;
    }

    constexpr auto operator&=(perms& a, perms b) noexcept -> perms&
    {
        a = a & b;
        return a;
    }

    constexpr auto operator^=(perms& a, perms b) noexcept -> perms&
    {
        a = a ^ b;
        return a;
    }

    enum class perm_options : unsigned int
    {
        replace = 1u,
        add = 2u,
        remove = 4u,
        nofollow = 8u
    };

    enum class copy_options : unsigned int
    {
        none = 0u,
        skip_existing = 1u,
        overwrite_existing = 2u,
        update_existing = 4u,
        recursive = 8u,
        copy_symlinks = 16u,
        skip_symlinks = 32u,
        directories_only = 64u,
        create_symlinks = 128u,
        create_hard_links = 256u
    };

    [[nodiscard]] constexpr auto operator|(copy_options a, copy_options b) noexcept -> copy_options
    {
        return static_cast<copy_options>(static_cast<unsigned int>(a) | static_cast<unsigned int>(b));
    }

    [[nodiscard]] constexpr auto operator&(copy_options a, copy_options b) noexcept -> copy_options
    {
        return static_cast<copy_options>(static_cast<unsigned int>(a) & static_cast<unsigned int>(b));
    }

    enum class directory_options : unsigned int
    {
        none = 0u,
        follow_directory_symlink = 1u,
        skip_permission_denied = 2u
    };

    [[nodiscard]] constexpr auto operator|(directory_options a, directory_options b) noexcept -> directory_options
    {
        return static_cast<directory_options>(static_cast<unsigned int>(a) | static_cast<unsigned int>(b));
    }

    [[nodiscard]] constexpr auto operator&(directory_options a, directory_options b) noexcept -> directory_options
    {
        return static_cast<directory_options>(static_cast<unsigned int>(a) & static_cast<unsigned int>(b));
    }

    using file_time_type = chrono::file_clock::time_point;

    class file_status
    {
      public:

        constexpr file_status() noexcept = default;

        constexpr explicit file_status(file_type ft, perms prms = perms::unknown) noexcept
            : type_(ft)
            , perms_(prms)
        {
        }

        [[nodiscard]] constexpr auto type() const noexcept -> file_type
        {
            return type_;
        }

        void type(file_type ft) noexcept
        {
            type_ = ft;
        }

        [[nodiscard]] constexpr auto permissions() const noexcept -> perms
        {
            return perms_;
        }

        void permissions(perms prms) noexcept
        {
            perms_ = prms;
        }

        [[nodiscard]] friend constexpr auto operator==(
            file_status const&,
            file_status const&
        ) noexcept -> bool = default;

      private:

        file_type type_ = file_type::none;
        perms perms_ = perms::unknown;
    };

    struct space_info
    {
        uintmax_t capacity = 0u;
        uintmax_t free = 0u;
        uintmax_t available = 0u;

        [[nodiscard]] friend constexpr auto operator==(
            space_info const&,
            space_info const&
        ) noexcept -> bool = default;
    };

    class path
    {
      public:

        using value_type = char;
        using string_type = std::string;
        static constexpr value_type preferred_separator = luna::pal::config::is_windows ? '\\' : '/';

        path() noexcept = default;
        path(path const&) = default;
        path(path&&) noexcept = default;
        ~path() = default;

        path(string_type&& source) noexcept
            : p_(move(source))
        {
        }

        path(string_type const& source)
            : p_(source)
        {
        }

        path(string_view source)
            : p_(source)
        {
        }

        path(char const* source)
            : p_(source ? source : "")
        {
        }

        path(u8string_view source)
        {
            for (size_t i = 0u; i < source.size(); ++i)
            {
                p_.push_back(static_cast<char>(source[i]));
            }
        }

        path(char8_t const* source)
        {
            if (source)
            {
                for (size_t i = 0u; source[i] != u8'\0'; ++i)
                {
                    p_.push_back(static_cast<char>(source[i]));
                }
            }
        }

        template <typename input_it_t>
        path(input_it_t first, input_it_t last)
        {
            for (; first != last; ++first)
            {
                p_.push_back(static_cast<char>(*first));
            }
        }

        auto operator=(path const&) -> path& = default;
        auto operator=(path&&) noexcept -> path& = default;

        auto operator=(string_type&& source) noexcept -> path&
        {
            p_ = move(source);
            return *this;
        }

        auto operator=(char const* source) -> path&
        {
            p_ = (source ? source : "");
            return *this;
        }

        auto operator=(string_view source) -> path&
        {
            p_ = std::string(source);
            return *this;
        }

        auto assign(string_view source) -> path&
        {
            p_ = std::string(source);
            return *this;
        }

        auto append(path const& p) -> path&
        {
            if (p.empty())
            {
                if (!empty() && !luna::fs_detail::is_sep(p_.back()))
                {
                    p_.push_back(preferred_separator);
                }
                return *this;
            }
            if (p.is_absolute() || (p.has_root_name() && p.root_name() != root_name()))
            {
                p_ = p.p_;
                return *this;
            }
            if (p.has_root_directory())
            {
                p_ = root_name().string() + p.p_;
                return *this;
            }
            if (!empty() && !luna::fs_detail::is_sep(p_.back()))
            {
                if (!(p_.size() == 2u && p_[1] == ':'))
                {
                    p_.push_back(preferred_separator);
                }
            }
            p_.append(p.p_);
            return *this;
        }

        auto operator/=(path const& p) -> path&
        {
            return append(p);
        }

        auto concat(path const& p) -> path&
        {
            p_.append(p.p_);
            return *this;
        }

        auto operator+=(path const& p) -> path&
        {
            return concat(p);
        }

        auto operator+=(string_view sv) -> path&
        {
            p_.append(sv);
            return *this;
        }

        auto operator+=(char c) -> path&
        {
            p_.push_back(c);
            return *this;
        }

        void clear() noexcept
        {
            p_.clear();
        }

        auto make_preferred() -> path&
        {
            if constexpr (luna::pal::config::is_windows)
            {
                for (size_t i = 0u; i < p_.size(); ++i)
                {
                    if (p_[i] == '/')
                    {
                        p_[i] = '\\';
                    }
                }
            }
            return *this;
        }

        auto remove_filename() -> path&
        {
            size_t const r = luna::fs_detail::root_len(string_view(p_));
            size_t pos = p_.size();
            while (pos > r && !luna::fs_detail::is_sep(p_[pos - 1u]))
            {
                --pos;
            }
            p_.resize(pos);
            return *this;
        }

        auto replace_filename(path const& replacement) -> path&
        {
            (void)remove_filename();
            return append(replacement);
        }

        auto replace_extension(path const& replacement = path()) -> path&
        {
            path const ext = extension();
            if (!ext.empty())
            {
                p_.resize(p_.size() - ext.p_.size());
            }
            if (!replacement.empty())
            {
                if (replacement.p_[0] != '.')
                {
                    p_.push_back('.');
                }
                p_.append(replacement.p_);
            }
            return *this;
        }

        void swap(path& rhs) noexcept
        {
            p_.swap(rhs.p_);
        }

        [[nodiscard]] auto c_str() const noexcept -> char const*
        {
            return p_.c_str();
        }

        [[nodiscard]] auto native() const noexcept -> string_type const&
        {
            return p_;
        }

        [[nodiscard]] operator string_type() const
        {
            return p_;
        }

        [[nodiscard]] auto string() const -> std::string
        {
            return p_;
        }

        [[nodiscard]] auto u8string() const -> std::u8string
        {
            std::u8string out;
            for (size_t i = 0u; i < p_.size(); ++i)
            {
                out.push_back(static_cast<char8_t>(p_[i]));
            }
            return out;
        }

        [[nodiscard]] auto generic_string() const -> std::string
        {
            std::string out = p_;
            for (size_t i = 0u; i < out.size(); ++i)
            {
                if (out[i] == '\\')
                {
                    out[i] = '/';
                }
            }
            return out;
        }

        [[nodiscard]] auto generic_u8string() const -> std::u8string
        {
            std::string g = generic_string();
            std::u8string out;
            for (size_t i = 0u; i < g.size(); ++i)
            {
                out.push_back(static_cast<char8_t>(g[i]));
            }
            return out;
        }

        [[nodiscard]] auto empty() const noexcept -> bool
        {
            return p_.empty();
        }

        [[nodiscard]] auto root_name() const -> path
        {
            if constexpr (luna::pal::config::is_windows)
            {
                if (p_.size() >= 2u && p_[1] == ':')
                {
                    return path(string_view(p_).substr(0u, 2u));
                }
                if (p_.size() >= 2u && luna::fs_detail::is_sep(p_[0]) && luna::fs_detail::is_sep(p_[1]))
                {
                    size_t idx = 2u;
                    while (idx < p_.size() && !luna::fs_detail::is_sep(p_[idx]))
                    {
                        ++idx;
                    }
                    return path(string_view(p_).substr(0u, idx));
                }
            }
            return path();
        }

        [[nodiscard]] auto root_directory() const -> path
        {
            size_t const rn = root_name().p_.size();
            if (rn < p_.size() && luna::fs_detail::is_sep(p_[rn]))
            {
                return path(string_view(p_).substr(rn, 1u));
            }
            return path();
        }

        [[nodiscard]] auto root_path() const -> path
        {
            return path(string_view(p_).substr(0u, luna::fs_detail::root_len(string_view(p_))));
        }

        [[nodiscard]] auto relative_path() const -> path
        {
            return path(string_view(p_).substr(luna::fs_detail::root_len(string_view(p_))));
        }

        [[nodiscard]] auto parent_path() const -> path
        {
            size_t const r = luna::fs_detail::root_len(string_view(p_));
            if (p_.size() <= r)
            {
                return *this;
            }
            size_t pos = p_.size();
            while (pos > r && !luna::fs_detail::is_sep(p_[pos - 1u]))
            {
                --pos;
            }
            while (pos > r && luna::fs_detail::is_sep(p_[pos - 1u]))
            {
                --pos;
            }
            return path(string_view(p_).substr(0u, pos));
        }

        [[nodiscard]] auto filename() const -> path
        {
            size_t const r = luna::fs_detail::root_len(string_view(p_));
            size_t pos = p_.size();
            while (pos > r && !luna::fs_detail::is_sep(p_[pos - 1u]))
            {
                --pos;
            }
            return path(string_view(p_).substr(pos));
        }

        [[nodiscard]] auto stem() const -> path
        {
            path const fn = filename();
            if (fn.p_ == "." || fn.p_ == "..")
            {
                return fn;
            }
            size_t dot = fn.p_.size();
            for (size_t i = fn.p_.size(); i > 0u; --i)
            {
                if (fn.p_[i - 1u] == '.')
                {
                    dot = i - 1u;
                    break;
                }
            }
            if (dot == 0u || dot == fn.p_.size())
            {
                return fn;
            }
            return path(string_view(fn.p_).substr(0u, dot));
        }

        [[nodiscard]] auto extension() const -> path
        {
            path const fn = filename();
            if (fn.p_ == "." || fn.p_ == "..")
            {
                return path();
            }
            size_t dot = fn.p_.size();
            for (size_t i = fn.p_.size(); i > 0u; --i)
            {
                if (fn.p_[i - 1u] == '.')
                {
                    dot = i - 1u;
                    break;
                }
            }
            if (dot == 0u || dot == fn.p_.size())
            {
                return path();
            }
            return path(string_view(fn.p_).substr(dot));
        }

        [[nodiscard]] auto has_root_path() const -> bool
        {
            return luna::fs_detail::root_len(string_view(p_)) > 0u;
        }

        [[nodiscard]] auto has_root_name() const -> bool
        {
            return !root_name().empty();
        }

        [[nodiscard]] auto has_root_directory() const -> bool
        {
            return !root_directory().empty();
        }

        [[nodiscard]] auto has_relative_path() const -> bool
        {
            return luna::fs_detail::root_len(string_view(p_)) < p_.size();
        }

        [[nodiscard]] auto has_parent_path() const -> bool
        {
            return !parent_path().empty();
        }

        [[nodiscard]] auto has_filename() const -> bool
        {
            return !filename().empty();
        }

        [[nodiscard]] auto has_stem() const -> bool
        {
            return !stem().empty();
        }

        [[nodiscard]] auto has_extension() const -> bool
        {
            return !extension().empty();
        }

        [[nodiscard]] auto is_absolute() const -> bool
        {
            if constexpr (luna::pal::config::is_windows)
            {
                return has_root_name() && has_root_directory();
            }
            else
            {
                return has_root_directory();
            }
        }

        [[nodiscard]] auto is_relative() const -> bool
        {
            return !is_absolute();
        }

        [[nodiscard]] auto lexically_normal() const -> path
        {
            if (empty())
            {
                return path();
            }
            path const rp = root_path();
            size_t const r = rp.p_.size();
            vector<string_view> parts;
            size_t i = r;
            bool trailing_sep = false;
            while (i < p_.size())
            {
                while (i < p_.size() && luna::fs_detail::is_sep(p_[i]))
                {
                    ++i;
                }
                if (i >= p_.size())
                {
                    trailing_sep = true;
                    break;
                }
                size_t const start = i;
                while (i < p_.size() && !luna::fs_detail::is_sep(p_[i]))
                {
                    ++i;
                }
                string_view const seg = string_view(p_).substr(start, i - start);
                if (seg == ".")
                {
                    trailing_sep = (i < p_.size());
                    continue;
                }
                if (seg == "..")
                {
                    if (!parts.empty() && parts.back() != "..")
                    {
                        parts.pop_back();
                    }
                    else if (!has_root_directory())
                    {
                        parts.push_back(seg);
                    }
                }
                else
                {
                    parts.push_back(seg);
                }
                trailing_sep = (i < p_.size());
            }
            std::string out = rp.p_;
            for (size_t k = 0u; k < parts.size(); ++k)
            {
                if (k > 0u)
                {
                    out.push_back(preferred_separator);
                }
                out.append(parts[k]);
            }
            if (out.empty())
            {
                return path(".");
            }
            if (trailing_sep && !parts.empty() && parts.back() != ".."
                && !luna::fs_detail::is_sep(out.back()))
            {
                out.push_back(preferred_separator);
            }
            return path(move(out));
        }

        [[nodiscard]] auto lexically_relative(path const& base) const -> path
        {
            if (root_name() != base.root_name() || is_absolute() != base.is_absolute()
                || (!has_root_directory() && base.has_root_directory()))
            {
                return path();
            }
            auto split_rel = [](std::string_view sv) -> vector<string_view>
            {
                vector<string_view> res;
                size_t i = luna::fs_detail::root_len(sv);
                while (i < sv.size())
                {
                    while (i < sv.size() && luna::fs_detail::is_sep(sv[i]))
                    {
                        ++i;
                    }
                    if (i >= sv.size())
                    {
                        break;
                    }
                    size_t const s = i;
                    while (i < sv.size() && !luna::fs_detail::is_sep(sv[i]))
                    {
                        ++i;
                    }
                    res.push_back(sv.substr(s, i - s));
                }
                return res;
            };
            vector<string_view> a = split_rel(string_view(p_));
            vector<string_view> b = split_rel(string_view(base.p_));
            size_t common = 0u;
            while (common < a.size() && common < b.size() && a[common] == b[common])
            {
                ++common;
            }
            path out;
            for (size_t i = common; i < b.size(); ++i)
            {
                if (b[i] == "..")
                {
                    return path();
                }
                if (b[i] != ".")
                {
                    out /= "..";
                }
            }
            for (size_t i = common; i < a.size(); ++i)
            {
                out /= path(a[i]);
            }
            return out.empty() ? path(".") : out;
        }

        [[nodiscard]] auto lexically_proximate(path const& base) const -> path
        {
            path r = lexically_relative(base);
            return r.empty() ? *this : r;
        }

        [[nodiscard]] auto compare(path const& p) const noexcept -> int
        {
            return p_.compare(p.p_);
        }

        [[nodiscard]] friend auto operator==(path const& a, path const& b) noexcept -> bool
        {
            return a.p_ == b.p_;
        }

        [[nodiscard]] friend auto operator<=>(path const& a, path const& b) noexcept
        {
            return a.p_ <=> b.p_;
        }

        [[nodiscard]] friend auto operator/(path const& lhs, path const& rhs) -> path
        {
            path tmp = lhs;
            tmp /= rhs;
            return tmp;
        }

      private:

        std::string p_;
    };

    inline void swap(path& a, path& b) noexcept
    {
        a.swap(b);
    }

    [[nodiscard]] inline auto hash_value(path const& p) noexcept -> size_t
    {
        return hash<std::string>()(p.native());
    }

    class filesystem_error : public system_error
    {
      public:

        filesystem_error(string const& what_arg, error_code ec)
            : system_error(ec, what_arg.c_str())
        {
        }

        filesystem_error(string const& what_arg, path const& p1, error_code ec)
            : system_error(ec, what_arg.c_str())
            , p1_(p1)
        {
        }

        filesystem_error(string const& what_arg, path const& p1, path const& p2, error_code ec)
            : system_error(ec, what_arg.c_str())
            , p1_(p1)
            , p2_(p2)
        {
        }

        [[nodiscard]] auto path1() const noexcept -> path const&
        {
            return p1_;
        }

        [[nodiscard]] auto path2() const noexcept -> path const&
        {
            return p2_;
        }

      private:

        path p1_;
        path p2_;
    };

    // === Operations ===

    [[nodiscard]] inline auto status(path const& p, error_code& ec) noexcept -> file_status
    {
        luna::pal::file_stat st;
        luna::pal::pal_status const ps = luna::pal::stat_path(p.c_str(), st);
        if (!luna::pal::pal_ok(ps))
        {
            if (ps == luna::pal::pal_status::not_found)
            {
                ec.clear();
                return file_status(file_type::not_found, perms::none);
            }
            ec = luna::fs_detail::pal_status_to_ec(ps);
            return file_status(file_type::none, perms::unknown);
        }
        ec.clear();
        file_type ft = file_type::unknown;
        switch (st.kind)
        {
            case luna::pal::file_kind::regular:
                ft = file_type::regular;
                break;
            case luna::pal::file_kind::directory:
                ft = file_type::directory;
                break;
            case luna::pal::file_kind::symlink:
                ft = file_type::symlink;
                break;
            default:
                ft = file_type::regular;
                break;
        }
        return file_status(ft, perms::all);
    }

    [[nodiscard]] inline auto status(path const& p) -> file_status
    {
        error_code ec;
        file_status s = status(p, ec);
        if (ec)
        {
            throw filesystem_error("status", p, ec);
        }
        return s;
    }

    [[nodiscard]] inline auto symlink_status(path const& p, error_code& ec) noexcept -> file_status
    {
        return status(p, ec);
    }

    [[nodiscard]] inline auto symlink_status(path const& p) -> file_status
    {
        return status(p);
    }

    [[nodiscard]] constexpr auto status_known(file_status s) noexcept -> bool
    {
        return s.type() != file_type::none;
    }

    [[nodiscard]] constexpr auto exists(file_status s) noexcept -> bool
    {
        return status_known(s) && s.type() != file_type::not_found;
    }

    [[nodiscard]] inline auto exists(path const& p, error_code& ec) noexcept -> bool
    {
        return exists(status(p, ec));
    }

    [[nodiscard]] inline auto exists(path const& p) -> bool
    {
        error_code ec;
        bool const res = exists(p, ec);
        if (ec)
        {
            throw filesystem_error("exists", p, ec);
        }
        return res;
    }

    [[nodiscard]] constexpr auto is_regular_file(file_status s) noexcept -> bool
    {
        return s.type() == file_type::regular;
    }

    [[nodiscard]] inline auto is_regular_file(path const& p, error_code& ec) noexcept -> bool
    {
        return is_regular_file(status(p, ec));
    }

    [[nodiscard]] inline auto is_regular_file(path const& p) -> bool
    {
        error_code ec;
        bool const res = is_regular_file(p, ec);
        if (ec)
        {
            throw filesystem_error("is_regular_file", p, ec);
        }
        return res;
    }

    [[nodiscard]] constexpr auto is_directory(file_status s) noexcept -> bool
    {
        return s.type() == file_type::directory;
    }

    [[nodiscard]] inline auto is_directory(path const& p, error_code& ec) noexcept -> bool
    {
        return is_directory(status(p, ec));
    }

    [[nodiscard]] inline auto is_directory(path const& p) -> bool
    {
        error_code ec;
        bool const res = is_directory(p, ec);
        if (ec)
        {
            throw filesystem_error("is_directory", p, ec);
        }
        return res;
    }

    [[nodiscard]] constexpr auto is_symlink(file_status s) noexcept -> bool
    {
        return s.type() == file_type::symlink;
    }

    [[nodiscard]] inline auto is_symlink(path const& p, error_code& ec) noexcept -> bool
    {
        return is_symlink(symlink_status(p, ec));
    }

    [[nodiscard]] inline auto is_symlink(path const& p) -> bool
    {
        return is_symlink(symlink_status(p));
    }

    [[nodiscard]] constexpr auto is_block_file(file_status s) noexcept -> bool
    {
        return s.type() == file_type::block;
    }

    [[nodiscard]] constexpr auto is_character_file(file_status s) noexcept -> bool
    {
        return s.type() == file_type::character;
    }

    [[nodiscard]] constexpr auto is_fifo(file_status s) noexcept -> bool
    {
        return s.type() == file_type::fifo;
    }

    [[nodiscard]] constexpr auto is_socket(file_status s) noexcept -> bool
    {
        return s.type() == file_type::socket;
    }

    [[nodiscard]] constexpr auto is_other(file_status s) noexcept -> bool
    {
        return exists(s) && !is_regular_file(s) && !is_directory(s) && !is_symlink(s);
    }

    [[nodiscard]] inline auto file_size(path const& p, error_code& ec) noexcept -> uintmax_t
    {
        luna::pal::file_stat st;
        luna::pal::pal_status const ps = luna::pal::stat_path(p.c_str(), st);
        if (!luna::pal::pal_ok(ps))
        {
            ec = luna::fs_detail::pal_status_to_ec(ps);
            return static_cast<uintmax_t>(-1);
        }
        ec.clear();
        return static_cast<uintmax_t>(st.size);
    }

    [[nodiscard]] inline auto file_size(path const& p) -> uintmax_t
    {
        error_code ec;
        uintmax_t const sz = file_size(p, ec);
        if (ec)
        {
            throw filesystem_error("file_size", p, ec);
        }
        return sz;
    }

    [[nodiscard]] inline auto last_write_time(path const& p, error_code& ec) noexcept -> file_time_type
    {
        luna::pal::file_stat st;
        luna::pal::pal_status const ps = luna::pal::stat_path(p.c_str(), st);
        if (!luna::pal::pal_ok(ps))
        {
            ec = luna::fs_detail::pal_status_to_ec(ps);
            return file_time_type::min();
        }
        ec.clear();
        return file_time_type(chrono::nanoseconds(st.mtime_ns));
    }

    [[nodiscard]] inline auto last_write_time(path const& p) -> file_time_type
    {
        error_code ec;
        file_time_type const t = last_write_time(p, ec);
        if (ec)
        {
            throw filesystem_error("last_write_time", p, ec);
        }
        return t;
    }

    [[nodiscard]] inline auto current_path(error_code& ec) -> path
    {
        char buf[4096] =
        {
            0
        };
        luna::pal::u64 len = 0ull;
        luna::pal::pal_status const ps = luna::pal::current_path(buf, sizeof(buf), len);
        if (!luna::pal::pal_ok(ps))
        {
            ec = luna::fs_detail::pal_status_to_ec(ps);
            return path();
        }
        ec.clear();
        return path(string_view(buf, static_cast<size_t>(len)));
    }

    [[nodiscard]] inline auto current_path() -> path
    {
        error_code ec;
        path p = current_path(ec);
        if (ec)
        {
            throw filesystem_error("current_path", ec);
        }
        return p;
    }

    [[nodiscard]] inline auto temp_directory_path(error_code& ec) -> path
    {
        char buf[4096] =
        {
            0
        };
        luna::pal::u64 len = 0ull;
        luna::pal::pal_status const ps = luna::pal::temp_path(buf, sizeof(buf), len);
        if (!luna::pal::pal_ok(ps))
        {
            ec = luna::fs_detail::pal_status_to_ec(ps);
            return path();
        }
        ec.clear();
        return path(string_view(buf, static_cast<size_t>(len)));
    }

    [[nodiscard]] inline auto temp_directory_path() -> path
    {
        error_code ec;
        path p = temp_directory_path(ec);
        if (ec)
        {
            throw filesystem_error("temp_directory_path", ec);
        }
        return p;
    }

    [[nodiscard]] inline auto absolute(path const& p, error_code& ec) -> path
    {
        ec.clear();
        if (p.is_absolute())
        {
            return p;
        }
        path base = current_path(ec);
        if (ec)
        {
            return path();
        }
        return base / p;
    }

    [[nodiscard]] inline auto absolute(path const& p) -> path
    {
        error_code ec;
        path res = absolute(p, ec);
        if (ec)
        {
            throw filesystem_error("absolute", p, ec);
        }
        return res;
    }

    [[nodiscard]] inline auto weakly_canonical(path const& p, error_code& ec) -> path
    {
        path abs_p = absolute(p, ec);
        if (ec)
        {
            return path();
        }
        return abs_p.lexically_normal();
    }

    [[nodiscard]] inline auto weakly_canonical(path const& p) -> path
    {
        error_code ec;
        path res = weakly_canonical(p, ec);
        if (ec)
        {
            throw filesystem_error("weakly_canonical", p, ec);
        }
        return res;
    }

    [[nodiscard]] inline auto canonical(path const& p, error_code& ec) -> path
    {
        if (!exists(p, ec))
        {
            if (!ec)
            {
                ec = make_error_code(errc::no_such_file_or_directory);
            }
            return path();
        }
        return weakly_canonical(p, ec);
    }

    [[nodiscard]] inline auto canonical(path const& p) -> path
    {
        error_code ec;
        path res = canonical(p, ec);
        if (ec)
        {
            throw filesystem_error("canonical", p, ec);
        }
        return res;
    }

    [[nodiscard]] inline auto relative(path const& p, path const& base, error_code& ec) -> path
    {
        path wp = weakly_canonical(p, ec);
        if (ec)
        {
            return path();
        }
        path wb = weakly_canonical(base, ec);
        if (ec)
        {
            return path();
        }
        return wp.lexically_relative(wb);
    }

    [[nodiscard]] inline auto relative(path const& p, error_code& ec) -> path
    {
        path cur = current_path(ec);
        if (ec)
        {
            return path();
        }
        return relative(p, cur, ec);
    }

    [[nodiscard]] inline auto relative(path const& p, path const& base = current_path()) -> path
    {
        error_code ec;
        path res = relative(p, base, ec);
        if (ec)
        {
            throw filesystem_error("relative", p, base, ec);
        }
        return res;
    }

    [[nodiscard]] inline auto proximate(path const& p, path const& base, error_code& ec) -> path
    {
        path r = relative(p, base, ec);
        return (ec || r.empty()) ? p : r;
    }

    [[nodiscard]] inline auto proximate(path const& p, path const& base = current_path()) -> path
    {
        error_code ec;
        path res = proximate(p, base, ec);
        if (ec)
        {
            throw filesystem_error("proximate", p, base, ec);
        }
        return res;
    }

    inline auto create_directory(path const& p, error_code& ec) noexcept -> bool
    {
        if (is_directory(p, ec))
        {
            ec.clear();
            return false;
        }
        ec.clear();
        luna::pal::pal_status const ps = luna::pal::create_dir(p.c_str());
        if (luna::pal::pal_ok(ps))
        {
            return true;
        }
        if (ps == luna::pal::pal_status::already_exists && is_directory(p, ec))
        {
            ec.clear();
            return false;
        }
        ec = luna::fs_detail::pal_status_to_ec(ps);
        return false;
    }

    inline auto create_directory(path const& p) -> bool
    {
        error_code ec;
        bool const created = create_directory(p, ec);
        if (ec)
        {
            throw filesystem_error("create_directory", p, ec);
        }
        return created;
    }

    inline auto create_directories(path const& p, error_code& ec) -> bool
    {
        if (p.empty())
        {
            ec.clear();
            return false;
        }
        if (is_directory(p, ec))
        {
            ec.clear();
            return false;
        }
        ec.clear();
        path const parent = p.parent_path();
        if (!parent.empty() && parent != p)
        {
            (void)create_directories(parent, ec);
            if (ec)
            {
                return false;
            }
        }
        return create_directory(p, ec);
    }

    inline auto create_directories(path const& p) -> bool
    {
        error_code ec;
        bool const created = create_directories(p, ec);
        if (ec)
        {
            throw filesystem_error("create_directories", p, ec);
        }
        return created;
    }

    inline auto remove(path const& p, error_code& ec) noexcept -> bool
    {
        luna::pal::pal_status const ps = luna::pal::remove_path(p.c_str());
        if (luna::pal::pal_ok(ps))
        {
            ec.clear();
            return true;
        }
        if (ps == luna::pal::pal_status::not_found)
        {
            ec.clear();
            return false;
        }
        ec = luna::fs_detail::pal_status_to_ec(ps);
        return false;
    }

    inline auto remove(path const& p) -> bool
    {
        error_code ec;
        bool const removed = remove(p, ec);
        if (ec)
        {
            throw filesystem_error("remove", p, ec);
        }
        return removed;
    }

    inline auto remove_file(path const& p) noexcept -> bool
    {
        error_code ec;
        return remove(p, ec);
    }

    inline auto remove_directory(path const& p) noexcept -> bool
    {
        error_code ec;
        return remove(p, ec);
    }

    inline auto remove_all(path const& p, error_code& ec) -> uintmax_t
    {
        file_status const st = symlink_status(p, ec);
        if (ec)
        {
            return static_cast<uintmax_t>(-1);
        }
        if (!exists(st))
        {
            return 0u;
        }
        uintmax_t count = 0u;
        if (is_directory(st))
        {
            struct collect_ctx
            {
                path const* base = nullptr;
                vector<path> children;
            };
            collect_ctx ctx;
            ctx.base = &p;
            luna::pal::pal_status const ls = luna::pal::list_dir(
                p.c_str(),
                [](luna::pal::dir_entry const& entry, void* c) noexcept -> bool
                {
                    auto* cc = static_cast<collect_ctx*>(c);
                    string_view const nm(entry.name, entry.name_len);
                    if (nm != "." && nm != "..")
                    {
                        cc->children.push_back(*cc->base / path(nm));
                    }
                    return true;
                },
                &ctx
            );
            if (!luna::pal::pal_ok(ls))
            {
                ec = luna::fs_detail::pal_status_to_ec(ls);
                return static_cast<uintmax_t>(-1);
            }
            for (size_t i = 0u; i < ctx.children.size(); ++i)
            {
                uintmax_t const sub = remove_all(ctx.children[i], ec);
                if (ec)
                {
                    return static_cast<uintmax_t>(-1);
                }
                count += sub;
            }
        }
        if (remove(p, ec))
        {
            ++count;
        }
        return ec ? static_cast<uintmax_t>(-1) : count;
    }

    inline auto remove_all(path const& p) -> uintmax_t
    {
        error_code ec;
        uintmax_t const n = remove_all(p, ec);
        if (ec)
        {
            throw filesystem_error("remove_all", p, ec);
        }
        return n;
    }

    inline void rename(path const& old_p, path const& new_p, error_code& ec) noexcept
    {
        luna::pal::pal_status const ps = luna::pal::rename_path(old_p.c_str(), new_p.c_str());
        ec = luna::fs_detail::pal_status_to_ec(ps);
    }

    inline void rename(path const& old_p, path const& new_p)
    {
        error_code ec;
        rename(old_p, new_p, ec);
        if (ec)
        {
            throw filesystem_error("rename", old_p, new_p, ec);
        }
    }

    inline auto copy_file(
        path const& from,
        path const& to,
        copy_options options,
        error_code& ec
    ) -> bool
    {
        bool const dest_exists = exists(to, ec);
        if (ec)
        {
            return false;
        }
        if (dest_exists)
        {
            if ((options & copy_options::skip_existing) != copy_options::none)
            {
                return false;
            }
            if ((options & copy_options::overwrite_existing) == copy_options::none
                && (options & copy_options::update_existing) == copy_options::none)
            {
                ec = make_error_code(errc::file_exists);
                return false;
            }
            if ((options & copy_options::update_existing) != copy_options::none)
            {
                auto t_src = last_write_time(from, ec);
                if (ec)
                {
                    return false;
                }
                auto t_dst = last_write_time(to, ec);
                if (ec)
                {
                    return false;
                }
                if (t_src <= t_dst)
                {
                    return false;
                }
            }
        }
        luna::pal::open_flags rf;
        rf.read = true;
        luna::pal::file_handle src_fh;
        luna::pal::pal_status st = luna::pal::open_file(from.c_str(), rf, src_fh);
        if (!luna::pal::pal_ok(st))
        {
            ec = luna::fs_detail::pal_status_to_ec(st);
            return false;
        }
        luna::pal::open_flags wf;
        wf.read = false;
        wf.write = true;
        wf.create = true;
        wf.truncate = true;
        luna::pal::file_handle dst_fh;
        st = luna::pal::open_file(to.c_str(), wf, dst_fh);
        if (!luna::pal::pal_ok(st))
        {
            (void)luna::pal::close_file(src_fh);
            ec = luna::fs_detail::pal_status_to_ec(st);
            return false;
        }
        unsigned char buf[4096] =
        {
            0u
        };
        for (;;)
        {
            luna::pal::u64 got = 0ull;
            st = luna::pal::read_file(src_fh, buf, sizeof(buf), got);
            if (!luna::pal::pal_ok(st))
            {
                (void)luna::pal::close_file(src_fh);
                (void)luna::pal::close_file(dst_fh);
                ec = luna::fs_detail::pal_status_to_ec(st);
                return false;
            }
            if (got == 0ull)
            {
                break;
            }
            luna::pal::u64 put = 0ull;
            st = luna::pal::write_file(dst_fh, buf, got, put);
            if (!luna::pal::pal_ok(st) || put != got)
            {
                (void)luna::pal::close_file(src_fh);
                (void)luna::pal::close_file(dst_fh);
                ec = luna::fs_detail::pal_status_to_ec(st);
                return false;
            }
        }
        (void)luna::pal::close_file(src_fh);
        (void)luna::pal::close_file(dst_fh);
        ec.clear();
        return true;
    }

    inline auto copy_file(path const& from, path const& to, error_code& ec) -> bool
    {
        return copy_file(from, to, copy_options::none, ec);
    }

    inline auto copy_file(path const& from, path const& to, copy_options options = copy_options::none) -> bool
    {
        error_code ec;
        bool const ok = copy_file(from, to, options, ec);
        if (ec)
        {
            throw filesystem_error("copy_file", from, to, ec);
        }
        return ok;
    }

    [[nodiscard]] inline auto equivalent(path const& p1, path const& p2, error_code& ec) -> bool
    {
        path c1 = canonical(p1, ec);
        if (ec)
        {
            return false;
        }
        path c2 = canonical(p2, ec);
        if (ec)
        {
            return false;
        }
        return c1 == c2;
    }

    [[nodiscard]] inline auto equivalent(path const& p1, path const& p2) -> bool
    {
        error_code ec;
        bool const eq = equivalent(p1, p2, ec);
        if (ec)
        {
            throw filesystem_error("equivalent", p1, p2, ec);
        }
        return eq;
    }

    [[nodiscard]] inline auto space(path const&, error_code& ec) noexcept -> space_info
    {
        ec.clear();
        space_info si;
        si.capacity = 1099511627776ull;
        si.free = 549755813888ull;
        si.available = 549755813888ull;
        return si;
    }

    [[nodiscard]] inline auto space(path const& p) -> space_info
    {
        error_code ec;
        return space(p, ec);
    }

    // === directory_entry & iterators ===

    class directory_entry
    {
      public:

        directory_entry() noexcept = default;

        explicit directory_entry(filesystem::path const& p)
            : path_(p)
        {
            refresh();
        }

        directory_entry(filesystem::path const& p, error_code& ec)
            : path_(p)
        {
            refresh(ec);
        }

        void assign(filesystem::path const& p)
        {
            path_ = p;
            refresh();
        }

        void replace_filename(filesystem::path const& p)
        {
            path_.replace_filename(p);
            refresh();
        }

        void refresh()
        {
            error_code ec;
            refresh(ec);
            if (ec)
            {
                throw filesystem_error("directory_entry::refresh", path_, ec);
            }
        }

        void refresh(error_code& ec) noexcept
        {
            status_ = filesystem::status(path_, ec);
        }

        [[nodiscard]] auto path() const noexcept -> filesystem::path const&
        {
            return path_;
        }

        [[nodiscard]] operator filesystem::path const&() const noexcept
        {
            return path_;
        }

        [[nodiscard]] auto exists() const -> bool
        {
            return filesystem::exists(status_);
        }

        [[nodiscard]] auto is_regular_file() const -> bool
        {
            return filesystem::is_regular_file(status_);
        }

        [[nodiscard]] auto is_directory() const -> bool
        {
            return filesystem::is_directory(status_);
        }

        [[nodiscard]] auto is_symlink() const -> bool
        {
            return filesystem::is_symlink(status_);
        }

        [[nodiscard]] auto file_size() const -> uintmax_t
        {
            return filesystem::file_size(path_);
        }

        [[nodiscard]] auto last_write_time() const -> file_time_type
        {
            return filesystem::last_write_time(path_);
        }

        [[nodiscard]] auto status() const -> file_status
        {
            return status_;
        }

        [[nodiscard]] auto symlink_status() const -> file_status
        {
            return status_;
        }

        [[nodiscard]] friend auto operator==(
            directory_entry const& a,
            directory_entry const& b
        ) noexcept -> bool
        {
            return a.path_ == b.path_;
        }

      private:

        filesystem::path path_;
        file_status status_;
    };

    class directory_iterator
    {
      public:

        using value_type = directory_entry;
        using difference_type = ptrdiff_t;
        using pointer = directory_entry const*;
        using reference = directory_entry const&;
        using iterator_category = input_iterator_tag;

        directory_iterator() noexcept = default;

        explicit directory_iterator(path const& p)
            : directory_iterator(p, directory_options::none)
        {
        }

        directory_iterator(path const& p, directory_options opts)
        {
            error_code ec;
            init(p, opts, ec);
            if (ec)
            {
                throw filesystem_error("directory_iterator", p, ec);
            }
        }

        directory_iterator(path const& p, error_code& ec)
            : directory_iterator(p, directory_options::none, ec)
        {
        }

        directory_iterator(path const& p, directory_options opts, error_code& ec)
        {
            init(p, opts, ec);
        }

        [[nodiscard]] auto operator*() const noexcept -> reference
        {
            return (*entries_)[idx_];
        }

        [[nodiscard]] auto operator->() const noexcept -> pointer
        {
            return &(*entries_)[idx_];
        }

        auto operator++() -> directory_iterator&
        {
            if (entries_ && idx_ + 1u < entries_->size())
            {
                ++idx_;
            }
            else
            {
                entries_.reset();
                idx_ = 0u;
            }
            return *this;
        }

        auto increment(error_code& ec) -> directory_iterator&
        {
            ec.clear();
            return ++(*this);
        }

        [[nodiscard]] friend auto operator==(
            directory_iterator const& a,
            directory_iterator const& b
        ) noexcept -> bool
        {
            return a.entries_ == b.entries_ && a.idx_ == b.idx_;
        }

      private:

        void init(path const& p, directory_options opts, error_code& ec)
        {
            struct dir_ctx
            {
                path const* base = nullptr;
                vector<directory_entry>* out = nullptr;
            };
            auto vec = make_shared<vector<directory_entry>>();
            dir_ctx ctx;
            ctx.base = &p;
            ctx.out = vec.get();
            luna::pal::pal_status const st = luna::pal::list_dir(
                p.c_str(),
                [](luna::pal::dir_entry const& entry, void* c) noexcept -> bool
                {
                    auto* dc = static_cast<dir_ctx*>(c);
                    string_view const nm(entry.name, entry.name_len);
                    if (nm != "." && nm != "..")
                    {
                        error_code dec;
                        dc->out->push_back(directory_entry(*dc->base / path(nm), dec));
                    }
                    return true;
                },
                &ctx
            );
            if (!luna::pal::pal_ok(st))
            {
                if ((opts & directory_options::skip_permission_denied) != directory_options::none
                    && st == luna::pal::pal_status::access_denied)
                {
                    ec.clear();
                    return;
                }
                ec = luna::fs_detail::pal_status_to_ec(st);
                return;
            }
            ec.clear();
            if (!vec->empty())
            {
                entries_ = move(vec);
                idx_ = 0u;
            }
        }

        shared_ptr<vector<directory_entry>> entries_;
        size_t idx_ = 0u;
    };

    [[nodiscard]] inline auto begin(directory_iterator iter) noexcept -> directory_iterator
    {
        return iter;
    }

    [[nodiscard]] inline auto end(directory_iterator) noexcept -> directory_iterator
    {
        return directory_iterator();
    }

    class recursive_directory_iterator
    {
      public:

        using value_type = directory_entry;
        using difference_type = ptrdiff_t;
        using pointer = directory_entry const*;
        using reference = directory_entry const&;
        using iterator_category = input_iterator_tag;

        recursive_directory_iterator() noexcept = default;

        explicit recursive_directory_iterator(path const& p)
            : recursive_directory_iterator(p, directory_options::none)
        {
        }

        recursive_directory_iterator(path const& p, directory_options opts)
            : opts_(opts)
        {
            error_code ec;
            push_dir(p, ec);
            if (ec)
            {
                throw filesystem_error("recursive_directory_iterator", p, ec);
            }
        }

        recursive_directory_iterator(path const& p, error_code& ec)
            : recursive_directory_iterator(p, directory_options::none, ec)
        {
        }

        recursive_directory_iterator(path const& p, directory_options opts, error_code& ec)
            : opts_(opts)
        {
            push_dir(p, ec);
        }

        [[nodiscard]] auto operator*() const noexcept -> reference
        {
            return *stack_->back();
        }

        [[nodiscard]] auto operator->() const noexcept -> pointer
        {
            return &(*stack_->back());
        }

        [[nodiscard]] auto depth() const noexcept -> int
        {
            return stack_ ? static_cast<int>(stack_->size()) - 1 : 0;
        }

        [[nodiscard]] auto recursion_pending() const noexcept -> bool
        {
            return pending_;
        }

        void disable_recursion_pending() noexcept
        {
            pending_ = false;
        }

        void pop()
        {
            if (stack_ && !stack_->empty())
            {
                stack_->pop_back();
                if (!stack_->empty())
                {
                    advance_top();
                }
                else
                {
                    stack_.reset();
                }
            }
        }

        auto operator++() -> recursive_directory_iterator&
        {
            error_code ec;
            return increment(ec);
        }

        auto increment(error_code& ec) -> recursive_directory_iterator&
        {
            ec.clear();
            if (!stack_ || stack_->empty())
            {
                return *this;
            }
            bool const go_down = pending_ && stack_->back()->is_directory();
            pending_ = true;
            if (go_down)
            {
                directory_iterator sub(stack_->back()->path(), opts_, ec);
                if (!ec && sub != directory_iterator())
                {
                    stack_->push_back(move(sub));
                    return *this;
                }
                ec.clear();
            }
            advance_top();
            return *this;
        }

        [[nodiscard]] friend auto operator==(
            recursive_directory_iterator const& a,
            recursive_directory_iterator const& b
        ) noexcept -> bool
        {
            return a.stack_ == b.stack_;
        }

      private:

        void push_dir(path const& p, error_code& ec)
        {
            directory_iterator it(p, opts_, ec);
            if (!ec && it != directory_iterator())
            {
                stack_ = make_shared<vector<directory_iterator>>();
                stack_->push_back(move(it));
            }
        }

        void advance_top()
        {
            while (stack_ && !stack_->empty())
            {
                ++stack_->back();
                if (stack_->back() != directory_iterator())
                {
                    return;
                }
                stack_->pop_back();
            }
            stack_.reset();
        }

        shared_ptr<vector<directory_iterator>> stack_;
        directory_options opts_ = directory_options::none;
        bool pending_ = true;
    };

    [[nodiscard]] inline auto begin(recursive_directory_iterator iter) noexcept -> recursive_directory_iterator
    {
        return iter;
    }

    [[nodiscard]] inline auto end(recursive_directory_iterator) noexcept -> recursive_directory_iterator
    {
        return recursive_directory_iterator();
    }

    [[nodiscard]] inline auto is_empty(path const& p, error_code& ec) -> bool
    {
        file_status const s = status(p, ec);
        if (ec)
        {
            return false;
        }
        if (is_directory(s))
        {
            return directory_iterator(p, ec) == directory_iterator();
        }
        return file_size(p, ec) == 0u;
    }

    [[nodiscard]] inline auto is_empty(path const& p) -> bool
    {
        error_code ec;
        bool const res = is_empty(p, ec);
        if (ec)
        {
            throw filesystem_error("is_empty", p, ec);
        }
        return res;
    }
}

export namespace std
{
    namespace fs = filesystem;

    template <>
    struct hash<filesystem::path>
    {
        [[nodiscard]] auto operator()(filesystem::path const& p) const noexcept -> size_t
        {
            return filesystem::hash_value(p);
        }
    };

    // P2845R8: Formatting of std::filesystem::path
    template <>
    struct formatter<filesystem::path, char>
    {
        formatter<string_view, char> base;

        constexpr auto parse(format_parse_context& ctx) -> format_parse_context::iterator
        {
            return base.parse(ctx);
        }

        auto format(filesystem::path const& p, format_context& ctx) const -> format_context::iterator
        {
            return base.format(string_view(p.native()), ctx);
        }
    };
}
