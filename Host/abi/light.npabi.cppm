export module light.npabi;

import std;

// BLAKE3 (unkeyed), reference algorithm. Used only for the WinX64 ABI
// fingerprint.
export namespace npabi_hash
{

    constexpr std::uint32_t kBlake3Iv[8] = {
        0x6A09E667u,
        0xBB67AE85u,
        0x3C6EF372u,
        0xA54FF53Au,
        0x510E527Fu,
        0x9B05688Cu,
        0x1F83D9ABu,
        0x5BE0CD19u,
    };

    constexpr unsigned kBlake3ChunkStart = 1u << 0;
    constexpr unsigned kBlake3ChunkEnd   = 1u << 1;
    constexpr unsigned kBlake3Parent     = 1u << 2;
    constexpr unsigned kBlake3Root       = 1u << 3;
    constexpr int      kBlake3BlockLen   = 64;
    constexpr int      kBlake3ChunkLen   = 1024;
    constexpr int      kBlake3MsgPerm[16] =
        {2, 6, 3, 10, 7, 0, 4, 13, 1, 11, 12, 5, 9, 14, 15, 8};

    constexpr std::uint32_t blake3Rotr(std::uint32_t x, unsigned n) noexcept
    {
        return (x >> n) | (x << ((32u - n) & 31u));
    }

    constexpr void blake3G(
        std::uint32_t (&s)[16],
        int           a,
        int           b,
        int           c,
        int           d,
        std::uint32_t mx,
        std::uint32_t my
    ) noexcept
    {
        s[a] = s[a] + s[b] + mx;
        s[d] = blake3Rotr(s[d] ^ s[a], 16);
        s[c] = s[c] + s[d];
        s[b] = blake3Rotr(s[b] ^ s[c], 12);
        s[a] = s[a] + s[b] + my;
        s[d] = blake3Rotr(s[d] ^ s[a], 8);
        s[c] = s[c] + s[d];
        s[b] = blake3Rotr(s[b] ^ s[c], 7);
    }

    constexpr void blake3Round(
        std::uint32_t (&s)[16],
        std::uint32_t const (&m)[16]
    ) noexcept
    {
        blake3G(s, 0, 4, 8, 12, m[0], m[1]);
        blake3G(s, 1, 5, 9, 13, m[2], m[3]);
        blake3G(s, 2, 6, 10, 14, m[4], m[5]);
        blake3G(s, 3, 7, 11, 15, m[6], m[7]);
        blake3G(s, 0, 5, 10, 15, m[8], m[9]);
        blake3G(s, 1, 6, 11, 12, m[10], m[11]);
        blake3G(s, 2, 7, 8, 13, m[12], m[13]);
        blake3G(s, 3, 4, 9, 14, m[14], m[15]);
    }

    constexpr void blake3Permute(std::uint32_t (&m)[16]) noexcept
    {
        std::uint32_t p[16]{};
        for (int i = 0; i < 16; ++i)
        {
            p[i] = m[kBlake3MsgPerm[i]];
        }
        for (int i = 0; i < 16; ++i)
        {
            m[i] = p[i];
        }
    }

    constexpr void blake3Compress(
        std::uint32_t const (&cv)[8],
        std::uint32_t const (&block_words)[16],
        std::uint64_t counter,
        std::uint32_t block_len,
        std::uint32_t flags,
        std::uint32_t (&out)[16]
    ) noexcept
    {
        out[0]  = cv[0];
        out[1]  = cv[1];
        out[2]  = cv[2];
        out[3]  = cv[3];
        out[4]  = cv[4];
        out[5]  = cv[5];
        out[6]  = cv[6];
        out[7]  = cv[7];
        out[8]  = kBlake3Iv[0];
        out[9]  = kBlake3Iv[1];
        out[10] = kBlake3Iv[2];
        out[11] = kBlake3Iv[3];
        out[12] = static_cast<std::uint32_t>(counter);
        out[13] = static_cast<std::uint32_t>(counter >> 32);
        out[14] = block_len;
        out[15] = flags;
        std::uint32_t block[16]{};
        for (int i = 0; i < 16; ++i)
        {
            block[i] = block_words[i];
        }
        for (int round = 0; round < 7; ++round)
        {
            blake3Round(out, block);
            if (round != 6)
            {
                blake3Permute(block);
            }
        }
        for (int i = 0; i < 8; ++i)
        {
            out[i] ^= out[i + 8];
            out[i + 8] ^= cv[i];
        }
    }

    constexpr void blake3WordsFromBlock(
        std::uint8_t const (&block)[64],
        std::uint32_t (&words)[16]
    ) noexcept
    {
        for (int i = 0; i < 16; ++i)
        {
            int const o = i * 4;
            words[i]    = static_cast<std::uint32_t>(block[o])
                          | (static_cast<std::uint32_t>(block[o + 1]) << 8)
                          | (static_cast<std::uint32_t>(block[o + 2]) << 16)
                          | (static_cast<std::uint32_t>(block[o + 3]) << 24);
        }
    }

    struct Blake3Output
    {
        std::uint32_t input_cv[8]{};
        std::uint32_t block_words[16]{};
        std::uint64_t counter   = 0;
        std::uint32_t block_len = 0;
        std::uint32_t flags     = 0;

        constexpr void chaining_value(std::uint32_t (&cv)[8]) const noexcept
        {
            std::uint32_t state[16]{};
            blake3Compress(
                input_cv,
                block_words,
                counter,
                block_len,
                flags,
                state
            );
            for (int i = 0; i < 8; ++i)
            {
                cv[i] = state[i];
            }
        }
    };

    struct Blake3Chunk
    {
        std::uint32_t cv[8]{};
        std::uint64_t chunk_counter = 0;
        std::uint8_t  block[64]{};
        std::uint8_t  block_len         = 0;
        std::uint8_t  blocks_compressed = 0;
        std::uint32_t flags             = 0;

        constexpr int len() const noexcept
        {
            return kBlake3BlockLen * static_cast<int>(blocks_compressed)
                   + static_cast<int>(block_len);
        }

        constexpr std::uint32_t start_flag() const noexcept
        {
            return blocks_compressed == 0 ? kBlake3ChunkStart : 0u;
        }

        constexpr void update(std::uint8_t const* input, std::size_t n) noexcept
        {
            std::size_t off = 0;
            while (off < n)
            {
                if (static_cast<int>(block_len) == kBlake3BlockLen)
                {
                    std::uint32_t words[16]{};
                    blake3WordsFromBlock(block, words);
                    std::uint32_t state[16]{};
                    blake3Compress(
                        cv,
                        words,
                        chunk_counter,
                        static_cast<std::uint32_t>(kBlake3BlockLen),
                        flags | start_flag(),
                        state
                    );
                    for (int i = 0; i < 8; ++i)
                    {
                        cv[i] = state[i];
                    }
                    ++blocks_compressed;
                    for (int i = 0; i < 64; ++i)
                    {
                        block[i] = 0;
                    }
                    block_len = 0;
                }
                std::size_t const want = static_cast<std::size_t>(
                    kBlake3BlockLen - static_cast<int>(block_len)
                );
                std::size_t const take = (n - off) < want ? (n - off) : want;
                for (std::size_t i = 0; i < take; ++i)
                {
                    block[static_cast<std::size_t>(block_len) + i] =
                        input[off + i];
                }
                block_len = static_cast<std::uint8_t>(block_len + take);
                off += take;
            }
        }

        constexpr Blake3Output output() const noexcept
        {
            Blake3Output o;
            for (int i = 0; i < 8; ++i)
            {
                o.input_cv[i] = cv[i];
            }
            blake3WordsFromBlock(block, o.block_words);
            o.counter   = chunk_counter;
            o.block_len = block_len;
            o.flags     = flags | start_flag() | kBlake3ChunkEnd;
            return o;
        }
    };

    struct Blake3Hasher
    {
        Blake3Chunk   chunk{};
        std::uint32_t key[8]{};
        std::uint32_t cv_stack[54][8]{};
        std::uint8_t  cv_stack_len = 0;
        std::uint32_t flags        = 0;

        constexpr Blake3Hasher() noexcept
        {
            for (int i = 0; i < 8; ++i)
            {
                key[i]      = kBlake3Iv[i];
                chunk.cv[i] = kBlake3Iv[i];
            }
        }

        constexpr void push_cv(std::uint32_t const (&cv)[8]) noexcept
        {
            for (int i = 0; i < 8; ++i)
            {
                cv_stack[cv_stack_len][i] = cv[i];
            }
            ++cv_stack_len;
        }

        constexpr void add_chunk_cv(
            std::uint32_t (&new_cv)[8],
            std::uint64_t total_chunks
        ) noexcept
        {
            while ((total_chunks & 1ull) == 0ull)
            {
                --cv_stack_len;
                Blake3Output parent;
                for (int i = 0; i < 8; ++i)
                {
                    parent.input_cv[i]        = key[i];
                    parent.block_words[i]     = cv_stack[cv_stack_len][i];
                    parent.block_words[i + 8] = new_cv[i];
                }
                parent.counter   = 0;
                parent.block_len = static_cast<std::uint32_t>(kBlake3BlockLen);
                parent.flags     = kBlake3Parent | flags;
                parent.chaining_value(new_cv);
                total_chunks >>= 1;
            }
            push_cv(new_cv);
        }

        constexpr void update(std::uint8_t const* input, std::size_t n) noexcept
        {
            std::size_t off = 0;
            while (off < n)
            {
                if (chunk.len() == kBlake3ChunkLen)
                {
                    Blake3Output  out = chunk.output();
                    std::uint32_t chunk_cv[8]{};
                    out.chaining_value(chunk_cv);
                    std::uint64_t const total = chunk.chunk_counter + 1ull;
                    add_chunk_cv(chunk_cv, total);
                    chunk = Blake3Chunk{};
                    for (int i = 0; i < 8; ++i)
                    {
                        chunk.cv[i] = key[i];
                    }
                    chunk.chunk_counter = total;
                    chunk.flags         = flags;
                }
                std::size_t const want =
                    static_cast<std::size_t>(kBlake3ChunkLen - chunk.len());
                std::size_t const take = (n - off) < want ? (n - off) : want;
                chunk.update(input + off, take);
                off += take;
            }
        }

        constexpr void update(std::string_view s) noexcept
        {
            for (std::size_t i = 0; i < s.size(); ++i)
            {
                auto const b = static_cast<std::uint8_t>(s[i]);
                update(&b, 1u);
            }
        }

        constexpr std::array<std::uint8_t, 16> finalize128() const noexcept
        {
            Blake3Output output  = chunk.output();
            int          parents = static_cast<int>(cv_stack_len);
            while (parents > 0)
            {
                --parents;
                std::uint32_t right[8]{};
                output.chaining_value(right);
                Blake3Output parent;
                for (int i = 0; i < 8; ++i)
                {
                    parent.input_cv[i]        = key[i];
                    parent.block_words[i]     = cv_stack[parents][i];
                    parent.block_words[i + 8] = right[i];
                }
                parent.counter   = 0;
                parent.block_len = static_cast<std::uint32_t>(kBlake3BlockLen);
                parent.flags     = kBlake3Parent | flags;
                output           = parent;
            }
            std::uint32_t state[16]{};
            blake3Compress(
                output.input_cv,
                output.block_words,
                0u,
                output.block_len,
                output.flags | kBlake3Root,
                state
            );
            std::array<std::uint8_t, 16> bytes{};
            for (int i = 0; i < 4; ++i)
            {
                bytes[static_cast<std::size_t>(i * 4 + 0)] =
                    static_cast<std::uint8_t>(state[i] & 0xFFu);
                bytes[static_cast<std::size_t>(i * 4 + 1)] =
                    static_cast<std::uint8_t>((state[i] >> 8) & 0xFFu);
                bytes[static_cast<std::size_t>(i * 4 + 2)] =
                    static_cast<std::uint8_t>((state[i] >> 16) & 0xFFu);
                bytes[static_cast<std::size_t>(i * 4 + 3)] =
                    static_cast<std::uint8_t>((state[i] >> 24) & 0xFFu);
            }
            return bytes;
        }
    };

    constexpr std::array<std::uint8_t, 16> blake3_128(
        std::string_view msg
    ) noexcept
    {
        Blake3Hasher h;
        h.update(msg);
        return h.finalize128();
    }

    constexpr std::array<std::uint8_t, 16> blake3_128_pattern(
        std::size_t n
    ) noexcept
    {
        Blake3Hasher h;
        std::uint8_t buf[64]{};
        std::size_t  filled = 0;
        for (std::size_t i = 0; i < n; ++i)
        {
            buf[filled++] = static_cast<std::uint8_t>(i % 251u);
            if (filled == 64u)
            {
                h.update(buf, 64u);
                filled = 0;
            }
        }
        if (filled != 0u)
        {
            h.update(buf, filled);
        }
        return h.finalize128();
    }

    constexpr int blake3Hex(char c) noexcept
    {
        if (c >= '0' && c <= '9')
        {
            return c - '0';
        }
        return c - 'a' + 10;
    }

    constexpr std::array<std::uint8_t, 16> blake3Parse16(
        char const* hex
    ) noexcept
    {
        std::array<std::uint8_t, 16> out{};
        for (int i = 0; i < 16; ++i)
        {
            out[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(
                (blake3Hex(hex[i * 2]) << 4) | blake3Hex(hex[i * 2 + 1])
            );
        }
        return out;
    }

    static_assert(
        blake3_128("") == blake3Parse16("af1349b9f5f9a1a6a0404dea36dcc949")
    );
    static_assert(
        blake3_128("abc") == blake3Parse16("6437b3ac38465133ffb63b75273a8db5")
    );
    static_assert(
        blake3_128_pattern(0)
        == blake3Parse16("af1349b9f5f9a1a6a0404dea36dcc949")
    );
    static_assert(
        blake3_128_pattern(1)
        == blake3Parse16("2d3adedff11b61f14c886e35afa03673")
    );
    static_assert(
        blake3_128_pattern(64)
        == blake3Parse16("4eed7141ea4a5cd4b788606bd23f46e2")
    );
    static_assert(
        blake3_128_pattern(65)
        == blake3Parse16("de1e5fa0be70df6d2be8fffd0e99ceaa")
    );
    static_assert(
        blake3_128_pattern(1024)
        == blake3Parse16("42214739f095a406f3fc83deb889744a")
    );
    static_assert(
        blake3_128_pattern(1025)
        == blake3Parse16("d00278ae47eb27b34faecf67b4fe263f")
    );
    static_assert(
        blake3_128_pattern(3072)
        == blake3Parse16("b98cb0ff3623be03326b373de6b90952")
    );

}  // namespace npabi_hash

// =============================================================================
// NPABI executable specification. Section tags [X.n] refer to
// docs/RFC-NPABI-0001. Nothing here emits code: it is the single source of
// truth for numbers the front end, lowering and linker must agree on.
// =============================================================================
export namespace light::npabi
{
    // ---- §6 profiles, fingerprint, .npabi.info ------------------------------
    enum class Profile : std::uint8_t
    {
        SysV64,
        WinX64,
        A64,
        RV64
    };

    struct AbiFlags
    {
        bool eh_table       = true;  // abi-eh=table (register = experimental)
        bool vtable_rel     = true;  // abi-vtable=relative
        bool rtti           = true;  // abi-rtti=on
        bool reloc_class    = true;  // abi-reloc-class=on
        bool cfi_type_hash  = true;  // abi-cfi=type-hash
        std::uint16_t epoch = 1;
    };

    // Preimage for BLAKE3-128; the reference compiler's WinX64 string is the
    // exact format (arch/os/env/pointer_bits/max_align_bits + flags + epoch).
    [[nodiscard]] inline std::string Preimage(Profile p, AbiFlags f = {})
    {
        std::string env = p == Profile::WinX64 ? "msvc-like LLP64" : "gnu LP64";
        std::string os  = p == Profile::WinX64 ? "windows" : "linux";
        std::string arch = p == Profile::A64    ? "aarch64"
                           : p == Profile::RV64 ? "riscv64"
                                                : "x86_64";
        return "arch=" + arch + ",os=" + os + ",env=" + env
               + ",pointer_bits=64,max_align_bits=128,abi-eh="
               + (f.eh_table ? "table" : "register")
               + ",abi-vtable=" + (f.vtable_rel ? "relative" : "absolute")
               + ",abi-rtti=" + (f.rtti ? "on" : "off")
               + ",abi-reloc-class=" + (f.reloc_class ? "on" : "off")
               + ",abi-cfi=" + (f.cfi_type_hash ? "type-hash" : "none")
               + ",abi_epoch=" + std::to_string(f.epoch);
    }

    inline constexpr std::size_t kInfoSize =
        22;  // 'NPABI', version 1, BLAKE3-128
    using Info = std::array<std::uint8_t, kInfoSize>;

    [[nodiscard]] constexpr Info MakeInfo(std::string_view preimage) noexcept
    {
        Info out{'N', 'P', 'A', 'B', 'I', 1};
        auto fp = npabi_hash::blake3_128(preimage);
        for (std::size_t i = 0; i < 16; ++i)
        {
            out[6 + i] = fp[i];
        }
        return out;
    }

    [[nodiscard]] inline Info MakeInfo(Profile p, AbiFlags f = {})
    {
        return MakeInfo(std::string_view(Preimage(p, f)));
    }

    [[nodiscard]] constexpr bool InfoWellFormed(
        std::span<std::uint8_t const> b
    ) noexcept
    {
        return b.size() >= kInfoSize && b[0] == 'N' && b[1] == 'P'
               && b[2] == 'A' && b[3] == 'B' && b[4] == 'I' && b[5] == 1;
    }

    // [F.2] fingerprints must match; E-ABI-0001 otherwise. `rtti_off_exempt`
    // is set when the rtti=off object uses no typeid/dynamic_cast/catch.
    [[nodiscard]] constexpr bool InfoCompatible(
        std::span<std::uint8_t const> a,
        std::span<std::uint8_t const> b
    ) noexcept
    {
        return InfoWellFormed(a) && InfoWellFormed(b)
               && std::equal(
                   a.begin() + 6,
                   a.begin() + kInfoSize,
                   b.begin() + 6
               );
    }

    [[nodiscard]] inline bool FlagsLinkable(
        AbiFlags a,
        AbiFlags b,
        bool     rtti_off_object_uses_rtti
    ) noexcept
    {
        if (a.eh_table != b.eh_table || a.vtable_rel != b.vtable_rel
            || a.epoch != b.epoch || a.reloc_class != b.reloc_class
            || a.cfi_type_hash != b.cfi_type_hash)
        {
            return false;
        }
        return a.rtti == b.rtti || !rtti_off_object_uses_rtti;
    }

    // ---- §7 data model ------------------------------------------------------
    struct SizeAlign
    {
        std::size_t size, align;
    };
    enum class Scalar : std::uint8_t
    {
        Bool,
        Char,
        SChar,
        UChar,
        Char8,
        Char16,
        Char32,
        WChar,
        Short,
        UShort,
        Int,
        UInt,
        Long,
        ULong,
        LongLong,
        ULongLong,
        Int128,
        Float,
        Double,
        LongDouble,
        Float16,
        BFloat16,
        Float32,
        Float64,
        Float128,
        Pointer,
        NullPtr,
        Byte
    };

    [[nodiscard]] constexpr SizeAlign ScalarLayout(Scalar s, Profile p) noexcept
    {
        switch (s)
        {
            case Scalar::Bool:
            case Scalar::Char:
            case Scalar::SChar:
            case Scalar::UChar:
            case Scalar::Char8:
            case Scalar::Byte:
                return {1, 1};
            case Scalar::Char16:
            case Scalar::Short:
            case Scalar::UShort:
            case Scalar::Float16:
            case Scalar::BFloat16:
                return {2, 2};
            case Scalar::Char32:
            case Scalar::WChar:
            case Scalar::Int:
            case Scalar::UInt:
            case Scalar::Float:
            case Scalar::Float32:
                return {4, 4};  // [W.1] wchar_t is 4 everywhere
            case Scalar::Long:
            case Scalar::ULong:
                return p == Profile::WinX64 ? SizeAlign{4, 4} : SizeAlign{8, 8};
            case Scalar::LongLong:
            case Scalar::ULongLong:
            case Scalar::Double:
            case Scalar::Float64:
            case Scalar::Pointer:
            case Scalar::NullPtr:
                return {8, 8};
            case Scalar::Int128:
            case Scalar::Float128:
                return {16, 16};
            case Scalar::LongDouble:  // psABI: x87 80-bit on x86-64 SysV,
                                      // binary128 on A64/RV64
                return p == Profile::SysV64   ? SizeAlign{16, 16}
                       : p == Profile::WinX64 ? SizeAlign{8, 8}
                                              : SizeAlign{16, 16};
        }
        return {0, 0};
    }

    // _BitInt(N): round up to 1,2,4,8 or a multiple of 8 bytes;
    // align=min(size,16).
    [[nodiscard]] constexpr SizeAlign BitIntLayout(std::size_t bits) noexcept
    {
        std::size_t bytes = (bits + 7) / 8, size = bytes <= 1   ? 1
                                                   : bytes <= 2 ? 2
                                                   : bytes <= 4
                                                       ? 4
                                                       : (bytes + 7) / 8 * 8;
        return {size, size < 16 ? size : 16};
    }

    [[nodiscard]] constexpr bool CharIsSigned(Profile p) noexcept
    {
        return p == Profile::SysV64 || p == Profile::WinX64;
    }  // [D.1]

    // ---- §8 object layout ---------------------------------------------------
    [[nodiscard]] constexpr std::size_t AlignUp(
        std::size_t v,
        std::size_t a
    ) noexcept
    {
        return a <= 1 ? v : (v + a - 1) / a * a;
    }

    struct MemberIn
    {
        std::size_t   size = 0, align = 1;
        std::size_t   dsize = 0;  // data size of the member type (<= size); 0
                                  // means "same as size"
        bool          empty = false;  // empty class type
        bool          no_unique_address = false;
        std::uint32_t type_id = 0;  // identity for empty-subobject conflicts
    };

    struct BaseIn
    {
        std::size_t   size = 0, align = 1, dsize = 0;
        bool          empty = false, dynamic = false, is_virtual = false;
        std::uint32_t type_id = 0;
    };

    struct ClassIn
    {
        std::vector<BaseIn>   bases;  // declaration order; virtual bases listed
                                      // in depth-first order
        std::vector<MemberIn> members;  // declaration order
        bool dynamic = false;  // has virtual functions or virtual bases
        bool c_compatible =
            false;  // §8.1: psABI struct layout, no tail-padding reuse
        std::size_t pack    = 0;      // [[abi::layout(packed(N))]]; 0 = off
        bool        reorder = false;  // [[abi::layout(reorder)]]
    };

    struct ClassLayout
    {
        std::size_t size = 1, align = 1, dsize = 0, nvsize = 0, nvalign = 1;
        bool        has_vptr = false;
        std::vector<std::size_t> base_offset, member_offset;
        std::vector<std::size_t>
            member_order;  // declaration-order index of each placed member
    };

    // [L.3]-[L.9]. Frozen algorithm; reorder follows §8.3.
    [[nodiscard]] inline ClassLayout LayoutClass(ClassIn const& in)
    {
        ClassLayout out;
        out.base_offset.assign(in.bases.size(), 0);
        out.member_offset.assign(in.members.size(), 0);
        std::size_t dsize = 0, align = 1;
        std::vector<std::pair<std::size_t, std::uint32_t>>
             empties;  // (offset, type) of placed empty subobjects
        auto conflict = [&](std::size_t off, std::uint32_t t)
        {
            return std::ranges::any_of(
                empties,
                [&](auto& e)
                {
                    return e.first == off && e.second == t;
                }
            );
        };
        auto cap = [&](std::size_t a)
        {
            return in.pack && a > in.pack ? in.pack : a;
        };

        // [L.4] primary base: first non-empty dynamic base, at offset 0.
        std::optional<std::size_t> primary;
        for (std::size_t i = 0; i < in.bases.size(); ++i)
        {
            if (!in.bases[i].is_virtual && in.bases[i].dynamic
                && !in.bases[i].empty)
            {
                primary = i;
                break;
            }
        }
        // [L.3] vptr at 0 unless a dynamic primary base provides it.
        if (in.dynamic && !primary)
        {
            out.has_vptr = true;
            dsize        = 8;
            align        = 8;
        }
        else if (primary)
        {
            out.has_vptr = true;
        }

        auto place_base = [&](std::size_t i)
        {
            auto const& b = in.bases[i];
            auto        d = b.dsize ? b.dsize : b.size;
            if (b.empty)
            {  // [L.5] EBO; move to the lowest offset without a same-type empty
                std::size_t off = 0;
                while (conflict(off, b.type_id))
                {
                    ++off;
                }
                out.base_offset[i] = off;
                empties.emplace_back(off, b.type_id);
                return;
            }
            std::size_t off = primary == i ? 0 : AlignUp(dsize, cap(b.align));
            out.base_offset[i] = off;
            dsize              = std::max(
                dsize,
                off + d
            );  // [L.8] tail padding of the base stays reusable
            align = std::max(align, cap(b.align));
        };
        if (primary)
        {
            place_base(*primary);
        }
        for (std::size_t i = 0; i < in.bases.size(); ++i)
        {
            if (!in.bases[i].is_virtual && i != primary)
            {
                place_base(i);
            }
        }

        std::vector<std::size_t> order(in.members.size());
        std::iota(order.begin(), order.end(), std::size_t{0});
        if (in.reorder)  // §8.3: by descending alignof (stable), nua members
                         // last in declaration order
        {
            std::ranges::stable_sort(
                order,
                [&](std::size_t a, std::size_t b)
                {
                    auto &x = in.members[a], &y = in.members[b];
                    if (x.no_unique_address != y.no_unique_address)
                    {
                        return !x.no_unique_address;
                    }
                    return !x.no_unique_address && x.align > y.align;
                }
            );
        }
        out.member_order = order;
        for (auto i : order)
        {
            auto const& m = in.members[i];
            if (m.empty)
            {  // [L.5][L.6] empty member: first non-conflicting offset; only a
               // non-[[no_unique_address]] one occupies a byte
                auto        ea  = cap(m.align);
                std::size_t off = AlignUp(dsize, ea);
                while (conflict(off, m.type_id))
                {
                    off += ea ? ea : 1;
                }
                out.member_offset[i] = off;
                empties.emplace_back(off, m.type_id);
                if (!m.no_unique_address)
                {
                    dsize = std::max(dsize, off + 1);
                }
                continue;
            }
            auto        a        = cap(m.align);
            std::size_t off      = AlignUp(dsize, a);
            out.member_offset[i] = off;
            auto d = (m.no_unique_address && !in.c_compatible && m.dsize)
                         ? m.dsize
                         : m.size;
            dsize  = std::max(dsize, off + d);
            align  = std::max(align, a);
        }
        out.nvsize  = dsize;
        out.nvalign = align;
        // [L.7] virtual bases after the non-virtual part, depth-first, left to
        // right.
        for (std::size_t i = 0; i < in.bases.size(); ++i)
        {
            auto const& b = in.bases[i];
            if (!b.is_virtual)
            {
                continue;
            }
            if (b.empty)
            {
                out.base_offset[i] = AlignUp(dsize, 1);
                continue;
            }
            std::size_t off    = AlignUp(dsize, cap(b.align));
            out.base_offset[i] = off;
            dsize              = off + (b.dsize ? b.dsize : b.size);
            align              = std::max(align, cap(b.align));
        }
        out.dsize = in.c_compatible ? AlignUp(dsize, align) : dsize;  // [L.1]
        out.align = align;
        out.size  = std::max<std::size_t>(
            AlignUp(std::max(dsize, out.nvsize), align),
            1
        );  // [L.9]
        if (in.c_compatible)
        {
            out.dsize  = out.size;
            out.nvsize = out.size;
        }
        return out;
    }

    // [A.1] array cookie
    [[nodiscard]] constexpr bool NeedsArrayCookie(
        bool non_trivial_destructor
    ) noexcept
    {
        return non_trivial_destructor;
    }

    [[nodiscard]] constexpr std::size_t ArrayCookieBytes(
        std::size_t size_t_bytes = 8
    ) noexcept
    {
        return size_t_bytes;
    }

    [[nodiscard]] constexpr std::size_t ArrayCookieHeader(
        std::size_t elem_align,
        std::size_t size_t_bytes = 8
    ) noexcept
    {
        return elem_align < size_t_bytes
                   ? size_t_bytes
                   : elem_align;  // max(alignof(T), alignof(size_t))
    }

    // new T[n]: block = header + n*sizeof(T); cookie at array - sizeof(size_t).
    [[nodiscard]] constexpr std::size_t ArrayCookieOffset(
        std::size_t elem_align
    ) noexcept
    {
        return ArrayCookieHeader(elem_align) - 8;
    }

    // ---- §9 pointers to members --------------------------------------------
    struct MemberFnPtr
    {
        std::int64_t ptr = 0, adj = 0;
    };

    inline constexpr std::int64_t kNullDataMemberPtr = -1;  // [M.1]

    [[nodiscard]] constexpr MemberFnPtr NonVirtualMemberFn(
        std::int64_t fn_address,
        std::int64_t this_adj
    ) noexcept
    {
        return {fn_address, this_adj};  // [M.2] adj even in the reference
                                        // encoding; caller passes an even value
    }

    [[nodiscard]] constexpr MemberFnPtr VirtualMemberFn(
        std::size_t  vtable_byte_offset,
        std::int64_t this_adj
    ) noexcept
    {
        return {
            static_cast<std::int64_t>(vtable_byte_offset) | 1,
            this_adj
        };  // [M.2] low bit 1
    }

    [[nodiscard]] constexpr bool IsVirtualMemberFn(MemberFnPtr p) noexcept
    {
        return p.ptr & 1;
    }

    [[nodiscard]] constexpr bool IsNullMemberFn(MemberFnPtr p) noexcept
    {
        return p.ptr == 0;
    }

    // ---- §10.2 passing classes ----------------------------------------------
    enum class PassClass : std::uint8_t
    {
        R0Empty,
        R1Trivial,
        R2Relocatable,
        R3Opaque
    };

    struct ClassTraits
    {
        bool                empty = false, trivially_copyable = false,
                            trivially_destructible = false;
        std::optional<bool> relocatable_attr;  // [[abi::relocatable(b)]]
        bool                polymorphic = false, virtual_bases = false;
        bool                user_copy_move_or_dtor = false;
        bool        members_and_bases_relocatable  = true;  // each R1 or R2
        std::size_t size                           = 0;
    };

    // [C.1] [C.2]
    [[nodiscard]] constexpr PassClass Classify(ClassTraits const& t) noexcept
    {
        if (t.empty)
        {
            return PassClass::R0Empty;
        }
        if (t.relocatable_attr && !*t.relocatable_attr)
        {
            return PassClass::R3Opaque;
        }
        if (t.trivially_copyable && t.trivially_destructible)
        {
            return PassClass::R1Trivial;
        }
        if (t.relocatable_attr && *t.relocatable_attr)
        {
            return PassClass::R2Relocatable;
        }
        if (!t.polymorphic && !t.virtual_bases
            && t.members_and_bases_relocatable && !t.user_copy_move_or_dtor)
        {
            return PassClass::R2Relocatable;
        }
        return PassClass::R3Opaque;
    }
    enum class Transfer : std::uint8_t
    {
        None,
        Registers,
        IndirectCalleeOwns,
        IndirectCallerOwns
    };

    // Arguments by value. R2 > 16 passes a pointer to a caller temporary,
    // callee owns [C.4].
    [[nodiscard]] constexpr Transfer ArgTransfer(
        PassClass   c,
        std::size_t size
    ) noexcept
    {
        switch (c)
        {
            case PassClass::R0Empty:
                return Transfer::None;
            case PassClass::R1Trivial:
                return size <= 16
                           ? Transfer::Registers
                           : Transfer::IndirectCallerOwns;  // stack/psABI
                                                            // memory
            case PassClass::R2Relocatable:
                return size <= 16 ? Transfer::Registers
                                  : Transfer::IndirectCalleeOwns;
            case PassClass::R3Opaque:
                return Transfer::IndirectCallerOwns;
        }
        return Transfer::IndirectCallerOwns;
    }

    // [C.7] returns through sret?
    [[nodiscard]] constexpr bool ReturnsViaSret(
        PassClass   c,
        std::size_t size
    ) noexcept
    {
        return c == PassClass::R3Opaque
               || ((c == PassClass::R1Trivial || c == PassClass::R2Relocatable)
                   && size > 16);
    }

    // [C.9] constructor variants
    struct CtorDtorVariants
    {
        bool c0, c1_alias_of_c0, d2_deleting;
    };

    [[nodiscard]] constexpr CtorDtorVariants Variants(
        bool virtual_bases,
        bool virtual_destructor
    ) noexcept
    {
        return {true, !virtual_bases, virtual_destructor};
    }

    // ---- §11 virtual tables (relative) --------------------------------------
    // vbase[i] at A-12-4i, offset-to-top A-8, rtti A-4, slot[n] at A+4n.
    inline constexpr std::size_t kSlotBytes = 4;

    [[nodiscard]] constexpr std::size_t VTableAddressPoint(
        std::size_t vbase_count
    ) noexcept
    {
        return 8 + 4 * vbase_count;
    }

    [[nodiscard]] constexpr std::size_t VTableBytes(
        std::size_t vbase_count,
        std::size_t slots
    ) noexcept
    {
        return VTableAddressPoint(vbase_count) + slots * kSlotBytes;
    }

    [[nodiscard]] constexpr std::size_t VBaseOffsetField(
        std::size_t vbase_count,
        std::size_t i
    ) noexcept
    {
        return VTableAddressPoint(vbase_count) - 12 - 4 * i;
    }

    [[nodiscard]] constexpr std::size_t OffsetToTopField(
        std::size_t vbase_count
    ) noexcept
    {
        return VTableAddressPoint(vbase_count) - 8;
    }

    [[nodiscard]] constexpr std::size_t RttiField(
        std::size_t vbase_count
    ) noexcept
    {
        return VTableAddressPoint(vbase_count) - 4;
    }

    [[nodiscard]] constexpr std::size_t SlotField(
        std::size_t vbase_count,
        std::size_t n
    ) noexcept
    {
        return VTableAddressPoint(vbase_count) + 4 * n;
    }

    // [V.2] a virtual destructor takes two consecutive slots (D1 complete, D2
    // deleting).
    [[nodiscard]] constexpr std::size_t SlotsFor(
        std::size_t plain_virtuals,
        std::size_t virtual_destructors
    ) noexcept
    {
        return plain_virtuals + 2 * virtual_destructors;
    }

    // Stored value of a relative entry: target - address of the entry itself
    // [V.1].
    [[nodiscard]] constexpr std::optional<std::int32_t> RelativeEntry(
        std::int64_t target,
        std::int64_t entry_address
    ) noexcept
    {
        auto d = target - entry_address;
        if (d < std::numeric_limits<std::int32_t>::min()
            || d > std::numeric_limits<std::int32_t>::max())
        {
            return std::nullopt;
        }
        return static_cast<std::int32_t>(
            d
        );  // nullopt => needs an _NT trampoline [V.4]
    }

    [[nodiscard]] constexpr std::int64_t ResolveEntry(
        std::int64_t entry_address,
        std::int32_t stored
    ) noexcept
    {
        return entry_address + stored;
    }

    // Primary + secondary tables live in one symbol _NV<class> in base order
    // [V.8].
    struct VTableGroupMember
    {
        std::size_t vbase_count = 0, slots = 0;
    };

    struct VTableGroupLayout
    {
        std::vector<std::size_t> address_point;
        std::size_t              bytes = 0;
    };

    [[nodiscard]] inline VTableGroupLayout LayoutVTableGroup(
        std::span<VTableGroupMember const> tables
    )
    {
        VTableGroupLayout g;
        for (auto const& t : tables)
        {
            g.address_point.push_back(
                g.bytes + VTableAddressPoint(t.vbase_count)
            );
            g.bytes += VTableBytes(t.vbase_count, t.slots);
        }
        return g;
    }

    // [V.7] statically-known final classes without virtual bases need no vtable
    // load.
    [[nodiscard]] constexpr bool CanDevirtualize(
        bool is_final,
        bool virtual_bases,
        bool dynamic_type_known
    ) noexcept
    {
        return is_final && !virtual_bases && dynamic_type_known;
    }

    [[nodiscard]] inline std::string VTableSymbol(std::string_view mangled)
    {
        return "_NV" + std::string(mangled);
    }

    [[nodiscard]] inline std::string ThunkSymbol(
        char             kind,
        std::int64_t     offset,
        std::string_view target
    )
    {  // _NTn<off>_<target>, _NTv..., _NTc...
        return std::string("_NT") + kind + (offset < 0 ? "m" : "")
               + std::to_string(offset < 0 ? -offset : offset) + "_"
               + std::string(target);
    }

    inline constexpr std::string_view kPureVirtual = "__npabi_pure_virtual",
                                      kDeletedVirtual =
                                          "__npabi_deleted_virtual";

    // ---- §12 RTTI -----------------------------------------------------------
    enum class TypeKind : std::uint16_t
    {
        Fundamental,
        Enum,
        Class,
        SiClass,
        VmiClass,
        Pointer,
        PtrToMember,
        Function
    };

    namespace tiflags
    {
        inline constexpr std::uint16_t IsFinal = 1, IsPolymorphic = 2,
                                       HasVirtualBases = 4, IsRelocatable = 8;
    }  // namespace tiflags

    // header {u64 hash; i32 name_off; u16 kind; u16 flags}, 16 bytes
    inline constexpr std::size_t kTypeInfoHeader = 16, kTiHash = 0,
                                 kTiNameOff = 8, kTiKind = 12, kTiFlags = 14;

    [[nodiscard]] constexpr std::size_t TypeInfoBytes(
        TypeKind    k,
        std::size_t count = 0
    ) noexcept
    {
        switch (k)
        {
            case TypeKind::Fundamental:
            case TypeKind::Enum:
            case TypeKind::Class:
                return 16;
            case TypeKind::SiClass:
                return 20;  // + i32 base_rel
            case TypeKind::VmiClass:
                return 24 + 8 * count;  // u32 flags, u32 count, {i32 type_rel;
                                        // u32 offset_flags}[count]
            case TypeKind::Pointer:
                return 24;  // u32 quals, i32 pointee_rel
            case TypeKind::PtrToMember:
                return 28;  // + i32 class_rel
            case TypeKind::Function:
                return 28 + 4 * count;  // u32 flags, u32 params, i32 ret, i32
                                        // param[count]
        }
        return 16;
    }

    // [R.1] equality: same address, else same hash and same mangled name.
    [[nodiscard]] inline bool TypeInfoEqual(
        std::uintptr_t   a,
        std::uintptr_t   b,
        std::uint64_t    ha,
        std::uint64_t    hb,
        std::string_view na,
        std::string_view nb
    ) noexcept
    {
        return a == b || (ha == hb && na == nb);
    }

    [[nodiscard]] constexpr std::uint64_t TypeHash(
        std::string_view mangled
    ) noexcept
    {
        auto h = npabi_hash::blake3_128(mangled);  // BLAKE3-64 = first 8 bytes
        std::uint64_t v = 0;
        for (int i = 0; i < 8; ++i)
        {
            v |= std::uint64_t(h[i]) << (8 * i);
        }
        return v;
    }

    // dynamic_cast over an abstract hierarchy (§12.2): returns the byte
    // adjustment from the most-derived object's start, or nullopt (null
    // result).
    struct Hierarchy
    {
        struct Edge
        {
            std::uint32_t base;
            std::size_t   offset;
            bool          is_virtual, is_public;
        };

        std::vector<std::vector<Edge>> bases;  // indexed by type id
    };

    [[nodiscard]] inline std::optional<std::ptrdiff_t> DynamicCast(
        Hierarchy const& h,
        std::uint32_t    dynamic_type,
        std::ptrdiff_t   src_subobject_offset,
        std::uint32_t    src_type,
        std::uint32_t    dst_type
    )
    {
        // collect distinct dst subobjects (virtual bases dedup by type) and
        // whether src is among them
        std::set<std::ptrdiff_t> hits;
        std::set<std::uint32_t>  seen_virtual;
        bool                     src_ok = false;
        auto                     walk   = [&](auto&&         self,
                                              std::uint32_t  t,
                                              std::ptrdiff_t off,
                                              bool           pub) -> void
        {
            if (t == dst_type && pub)
            {
                hits.insert(off);
            }
            if (t == src_type && off == src_subobject_offset)
            {
                src_ok = true;
            }
            for (auto const& e : h.bases[t])
            {
                if (e.is_virtual && !seen_virtual.insert(e.base).second)
                {
                    continue;
                }
                self(
                    self,
                    e.base,
                    off + static_cast<std::ptrdiff_t>(e.offset),
                    pub && e.is_public
                );
            }
        };
        walk(walk, dynamic_type, 0, true);
        if (hits.size() != 1)
        {
            return std::nullopt;  // none or ambiguous
        }
        (void)src_ok;
        return *hits.begin();
    }

    // ---- §13.2 exception object --------------------------------------------
    inline constexpr std::uint64_t kExceptionMagic =
        0x4E50'4142'4945'5843ull;  // 'NPABIEXC'
    inline constexpr std::size_t kExMagic = 0, kExType = 8, kExDtor = 16,
                                 kExRefcount = 24, kExFlags = 28,
                                 kExUnwind = 32, kUnwindExceptionBytes = 32,
                                 kExceptionHeaderBytes = 64;

    [[nodiscard]] constexpr std::size_t ExceptionObjectOffset(
        std::size_t obj_align
    ) noexcept
    {
        return AlignUp(
            kExceptionHeaderBytes,
            obj_align < 16 ? 16 : obj_align
        );  // follows header, max_align_t aligned
    }

    inline constexpr std::size_t kEmergencyPoolBytes = 64 * 1024;  // [E.5]

    // ---- §15 initialisation -------------------------------------------------
    // [I.7] 8-byte guard: low byte state, high 4 bytes owner thread id.
    enum class GuardState : std::uint8_t
    {
        Uninit     = 0,
        InProgress = 1,
        Done       = 2
    };
    enum class GuardResult : std::uint8_t
    {
        Run,
        AlreadyDone,
        WaitOtherThread,
        RecursiveTerminate
    };

    struct Guard
    {
        std::uint64_t word = 0;

        [[nodiscard]] constexpr GuardState state() const noexcept
        {
            return GuardState(word & 0xFF);
        }

        [[nodiscard]] constexpr std::uint32_t owner() const noexcept
        {
            return std::uint32_t(word >> 32);
        }
    };

    [[nodiscard]] constexpr GuardResult GuardAcquire(
        Guard&        g,
        std::uint32_t tid
    ) noexcept
    {
        switch (g.state())
        {
            case GuardState::Done:
                return GuardResult::AlreadyDone;
            case GuardState::InProgress:
                return g.owner() == tid
                           ? GuardResult::RecursiveTerminate
                           : GuardResult::WaitOtherThread;  // [I.8]
            case GuardState::Uninit:
                break;
        }
        g.word =
            (std::uint64_t(tid) << 32) | std::uint64_t(GuardState::InProgress);
        return GuardResult::Run;
    }

    constexpr void GuardRelease(Guard& g) noexcept
    {
        g.word = std::uint64_t(GuardState::Done);
    }

    constexpr void GuardAbort(Guard& g) noexcept
    {
        g.word = 0;
    }

    [[nodiscard]] inline std::string ModuleInitSymbol(std::string_view m)
    {
        return "_NI" + std::string(m);
    }

    [[nodiscard]] inline std::string ModuleGuardSymbol(std::string_view m)
    {
        return "_NG" + std::string(m);
    }

    // [I.2] order of calls in _NI<module>: guard, imports in `import` order,
    // then own variables. [I.3] omitted entirely when no dynamic
    // initialisation.
    [[nodiscard]] constexpr bool NeedsModuleInit(
        bool has_dynamic_init,
        bool any_import_needs_init
    ) noexcept
    {
        return has_dynamic_init || any_import_needs_init;
    }

    // ---- §19 standard library layout ---------------------------------------
    struct StdLayout
    {
        std::size_t size, align;
        PassClass   cls;
    };

    inline constexpr StdLayout kTypeInfo{16, 8, PassClass::R3Opaque},
        kStringView{16, 8, PassClass::R1Trivial},
        kSpanDynamic{16, 8, PassClass::R1Trivial},
        kSpanStatic{8, 8, PassClass::R1Trivial},
        kInitializerList{16, 8, PassClass::R1Trivial},
        kSourceLocation{24, 8, PassClass::R1Trivial},
        kUniquePtr{8, 8, PassClass::R2Relocatable},
        kSharedPtr{16, 8, PassClass::R2Relocatable},
        kString{32, 8, PassClass::R2Relocatable},
        kVector{24, 8, PassClass::R2Relocatable},
        kFunctionRef{16, 8, PassClass::R1Trivial},
        kMutex{4, 4, PassClass::R3Opaque},
        kExceptionPtr{8, 8, PassClass::R2Relocatable},
        kCoroutineHandle{8, 8, PassClass::R1Trivial};

    // variant index type [§19]: u8 for <=255 alternatives else u16
    [[nodiscard]] constexpr std::size_t VariantIndexBytes(
        std::size_t alternatives
    ) noexcept
    {
        return alternatives <= 255 ? 1 : 2;
    }

    // inplace_vector<T,N> size field: smallest unsigned holding N
    [[nodiscard]] constexpr std::size_t InplaceVectorSizeBytes(
        std::uint64_t n
    ) noexcept
    {
        return n <= 0xFF ? 1 : n <= 0xFFFF ? 2 : n <= 0xFFFFFFFFull ? 4 : 8;
    }

    // [S.1] std::string, 32 bytes. SSO: buf[0..30], last byte = 31 - size.
    // Heap: {char* data; u64 size; u64 cap; u64 marker}, marker's top byte
    // 0xFF.
    inline constexpr std::size_t kStringSsoCapacity = 31, kStringSizeof = 32;

    [[nodiscard]] constexpr bool StringIsHeap(std::uint8_t last_byte) noexcept
    {
        return last_byte > 31;
    }

    [[nodiscard]] constexpr std::size_t StringSsoSize(
        std::uint8_t last_byte
    ) noexcept
    {
        return 31u - last_byte;
    }

    [[nodiscard]] constexpr std::uint8_t StringSsoMarker(
        std::size_t size
    ) noexcept
    {
        return std::uint8_t(31 - size);
    }

    inline constexpr std::uint64_t kStringHeapMarker = 0xFF00'0000'0000'0000ull;

    // ---- Appendix B diagnostics ---------------------------------------------
    enum class Diag : std::uint16_t
    {
        FingerprintMismatch   = 1,
        StaleBmi              = 2,
        InterfaceVersionClash = 3,
        NotCCompatible        = 10,
        PackedMemberReference = 11,
        LockFileViolation     = 20,
        PassClassChanged      = 21,
        RttiDisabled          = 30,
        ConstevalOnlyEntity   = 40
    };

    [[nodiscard]] inline std::string DiagCode(Diag d)
    {
        auto n = std::to_string(static_cast<unsigned>(d));
        return "E-ABI-" + std::string(4 - n.size(), '0') + n;
    }

    // Runtime symbols the linker must provide (reference: native_linker).
    inline constexpr std::array<std::string_view, 12> kRuntimeSymbols{
        "__npabi_atexit",
        "__npabi_run_fini",
        "__npabi_run_inits",
        "__npabi_guard_acquire",
        "__npabi_guard_release",
        "__npabi_guard_abort",
        "__npabi_allocate_exception",
        "__npabi_dynamic_cast",
        "__npabi_terminate_noexcept",
        "__npabi_pure_virtual",
        "__npabi_deleted_virtual",
        "__npabi_personality_v1"
    };
}  // namespace light::npabi
