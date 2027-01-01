/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Workspace;

export namespace luna::native
{
    // The LBMI trailer is lowercase SHA-256 over all preceding bytes.
    // Use the freestanding FIPS 180-4 routine from SDK/NextOS/Vela.Crypto
    // with Native's fixed-size types, without importing the Vela runtime.
    auto ArchiveRotate(Id x, Id n) noexcept -> Id
    {
        return (x >> n) | (x << (32 - n));
    }

    auto ArchiveBlock(Id* state, const Byte* bytes) noexcept -> void
    {
        constexpr Id k[64] = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u,
            0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
            0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u,
            0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
            0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
            0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
            0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
            0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
            0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au,
            0x5b9cca4fu, 0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
            0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
        };
        Id words[64];
        for (Id i = 0; i < 16; ++i)
        {
            const Byte* p = bytes + i * 4;
            words[i] = (static_cast<Id>(p[0]) << 24) | (static_cast<Id>(p[1]) << 16)
                | (static_cast<Id>(p[2]) << 8) | p[3];
        }
        for (Id i = 16; i < 64; ++i)
        {
            Id x = words[i - 15];
            Id y = words[i - 2];
            Id s0 = ArchiveRotate(x, 7) ^ ArchiveRotate(x, 18) ^ (x >> 3);
            Id s1 = ArchiveRotate(y, 17) ^ ArchiveRotate(y, 19) ^ (y >> 10);
            words[i] = words[i - 16] + s0 + words[i - 7] + s1;
        }
        Id a = state[0];
        Id b = state[1];
        Id c = state[2];
        Id d = state[3];
        Id e = state[4];
        Id f = state[5];
        Id g = state[6];
        Id h = state[7];
        for (Id i = 0; i < 64; ++i)
        {
            Id s1 = ArchiveRotate(e, 6) ^ ArchiveRotate(e, 11) ^ ArchiveRotate(e, 25);
            Id choice = (e & f) ^ ((~e) & g);
            Id t1 = h + s1 + choice + k[i] + words[i];
            Id s0 = ArchiveRotate(a, 2) ^ ArchiveRotate(a, 13) ^ ArchiveRotate(a, 22);
            Id majority = (a & b) ^ (a & c) ^ (b & c);
            Id t2 = s0 + majority;
            h = g;
            g = f;
            f = e;
            e = d + t1;
            d = c;
            c = b;
            b = a;
            a = t1 + t2;
        }
        state[0] += a;
        state[1] += b;
        state[2] += c;
        state[3] += d;
        state[4] += e;
        state[5] += f;
        state[6] += g;
        state[7] += h;
    }

    auto ArchiveDigest(const Byte* data, Id length, char* digest) noexcept -> void
    {
        Id state[8] = { 0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
            0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u };
        Id offset = 0;
        while (length - offset >= 64)
        {
            ArchiveBlock(state, data + offset);
            offset += 64;
        }
        Byte tail[128]{};
        Id rest = length - offset;
        for (Id i = 0; i < rest; ++i) tail[i] = data[offset + i];
        tail[rest] = 128;
        Id padded = rest < 56 ? 64 : 128;
        Word bits = static_cast<Word>(length) * 8;
        for (Id i = 0; i < 8; ++i) tail[padded - 1 - i] = static_cast<Byte>(bits >> (i * 8));
        ArchiveBlock(state, tail);
        if (padded == 128) ArchiveBlock(state, tail + 64);
        const char* hex = "0123456789abcdef";
        for (Id i = 0; i < 64; ++i)
            digest[i] = hex[(state[i / 8] >> (28 - (i % 8) * 4)) & 15];
    }
}
