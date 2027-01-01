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
}
