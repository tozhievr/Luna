export module light.driver.cache;

import light.driver.files;
import std;
import light.driver.options;

export namespace light::driver
{
    namespace detail
    {
        struct StdlibDirStamp
        {
            std::string  dir_path;
            std::int64_t mtime_ticks = -1;
        };

        struct StdlibIndexEntry
        {
            std::string   path;
            std::uint64_t size        = 0;
            std::int64_t  mtime_ticks = 0;
            ModuleDepInfo dep{};
        };

        struct StdlibIndexSnapshot
        {
            bool                          has_disk_std      = false;
            bool                          has_disk_std_meta = false;
            std::vector<StdlibDirStamp>   dirs;
            std::vector<StdlibIndexEntry> entries;
            std::unordered_map<std::string, std::string> mod_files;
            std::unordered_map<std::string, std::string> implicit_names;
            std::unordered_map<std::string, std::vector<std::string>>
                                                           mod_impl_files;
            std::vector<std::string>                       runtime_cpp_files;
            std::unordered_set<std::string>                stdlib_paths;
            std::unordered_map<std::string, ModuleDepInfo> dep_by_path;
        };

        [[nodiscard]] inline std::filesystem::path stdlib_cache_dir()
        {
            if (char const* env = std::getenv("LUNAC_CACHE_DIR"); env && *env)
            {
                return std::filesystem::path(env);
            }
            std::error_code ec;
            auto            tmp = std::filesystem::temp_directory_path(ec);
            if (!ec && !tmp.empty())
            {
                return tmp / "lunac_cache";
            }
            return std::filesystem::path(".lunac_cache");
        }

        [[nodiscard]] inline std::int64_t path_mtime_ticks(
            std::filesystem::path const& p,
            std::error_code&             ec
        ) noexcept
        {
            auto const ft = std::filesystem::last_write_time(p, ec);
            if (ec)
            {
                return -1;
            }
            return static_cast<std::int64_t>(ft.time_since_epoch().count());
        }

        [[nodiscard]] inline bool validate_stdlib_snapshot(
            StdlibIndexSnapshot const&   snap,
            std::filesystem::path const& stdlib_root
        )
        {
            std::error_code ec;
            bool const      has_std_file =
                std::filesystem::exists(stdlib_root / "std.ixx", ec)
                && std::filesystem::is_regular_file(
                    stdlib_root / "std.ixx",
                    ec
                );
            if (has_std_file != snap.has_disk_std)
            {
                return false;
            }

            for (auto const& d : snap.dirs)
            {
                std::filesystem::path dp(d.dir_path);
                bool const            exists_now =
                    std::filesystem::exists(dp, ec)
                    && std::filesystem::is_directory(dp, ec);
                if (!exists_now)
                {
                    if (d.mtime_ticks != -1)
                    {
                        return false;
                    }
                    continue;
                }
                if (d.mtime_ticks == -1)
                {
                    return false;
                }
                if (path_mtime_ticks(dp, ec) != d.mtime_ticks)
                {
                    return false;
                }
            }
            for (auto const& e : snap.entries)
            {
                std::filesystem::path ep(e.path);
                if (!std::filesystem::exists(ep, ec)
                    || !std::filesystem::is_regular_file(ep, ec))
                {
                    return false;
                }
                auto const sz = std::filesystem::file_size(ep, ec);
                if (ec || sz != e.size)
                {
                    return false;
                }
                if (path_mtime_ticks(ep, ec) != e.mtime_ticks)
                {
                    return false;
                }
            }
            return true;
        }

        inline bool save_stdlib_snapshot(
            std::filesystem::path const& cache_file,
            StdlibIndexSnapshot const&   snap
        )
        {
            std::vector<std::uint8_t> buf;
            auto                      push_u8 = [&](std::uint8_t v)
            {
                buf.push_back(v);
            };
            auto push_u32 = [&](std::uint32_t v)
            {
                for (int i = 0; i < 4; ++i)
                {
                    buf.push_back(
                        static_cast<std::uint8_t>((v >> (8 * i)) & 0xffu)
                    );
                }
            };
            auto push_u64 = [&](std::uint64_t v)
            {
                for (int i = 0; i < 8; ++i)
                {
                    buf.push_back(
                        static_cast<std::uint8_t>((v >> (8 * i)) & 0xffu)
                    );
                }
            };
            auto push_i64 = [&](std::int64_t v)
            {
                push_u64(static_cast<std::uint64_t>(v));
            };
            auto push_str = [&](std::string_view s)
            {
                push_u32(static_cast<std::uint32_t>(s.size()));
                buf.insert(buf.end(), s.begin(), s.end());
            };

            static constexpr char kMagic[8] =
                {'L', 'S', 'I', 'D', 'X', '0', '0', '4'};
            buf.insert(buf.end(), kMagic, kMagic + 8);
            push_u8(snap.has_disk_std ? 1u : 0u);
            push_u8(snap.has_disk_std_meta ? 1u : 0u);

            push_u32(static_cast<std::uint32_t>(snap.dirs.size()));
            for (auto const& d : snap.dirs)
            {
                push_str(d.dir_path);
                push_i64(d.mtime_ticks);
            }

            push_u32(static_cast<std::uint32_t>(snap.entries.size()));
            for (auto const& e : snap.entries)
            {
                push_str(e.path);
                push_u64(e.size);
                push_i64(e.mtime_ticks);
                push_str(e.dep.provides);
                push_u8(e.dep.is_interface ? 1u : 0u);
                push_u8(e.dep.is_partition ? 1u : 0u);
                push_u32(static_cast<std::uint32_t>(e.dep.imports.size()));
                for (auto const& imp : e.dep.imports)
                {
                    push_str(imp);
                }
                push_u32(
                    static_cast<std::uint32_t>(e.dep.exported_imports.size())
                );
                for (auto const& eimp : e.dep.exported_imports)
                {
                    push_str(eimp);
                }
                push_u64(e.dep.content_hash);
            }

            push_u32(static_cast<std::uint32_t>(snap.mod_files.size()));
            for (auto const& [k, v] : snap.mod_files)
            {
                push_str(k);
                push_str(v);
            }

            push_u32(static_cast<std::uint32_t>(snap.stdlib_paths.size()));
            for (auto const& p : snap.stdlib_paths)
            {
                push_str(p);
            }

            push_u32(static_cast<std::uint32_t>(snap.mod_impl_files.size()));
            for (auto const& [k, vec] : snap.mod_impl_files)
            {
                push_str(k);
                push_u32(static_cast<std::uint32_t>(vec.size()));
                for (auto const& p : vec)
                {
                    push_str(p);
                }
            }

            push_u32(static_cast<std::uint32_t>(snap.runtime_cpp_files.size()));
            for (auto const& p : snap.runtime_cpp_files)
            {
                push_str(p);
            }

            push_u32(static_cast<std::uint32_t>(snap.implicit_names.size()));
            for (auto const& [p, m] : snap.implicit_names)
            {
                push_str(p);
                push_str(m);
            }

            return write_file_bytes(cache_file.string(), buf);
        }

        inline bool load_stdlib_snapshot(
            std::filesystem::path const& cache_file,
            StdlibIndexSnapshot&         out
        )
        {
            std::vector<std::uint8_t> buf;
            if (!read_file_bytes(cache_file.string(), buf) || buf.size() < 10)
            {
                return false;
            }
            static constexpr char kMagic[8] =
                {'L', 'S', 'I', 'D', 'X', '0', '0', '4'};
            if (!std::equal(
                    kMagic,
                    kMagic + 8,
                    reinterpret_cast<char const*>(buf.data())
                ))
            {
                return false;
            }
            std::size_t pos  = 8;
            auto        need = [&](std::size_t n) -> bool
            {
                return n <= buf.size() - pos;
            };
            auto read_u8 = [&](std::uint8_t& v) -> bool
            {
                if (!need(1))
                {
                    return false;
                }
                v = buf[pos++];
                return true;
            };
            auto read_u32 = [&](std::uint32_t& v) -> bool
            {
                if (!need(4))
                {
                    return false;
                }
                v = 0;
                for (int i = 0; i < 4; ++i)
                {
                    v |= static_cast<std::uint32_t>(buf[pos++]) << (8 * i);
                }
                return true;
            };
            auto read_u64 = [&](std::uint64_t& v) -> bool
            {
                if (!need(8))
                {
                    return false;
                }
                v = 0;
                for (int i = 0; i < 8; ++i)
                {
                    v |= static_cast<std::uint64_t>(buf[pos++]) << (8 * i);
                }
                return true;
            };
            auto read_i64 = [&](std::int64_t& v) -> bool
            {
                std::uint64_t u = 0;
                if (!read_u64(u))
                {
                    return false;
                }
                v = static_cast<std::int64_t>(u);
                return true;
            };
            auto read_str = [&](std::string& s) -> bool
            {
                std::uint32_t len = 0;
                if (!read_u32(len) || !need(len))
                {
                    return false;
                }
                s.assign(reinterpret_cast<char const*>(buf.data() + pos), len);
                pos += len;
                return true;
            };

            std::uint8_t b1 = 0, b2 = 0;
            if (!read_u8(b1) || !read_u8(b2))
            {
                return false;
            }
            out.has_disk_std      = (b1 != 0);
            out.has_disk_std_meta = (b2 != 0);

            std::uint32_t ndirs = 0;
            if (!read_u32(ndirs) || ndirs > 4096)
            {
                return false;
            }
            out.dirs.resize(ndirs);
            for (std::uint32_t i = 0; i < ndirs; ++i)
            {
                if (!read_str(out.dirs[i].dir_path)
                    || !read_i64(out.dirs[i].mtime_ticks))
                {
                    return false;
                }
            }

            std::uint32_t nentries = 0;
            if (!read_u32(nentries) || nentries > 16'384)
            {
                return false;
            }
            out.entries.resize(nentries);
            for (std::uint32_t i = 0; i < nentries; ++i)
            {
                auto& e = out.entries[i];
                if (!read_str(e.path) || !read_u64(e.size)
                    || !read_i64(e.mtime_ticks))
                {
                    return false;
                }
                e.dep.source_path  = e.path;
                std::uint8_t iface = 0, part = 0;
                if (!read_str(e.dep.provides) || !read_u8(iface)
                    || !read_u8(part))
                {
                    return false;
                }
                e.dep.is_interface = (iface != 0);
                e.dep.is_partition = (part != 0);
                std::uint32_t nimp = 0;
                if (!read_u32(nimp) || nimp > 4096)
                {
                    return false;
                }
                e.dep.imports.resize(nimp);
                for (std::uint32_t j = 0; j < nimp; ++j)
                {
                    if (!read_str(e.dep.imports[j]))
                    {
                        return false;
                    }
                }
                std::uint32_t neimp = 0;
                if (!read_u32(neimp) || neimp > 4096)
                {
                    return false;
                }
                e.dep.exported_imports.resize(neimp);
                for (std::uint32_t j = 0; j < neimp; ++j)
                {
                    if (!read_str(e.dep.exported_imports[j]))
                    {
                        return false;
                    }
                }
                if (!read_u64(e.dep.content_hash))
                {
                    return false;
                }
                out.dep_by_path.try_emplace(e.path, e.dep);
            }

            std::uint32_t nmod = 0;
            if (!read_u32(nmod) || nmod > 16'384)
            {
                return false;
            }
            for (std::uint32_t i = 0; i < nmod; ++i)
            {
                std::string k, v;
                if (!read_str(k) || !read_str(v))
                {
                    return false;
                }
                out.mod_files.try_emplace(std::move(k), std::move(v));
            }

            std::uint32_t nsp = 0;
            if (!read_u32(nsp) || nsp > 16'384)
            {
                return false;
            }
            for (std::uint32_t i = 0; i < nsp; ++i)
            {
                std::string p;
                if (!read_str(p))
                {
                    return false;
                }
                out.stdlib_paths.insert(std::move(p));
            }

            std::uint32_t nimpl = 0;
            if (!read_u32(nimpl) || nimpl > 16'384)
            {
                return false;
            }
            for (std::uint32_t i = 0; i < nimpl; ++i)
            {
                std::string   k;
                std::uint32_t cnt = 0;
                if (!read_str(k) || !read_u32(cnt) || cnt > 4096)
                {
                    return false;
                }
                auto& vec = out.mod_impl_files[std::move(k)];
                vec.resize(cnt);
                for (std::uint32_t j = 0; j < cnt; ++j)
                {
                    if (!read_str(vec[j]))
                    {
                        return false;
                    }
                }
            }

            std::uint32_t nrt = 0;
            if (!read_u32(nrt) || nrt > 4096)
            {
                return false;
            }
            out.runtime_cpp_files.resize(nrt);
            for (std::uint32_t i = 0; i < nrt; ++i)
            {
                if (!read_str(out.runtime_cpp_files[i]))
                {
                    return false;
                }
            }

            std::uint32_t nimp_names = 0;
            if (!read_u32(nimp_names) || nimp_names > 16'384)
            {
                return false;
            }
            for (std::uint32_t i = 0; i < nimp_names; ++i)
            {
                std::string p, m;
                if (!read_str(p) || !read_str(m))
                {
                    return false;
                }
                out.implicit_names.try_emplace(std::move(p), std::move(m));
            }
            return pos == buf.size();
        }
    }  // namespace detail
}  // namespace light::driver
