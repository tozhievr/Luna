/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.slice;
export import Vela.Wire;
export import Vela.Crypto;

export namespace luna
{
    // All fields are little endian. The on-disk format contains no host
    // pointers, object representations or allocator-dependent padding.
    struct CacheWire
    {
        using Byte = next::vela::u8;
        using Digest = next::vela::Digest32;
        Buffer bytes;
        unsigned pos = 0;
        bool failed = false;

        auto Take(unsigned count) noexcept -> unsigned
        {
            if (failed || count > bytes.size() - pos)
            {
                failed = true;
                return 0;
            }
            unsigned start = pos;
            pos += count;
            return start;
        }

        auto Put(unsigned value) noexcept -> void
        {
            auto start = Take(4);
            if (!failed) next::vela::wr_u32_le(reinterpret_cast<Byte*>(&bytes[start]), value);
        }

        auto Patch(unsigned offset, unsigned value) noexcept -> void
        {
            if (failed || offset > pos || pos - offset < 4)
            {
                failed = true;
                return;
            }
            next::vela::wr_u32_le(reinterpret_cast<Byte*>(&bytes[offset]), value);
        }

        auto Get() noexcept -> unsigned
        {
            auto start = Take(4);
            if (failed) return 0;
            return next::vela::rd_u32_le(reinterpret_cast<const Byte*>(&bytes[start]));
        }

        auto Copy(const char* source, unsigned length) noexcept -> void
        {
            auto start = Take(length);
            if (failed) return;
            for (unsigned i = 0; i < length; ++i) bytes[start + i] = source[i];
        }

        auto Hash(unsigned length) const noexcept -> Digest
        {
            return next::vela::crypto::sha256(next::vela::StrView{&bytes[0], length});
        }

        auto Matches(unsigned offset, const Digest& digest) const noexcept -> bool
        {
            if (offset > bytes.size() || bytes.size() - offset < 32) return false;
            return next::vela::crypto::ct_eq(reinterpret_cast<const Byte*>(&bytes[offset]), digest.bytes, 32);
        }
    };
}
