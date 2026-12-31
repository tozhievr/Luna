/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Relocate;
import Types;
import Memory;
import Bytes;
import Hash;
import Pack;

export namespace luna::native
{
    constexpr Id Page = 4096;
    Id states[FrameStateLimit];
    Byte unwind[(FrameStateLimit + 1) * 32];
    Byte packed[ImageLimit];

    auto SealProgram(Workspace& w) noexcept -> bool
    {
        Id entry = EntryPoint(w, "start", 1);
        if (!entry) return Fail(w, "expected int start(void*)");
        const auto& fn = w.Routines[entry];
        Id arg = w.Arguments[fn.First].TypeId;
        if (w.Names[fn.SymbolId].TypeId != Int || (fn.Flags & MsAbi)
            || w.Shapes[arg].Kind != PointerType || w.Shapes[arg].Base != VoidType)
            return Fail(w, "invalid SEAL START signature");
        w.FrameStates = states;
        w.InitLabel = LabelId(w);
        w.Entry = Page;
        w.CodeSize = Page;
        for (Id i = 1; i <= w.Symbols && !w.Status; ++i)
            if (RuntimeScalar(w, w.Names[i])) GlobalLabel(w, i);

        // Preserve the call block and align RSP across initialization.
        Emit(w, 0xfa1e0ff3, 4);
        One(w, 0x57);
        FrameState(w, 3);
        One(w, 0xe8);
        Relative(w, w.InitLabel);
        One(w, 0x5f);
        FrameState(w, 0);
        One(w, 0xe9);
        Relative(w, Schedule(w, entry));
        return FinishProgram(w);
    }

    auto SealFrames(Workspace& w, Id end) noexcept -> Id
    {
        Id begin = Page;
        Id state = 0;
        Id count = 0;
        for (Id i = 0; i <= w.FrameCount; ++i)
        {
            Id next = i == w.FrameCount ? end : states[i] >> 2;
            if (next > begin)
            {
                Byte* row = unwind + 32 * count++;
                Little(row, begin, 8);
                Little(row + 8, next, 8);
                row[16] = state == 2 ? 1 : 0;
                Little(row + 20, state ? 16 : 8, 4);
                Little(row + 24, 0xfffffff8u, 4);
                Little(row + 28, state == 1 || state == 2 ? 0xfffffff0u : 0x80000000u, 4);
            }
            begin = next;
            if (i < w.FrameCount) state = states[i] & 3;
        }
        return count;
    }

    auto RegionRow(Byte* row, Id kind, Id rva, Id size, Id used, Id meta) noexcept -> void
    {
        Little(row, kind, 2);
        Little(row + 4, Page, 4);
        Little(row + 8, rva, 8);
        Little(row + 16, size, 8);
        if (used) Little(row + 24, meta + rva - Page, 8);
        Little(row + 32, used, 8);
    }

    auto SealImage(Workspace& w, const Byte* publisher, Word epoch) noexcept -> Id
    {
        Id constants = Align(w.CodeSize, Page);
        Id data = constants + Align(w.ReadOnlySize, Page);
        Id zeros = data + Align(w.DataSize, Page);
        Id end = zeros + Align(w.ZeroSize, Page);
        if (zeros > ImageLimit || end > 256u * 1024u * 1024u)
            return Limit(w, "SEAL image exceeds compiler budget");
        Link(w, constants, data, zeros);
        if (w.Status) return 0;
        seal::Fill(w.Image + w.CodeSize, 0xcc, constants - w.CodeSize);
        seal::Copy(w.Image + constants, w.Data, w.ReadOnlySize);
        seal::Copy(w.Image + data, w.Data + DataLimit - w.DataSize, w.DataSize);

        Byte manifest[160]{};
        auto product = seal::Blake3(reinterpret_cast<const Byte*>(w.Package), w.PackageLength);
        seal::StoreHash(manifest, product);
        seal::Copy(manifest + 32, publisher, 32);
        Little(manifest + 96, epoch, 8);
        Little(manifest + 104, 1, 4);
        Little(manifest + 112, 16, 4);
        Little(manifest + 116, 16, 4);
        Little(manifest + 120, 8, 4);
        Little(manifest + 124, 1, 4);
        Little(manifest + 128, end + 16777216, 8);
        Little(manifest + 136, 1000000000, 8);
        Little(manifest + 144, 1000000000, 8);

        Byte entry[32]{};
        Little(entry, w.Entry, 8);
        Little(entry + 8, 1, 2);
        Little(entry + 20, 16, 4);
        Little(entry + 24, 0xffffffffu, 4);
        Byte cfi[40]{};
        Byte role[8]{};
        role[0] = 1;
        Little(cfi, w.Entry, 8);
        auto signature = seal::HashConcat("entry", role, 8);
        seal::StoreHash(cfi + 8, signature);

        Id frames = SealFrames(w, constants);
        Id count = 1;
        if (data > constants) ++count;
        if (zeros > data) ++count;
        if (end > zeros) ++count;
        Id meta = Align(64 + 5 * 32 + 160 + count * 48 + 32 + 40 + frames * 32, Page);
        Byte regions[192]{};
        RegionRow(regions, 1, Page, constants - Page, constants - Page, meta);
        Id pos = 48;
        if (data > constants)
        {
            RegionRow(regions + pos, 2, constants, data - constants, w.ReadOnlySize, meta);
            pos += 48;
        }
        if (zeros > data)
        {
            RegionRow(regions + pos, 4, data, zeros - data, w.DataSize, meta);
            pos += 48;
        }
        if (end > zeros) RegionRow(regions + pos, 5, zeros, end - zeros, 0, meta);

        seal::TableBlob tables[5] = {
            {1, 160, 1, manifest, 160},
            {2, 48, count, regions, count * 48},
            {9, 32, 1, entry, 32},
            {12, 40, 1, cfi, 40},
            {13, 32, frames, unwind, frames * 32}};
        seal::u64 bytes = 0;
        if (!seal::PackImage(seal::Profile::X, 3, tables, 5, w.Image + Page,
            zeros - Page, packed, ImageLimit, bytes)) return Fail(w, "cannot pack SEAL/X");
        seal::Copy(w.Image, packed, bytes);
        return static_cast<Id>(bytes);
    }
}
