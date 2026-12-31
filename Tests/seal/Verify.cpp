/*
    Luna - C++ Compiler
    MIT Licensed Component
    In-memory interoperability test. Public fixtures only. No signed output.
*/

import Types;
import Bytes;
import Memory;
import Format;
import Pack;
import Hash;
import Sign;
import Verify;
import Policy;
import Crypto.Ed25519;
import Crypto.MlDsa65;

import Luna.IO;

seal::u8 image[48 << 20];

bool Same(const char* first, const char* second)
{
    while (*first && *first == *second) { ++first; ++second; }
    return *first == *second;
}

int main(int argc, char** argv)
{
    if (argc == 3)
    {
        seal::u64 size = 0;
        if (!seal::MakeMinimalX(image, sizeof(image), size)) return 8;
        return luna::io::Write(reinterpret_cast<char const*>(image), size) ? 0 : 9;
    }
    seal::u8 ed[32]{};
    seal::u8 seed[32]{};
    seal::u8 ml[seal::MlDsa65SecretSize];
    seal::TrustKey test{};
    seal::Ed25519Public(ed, test.Ed);
    seal::MlDsa65Keypair(seed, test.Ml, ml);
    test.Key = seal::PublisherKey(test.Ed, test.Ml);
    bool library = argc == 2 && Same(argv[1], "library");
    if (argc == 2 && !library)
    {
        if (!Same(argv[1], "publisher")) return 64;
        char hex[64];
        unsigned i = 0;
        for (auto byte : test.Key.Bytes)
        {
            hex[i++] = "0123456789abcdef"[byte >> 4];
            hex[i++] = "0123456789abcdef"[byte & 15];
        }
        return luna::io::Write(hex, sizeof(hex)) ? 0 : 9;
    }
    seal::u64 size = 0;
    for (;;)
    {
        if (size == sizeof(image)) return 1;
        long count = luna::io::luna_read(0, image + size, sizeof(image) - size);
        if (count == -4) continue;
        if (count < 0) return 1;
        if (!count) break;
        size += static_cast<seal::u64>(count);
    }
    seal::Layout layout{};
    seal::Manifest manifest{};
    seal::Diagnostic diagnostic{};
    if (!seal::VerifyLayout(image, size, layout, diagnostic)) return 2;
    auto root = seal::LoadHash(image + layout.Head.SealOffset + 40);
    if (!seal::VerifyTreeFull(image, size, layout.Head.TreeOffset, root)) return 3;
    if (!seal::SignImage(image, size, ed, ml, test.Ed, test.Ml)) return 4;
    if (!seal::VerifyImage(image, size, &test, 1, layout, manifest, diagnostic)) return 5;
    seal::PolicyView policy{};
    policy.MinEpoch = 1;
    policy.HostCpu = 3;
    policy.MemoryLimit = 512ull << 20;
    if (!seal::VerifyPolicy(layout, manifest, root, policy, diagnostic)) return 6;
    auto expected = library ? seal::Profile::L : seal::Profile::X;
    if (manifest.Epoch != 1 || layout.Head.ProfileId != expected) return 7;
    return 0;
}
