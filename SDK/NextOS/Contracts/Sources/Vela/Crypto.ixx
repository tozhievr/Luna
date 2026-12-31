/*
    NextOS - Contracts
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Vela.Wire;

// Standalone freestanding FIPS 180-4 SHA-256, SHA-512, and RFC 8032 Ed25519
// with zero preprocessor directives, zero heap, zero SSE, and zero __int128.
// Ed25519 field/scalar arithmetic follows the audited portable i64[16] limbs
// already used in NextOS StandardLibrary/Sources/OS/Std/Crypto.ixx.

export namespace next::vela::crypto {

[[nodiscard]] constexpr auto ct_eq(u8 const* a, u8 const* b, usize n) noexcept -> bool {
    u8 diff = 0u;
    for (usize i = 0u; i < n; ++i) diff |= static_cast<u8>(a[i] ^ b[i]);
    return diff == 0u;
}

[[nodiscard]] constexpr auto rotr32(u32 x, u32 n) noexcept -> u32 {
    return (x >> n) | (x << (32u - n));
}

[[nodiscard]] constexpr auto rotr64(u64 x, u32 n) noexcept -> u64 {
    return (x >> n) | (x << (64u - n));
}

[[nodiscard]] constexpr auto rd_be32(u8 const* p) noexcept -> u32 {
    return (static_cast<u32>(p[0]) << 24)
         | (static_cast<u32>(p[1]) << 16)
         | (static_cast<u32>(p[2]) << 8)
         | static_cast<u32>(p[3]);
}

[[nodiscard]] constexpr auto rd_be64(u8 const* p) noexcept -> u64 {
    return (static_cast<u64>(rd_be32(p)) << 32)
         | static_cast<u64>(rd_be32(p + 4u));
}

constexpr void wr_be32(u8* p, u32 v) noexcept {
    p[0] = static_cast<u8>((v >> 24) & 0xffu);
    p[1] = static_cast<u8>((v >> 16) & 0xffu);
    p[2] = static_cast<u8>((v >> 8) & 0xffu);
    p[3] = static_cast<u8>(v & 0xffu);
}

constexpr void wr_be64(u8* p, u64 v) noexcept {
    wr_be32(p, static_cast<u32>(v >> 32));
    wr_be32(p + 4u, static_cast<u32>(v & 0xffffffffull));
}

// ============================================================================
// FIPS 180-4 SHA-256
// ============================================================================

class Sha256 {
public:
    static constexpr usize kDigestSize = 32u;
    static constexpr usize kBlockSize  = 64u;

    constexpr Sha256() noexcept { reset(); }

    constexpr void reset() noexcept {
        state_[0] = 0x6a09e667u;
        state_[1] = 0xbb67ae85u;
        state_[2] = 0x3c6ef372u;
        state_[3] = 0xa54ff53au;
        state_[4] = 0x510e527fu;
        state_[5] = 0x9b05688cu;
        state_[6] = 0x1f83d9abu;
        state_[7] = 0x5be0cd19u;
        bit_len_  = 0ull;
        buf_len_  = 0u;
    }

    constexpr void update(u8 const* data, usize len) noexcept {
        if (!data || len == 0u) return;
        bit_len_ += static_cast<u64>(len) * 8ull;
        usize pos = 0u;
        while (pos < len) {
            usize const space = kBlockSize - buf_len_;
            usize const take  = (len - pos) < space ? (len - pos) : space;
            for (usize i = 0u; i < take; ++i) {
                buf_[buf_len_ + i] = data[pos + i];
            }
            buf_len_ += take;
            pos += take;
            if (buf_len_ == kBlockSize) {
                compress(buf_);
                buf_len_ = 0u;
            }
        }
    }

    // Only full, consecutive blocks may bypass the staging buffer.
    // Length accounting, tail data and SHA padding stay identical on
    // platforms with and without an accelerated block implementation.
    template<class Blocks>
    void UpdateBlocks(u8 const* Data, usize Length, Blocks Compress) noexcept
    {
        if (!Data || !Length) return;
        if (buf_len_)
        {
            auto Prefix = kBlockSize - buf_len_;
            if (Prefix >= Length) return update(Data, Length);
            update(Data, Prefix);
            Data += Prefix;
            Length -= Prefix;
        }
        usize Count = Length / kBlockSize;
        if (Count)
        {
            Compress(state_, Data, Count, kRoundK);
            usize Bytes = Count * kBlockSize;
            bit_len_ += static_cast<u64>(Bytes) * 8u;
            Data += Bytes;
            Length -= Bytes;
        }
        update(Data, Length);
    }

    constexpr void update(ByteSlice s) noexcept {
        update(s.data, s.size);
    }

    constexpr void update(StrView s) noexcept {
        if (!s.data || s.size == 0u) return;
        bit_len_ += static_cast<u64>(s.size) * 8ull;
        usize pos = 0u;
        while (pos < s.size) {
            usize const space = kBlockSize - buf_len_;
            usize const take  = (s.size - pos) < space ? (s.size - pos) : space;
            for (usize i = 0u; i < take; ++i) {
                buf_[buf_len_ + i] = static_cast<u8>(s.data[pos + i]);
            }
            buf_len_ += take;
            pos += take;
            if (buf_len_ == kBlockSize) {
                compress(buf_);
                buf_len_ = 0u;
            }
        }
    }

    constexpr void update_zeros(usize len) noexcept {
        u8 zeros[64]{};
        usize rem = len;
        while (rem > 0u) {
            usize const chunk = rem < 64u ? rem : 64u;
            update(zeros, chunk);
            rem -= chunk;
        }
    }

    [[nodiscard]] constexpr auto finalize() noexcept -> Digest32 {
        buf_[buf_len_++] = 0x80u;
        if (buf_len_ > 56u) {
            while (buf_len_ < kBlockSize) buf_[buf_len_++] = 0u;
            compress(buf_);
            buf_len_ = 0u;
        }
        while (buf_len_ < 56u) buf_[buf_len_++] = 0u;
        wr_be64(buf_ + 56u, bit_len_);
        compress(buf_);

        Digest32 out{};
        for (usize i = 0u; i < 8u; ++i) {
            wr_be32(out.bytes + i * 4u, state_[i]);
        }
        return out;
    }

private:
    static constexpr u32 kRoundK[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
    };

    constexpr void compress(u8 const blk[kBlockSize]) noexcept {
        u32 w[64]{};
        for (usize i = 0u; i < 16u; ++i) w[i] = rd_be32(blk + i * 4u);
        for (usize i = 16u; i < 64u; ++i) {
            u32 const s0 = rotr32(w[i - 15u], 7u) ^ rotr32(w[i - 15u], 18u) ^ (w[i - 15u] >> 3u);
            u32 const s1 = rotr32(w[i - 2u], 17u) ^ rotr32(w[i - 2u], 19u) ^ (w[i - 2u] >> 10u);
            w[i] = w[i - 16u] + s0 + w[i - 7u] + s1;
        }
        u32 a = state_[0], b = state_[1], c = state_[2], d = state_[3];
        u32 e = state_[4], f = state_[5], g = state_[6], h = state_[7];
        for (usize i = 0u; i < 64u; ++i) {
            u32 const S1  = rotr32(e, 6u) ^ rotr32(e, 11u) ^ rotr32(e, 25u);
            u32 const ch  = (e & f) ^ ((~e) & g);
            u32 const t1  = h + S1 + ch + kRoundK[i] + w[i];
            u32 const S0  = rotr32(a, 2u) ^ rotr32(a, 13u) ^ rotr32(a, 22u);
            u32 const maj = (a & b) ^ (a & c) ^ (b & c);
            u32 const t2  = S0 + maj;
            h = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        state_[0] += a; state_[1] += b; state_[2] += c; state_[3] += d;
        state_[4] += e; state_[5] += f; state_[6] += g; state_[7] += h;
    }

    u32   state_[8]{};
    u64   bit_len_{0ull};
    u8    buf_[kBlockSize]{};
    usize buf_len_{0u};
};

[[nodiscard]] constexpr auto sha256(ByteSlice data) noexcept -> Digest32 {
    Sha256 ctx;
    ctx.update(data);
    return ctx.finalize();
}

[[nodiscard]] constexpr auto sha256(StrView s) noexcept -> Digest32 {
    Sha256 ctx;
    ctx.update(s);
    return ctx.finalize();
}

// Compute SHA-256 over data with [zero_off, zero_off + zero_len) treated as zeros.
[[nodiscard]] constexpr auto sha256_zeroed_range(ByteSlice data, usize zero_off, usize zero_len) noexcept -> Digest32 {
    Sha256 ctx;
    if (zero_off <= data.size && zero_len <= data.size - zero_off) {
        ctx.update(data.data, zero_off);
        ctx.update_zeros(zero_len);
        ctx.update(data.data + zero_off + zero_len, data.size - zero_off - zero_len);
    } else {
        ctx.update(data);
    }
    return ctx.finalize();
}

// RFC-0004 §4.2: module_id = SHA-256("NextOS.Module.1\0" || publisher32 || app_id || "\0" || local_name).
[[nodiscard]] constexpr auto derive_module_id(Digest32 const& publisher, StrView app_id, StrView local_name) noexcept -> Digest32 {
    Sha256 ctx;
    ctx.update(kModuleDomain, sizeof(kModuleDomain));
    ctx.update(publisher.bytes, 32u);
    ctx.update(app_id);
    u8 const nul = 0u;
    ctx.update(&nul, 1u);
    ctx.update(local_name);
    return ctx.finalize();
}

// RFC-0004 §5.1: contract = SHA-256("NextOS.Contract.1\0" || canonical_json).
[[nodiscard]] constexpr auto derive_contract_hash(ByteSlice canonical_json) noexcept -> Digest32 {
    Sha256 ctx;
    ctx.update(kContractDomain, sizeof(kContractDomain));
    ctx.update(canonical_json);
    return ctx.finalize();
}

// RFC-0004 §3.1: publisher = SHA-256(ed25519_pubkey_32).
[[nodiscard]] constexpr auto derive_publisher_id(u8 const pubkey[32]) noexcept -> Digest32 {
    Sha256 ctx;
    ctx.update(pubkey, 32u);
    return ctx.finalize();
}

// ============================================================================
// FIPS 180-4 SHA-512
// ============================================================================

class Sha512 {
public:
    static constexpr usize kDigestSize = 64u;
    static constexpr usize kBlockSize  = 128u;

    constexpr Sha512() noexcept { reset(); }

    constexpr void reset() noexcept {
        state_[0] = 0x6a09e667f3bcc908ull;
        state_[1] = 0xbb67ae8584caa73bull;
        state_[2] = 0x3c6ef372fe94f82bull;
        state_[3] = 0xa54ff53a5f1d36f1ull;
        state_[4] = 0x510e527fade682d1ull;
        state_[5] = 0x9b05688c2b3e6c1full;
        state_[6] = 0x1f83d9abfb41bd6bull;
        state_[7] = 0x5be0cd19137e2179ull;
        len_lo_   = 0ull;
        len_hi_   = 0ull;
        buf_len_  = 0u;
    }

    constexpr void update(u8 const* data, usize len) noexcept {
        if (!data || len == 0u) return;
        u64 const bits_lo = static_cast<u64>(len) << 3;
        u64 const bits_hi = static_cast<u64>(len) >> 61;
        len_lo_ += bits_lo;
        if (len_lo_ < bits_lo) ++len_hi_;
        len_hi_ += bits_hi;

        usize pos = 0u;
        while (pos < len) {
            usize const space = kBlockSize - buf_len_;
            usize const take  = (len - pos) < space ? (len - pos) : space;
            for (usize i = 0u; i < take; ++i) {
                buf_[buf_len_ + i] = data[pos + i];
            }
            buf_len_ += take;
            pos += take;
            if (buf_len_ == kBlockSize) {
                compress(buf_);
                buf_len_ = 0u;
            }
        }
    }

    constexpr void finalize(u8 out[kDigestSize]) noexcept {
        buf_[buf_len_++] = 0x80u;
        if (buf_len_ > 112u) {
            while (buf_len_ < kBlockSize) buf_[buf_len_++] = 0u;
            compress(buf_);
            buf_len_ = 0u;
        }
        while (buf_len_ < 112u) buf_[buf_len_++] = 0u;
        wr_be64(buf_ + 112u, len_hi_);
        wr_be64(buf_ + 120u, len_lo_);
        compress(buf_);

        for (usize i = 0u; i < 8u; ++i) {
            wr_be64(out + i * 8u, state_[i]);
        }
    }

private:
    static constexpr u64 kRoundK[80] = {
        0x428a2f98d728ae22ull, 0x7137449123ef65cdull, 0xb5c0fbcfec4d3b2full, 0xe9b5dba58189dbbcull,
        0x3956c25bf348b538ull, 0x59f111f1b605d019ull, 0x923f82a4af194f9bull, 0xab1c5ed5da6d8118ull,
        0xd807aa98a3030242ull, 0x12835b0145706fbeull, 0x243185be4ee4b28cull, 0x550c7dc3d5ffb4e2ull,
        0x72be5d74f27b896full, 0x80deb1fe3b1696b1ull, 0x9bdc06a725c71235ull, 0xc19bf174cf692694ull,
        0xe49b69c19ef14ad2ull, 0xefbe4786384f25e3ull, 0x0fc19dc68b8cd5b5ull, 0x240ca1cc77ac9c65ull,
        0x2de92c6f592b0275ull, 0x4a7484aa6ea6e483ull, 0x5cb0a9dcbd41fbd4ull, 0x76f988da831153b5ull,
        0x983e5152ee66dfabull, 0xa831c66d2db43210ull, 0xb00327c898fb213full, 0xbf597fc7beef0ee4ull,
        0xc6e00bf33da88fc2ull, 0xd5a79147930aa725ull, 0x06ca6351e003826full, 0x142929670a0e6e70ull,
        0x27b70a8546d22ffcull, 0x2e1b21385c26c926ull, 0x4d2c6dfc5ac42aedull, 0x53380d139d95b3dfull,
        0x650a73548baf63deull, 0x766a0abb3c77b2a8ull, 0x81c2c92e47edaee6ull, 0x92722c851482353bull,
        0xa2bfe8a14cf10364ull, 0xa81a664bbc423001ull, 0xc24b8b70d0f89791ull, 0xc76c51a30654be30ull,
        0xd192e819d6ef5218ull, 0xd69906245565a910ull, 0xf40e35855771202aull, 0x106aa07032bbd1b8ull,
        0x19a4c116b8d2d0c8ull, 0x1e376c085141ab53ull, 0x2748774cdf8eeb99ull, 0x34b0bcb5e19b48a8ull,
        0x391c0cb3c5c95a63ull, 0x4ed8aa4ae3418acbull, 0x5b9cca4f7763e373ull, 0x682e6ff3d6b2b8a3ull,
        0x748f82ee5defb2fcull, 0x78a5636f43172f60ull, 0x84c87814a1f0ab72ull, 0x8cc702081a6439ecull,
        0x90befffa23631e28ull, 0xa4506cebde82bde9ull, 0xbef9a3f7b2c67915ull, 0xc67178f2e372532bull,
        0xca273eceea26619cull, 0xd186b8c721c0c207ull, 0xeada7dd6cde0eb1eull, 0xf57d4f7fee6ed178ull,
        0x06f067aa72176fbaull, 0x0a637dc5a2c898a6ull, 0x113f9804bef90daeull, 0x1b710b35131c471bull,
        0x28db77f523047d84ull, 0x32caab7b40c72493ull, 0x3c9ebe0a15c9bebcull, 0x431d67c49c100d4cull,
        0x4cc5d4becb3e42b6ull, 0x597f299cfc657e2aull, 0x5fcb6fab3ad6faecull, 0x6c44198c4a475817ull,
    };

    constexpr void compress(u8 const blk[kBlockSize]) noexcept {
        u64 w[80]{};
        for (usize i = 0u; i < 16u; ++i) w[i] = rd_be64(blk + i * 8u);
        for (usize i = 16u; i < 80u; ++i) {
            u64 const s0 = rotr64(w[i - 15u], 1u) ^ rotr64(w[i - 15u], 8u) ^ (w[i - 15u] >> 7u);
            u64 const s1 = rotr64(w[i - 2u], 19u) ^ rotr64(w[i - 2u], 61u) ^ (w[i - 2u] >> 6u);
            w[i] = w[i - 16u] + s0 + w[i - 7u] + s1;
        }
        u64 a = state_[0], b = state_[1], c = state_[2], d = state_[3];
        u64 e = state_[4], f = state_[5], g = state_[6], h = state_[7];
        for (usize i = 0u; i < 80u; ++i) {
            u64 const S1  = rotr64(e, 14u) ^ rotr64(e, 18u) ^ rotr64(e, 41u);
            u64 const ch  = (e & f) ^ ((~e) & g);
            u64 const t1  = h + S1 + ch + kRoundK[i] + w[i];
            u64 const S0  = rotr64(a, 28u) ^ rotr64(a, 34u) ^ rotr64(a, 39u);
            u64 const maj = (a & b) ^ (a & c) ^ (b & c);
            u64 const t2  = S0 + maj;
            h = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        state_[0] += a; state_[1] += b; state_[2] += c; state_[3] += d;
        state_[4] += e; state_[5] += f; state_[6] += g; state_[7] += h;
    }

    u64   state_[8]{};
    u64   len_lo_{0ull};
    u64   len_hi_{0ull};
    u8    buf_[kBlockSize]{};
    usize buf_len_{0u};
};

// ============================================================================
// RFC 8032 Ed25519
// ============================================================================

namespace detail::ed25519 {

struct Gf {
    i64 v[16]{};
};

struct GeExt {
    Gf x{};
    Gf y{};
    Gf z{};
    Gf t{};
};

inline constexpr Gf kGfZero = {{ 0 }};
inline constexpr Gf kGfD2   = {{
    0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283, 0x149a, 0x00e0,
    0xd130, 0xeef3, 0x80f2, 0x198e, 0xfce7, 0x56df, 0xd9dc, 0x2406,
}};
inline constexpr Gf kGfD = {{
    0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070,
    0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203,
}};
inline constexpr Gf kGfI = {{
    0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43,
    0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83,
}};
inline constexpr Gf kGfBx = {{
    0xd51a, 0x8f25, 0x2d60, 0xc956, 0xa7b2, 0x9525, 0xc760, 0x692c,
    0xdc5c, 0xfdd6, 0xe231, 0xc0a4, 0x53fe, 0xcd6e, 0x36d3, 0x2169,
}};
inline constexpr Gf kGfBy = {{
    0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666,
    0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666,
}};
inline constexpr u8 kEdL[32] = {
    0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58,
    0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10,
};

inline void gf_set(Gf& o, i64 val) noexcept {
    o.v[0] = val;
    for (int i = 1; i < 16; ++i) o.v[i] = 0;
}

inline void gf_add(Gf& o, Gf const& a, Gf const& b) noexcept {
    for (int i = 0; i < 16; ++i) o.v[i] = a.v[i] + b.v[i];
}

inline void gf_sub(Gf& o, Gf const& a, Gf const& b) noexcept {
    for (int i = 0; i < 16; ++i) o.v[i] = a.v[i] - b.v[i];
}

inline void gf_car(Gf& o) noexcept {
    for (int i = 0; i < 16; ++i) {
        o.v[i] += (i64{1} << 16);
        i64 const c = o.v[i] >> 16;
        o.v[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
        o.v[i] -= c << 16;
    }
}

inline void gf_sel(Gf& p, Gf& q, int b) noexcept {
    i64 const c = ~static_cast<i64>(b - 1);
    for (int i = 0; i < 16; ++i) {
        i64 const t = c & (p.v[i] ^ q.v[i]);
        p.v[i] ^= t;
        q.v[i] ^= t;
    }
}

inline void gf_mul(Gf& o, Gf const& a, Gf const& b) noexcept {
    i64 t[31]{};
    for (int i = 0; i < 16; ++i) {
        for (int j = 0; j < 16; ++j) {
            t[i + j] += a.v[i] * b.v[j];
        }
    }
    for (int i = 0; i < 15; ++i) t[i] += 38 * t[i + 16];
    for (int i = 0; i < 16; ++i) o.v[i] = t[i];
    gf_car(o);
    gf_car(o);
}

inline void gf_sq(Gf& o, Gf const& a) noexcept { gf_mul(o, a, a); }

inline void gf_inv(Gf& o, Gf const& in) noexcept {
    Gf c = in;
    for (int a = 253; a >= 0; --a) {
        gf_sq(c, c);
        if (a != 2 && a != 4) gf_mul(c, c, in);
    }
    o = c;
}

inline void gf_pack(u8 o[32], Gf const& n) noexcept {
    Gf m{}, t = n;
    gf_car(t);
    gf_car(t);
    gf_car(t);
    for (int j = 0; j < 2; ++j) {
        m.v[0] = t.v[0] - 0xffed;
        for (int i = 1; i < 15; ++i) {
            m.v[i] = t.v[i] - 0xffff - ((m.v[i - 1] >> 16) & 1);
            m.v[i - 1] &= 0xffff;
        }
        m.v[15] = t.v[15] - 0x7fff - ((m.v[14] >> 16) & 1);
        int const b = static_cast<int>((m.v[15] >> 16) & 1);
        m.v[14] &= 0xffff;
        gf_sel(t, m, 1 - b);
    }
    for (int i = 0; i < 16; ++i) {
        o[2 * i]     = static_cast<u8>(t.v[i] & 0xff);
        o[2 * i + 1] = static_cast<u8>(t.v[i] >> 8);
    }
}

[[nodiscard]] inline auto gf_neq(Gf const& a, Gf const& b) noexcept -> bool {
    u8 c[32]{}, d[32]{};
    gf_pack(c, a);
    gf_pack(d, b);
    return !ct_eq(c, d, 32u);
}

[[nodiscard]] inline auto gf_par(Gf const& a) noexcept -> int {
    u8 d[32]{};
    gf_pack(d, a);
    return d[0] & 1;
}

inline void gf_pow2523(Gf& o, Gf const& in) noexcept {
    Gf c = in;
    for (int a = 250; a >= 0; --a) {
        gf_sq(c, c);
        if (a != 1) gf_mul(c, c, in);
    }
    o = c;
}

inline void ge_zero(GeExt& p) noexcept {
    gf_set(p.x, 0);
    gf_set(p.y, 1);
    gf_set(p.z, 1);
    gf_set(p.t, 0);
}

inline void ge_base(GeExt& b) noexcept {
    b.x = kGfBx;
    b.y = kGfBy;
    gf_set(b.z, 1);
    gf_mul(b.t, b.x, b.y);
}

inline void ge_add(GeExt& r, GeExt const& p, GeExt const& q) noexcept {
    Gf a{}, b{}, c{}, d{}, e{}, f{}, g{}, h{}, t1{}, t2{};
    gf_sub(t1, p.y, p.x);
    gf_sub(t2, q.y, q.x);
    gf_mul(a, t1, t2);
    gf_add(t1, p.y, p.x);
    gf_add(t2, q.y, q.x);
    gf_mul(b, t1, t2);
    gf_mul(t1, p.t, q.t);
    gf_mul(c, t1, kGfD2);
    gf_mul(t1, p.z, q.z);
    gf_add(d, t1, t1);
    gf_sub(e, b, a);
    gf_sub(f, d, c);
    gf_add(g, d, c);
    gf_add(h, b, a);
    gf_mul(r.x, e, f);
    gf_mul(r.y, g, h);
    gf_mul(r.t, e, h);
    gf_mul(r.z, f, g);
}

[[nodiscard]] inline auto ge_equal(GeExt const& p, GeExt const& q) noexcept -> bool {
    Gf x1z2{}, x2z1{}, y1z2{}, y2z1{};
    gf_mul(x1z2, p.x, q.z);
    gf_mul(x2z1, q.x, p.z);
    gf_mul(y1z2, p.y, q.z);
    gf_mul(y2z1, q.y, p.z);
    return !gf_neq(x1z2, x2z1) && !gf_neq(y1z2, y2z1);
}

inline void ge_pack(u8 s[32], GeExt const& p) noexcept {
    Gf zi{}, tx{}, ty{};
    gf_inv(zi, p.z);
    gf_mul(tx, p.x, zi);
    gf_mul(ty, p.y, zi);
    gf_pack(s, ty);
    s[31] ^= static_cast<u8>(gf_par(tx) << 7);
}

[[nodiscard]] inline auto ge_frombytes(GeExt& h, u8 const s[32]) noexcept -> bool {
    if ((s[31] & 0x7fu) == 0x7fu) {
        bool all_ff = true;
        for (int i = 1; i < 31; ++i) {
            if (s[i] != 0xffu) {
                all_ff = false;
                break;
            }
        }
        if (all_ff && s[0] >= 0xedu) return false;
    }

    for (int i = 0; i < 16; ++i) {
        h.y.v[i] = static_cast<i64>(s[2 * i]) + (static_cast<i64>(s[2 * i + 1]) << 8);
    }
    h.y.v[15] &= 0x7fff;
    gf_set(h.z, 1);

    Gf u{}, v{}, v3{}, vxx{}, chk{}, one{};
    gf_set(one, 1);
    gf_sq(u, h.y);
    gf_mul(v, u, kGfD);
    gf_sub(u, u, one);
    gf_add(v, v, one);

    gf_sq(v3, v);
    gf_mul(v3, v3, v);
    gf_sq(h.x, v3);
    gf_mul(h.x, h.x, v);
    gf_mul(h.x, h.x, u);

    gf_pow2523(h.x, h.x);
    gf_mul(h.x, h.x, v3);
    gf_mul(h.x, h.x, u);

    gf_sq(vxx, h.x);
    gf_mul(vxx, vxx, v);
    gf_sub(chk, vxx, u);
    if (gf_neq(chk, kGfZero)) {
        gf_add(chk, vxx, u);
        if (gf_neq(chk, kGfZero)) return false;
        gf_mul(h.x, h.x, kGfI);
    }

    int const sign = (s[31] >> 7) & 1;
    if (!gf_neq(h.x, kGfZero) && sign == 1) return false;
    if (gf_par(h.x) != sign) {
        gf_sub(h.x, kGfZero, h.x);
    }
    gf_mul(h.t, h.x, h.y);
    return true;
}

inline void ge_scalarmult(GeExt& r, GeExt const& p, u8 const s[32]) noexcept {
    ge_zero(r);
    for (int i = 255; i >= 0; --i) {
        ge_add(r, r, r);
        if ((s[i >> 3] >> (i & 7)) & 1) {
            ge_add(r, r, p);
        }
    }
}

[[nodiscard]] inline auto sc_is_canonical(u8 const s[32]) noexcept -> bool {
    for (int i = 31; i >= 0; --i) {
        if (s[i] < kEdL[i]) return true;
        if (s[i] > kEdL[i]) return false;
    }
    return false;
}

inline void sc_sub_L_if_needed(u8 s[32]) noexcept {
    if (sc_is_canonical(s)) return;
    i32 borrow = 0;
    for (int i = 0; i < 32; ++i) {
        i32 const diff = static_cast<i32>(s[i]) - static_cast<i32>(kEdL[i]) - borrow;
        if (diff < 0) {
            s[i]   = static_cast<u8>(diff + 256);
            borrow = 1;
        } else {
            s[i]   = static_cast<u8>(diff);
            borrow = 0;
        }
    }
}

inline void mod_L(u8 out[32], i64 x[64]) noexcept {
    for (int i = 0; i < 63; ++i) {
        x[i + 1] += x[i] >> 8;
        x[i] &= 255;
    }
    for (int i = 63; i >= 32; --i) {
        i64 carry = 0;
        for (int j = i - 32, k = 0; j < i - 12; ++j, ++k) {
            x[j] += carry - 16 * x[i] * static_cast<i64>(kEdL[k]);
            carry = (x[j] + 128) >> 8;
            x[j] -= carry << 8;
        }
        x[i - 12] += carry;
        x[i] = 0;
    }
    i64 carry = 0;
    i64 const q = x[31] >> 4;
    for (int j = 0; j < 32; ++j) {
        x[j] += carry - q * static_cast<i64>(kEdL[j]);
        carry = x[j] >> 8;
        x[j] &= 255;
    }
    for (int j = 0; j < 32; ++j) {
        x[j] -= carry * static_cast<i64>(kEdL[j]);
    }
    for (int i = 0; i < 32; ++i) {
        if (i + 1 < 64) x[i + 1] += x[i] >> 8;
        out[i] = static_cast<u8>(x[i] & 255);
    }
    sc_sub_L_if_needed(out);
}

inline void sc_reduce(u8 r[64]) noexcept {
    i64 x[64]{};
    for (int i = 0; i < 64; ++i) x[i] = static_cast<i64>(r[i]);
    u8 out[32]{};
    mod_L(out, x);
    for (int i = 0; i < 32; ++i) r[i] = out[i];
    for (int i = 32; i < 64; ++i) r[i] = 0u;
}

inline void sc_muladd(u8 s[32], u8 const a[32], u8 const b[32], u8 const c[32]) noexcept {
    i64 x[64]{};
    for (int i = 0; i < 32; ++i) x[i] = static_cast<i64>(c[i]);
    for (int i = 0; i < 32; ++i) {
        for (int j = 0; j < 32; ++j) {
            x[i + j] += static_cast<i64>(a[i]) * static_cast<i64>(b[j]);
        }
    }
    mod_L(s, x);
}

inline void clamp_scalar(u8 s[32]) noexcept {
    s[0] &= 248u;
    s[31] &= 127u;
    s[31] |= 64u;
}

} // namespace detail::ed25519

inline void ed25519_pubkey(u8 pub_out[32], u8 const seed[32]) noexcept {
    if (!pub_out || !seed) return;
    u8 az[64]{};
    Sha512 h_ctx;
    h_ctx.update(seed, 32u);
    h_ctx.finalize(az);
    detail::ed25519::clamp_scalar(az);

    detail::ed25519::GeExt B{}, A{};
    detail::ed25519::ge_base(B);
    detail::ed25519::ge_scalarmult(A, B, az);
    detail::ed25519::ge_pack(pub_out, A);
}

inline void ed25519_sign(u8 sig_out[64], ByteSlice msg,
                         u8 const pub[32], u8 const seed[32]) noexcept {
    if (!sig_out || !pub || !seed || (!msg.data && msg.size > 0u)) return;
    u8 az[64]{};
    Sha512 az_ctx;
    az_ctx.update(seed, 32u);
    az_ctx.finalize(az);
    detail::ed25519::clamp_scalar(az);

    u8 r[64]{};
    Sha512 r_ctx;
    r_ctx.update(az + 32u, 32u);
    if (msg.size > 0u) r_ctx.update(msg.data, msg.size);
    r_ctx.finalize(r);
    detail::ed25519::sc_reduce(r);

    detail::ed25519::GeExt B{}, R{};
    detail::ed25519::ge_base(B);
    detail::ed25519::ge_scalarmult(R, B, r);
    detail::ed25519::ge_pack(sig_out, R);

    u8 k[64]{};
    Sha512 k_ctx;
    k_ctx.update(sig_out, 32u);
    k_ctx.update(pub, 32u);
    if (msg.size > 0u) k_ctx.update(msg.data, msg.size);
    k_ctx.finalize(k);
    detail::ed25519::sc_reduce(k);

    detail::ed25519::sc_muladd(sig_out + 32u, k, az, r);
}

[[nodiscard]] inline auto ed25519_verify(ByteSlice msg,
                                         u8 const sig[64],
                                         u8 const pub[32]) noexcept -> bool {
    if (!sig || !pub || (!msg.data && msg.size > 0u)) return false;
    u8 const* r_enc = sig;
    u8 const* s_enc = sig + 32u;
    if (!detail::ed25519::sc_is_canonical(s_enc)) return false;

    detail::ed25519::GeExt A{}, R{};
    if (!detail::ed25519::ge_frombytes(A, pub)) return false;
    if (!detail::ed25519::ge_frombytes(R, r_enc)) return false;

    u8 h[64]{};
    Sha512 k_ctx;
    k_ctx.update(r_enc, 32u);
    k_ctx.update(pub, 32u);
    if (msg.size > 0u) k_ctx.update(msg.data, msg.size);
    k_ctx.finalize(h);
    detail::ed25519::sc_reduce(h);

    detail::ed25519::GeExt B{}, sb{}, ha{}, rhs{};
    detail::ed25519::ge_base(B);
    detail::ed25519::ge_scalarmult(sb, B, s_enc);
    detail::ed25519::ge_scalarmult(ha, A, h);
    detail::ed25519::ge_add(rhs, R, ha);
    return detail::ed25519::ge_equal(sb, rhs);
}

// Verify Sail Signature[96] = pubkey[32] || sig[64] over "NextOS.Sail.1\0" || Index.json.
[[nodiscard]] inline auto ed25519_verify_sail(ByteSlice sig96, ByteSlice index_json) noexcept -> bool {
    if (sig96.size != kSailSigBytes) return false;
    u8 const* pub   = sig96.data;
    u8 const* sig   = sig96.data + 32u;
    u8 const* r_enc = sig;
    u8 const* s_enc = sig + 32u;
    if (!detail::ed25519::sc_is_canonical(s_enc)) return false;

    detail::ed25519::GeExt A{}, R{};
    if (!detail::ed25519::ge_frombytes(A, pub)) return false;
    if (!detail::ed25519::ge_frombytes(R, r_enc)) return false;

    u8 h[64]{};
    Sha512 k_ctx;
    k_ctx.update(r_enc, 32u);
    k_ctx.update(pub, 32u);
    k_ctx.update(kSailDomain, sizeof(kSailDomain));
    if (index_json.size > 0u) k_ctx.update(index_json.data, index_json.size);
    k_ctx.finalize(h);
    detail::ed25519::sc_reduce(h);

    detail::ed25519::GeExt B{}, sb{}, ha{}, rhs{};
    detail::ed25519::ge_base(B);
    detail::ed25519::ge_scalarmult(sb, B, s_enc);
    detail::ed25519::ge_scalarmult(ha, A, h);
    detail::ed25519::ge_add(rhs, R, ha);
    return detail::ed25519::ge_equal(sb, rhs);
}

inline void ed25519_sign_sail(u8 sig96_out[96], ByteSlice index_json, u8 const seed[32]) noexcept {
    if (!sig96_out || !seed) return;
    u8* pub = sig96_out;
    u8* sig = sig96_out + 32u;
    ed25519_pubkey(pub, seed);

    u8 az[64]{};
    Sha512 az_ctx;
    az_ctx.update(seed, 32u);
    az_ctx.finalize(az);
    detail::ed25519::clamp_scalar(az);

    u8 r[64]{};
    Sha512 r_ctx;
    r_ctx.update(az + 32u, 32u);
    r_ctx.update(kSailDomain, sizeof(kSailDomain));
    if (index_json.size > 0u) r_ctx.update(index_json.data, index_json.size);
    r_ctx.finalize(r);
    detail::ed25519::sc_reduce(r);

    detail::ed25519::GeExt B{}, R{};
    detail::ed25519::ge_base(B);
    detail::ed25519::ge_scalarmult(R, B, r);
    detail::ed25519::ge_pack(sig, R);

    u8 k[64]{};
    Sha512 k_ctx;
    k_ctx.update(sig, 32u);
    k_ctx.update(pub, 32u);
    k_ctx.update(kSailDomain, sizeof(kSailDomain));
    if (index_json.size > 0u) k_ctx.update(index_json.data, index_json.size);
    k_ctx.finalize(k);
    detail::ed25519::sc_reduce(k);

    detail::ed25519::sc_muladd(sig + 32u, k, az, r);
}

} // namespace next::vela::crypto
