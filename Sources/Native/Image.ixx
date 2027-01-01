/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Relocate;
import Vela.Wire;
import Vela.Crypto;

export namespace luna::native
{
    auto Map(Workspace& w, Id index, Id section, Id start, Id length) noexcept -> void
    {
        Byte* entry = w.Image + next::vela::kVelaHeaderBytes + next::vela::kDirEntryBytes
            + index * next::vela::kMapEntryBytes;
        Little(entry, start, 8);
        if (section != ZeroSection)
        {
            Little(entry + 8, start, 8);
            Little(entry + 16, length, 8);
        }
        Little(entry + 24, length, 8);
        entry[32] = static_cast<Byte>(section);
    }

    auto Image(Workspace& w) noexcept -> Id
    {
        Id page = w.PageSize ? w.PageSize : next::vela::kPage4K;
        Id constants = Align(w.CodeSize, page);
        Id data = constants + Align(w.ReadOnlySize, page);
        Id zeros = data + Align(w.DataSize, page);
        Id end = zeros + Align(w.ZeroSize, page);
        if (zeros > ImageLimit || end > 256u * 1024u * 1024u)
            return Limit(w, "image exceeds Vela process budget");
        Link(w, constants, data, zeros);
        if (w.Status) return 0;
        for (Id i = 0; i < w.ReadOnlySize; ++i) w.Image[constants + i] = w.Data[i];
        for (Id i = 0; i < w.DataSize; ++i) w.Image[data + i] = w.Data[DataLimit - w.DataSize + i];
        Id count = 0;
        Map(w, count++, TextSection, page, constants - page);
        if (constants < data) Map(w, count++, ConstSection, constants, data - constants);
        if (data < zeros) Map(w, count++, DataSection, data, zeros - data);
        if (zeros < end) Map(w, count++, ZeroSection, zeros, end - zeros);
        auto directory = w.Image + next::vela::kVelaHeaderBytes;
        Little(directory, static_cast<Id>(next::vela::DirType::Map), 2);
        Little(directory + 2, next::vela::kDirFlagRequired, 2);
        Little(directory + 4, next::vela::kMapEntryBytes, 4);
        Little(directory + 8, next::vela::kVelaHeaderBytes + next::vela::kDirEntryBytes, 8);
        Little(directory + 16, count, 8);
        Little(directory + 24, count * next::vela::kMapEntryBytes, 8);

        next::vela::VelaHeader header{};
        for (Id i = 0; i < 8; ++i) header.magic[i] = next::vela::kVelaMagic[i];
        header.major = next::vela::kFormatMajor;
        header.header_bytes = next::vela::kVelaHeaderBytes;
        header.kind = static_cast<Byte>(next::vela::ImageKind::Vela);
        header.isa = static_cast<Byte>(next::vela::Isa::X86_64);
        header.page_shift = page == next::vela::kPage16K ? next::vela::kPageShift16K : next::vela::kPageShift4K;
        header.abi = next::vela::kAbiV1;
        header.dir_count = 1;
        header.file_bytes = zeros;
        header.span = end;
        header.entry = w.Entry;
        header.dir_fo = next::vela::kVelaHeaderBytes;
        header.api_major = 1;
        header.stack_bytes = 4 * 1024 * 1024;
        header.hot_end = page;

        next::vela::Digest32 publisher{};
        for (Id i = 0; i < sizeof(w.Publisher); ++i) publisher.bytes[i] = w.Publisher[i];
        next::vela::StrView package{w.Package, w.PackageLength};
        next::vela::StrView name{"main", 4};
        header.module_id = next::vela::crypto::derive_module_id(publisher, package, name);
        next::vela::MutByteSlice bytes{w.Image, zeros};
        if (!next::vela::encode_vela_header(header, bytes)) return Fail(w, "invalid executable header");
        header.build_id = next::vela::crypto::sha256(bytes.as_const());
        if (!next::vela::encode_vela_header(header, bytes)) return Fail(w, "invalid build identity");
        return zeros;
    }
}
