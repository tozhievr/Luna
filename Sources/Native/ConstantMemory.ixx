/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Nodes;

export namespace luna::native
{
    // A constant pointer identifies an object and an element index. No
    // address in the compiler process is exposed to the program being built.
    constexpr Word ObjectTag = 0x4c554e0000000000ull;
    constexpr Word IndexMask = 0xfffffull;

    auto ObjectPointer(Id object, Id index = 0) noexcept -> Word
    {
        return ObjectTag | (static_cast<Word>(object) << 20) | index;
    }

    auto PointerObject(Workspace& w, Word value) noexcept -> Id
    {
        if ((value & 0xffffff0000000000ull) != ObjectTag) return 0;
        Id object = static_cast<Id>((value >> 20) & IndexMask);
        return object <= w.Symbols ? object : 0;
    }

    auto PointerIndex(Word value) noexcept -> Id
    {
        return static_cast<Id>(value & IndexMask);
    }

    auto ActiveScope(Workspace& w, Id scope, Id target) noexcept -> bool
    {
        while (scope && scope != target) scope = w.Regions[scope].Parent;
        return scope == target;
    }

    auto ConstantLifetime(Workspace& w, Id object) noexcept -> bool
    {
        const auto& item = w.Names[object];
        if (!object || item.Kind == Released) return Fail(w, "constant object is no longer alive");
        if (item.Kind == Allocation || item.Scope == 1 || w.Regions[item.Scope].Owner ||
            ActiveScope(w, w.ScopeId, item.Scope)) return true;
        for (Id i = 0; i < w.ConstantFrames; ++i)
            if (ActiveScope(w, w.CallerScopes[i], item.Scope)) return true;
        return Fail(w, "constant pointer outlives its object");
    }

    auto ElementCount(Workspace& w, Id object) noexcept -> Id
    {
        const auto& item = w.Names[object];
        if (item.Kind == Allocation) return item.Member;
        if (w.Shapes[item.TypeId].Kind == ArrayType) return w.Shapes[item.TypeId].Count;
        return 1;
    }

    auto ElementType(Workspace& w, Id object) noexcept -> Id
    {
        Id type = w.Names[object].TypeId;
        return w.Shapes[type].Kind == ArrayType ? w.Shapes[type].Base : type;
    }

    auto ShiftPointer(Workspace& w, Word value, Word offset) noexcept -> Word
    {
        Id object = PointerObject(w, value);
        if (!ConstantLifetime(w, object)) return 0;
        Word index = PointerIndex(value) + offset;
        if (index > ElementCount(w, object) || index > IndexMask)
            return Fail(w, "constant pointer outside object");
        return ObjectPointer(object, static_cast<Id>(index));
    }

    auto ConstantLvalue(Workspace& w, Word value, Id type) noexcept -> Id
    {
        Id object = PointerObject(w, value);
        Id index = PointerIndex(value);
        if (!ConstantLifetime(w, object)) return 0;
        if (index >= ElementCount(w, object)) return Fail(w, "dereference of one-past pointer");
        const auto& item = w.Names[object];
        if (Unqualified(w, type) != Unqualified(w, ElementType(w, object)))
            return Fail(w, "constant pointer has the wrong pointee type");
        if (item.Kind == Allocation || w.Shapes[item.TypeId].Kind == ArrayType)
        {
            if (!item.Offset || item.Kind == Global) return Fail(w, "missing constant array storage");
            return item.Offset + index;
        }
        return object;
    }

    auto ReadConstant(Workspace& w, Word value, Id type, Id* result) noexcept -> Word
    {
        Id id = ConstantLvalue(w, value, type);
        const auto& item = w.Names[id];
        if (item.Kind != Constant || item.Uninitialized)
            return Fail(w, "read of an uninitialized or non-constant object");
        if (result) *result = type;
        return item.Value;
    }

    auto CheckConstantCast(Workspace& w, Id type, Word value) noexcept -> bool
    {
        Id object = PointerObject(w, value);
        if (!object || w.Shapes[type].Kind != PointerType) return true;
        Id to = Unqualified(w, w.Shapes[type].Base);
        if (!ConstantLifetime(w, object)) return false;
        if (to != VoidType && to != Unqualified(w, ElementType(w, object)))
            return Fail(w, "incompatible pointer cast in constant expression");
        return true;
    }

    auto ConstantStorage(Workspace& w, Id owner, Id count, Id type, bool zero) noexcept -> bool
    {
        if (count >= SymbolLimit - w.Symbols) return Limit(w, "constant storage exhausted");
        if (!type || type == VoidType || !w.Shapes[type].Size || w.Shapes[type].Size > 8 ||
            w.Shapes[type].Kind == RecordType || w.Shapes[type].Kind == ArrayType)
            return Fail(w, "constant array requires scalar elements");
        auto& object = w.Names[owner];
        object.Offset = w.Symbols + 1;
        for (Id i = 0; i < count && !w.Status; ++i)
        {
            Id element = Declare(w, w.ScopeId, 0, Constant, type, object.Flags & Immediate);
            w.Names[element].Uninitialized = !zero;
        }
        return !w.Status;
    }

    auto ReleaseConstant(Workspace& w, Word pointer, bool array) noexcept -> void
    {
        if (!pointer) return;
        Id id = PointerObject(w, pointer);
        auto& object = w.Names[id];
        if (!id || object.Kind != Allocation || PointerIndex(pointer))
            Fail(w, "constant delete requires a live allocation");
        else if (array != (object.Init != 0)) Fail(w, "mismatched constant delete");
        else
        {
            object.Kind = Released;
            --w.LiveAllocations;
        }
    }

    auto ConstantText(Workspace& w, Id start, Id end, Id type) noexcept -> Id
    {
        const auto& shape = w.Shapes[type];
        Id id = Declare(w, w.ScopeId, 0, Constant, type, Immediate);
        if (!ConstantStorage(w, id, shape.Count, shape.Base, true)) return 0;
        Id first = StaticWords(w, shape.Count);
        if (w.Status) return 0;
        StringUnits(w, start, end, shape.Base, nullptr, w.StaticData + first);
        for (Id i = 0; i < shape.Count; ++i)
            w.Names[w.Names[id].Offset + i].Value = w.StaticData[first + i];
        w.StaticWords = first;
        w.Names[id].Init = start;
        w.Names[id].Value = ObjectPointer(id);
        return id;
    }

    auto StoredRecord(Workspace& w, Id type) noexcept -> bool
    {
        const auto& shape = w.Shapes[type];
        if (shape.Kind != RecordType) return false;
        if (shape.Base || shape.Size > 8 || w.Shapes[shape.Conversion].Kind == ReferenceType) return true;
        for (Id i = shape.First; i; i = w.Names[i].Member)
        {
            Id kind = w.Shapes[w.Names[i].TypeId].Kind;
            if (kind == ArrayType || kind == RecordType) return true;
        }
        return false;
    }

    auto ReserveMembers(Workspace& w, Id object, Id type, Id& last, bool flatten) noexcept -> void
    {
        const auto& shape = w.Shapes[type];
        if (shape.Base && !shape.VirtualBase) ReserveMembers(w, object, shape.Base, last, flatten);
        for (Id field = shape.First; field && !w.Status; field = w.Names[field].Member)
        {
            const auto& item = w.Names[field];
            if (item.VirtualBase) continue;
            if (flatten && (item.Flags & SecondaryBase))
            {
                ReserveMembers(w, object, item.TypeId, last, true);
                continue;
            }
            Id part = Declare(w, w.ScopeId, 0, Constant, w.Names[field].TypeId, 0);
            w.Names[part].Previous = field;
            if (last) w.Names[last].Member = part;
            else w.Names[object].Offset = part;
            last = part;
        }
    }

    auto ReserveFields(Workspace& w, Id type) noexcept -> Id
    {
        Id object = Declare(w, w.ScopeId, 0, Constant, type, 0);
        Id last = 0;
        // The evaluator identifies fields by declaration. Reserve inherited
        // fields of a shared base exactly once, before the ordinary bases.
        Id shared = w.Shapes[type].VirtualBases;
        for (Id i = shared; i && !w.Status; i = w.Names[i].Member)
            ReserveMembers(w, object, w.Names[i].TypeId, last, true);
        ReserveMembers(w, object, type, last, shared != 0);
        return object;
    }

    auto StoredField(Workspace& w, Word object, Id field) noexcept -> Id
    {
        Id storage = PointerObject(w, object);
        for (Id id = w.Names[storage].Offset; id; id = w.Names[id].Member)
            if (w.Names[id].Previous == field) return id;
        return Fail(w, "constant subobject not found");
    }

    // Aggregate results are values. Their subobjects live in the caller
    // even after the producing function's parameter scope has ended.
    auto TransferScope(Workspace& w, Id storage, Id scope) noexcept -> void
    {
        w.Names[storage].Scope = scope;
        for (Id i = w.Names[storage].Offset; i; i = w.Names[i].Member)
        {
            auto& child = w.Names[i];
            child.Scope = scope;
            if (StoredRecord(w, child.TypeId)) TransferScope(w, PointerObject(w, child.Value), scope);
        }
    }
}
