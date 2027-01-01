/*
    Luna - C++ Compiler
    MIT Licensed Component
    SEAL/L v1. Resolve wire records from the same type graph as the generated code.
*/

export import Native.Seal;
import Types;
import Memory;
import Bytes;
import Hash;
import Pack;
import Library.Contract;

export namespace luna::native
{
    constexpr Id ServiceLimit = 256;
    constexpr Id WireLimit = 1024;
    constexpr Id FieldLimit = 8192;

    struct WireField
    {
        Id Tag;
        Id Type;
        Id Repeat;
        Id Offset;
    };

    struct WireRecord
    {
        seal::Hash Identity;
        Id Kind;
        Id Depth;
        Id Bytes;
        Id First;
        Id Fields;
        Id Sorted;
    };

    struct Service
    {
        Id FunctionId;
        Id Input;
        Id Output;
        Id Rva;
    };

    struct Catalogue
    {
        WireRecord Messages[WireLimit];
        WireField Members[FieldLimit];
        Service Methods[ServiceLimit];
        Id Known[TypeLimit];
        Id Order[WireLimit];
        Id Count;
        Id Fields;
        Id Services;
        Byte Types[48 * WireLimit];
        Byte FieldsData[16 * FieldLimit];
        Byte Slots[48 * ServiceLimit];
        Byte Entries[32 * ServiceLimit];
        Byte Targets[40 * ServiceLimit];
    };

    Catalogue catalogue;

    // A record's companion enum assigns explicit tags. A slot's input and
    // output aliases are resolved by the frontend. Their names stay local.
    auto Related(Workspace& w, Id name, const char* ending, Id owner) noexcept -> Id
    {
        char text[224];
        Id length = 0;
        if (name)
        {
            const auto& t = w.Stream[name];
            if (t.Length > 192) return Fail(w, "S101 ABI identifier too long");
            for (Id i = 0; i < t.Length; ++i) text[length++] = w.Source[t.Begin + i];
        }
        for (Id i = 0; ending[i]; ++i) text[length++] = ending[i];
        text[length] = 0;
        Id found = 0;
        for (Id i = 1; i <= w.Symbols; ++i)
        {
            const auto& s = w.Names[i];
            if (s.Scope != owner || s.Kind != Alias || !s.Name || s.Name >= TokenLimit || !Is(w, s.Name, text)) continue;
            if (s.ModuleId != 1 && !Visible(w, i)) continue;
            if (found && found != s.TypeId) return Fail(w, "S102 conflicting wire declaration");
            found = s.TypeId;
        }
        if (!found) return Fail(w, "S101 missing slot type, field tags or SealSlots");
        return found;
    }

    auto Primitive(Id type) noexcept -> Id
    {
        if (type == VoidType) return 0;
        if (type == UChar) return 1;
        if (type == UShort) return 2;
        if (type == UInt) return 3;
        if (type == ULong) return 4;
        if (type == Int) return 5;
        if (type == Long) return 6;
        return 7;
    }

    auto Describe(Workspace& w, Catalogue& c, Id type, Id level) noexcept -> Id
    {
        if (w.Status) return 0;
        if (level > 64) return Fail(w, "S101 wire type depth exceeds 64");
        if (c.Known[type]) return c.Known[type];
        if (!type || c.Count + 1 >= WireLimit) return Limit(w, "too many wire records");
        const auto& t = w.Shapes[type];
        WireRecord row{};
        row.Kind = Primitive(MachineType(w, type));
        if (row.Kind < 7) row.Bytes = seal::PrimitiveSize(static_cast<seal::TypeKind>(row.Kind));
        else
        {
            if (t.Kind != RecordType || t.Base || !t.First || t.DispatchCount || t.Constructor ||
                t.Destructor || (t.Flags & (UnionType | NonPublic)))
                return Fail(w, "S101 unsupported message field or class");
            const auto& decl = w.Names[t.Declaration];
            Id tags = Related(w, decl.Name, "Tags", decl.Scope);
            if (w.Shapes[tags].Kind != EnumType || w.Shapes[tags].Base != UInt)
                return Fail(w, "S101 field tags must be an unsigned enum");
            for (Id i = t.First; i; i = w.Names[i].Member) ++row.Fields;
            if (row.Fields > FieldLimit - c.Fields) return Limit(w, "too many wire fields");
            row.First = c.Fields;
            c.Fields += row.Fields;
            Id count = 0;
            for (Id item = w.Shapes[tags].First; item && !w.Status; item = w.Names[item].Member)
            {
                const auto& tag = w.Names[item];
                Id member = Find(w, t.Scope, tag.Name);
                const auto& field = w.Names[member];
                if (!tag.Value || count >= row.Fields || field.Kind != Field || field.Scope != t.Scope)
                    return Fail(w, "S102 missing or invalid member tag");
                Id value = field.TypeId;
                Id repeat = 1;
                if (w.Shapes[value].Kind == ArrayType)
                {
                    repeat = w.Shapes[value].Count;
                    value = w.Shapes[value].Base;
                }
                Id child = Describe(w, c, value, level + 1);
                if (w.Status) return 0;
                Id pos = row.First + count;
                for (Id j = row.First; j < pos; ++j)
                    if (c.Members[j].Tag == tag.Value) return Fail(w, "S102 duplicate tag");
                while (pos > row.First && c.Members[pos - 1].Tag > tag.Value)
                {
                    c.Members[pos] = c.Members[pos - 1];
                    --pos;
                }
                c.Members[pos] = {static_cast<Id>(tag.Value), child, repeat, 0};
                ++count;
            }
            if (count != row.Fields) return Fail(w, "S102 every member requires an explicit tag");
            for (Id i = 0; i < count; ++i)
            {
                auto& member = c.Members[row.First + i];
                const auto& child = c.Messages[member.Type];
                if (!child.Bytes || !member.Repeat || member.Repeat > (seal::MessageLimit - row.Bytes) / child.Bytes)
                    return Fail(w, "S101 invalid wire size");
                member.Offset = row.Bytes;
                row.Bytes += child.Bytes * member.Repeat;
                if (row.Depth <= child.Depth) row.Depth = child.Depth + 1;
            }
            if (row.Depth > 64) return Fail(w, "S101 wire type depth exceeds 64");
        }
        seal::Hasher h{};
        seal::BeginType(h, row.Kind, row.Bytes, row.Fields);
        for (Id i = 0; i < row.Fields; ++i)
        {
            const auto& f = c.Members[row.First + i];
            seal::AddField(h, f.Tag, c.Messages[f.Type].Identity, f.Offset, f.Repeat);
        }
        row.Identity = h.Finish();
        Id pos = c.Count;
        while (pos)
        {
            const auto& prior = c.Messages[c.Order[pos - 1]];
            if (prior.Depth < row.Depth) break;
            if (prior.Depth == row.Depth)
            {
                int order = seal::HashCompare(prior.Identity, row.Identity);
                if (!order)
                {
                    c.Fields -= row.Fields;
                    c.Known[type] = c.Order[pos - 1];
                    return c.Known[type];
                }
                if (order < 0) break;
            }
            --pos;
        }
        for (Id i = c.Count; i > pos; --i) c.Order[i] = c.Order[i - 1];
        Id id = ++c.Count;
        c.Order[pos] = id;
        c.Known[type] = id;
        c.Messages[id] = row;
        return id;
    }

    auto Services(Workspace& w, Catalogue& c) noexcept -> bool
    {
        w.File = 1;
        Id names = Related(w, 0, "SealSlots", 1);
        if (!names || w.Shapes[names].Kind != EnumType || w.Shapes[names].Base != UInt)
            return Fail(w, "S101 expected enum class SealSlots : unsigned");
        for (Id slot = w.Shapes[names].First; slot && !w.Status; slot = w.Names[slot].Member)
        {
            const auto& name = w.Names[slot];
            if (name.Value != c.Services) return Fail(w, "S103 slots must start at zero and increase by one");
            if (c.Services == ServiceLimit) return Limit(w, "too many services");
            auto& service = c.Methods[c.Services++];
            for (Id i = 1; i <= w.Functions; ++i)
            {
                const auto& fn = w.Routines[i];
                const auto& sym = w.Names[fn.SymbolId];
                if (!fn.Body || sym.ModuleId != 1 || sym.Scope != 1 || sym.Name != name.Name) continue;
                if (service.FunctionId || fn.Count != 1 || sym.TypeId != Int || (fn.Flags & MsAbi))
                    return Fail(w, "S104 expected unique int service(void*)");
                Id arg = w.Arguments[fn.First].TypeId;
                if (w.Shapes[arg].Kind != PointerType || w.Shapes[arg].Base != VoidType)
                    return Fail(w, "S104 expected call block pointer");
                service.FunctionId = i;
            }
            if (!service.FunctionId) return Fail(w, "S104 missing service body");
            service.Input = Describe(w, c, Related(w, name.Name, "Input", 1), 0);
            service.Output = Describe(w, c, Related(w, name.Name, "Output", 1), 0);
        }
        return !w.Status && (c.Services || Fail(w, "S104 library must export a service"));
    }

    auto MatchingTarget(Workspace& w, const Function& site, const Function& target) noexcept -> bool
    {
        if (!target.AddressTaken || !target.Label || !target.Body || target.Owner ||
            ((site.Flags ^ target.Flags) & MsAbi) || site.Count != target.Count ||
            w.Names[target.SymbolId].TypeId != site.GateResult) return false;
        for (Id i = 0; i < site.Count; ++i)
            if (w.Arguments[site.First + i].TypeId != w.Arguments[target.First + i].TypeId) return false;
        return true;
    }

    auto LibraryProgram(Workspace& w, Catalogue& c) noexcept -> bool
    {
        if (!Services(w, c)) return false;
        w.FrameStates = states;
        w.LibraryTarget = true;
        w.InitLabel = LabelId(w);
        w.CodeSize = Page;
        for (Id i = 1; i <= w.Symbols; ++i)
            if (RuntimeScalar(w, w.Names[i])) return Fail(w, "S106 hidden global initializer");
        for (Id i = 0; i < c.Services; ++i)
        {
            auto& method = c.Methods[i];
            method.Rva = w.CodeSize;
            Emit(w, 0xfa1e0ff3, 4);
            Jump(w, Schedule(w, method.FunctionId));
        }
        if (!FinishProgram(w)) return false;
        if (w.InitCount) return Fail(w, "S106 dynamic initialization needs an explicit INIT");
        // Lower address-taken callbacks to a type-specific list of direct
        // branches. Unknown addresses trap. No indirect branch enters a body.
        for (Id i = 1; i <= w.Functions && !w.Status; ++i)
        {
            const auto& site = w.Routines[i];
            if (!site.CallGate) continue;
            Here(w, site.CallGate);
            for (Id j = 1; j <= w.Functions; ++j)
            {
                const auto& target = w.Routines[j];
                if (!MatchingTarget(w, site, target)) continue;
                Emit(w, 0x158d4c, 3); // lea r10,[rip+target]
                Relative(w, target.Label);
                Emit(w, 0xd3394d, 3); // cmp r11,r10
                Emit(w, 0x840f, 2);
                Relative(w, target.Label);
            }
            Emit(w, 0x0b0f, 2);
        }
        return !w.Status;
    }

    auto EmitCatalogue(Catalogue& c, seal::Hash family) noexcept -> Id
    {
        Id fields = 0;
        for (Id i = 0; i < c.Count; ++i)
        {
            auto& row = c.Messages[c.Order[i]];
            row.Sorted = i;
            Byte* p = c.Types + i * 48;
            seal::StoreHash(p, row.Identity);
            Little(p + 32, row.Kind, 2);
            Little(p + 36, row.Bytes, 4);
            Little(p + 40, row.Fields ? fields : 0, 4);
            Little(p + 44, row.Fields, 4);
            for (Id j = 0; j < row.Fields; ++j)
            {
                const auto& field = c.Members[row.First + j];
                Byte* f = c.FieldsData + fields++ * 16;
                Little(f, field.Tag, 4);
                Little(f + 4, c.Messages[field.Type].Sorted, 4);
                Little(f + 8, field.Offset, 4);
                Little(f + 12, field.Repeat, 4);
            }
        }
        auto prefix = seal::FirstPrefix(family);
        for (Id i = 0; i < c.Services; ++i)
        {
            const auto& fn = c.Methods[i];
            const auto& input = c.Messages[fn.Input];
            const auto& output = c.Messages[fn.Output];
            Byte kind = input.Bytes ? 1 : 3;
            auto sig = seal::ServiceSignature(kind, 2, input.Identity, output.Identity);
            prefix = seal::NextPrefix(prefix, i, sig);
            Byte* slot = c.Slots + i * 48;
            seal::StoreHash(slot, prefix);
            Little(slot + 32, input.Sorted, 4);
            Little(slot + 36, output.Sorted, 4);
            Little(slot + 40, i, 4);
            slot[44] = kind;
            slot[45] = 2;
            Byte* entry = c.Entries + i * 32;
            Little(entry, fn.Rva, 8);
            Little(entry + 8, 3, 2);
            Little(entry + 20, 16, 4);
            Little(entry + 24, 0xffffffffu, 4);
            Byte* target = c.Targets + i * 40;
            Little(target, fn.Rva, 8);
            seal::StoreHash(target + 8, sig);
        }
        return fields;
    }


    auto LibraryImage(Workspace& w, Catalogue& c, const char* group, const Byte* publisher, Word epoch) noexcept -> Id
    {
        Id constants = Align(w.CodeSize, Page);
        Id data = constants + Align(w.ReadOnlySize, Page);
        Id zero = data + Align(w.DataSize, Page);
        Id end = zero + Align(w.ZeroSize, Page);
        if (zero > ImageLimit || end < zero || end > 256u * 1024u * 1024u)
            return Limit(w, "SEAL library exceeds compiler budget");
        Link(w, constants, data, zero);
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

        Byte iface[40]{};
        auto family = seal::Blake3(group);
        seal::StoreHash(iface, family);
        Little(iface + 36, c.Services, 4);
        Id fields = EmitCatalogue(c, family);
        Id frames = SealFrames(w, constants);
        Byte regions[192]{};
        Id count = 1;
        if (data > constants) ++count;
        if (zero > data) ++count;
        if (end > zero) ++count;
        seal::TableBlob tables[9]{};
        Id n = 0;
        tables[n++] = {1, 160, 1, manifest, 160};
        tables[n++] = {2, 48, count, regions, count * 48};
        tables[n++] = {3, 48, c.Count, c.Types, c.Count * 48};
        if (fields) tables[n++] = {4, 16, fields, c.FieldsData, fields * 16};
        tables[n++] = {5, 40, 1, iface, 40};
        tables[n++] = {6, 48, c.Services, c.Slots, c.Services * 48};
        tables[n++] = {9, 32, c.Services, c.Entries, c.Services * 32};
        tables[n++] = {12, 40, c.Services, c.Targets, c.Services * 40};
        tables[n++] = {13, 32, frames, unwind, frames * 32};
        Id bytes = 64 + n * 32;
        for (Id i = 0; i < n; ++i) bytes += tables[i].Length;
        Id meta = Align(bytes, Page);
        Id pos = 48;
        RegionRow(regions, 1, Page, constants - Page, constants - Page, meta);
        if (data > constants)
        {
            RegionRow(regions + pos, 2, constants, data - constants, w.ReadOnlySize, meta);
            pos += 48;
        }
        if (zero > data)
        {
            RegionRow(regions + pos, 4, data, zero - data, w.DataSize, meta);
            pos += 48;
        }
        if (end > zero) RegionRow(regions + pos, 5, zero, end - zero, 0, meta);
        seal::u64 result{};
        if (!seal::PackImage(seal::Profile::L, 3, tables, n, w.Image + Page, zero - Page,
            packed, ImageLimit, result)) return Fail(w, "cannot pack SEAL/L");
        seal::Copy(w.Image, packed, result);
        return static_cast<Id>(result);
    }
}
