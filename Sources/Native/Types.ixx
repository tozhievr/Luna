/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Modules;

export namespace luna::native
{
    constexpr Id VoidType = 1;
    constexpr Id Boolean = 2;
    constexpr Id Char = 3;
    constexpr Id SChar = 4;
    constexpr Id UChar = 5;
    constexpr Id Short = 6;
    constexpr Id UShort = 7;
    constexpr Id Int = 8;
    constexpr Id UInt = 9;
    // C++ long has its own overload identity, including on LP64.
    // Long and ULong are the full-width Native words (C++ long long).
    constexpr Id CLong = 10;
    constexpr Id CULong = 11;
    constexpr Id Long = 12;
    constexpr Id ULong = 13;
    constexpr Id Float = 14;
    constexpr Id Double = 15;
    constexpr Id Auto = 16;
    // The NextOS ABI keeps long double distinct for overload resolution,
    // with the same binary64 representation as double.
    constexpr Id LongDouble = 17;
    constexpr Id ReflectionInfo = 18;
    constexpr Id NullPointer = 19;
    constexpr Id PointerType = 17;
    constexpr Id ReferenceType = 18;
    constexpr Id ArrayType = 19;
    constexpr Id RecordType = 20;
    constexpr Id EnumType = 21;
    constexpr Id FunctionType = 22;
    constexpr Id MemberPointerType = 23;
    constexpr Id ReflectionType = 24;
    constexpr Id Packed = 1;
    constexpr Id UnionType = 2;
    constexpr Id NonPublic = 4;
    constexpr Id ScopedEnum = 8;

    constexpr Id Released = 18;
    constexpr Id Allocation = 17;
    constexpr Id GlobalBinding = 16;
    constexpr Id ObjectAlias = 15;
    constexpr Id GenericAlias = 14;
    constexpr Id GenericRecord = 9;
    constexpr Id GenericFunction = 10;
    constexpr Id GenericValue = 11;
    constexpr Id Concept = 12;
    constexpr Id PackArgument = 13;
    constexpr Id Namespace = 1;
    constexpr Id Alias = 2;
    constexpr Id Constant = 3;
    constexpr Id Global = 4;
    constexpr Id Field = 5;
    constexpr Id Routine = 6;
    constexpr Id Local = 7;
    constexpr Id Import = 8;

    constexpr Id Exported = 1;
    constexpr Id Static = 2;
    constexpr Id External = 4;
    constexpr Id ReadOnly = 8;
    constexpr Id Constructor = 16;
    constexpr Id Destructor = 32;
    constexpr Id Enqueued = 64;
    constexpr Id MsAbi = 128;
    constexpr Id Inline = 256;
    constexpr Id Immediate = 512;
    constexpr Id PrivateMember = 8388608;
    constexpr Id ProtectedMember = 16777216;
    constexpr Id FinalMember = 33554432;
    constexpr Id ExplicitMember = 67108864;
    constexpr Id MutableMember = 134217728;
    constexpr Id VolatileMember = 268435456;
    constexpr Id LValueMethod = 536870912;
    constexpr Id RValueMethod = 1073741824;
    constexpr Id CppLinkage = 2147483648u;
    constexpr Id Variadic = 4194304;
    constexpr Id NoUniqueAddress = 2097152;
    // This bit has separate meanings on variables and routines.
    constexpr Id ConstInit = 1048576;
    constexpr Id ImmediateOnly = 1048576;
    constexpr Id SecondaryBase = 524288;
    constexpr Id ContextRoutine = 524288; // routine, never a field
    constexpr Id RayExport = 262144;
    constexpr Id NoThrow = 131072;
    constexpr Id SeparateDefinition = 65536;
    constexpr Id Virtual = 8192;
    constexpr Id Override = 16384;
    constexpr Id Pure = 32768;
    constexpr Id ClosureBody = 4096;
    constexpr Id Defaulted = 1024;
    constexpr Id Deleted = 2048;
    constexpr Id ObjectFile = 1;
    constexpr Id FirmwareFile = 2;
    constexpr Id PieFile = 4;
    constexpr Id MsAbiHost = 8;
    constexpr Id WindowsHost = 16;
    constexpr Id DarwinHost = 32;
    constexpr Id AbiInfo = 64;
    constexpr Id CheckBodies = 128;
    constexpr Id NextOSHost = 256;
    constexpr Id ObjectStart = 256;

    auto NewScope(Workspace& w, Id parent) noexcept -> Id
    {
        if (w.Scopes + 1 >= ScopeLimit) return Limit(w, "scope storage exhausted");
        Id scope = ++w.Scopes;
        auto& region = w.Regions[scope];
        region.Parent = parent;
        region.Barrier = w.Regions[parent].Barrier;
        region.Record = 0;
        region.Owner = 0;
        region.FirstUsing = 0;
        return scope;
    }

    auto NewType(Workspace& w, Id kind, Id size, Id alignment) noexcept -> Id
    {
        if (w.Types + 1 >= TypeLimit) return Limit(w, "type storage exhausted");
        Id id = ++w.Types;
        auto& t = w.Shapes[id];
        t.Kind = kind;
        t.Size = size;
        t.Align = alignment;
        return id;
    }

    auto InitializeTypes(Workspace& w) noexcept -> void
    {
        NewType(w, VoidType, 0, 1);
        NewType(w, Boolean, 1, 1);
        NewType(w, Char, 1, 1);
        NewType(w, SChar, 1, 1);
        NewType(w, UChar, 1, 1);
        NewType(w, Short, 2, 2);
        NewType(w, UShort, 2, 2);
        NewType(w, Int, 4, 4);
        NewType(w, UInt, 4, 4);
        Id abiLong = w.Options & WindowsHost ? 4 : 8;
        NewType(w, CLong, abiLong, abiLong);
        NewType(w, CULong, abiLong, abiLong);
        NewType(w, Long, 8, 8);
        NewType(w, ULong, 8, 8);
        NewType(w, Float, 4, 4);
        NewType(w, Double, 8, 8);
        NewType(w, Auto, 0, 1);
        NewType(w, Double, 8, 8);
        NewType(w, ReflectionType, 8, 8);
        NewType(w, PointerType, 8, 8);
        w.Shapes[NullPointer].Base = VoidType;
        w.ScopeId = NewScope(w, 0);
    }

    auto Unqualified(Workspace& w, Id type) noexcept -> Id
    {
        Id plain = w.Shapes[type].Unqualified;
        return plain ? plain : type;
    }

    auto SameValueType(Workspace& w, Id a, Id b) noexcept -> bool
    {
        a = Unqualified(w, a);
        b = Unqualified(w, b);
        while (a != b && w.Shapes[a].Kind == ArrayType && w.Shapes[b].Kind == ArrayType &&
            w.Shapes[a].Count == w.Shapes[b].Count && w.Shapes[a].Cv == w.Shapes[b].Cv)
        {
            a = w.Shapes[a].Base;
            b = w.Shapes[b].Base;
        }
        return a == b;
    }

    // Keep top-level cv information during substitution. References and
    // function types ignore additional cv-qualifiers in alias declarations.
    auto WithQualifiers(Workspace& w, Id type, Id cv) noexcept -> Id
    {
        if (!cv || !type || w.Shapes[type].Kind == ReferenceType ||
            w.Shapes[type].Kind == FunctionType) return type;
        cv |= w.Shapes[type].Cv;
        Id plain = Unqualified(w, type);
        auto& base = w.Shapes[plain];
        if (base.QualifiedTypes[cv - 1]) return base.QualifiedTypes[cv - 1];
        Id id = NewType(w, base.Kind, base.Size, base.Align);
        if (!id) return 0;
        auto& target = w.Shapes[id];
        target = base;
        target.Unqualified = plain;
        target.Cv = cv;
        target.Reference = 0;
        target.RValueReference = 0;
        target.Pointer = 0;
        base.QualifiedTypes[cv - 1] = id;
        return id;
    }

    auto PointerTo(Workspace& w, Id type) noexcept -> Id
    {
        if (!w.Shapes[type].Pointer)
        {
            Id id = NewType(w, PointerType, 8, 8);
            w.Shapes[id].Base = type;
            w.Shapes[type].Pointer = id;
        }
        return w.Shapes[type].Pointer;
    }

    auto RValueReference(Workspace& w, Id type) noexcept -> bool
    {
        const auto& t = w.Shapes[type];
        return t.Kind == ReferenceType && w.Shapes[t.Base].RValueReference == type;
    }

    // Both kinds use the same ABI address. Preserve the category through
    // alias substitution so T& && collapses to T& and T&& && stays T&&.
    auto ReferenceTo(Workspace& w, Id type, bool moving = false) noexcept -> Id
    {
        if (w.Shapes[type].Kind == ReferenceType)
        {
            if (moving || !RValueReference(w, type)) return type;
            type = w.Shapes[type].Base;
        }
        if (moving)
        {
            if (!w.Shapes[type].RValueReference)
            {
                Id id = NewType(w, ReferenceType, 8, 8);
                w.Shapes[id].Base = type;
                w.Shapes[type].RValueReference = id;
            }
            return w.Shapes[type].RValueReference;
        }
        if (!w.Shapes[type].Reference)
        {
            Id id = NewType(w, ReferenceType, 8, 8);
            w.Shapes[id].Base = type;
            w.Shapes[type].Reference = id;
        }
        return w.Shapes[type].Reference;
    }

    auto MemberPointerTo(Workspace& w, Id owner, Id target) noexcept -> Id
    {
        if (w.Shapes[owner].Kind != RecordType || !target || target == VoidType ||
            w.Shapes[target].Kind == ReferenceType) return Fail(w, "invalid member pointer type");
        for (Id i = 1; i <= w.Types; ++i)
        {
            const auto& shape = w.Shapes[i];
            if (shape.Kind == MemberPointerType && shape.Enclosing == owner &&
                shape.Base == target && !shape.Cv) return i;
        }
        Id type = NewType(w, MemberPointerType, 8, 8);
        w.Shapes[type].Base = target;
        w.Shapes[type].Enclosing = owner;
        return type;
    }

    auto ArrayOf(Workspace& w, Id type, Id count) noexcept -> Id
    {
        const auto& base = w.Shapes[type];
        if (!base.Size || static_cast<Word>(base.Size) * count > 0x7fffffffull)
            return Fail(w, "invalid array extent");
        Id id = NewType(w, ArrayType, base.Size * count, base.Align);
        w.Shapes[id].Base = type;
        w.Shapes[id].Count = count;
        return id;
    }

    auto Plain(Workspace& w, Id type) noexcept -> Id
    {
        if (w.Shapes[type].Kind == ReferenceType) return w.Shapes[type].Base;
        return type;
    }

    auto Decay(Workspace& w, Id type) noexcept -> Id
    {
        type = Plain(w, type);
        if (w.Shapes[type].Kind == ArrayType) return PointerTo(w, w.Shapes[type].Base);
        return type;
    }

    auto Underlying(Workspace& w, Id type) noexcept -> Id
    {
        type = Unqualified(w, type);
        if (w.Shapes[type].Kind == EnumType) return w.Shapes[type].Base;
        return type;
    }

    // Collapse ABI-equivalent integer types only after overload selection.
    auto MachineType(Workspace& w, Id type) noexcept -> Id
    {
        if (type == SChar) return Char;
        if (type == CLong) return w.Shapes[CLong].Size == 4 ? Int : Long;
        if (type == CULong) return w.Shapes[CULong].Size == 4 ? UInt : ULong;
        return type;
    }

    auto IsSigned(Workspace& w, Id type) noexcept -> bool
    {
        type = Underlying(w, type);
        return type == Char || type == SChar || type == Short || type == Int || type == CLong || type == Long;
    }

    auto Floating(Id type) noexcept -> bool
    {
        return type == Float || type == Double || type == LongDouble;
    }

    auto Truncate(Workspace& w, Word value, Id type) noexcept -> Word
    {
        if (type == Boolean) return value != 0;
        Id size = w.Shapes[type].Size;
        if (size >= 8 || !size) return value;
        Id shift = 64 - size * 8;
        if (IsSigned(w, type)) return static_cast<Signed>(value << shift) >> shift;
        return (value << shift) >> shift;
    }

    auto ScopedEnumeration(Workspace& w, Id type) noexcept -> bool
    {
        return w.Shapes[type].Kind == EnumType && (w.Shapes[type].Flags & ScopedEnum);
    }

    auto ArithmeticOperands(Workspace& w, Id level, Id a, Id b) noexcept -> bool
    {
        bool first = w.Shapes[a].Kind == EnumType;
        bool second = w.Shapes[b].Kind == EnumType;
        if (!first && !second) return true;
        if (ScopedEnumeration(w, a) || ScopedEnumeration(w, b))
        {
            if (a == b && (level == 8 || level == 9)) return true;
            return Fail(w, "invalid arithmetic on a scoped enumeration");
        }
        if (level == 3 || level == 4 || level == 10) return true;
        if (first && second && a != b) return Fail(w, "arithmetic on distinct enumerations");
        if (Floating(a) || Floating(b)) return Fail(w, "mixed enum and floating operands");
        return true;
    }

    auto Common(Workspace& w, Id a, Id b) noexcept -> Id
    {
        a = Underlying(w, Decay(w, a));
        b = Underlying(w, Decay(w, b));
        if (w.Shapes[a].Kind == FunctionType) return a;
        if (w.Shapes[b].Kind == FunctionType) return b;
        if (w.Shapes[a].Kind == PointerType) return a;
        if (w.Shapes[b].Kind == PointerType) return b;
        if (a == LongDouble || b == LongDouble) return LongDouble;
        if (a == Double || b == Double) return Double;
        if (a == Float || b == Float) return Float;
        if (a == ULong || b == ULong) return ULong;
        if (a == Long || b == Long)
        {
            if ((a == CULong || b == CULong) && w.Shapes[CULong].Size == 8) return ULong;
            return Long;
        }
        if (a == CULong || b == CULong) return CULong;
        if (a == CLong || b == CLong)
        {
            if ((a == UInt || b == UInt) && w.Shapes[CLong].Size == 4) return CULong;
            return CLong;
        }
        if (a == UInt || b == UInt) return UInt;
        return Int;
    }

    auto Hash(Id scope, Id name) noexcept -> Id
    {
        return ((scope * 2654435761u) ^ (name * 2246822519u)) & (SymbolBuckets - 1);
    }

    auto Declare(Workspace& w, Id scope, Id name, Id kind, Id type, Id flags) noexcept -> Id
    {
        if (w.Symbols + 1 >= SymbolLimit) return Limit(w, "symbol storage exhausted");
        Id id = ++w.Symbols;
        auto& symbol = w.Names[id];
        symbol.Kind = kind;
        symbol.Scope = scope;
        symbol.Name = name;
        symbol.TypeId = type;
        symbol.Flags = flags;
        symbol.ModuleId = w.File;
        symbol.TokenId = w.Position;
        auto& bucket = w.Buckets[Hash(scope, name)];
        symbol.Next = bucket;
        bucket = id;
        return id;
    }

    auto Visible(Workspace& w, Id id) noexcept -> bool
    {
        const auto& item = w.Names[id];
        Id file = item.ModuleId;
        if (file == w.File || item.Kind == Namespace) return true;
        if (file && w.Files[w.File].Primary == file && !(item.Flags & Static)) return true;
        // Member lookup follows the identity of an already resolved type.
        // Its declaring module need not be a direct import of the caller.
        if (w.Regions[item.Scope].Record) return true;
        if (item.Kind == Routine && w.Routines[item.Offset].Owner) return true;
        if (!(item.Flags & Exported)) return false;
        return (w.Files[w.File].Visible[file / 64] & (1ull << (file % 64))) != 0;
    }

    auto Find(Workspace& w, Id scope, Id name) noexcept -> Id
    {
        Id id = w.Buckets[Hash(scope, name)];
        while (id)
        {
            const auto& s = w.Names[id];
            if (s.Name == name && s.Scope == scope && Visible(w, id))
                return s.Kind == ObjectAlias ? s.Offset : id;
            id = s.Next;
        }
        Id record = w.Regions[scope].Record;
        const auto& type = w.Shapes[record];
        if (!record || type.Kind != RecordType || !type.Base) return 0;
        // Constructors are inherited only by an explicit using declaration.
        if (name == TokenLimit + 1 + '{' && !type.Inherited) return 0;
        if (name == TokenLimit + 1 + '~') return 0;
        Id base = Find(w, w.Shapes[type.Base].Scope, name);
        for (Id i = type.First; i && (w.Names[i].Flags & SecondaryBase); i = w.Names[i].Member)
        {
            Id other = Find(w, w.Shapes[w.Names[i].TypeId].Scope, name);
            if (other && base && other != base)
                return Fail(w, "ambiguous inherited member");
            if (other) base = other;
        }
        return base;
    }

    auto Named(Workspace& w, Id scope, const char* name) noexcept -> Id
    {
        for (Id i = w.Symbols; i; --i)
        {
            const auto& item = w.Names[i];
            if (item.Scope == scope && item.Name && item.Name < TokenLimit
                && Is(w, item.Name, name) && Visible(w, i)) return i;
        }
        return 0;
    }

    auto MemberNamed(Workspace& w, Id type, const char* name) noexcept -> Id
    {
        while (w.Shapes[type].Kind == RecordType)
        {
            Id id = Named(w, w.Shapes[type].Scope, name);
            if (id) return id;
            type = w.Shapes[type].Base;
        }
        return 0;
    }

    // A using-directive contributes names in the nearest common ancestor
    // of both scopes. The parent of every region was allocated before it.
    // Keep the meeting scope on the directive so that a local parameter
    // cannot be shadowed by an imported constant in an inner block.
    auto Use(Workspace& w, Id scope, Id other, Id flags, bool direct) noexcept -> void
    {
        Id enclosing = scope;
        Id target = other;
        while (!direct && enclosing != target)
        {
            if (enclosing > target) enclosing = w.Regions[enclosing].Parent;
            else target = w.Regions[target].Parent;
        }
        Id id = Declare(w, scope, 0, Import, 0, flags);
        w.Names[id].Init = enclosing;
        w.Names[id].Offset = other;
        w.Names[id].Member = w.Regions[scope].FirstUsing;
        w.Regions[scope].FirstUsing = id;
    }

    auto Imported(Workspace& w, Id scope, Id name, Id depth) noexcept -> Id
    {
        Id id = Find(w, scope, name);
        if (id || depth >= 32) return id;
        for (Id i = w.Regions[scope].FirstUsing; i; i = w.Names[i].Member)
        {
            if (!Visible(w, i) || w.Names[i].Offset == scope) continue;
            id = Imported(w, w.Names[i].Offset, name, depth + 1);
            if (id) return id;
        }
        return 0;
    }

    auto Lookup(Workspace& w, Id scope, Id name) noexcept -> Id
    {
        Id candidate = 0;
        Id enclosing = 0;
        while (scope && !w.Status)
        {
            Id local = Find(w, scope, name);
            if (local && Is(w, name, "_"))
            {
                for (Id i = w.Names[local].Next; i; i = w.Names[i].Next)
                    if (w.Names[i].Name == name && w.Names[i].Scope == scope && Visible(w, i))
                        return Fail(w, "ambiguous use of a name-independent declaration");
            }
            if (local) return local;
            for (Id i = w.Regions[scope].FirstUsing; i; i = w.Names[i].Member)
            {
                const auto& directive = w.Names[i];
                if (directive.Init < enclosing || directive.Offset == scope || !Visible(w, i))
                    continue;
                Id match = Imported(w, directive.Offset, name, 1);
                if (!match) continue;
                if (candidate && candidate != match && enclosing == directive.Init &&
                    w.Names[match].Kind != Routine && w.Names[candidate].Kind != Routine &&
                    w.Names[match].Kind != GenericFunction && w.Names[candidate].Kind != GenericFunction)
                    return Fail(w, "ambiguous name from using-directives");
                candidate = match;
                enclosing = directive.Init;
            }
            if (enclosing == scope) return candidate;
            scope = w.Regions[scope].Parent;
        }
        return 0;
    }

    auto Region(Workspace& w, Id symbol) noexcept -> Id
    {
        const auto& item = w.Names[symbol];
        if (item.Kind == Namespace) return item.Offset;
        if (item.Kind == Alias) return w.Shapes[item.TypeId].Scope;
        return 0;
    }

}
