/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Workspace;

export namespace luna::native
{
    // LBMI v3 stores each source/recipe independently. Equal lengths mean
    // raw data. A back reference can copy bytes it has just produced.
    auto UnpackBlock(const Byte* input, Id stored, char* output, Id raw) noexcept -> bool
    {
        if (stored == raw)
        {
            if (output)
                for (Id i = 0; i < raw; ++i) output[i] = static_cast<char>(input[i]);
            return true;
        }
        if (stored > raw || raw > 44ull * stored) return false;
        Id read = 0;
        Id written = 0;
        while (read < stored)
        {
            Id tag = input[read++];
            Id n = tag < 128 ? tag + 1 : tag - 124;
            if (n > raw - written) return false;
            if (tag < 128)
            {
                if (n > stored - read) return false;
                if (output)
                    for (Id i = 0; i < n; ++i) output[written + i] = static_cast<char>(input[read + i]);
                read += n;
            }
            else
            {
                if (stored - read < 2) return false;
                Id back = input[read] | (static_cast<Id>(input[read + 1]) << 8);
                read += 2;
                if (!back || back > written) return false;
                if (output)
                    for (Id i = 0; i < n; ++i) output[written + i] = output[written + i - back];
            }
            written += n;
        }
        return written == raw;
    }

    auto LiteralBytes(const char* text, Id begin, Id end, Byte* out, Id size, Id& at) noexcept -> bool
    {
        while (begin < end)
        {
            Id n = end - begin;
            if (n > 128) n = 128;
            if (size - at <= n) return false;
            out[at++] = static_cast<Byte>(n - 1);
            for (Id i = 0; i < n; ++i) out[at++] = static_cast<Byte>(text[begin++]);
        }
        return true;
    }

    auto TryPack(const char* text, Id size, Byte* out, Id* table) noexcept -> Id
    {
        if (size < 8) return size;
        for (Id i = 0; i < 65536; ++i) table[i] = 0;
        Id at = 0;
        Id begin = 0;
        Id pos = 0;
        while (size - pos >= 4)
        {
            Id key = 0;
            for (Id j = 0; j < 4; ++j) key = (key << 8) | static_cast<Byte>(text[pos + j]);
            Id hash = key * 2654435761u;
            Id slot = hash >> 16;
            Id prev = table[slot];
            table[slot] = pos;
            Id back = pos - prev;
            if (!back || back > 65535 || !Same(text + prev, text + pos, 4))
            {
                ++pos;
                continue;
            }
            if (!LiteralBytes(text, begin, pos, out, size, at) || size - at < 3) return size;
            Id n = 4;
            while (n < 131 && n < size - pos && text[prev + n] == text[pos + n]) ++n;
            out[at++] = static_cast<Byte>(124 + n);
            out[at++] = static_cast<Byte>(back);
            out[at++] = static_cast<Byte>(back >> 8);
            pos += n;
            begin = pos;
        }
        if (!LiteralBytes(text, begin, size, out, size, at)) return size;
        return at;
    }

    auto PackBlock(const char* text, Id size, Byte* out, Id* table) noexcept -> Id
    {
        Id stored = TryPack(text, size, out, table);
        if (stored == size)
            for (Id i = 0; i < size; ++i) out[i] = static_cast<Byte>(text[i]);
        return stored;
    }
}
