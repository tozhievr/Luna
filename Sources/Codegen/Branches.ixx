/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Printer;

export namespace luna::skarn
{
    struct BranchFixups
    {
        Index labels[2 * block_limit + 1];
        Index jumps[3 * block_limit];
        Index short_end[3 * block_limit];
        bool compact[3 * block_limit];
        Index targets[3 * block_limit];
        Index count;
        bool retry;

        auto Reset() noexcept -> void
        {
            count = 0;
            for (Index i = 0; i < 3 * block_limit; ++i) compact[i] = false;
        }

        auto Emit(Writer& out, Index target, Index cc) noexcept -> void
        {
            if (count >= 3 * block_limit || target > 2 * block_limit || (cc != none && cc > 15))
            {
                out.full = true;
                return;
            }
            short_end[count] = out.size + 2;
            targets[count] = target;
            if (compact[count]) out.Put(static_cast<char>(cc == none ? 0xeb : 0x70 | cc));
            else if (cc == none) out.Put(static_cast<char>(0xe9));
            else
            {
                out.Put(15);
                out.Put(static_cast<char>(0x80 | cc));
            }
            jumps[count] = out.size;
            Index width = compact[count] ? 1u : 4u;
            for (Index i = 0; i < width; ++i) out.Put(0);
            ++count;
        }

        auto Patch(Writer& out, Index pos, unsigned x) noexcept -> void
        {
            if (pos > out.size || out.size - pos < 4)
            {
                out.full = true;
                return;
            }
            for (unsigned i = 0; i < 4; ++i)
                out.bytes[pos + i] = static_cast<char>((x >> (8 * i)) & 255);
        }

        auto Resolve(Writer& out, Index pass) noexcept -> Error
        {
            if (out.full) return Error::Limit;
            retry = false;
            for (Index i = 0; i < count; ++i)
            {
                Index dest = labels[targets[i]];
                Index end = jumps[i] + (compact[i] ? 1 : 4);
                // For a forward jump both the label and the end move.
                // For a back edge only the end of the instruction moves.
                bool fits = dest < end ? dest <= short_end[i] && short_end[i] - dest <= 128
                                       : dest - end <= 127;
                if (compact[i])
                {
                    if (!fits) return Error::InvalidMachine;
                    out.bytes[jumps[i]] = static_cast<char>((dest - end) & 255);
                }
                else if (fits && pass < 3)
                {
                    compact[i] = true;
                    retry = true;
                }
                else Patch(out, jumps[i], dest - end);
            }
            return out.full ? Error::Limit : Error::Ok;
        }
    };
}
