// Independent, bounded LBMI blocks. No platform compression runtime required.
export module light.driver.blocks;
import std;

export namespace light::driver::blocks
{
    // A raw block has stored size == decoded size. Otherwise a low tag
    // starts 1..128 literals, a high tag copies 4..131 bytes from the last
    // 65535 bytes. Matches may overlap, e.g. repeated spaces.
    inline std::string pack(std::string_view input)
    {
        if (input.size() < 8) return std::string(input);
        std::vector<std::uint32_t> table(65536);
        std::string out;
        std::size_t start{};
        auto literals = [&](std::size_t end) {
            while (start < end)
            {
                auto length = std::min<std::size_t>(128, end - start);
                out.push_back(static_cast<char>(length - 1));
                out.append(input.substr(start, length));
                start += length;
            }
        };
        for (std::size_t i = 0; i + 4 <= input.size();)
        {
            std::uint32_t word{};
            for (unsigned j = 0; j < 4; ++j)
                word = (word << 8) | static_cast<unsigned char>(input[i+j]);
            auto& slot = table[(word * 2654435761u) >> 16];
            auto prev = std::exchange(slot, static_cast<std::uint32_t>(i));
            auto distance = i - prev;
            if (!distance || distance > 65535 || input.substr(prev, 4) != input.substr(i, 4))
            {
                ++i;
                continue;
            }
            literals(i);
            std::size_t n = 4;
            while (n < 131 && i + n < input.size() && input[i+n] == input[prev+n]) ++n;
            out.push_back(static_cast<char>(128 + n - 4));
            out.push_back(static_cast<char>(distance));
            out.push_back(static_cast<char>(distance >> 8));
            i += n;
            start = i;
        }
        literals(input.size());
        if (out.size() >= input.size()) return std::string(input);
        return out;
    }

    inline bool unpack(std::string_view input, std::size_t size, std::string& out)
    {
        if (input.size() == size)
        {
            out.assign(input);
            return true;
        }
        if (input.size() > size || size > 44 * input.size()) return false;
        out.clear();
        out.reserve(size);
        while (!input.empty())
        {
            auto tag = static_cast<unsigned char>(input.front());
            input.remove_prefix(1);
            if (tag < 128)
            {
                std::size_t n = tag + 1;
                if (input.size() < n || n > size - out.size()) return false;
                out.append(input.substr(0, n));
                input.remove_prefix(n);
            }
            else
            {
                std::size_t n = tag - 128 + 4;
                if (input.size() < 2 || n > size - out.size()) return false;
                std::size_t distance = static_cast<unsigned char>(input[0])
                    | (unsigned(static_cast<unsigned char>(input[1])) << 8);
                if (!distance || distance > out.size()) return false;
                input.remove_prefix(2);
                while (n--) out.push_back(out[out.size() - distance]);
            }
        }
        return out.size() == size;
    }
}
