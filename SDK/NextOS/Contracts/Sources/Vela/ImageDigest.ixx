/*
    NextOS - Incremental verification of system images
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Vela.Wire;
import Vela.Crypto;

export namespace next::vela
{
    namespace Hardware
    {
        extern "C" [[luna_msabi]] void NxSha256Blocks(u32*, const u8*, usize, const u32*) noexcept;
    }

    struct ImageDigest
    {
        crypto::Sha256 Context{};
        bool Accelerated{};

        template<class CpuQuery>
        auto Reset(CpuQuery Query) noexcept -> void
        {
            Context.reset();
            Accelerated = false;
            u32 A{}, B{}, C{}, D{};
            Query(0, 0, A, B, C, D);
            if (A < 7) return;
            Query(1, 0, A, B, C, D);
            if (!(C & (1u << 9))) return;
            Query(7, 0, A, B, C, D);
            Accelerated = (B & (1u << 29)) != 0;
        }

        auto Update(const u8* Data, usize Size) noexcept -> void
        {
            if (!Accelerated) return Context.update(Data, Size);
            // Use the same stream and padding for arbitrary partial reads.
            // Hardware consumes only consecutive, complete SHA-256 blocks.
            Context.UpdateBlocks(Data, Size,
                [](u32* State, const u8* Block, usize Count, const u32* K)
                {
                    Hardware::NxSha256Blocks(State, Block, Count, K);
                });
        }

        auto Finish() noexcept -> Digest32
        {
            return Context.finalize();
        }
    };
}
