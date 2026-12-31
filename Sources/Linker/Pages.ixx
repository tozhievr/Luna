/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Linker.Slots;
export import pal.io;

export namespace luna::link
{
    constexpr Index page_bytes = 16384;

    struct Page
    {
        Index start;
        char data[page_bytes];
    };

    struct Pages
    {
        pal::file_handle file;
        Index length;
        Page cache[8];
        bool failed;
        char name[1025];

        auto Fits(Word at, Word size) noexcept -> bool
        {
            return at <= length && size <= length - at;
        }

        auto Get(Index at, unsigned n = 4) noexcept -> Word
        {
            Word x = 0;
            for (unsigned i = n; i; --i)
                x = (x << 8) | this->At(at + i - 1);
            return x;
        }

        auto Open(char (&path)[4096]) noexcept -> bool
        {
            pal::open_flags flags{};
            flags.read = true;
            if (!pal::pal_ok(pal::open_file(path, flags, file))) return false;
            Word size = 0;
            if (!pal::pal_ok(pal::file_size(file, size)) || size > 0xffffffffull)
            {
                (void)pal::close_file(file);
                return false;
            }
            length = static_cast<Index>(size);
            for (Index i = 0; i < 8; ++i) cache[i].start = missing;
            failed = false;
            return true;
        }

        auto Close() noexcept -> bool
        {
            return pal::pal_ok(pal::close_file(file)) && !failed;
        }

        auto At(Index pos) noexcept -> unsigned
        {
            if (pos >= length || failed)
            {
                failed = true;
                return 0;
            }
            Index index = pos / page_bytes;
            auto& page = cache[index % 8];
            Index base = index * page_bytes;
            if (page.start != base)
            {
                Word got = 0;
                Index n = length - base;
                if (n > page_bytes) n = page_bytes;
                if (!pal::pal_ok(pal::read_file_at(file, base, page.data, n, got)) || got != n)
                {
                    failed = true;
                    return 0;
                }
                page.start = base;
            }
            return static_cast<unsigned char>(page.data[pos - base]);
        }
    };
}
