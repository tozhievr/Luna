export module light.driver.files;

import std;
import light.driver.options;

export namespace light::driver
{
    namespace detail
    {
        [[nodiscard]] inline InputKind detect_input_kind(
            InputUnit const& unit
        ) noexcept
        {
            if (unit.kind != InputKind::Auto)
            {
                return unit.kind;
            }
            if (!unit.binary_bytes.empty())
            {
                return InputKind::Bitcode;
            }
            std::string_view const n = unit.name;
            if (n.ends_with(".lmir") || n.ends_with(".bc"))
            {
                return InputKind::Bitcode;
            }
            if (n.ends_with(".mir"))
            {
                return InputKind::Mir;
            }
            return InputKind::Cpp;
        }

        [[nodiscard]] inline bool read_file_text(
            std::string_view path,
            std::string&     out
        )
        {
            std::ifstream f(
                std::filesystem::path(path),
                std::ios::binary | std::ios::ate
            );
            if (!f)
            {
                return false;
            }
            auto const sz = f.tellg();
            if (sz < 0)
            {
                return false;
            }
            out.resize(static_cast<std::size_t>(sz));
            f.seekg(0);
            if (sz > 0)
            {
                f.read(out.data(), sz);
            }
            return static_cast<bool>(f);
        }

        [[nodiscard]] inline bool read_file_bytes(
            std::string_view           path,
            std::vector<std::uint8_t>& out
        )
        {
            std::ifstream f(
                std::filesystem::path(path),
                std::ios::binary | std::ios::ate
            );
            if (!f)
            {
                return false;
            }
            auto const sz = f.tellg();
            if (sz < 0)
            {
                return false;
            }
            out.resize(static_cast<std::size_t>(sz));
            f.seekg(0);
            if (sz > 0)
            {
                f.read(reinterpret_cast<char*>(out.data()), sz);
            }
            return static_cast<bool>(f);
        }

        [[nodiscard]] inline bool write_file_bytes(
            std::string_view              path,
            std::span<std::uint8_t const> data
        )
        {
            std::filesystem::path p(path);
            if (p.has_parent_path())
            {
                std::error_code ec;
                std::filesystem::create_directories(p.parent_path(), ec);
            }
            std::ofstream f(p, std::ios::binary | std::ios::trunc);
            if (!f)
            {
                return false;
            }
            if (!data.empty())
            {
                f.write(
                    reinterpret_cast<char const*>(data.data()),
                    static_cast<std::streamsize>(data.size())
                );
            }
            return static_cast<bool>(f);
        }

    }  // namespace detail
}  // namespace light::driver
