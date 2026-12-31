/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Flow;

export namespace luna::sema
{
    // A reference names a storage object. A pointer additionally has a
    // pointee, which can change without rebinding the reference.
    auto StorageId(const Store& s, Id name) noexcept -> Id
    {
        if (name >= s.symbol_count) return none;
        Id bound = s.symbols[name].referent;
        return bound == none ? name : bound;
    }

    auto PointerOrigin(const Store& s, Id name) noexcept -> Id
    {
        Id id = StorageId(s, name);
        return id == none ? none : s.symbols[id].pointee_origin;
    }

    auto TrackInitializer(Store& s, Id id, Value value, Id conversion) noexcept -> void
    {
        if (id >= s.symbol_count || s.probing) return;
        auto& item = s.symbols[id];
        if (GetReference(item.type))
        {
            bool temporary = !value.lvalue && !value.xvalue;
            if (conversion != none)
            {
                const auto& fn = s.symbols[conversion];
                temporary = !fn.conversion_function || !GetReference(fn.type);
                value.symbol = none;
            }
            else if (GetObject(item.type) != value.type && !(GetRecord(item.type) && !Pointer(item.type)))
                temporary = true;
            if (temporary)
            {
                item.temporary = true;
                item.referent = id;
            }
            else item.referent = StorageId(s, value.symbol);
        }
        if (Pointer(item.type) && conversion == none) item.pointee_origin = value.origin;
    }

    auto AssignPointer(Store& s, Value& left, Value right) noexcept -> void
    {
        left.origin = right.origin;
        Id id = StorageId(s, left.symbol);
        if (id == none || s.probing) return;
        auto& item = s.symbols[id];
        if (!Pointer(item.type) || item.scope == 0 || s.scopes[item.scope].named
            || s.scopes[item.scope].owner != none || item.kind == NameKind::Function) return;
        WriteFlow(s, id * 2, right.origin);
    }

    auto CheckAlive(Store& s, Id name, Id begin, Id end) noexcept -> void
    {
        if (s.probing) return;
        Id id = StorageId(s, name);
        if (id == none) return;
        const auto& item = s.symbols[id];
        if (item.kind != NameKind::Variable && item.kind != NameKind::Parameter) return;
        if (item.scope >= s.scope_count || s.scopes[item.scope].owner != none) return;
        if (item.ended_at == none)
        {
            if (item.scope == 0 || s.scopes[item.scope].named) return;
            for (Id i = s.current; i < s.scope_count && s.Step(); i = s.scopes[i].parent)
                if (i == item.scope) return;
        }
        s.Report(Code::LifetimeUseAfterLifetime, begin, end, id);
    }

    auto EndLifetime(Store& s, Value receiver, Id point) noexcept -> void
    {
        Id id = StorageId(s, receiver.symbol);
        if (id == none || s.probing) return;
        const auto& item = s.symbols[id];
        if (item.scope == 0 || item.scope >= s.scope_count || s.scopes[item.scope].named
            || s.scopes[item.scope].owner != none || GetObject(item.type) != receiver.type) return;
        WriteFlow(s, id * 2 + 1, point);
    }

    auto CheckEscape(Store& s, Type result, Value value, Id begin, Id end) noexcept -> void
    {
        Id id = StorageId(s, GetReference(result) ? value.symbol : value.origin);
        if (id == none) return;
        const auto& item = s.symbols[id];
        if (item.scope == 0 || item.scope >= s.scope_count || s.scopes[item.scope].owner != none
            || s.scopes[item.scope].named || item.kind == NameKind::Function) return;
        if (item.temporary && GetReference(result) && !value.through_pointer)
        {
            s.Report(Code::LifetimeReturnReferenceToTemporary, begin, end, id);
            return;
        }
        if (GetReference(item.type) && !item.temporary) return;
        Code code = GetReference(result) ? Code::LifetimeReturnReferenceToLocal : Code::LifetimeReturnAddressOfLocal;
        s.Report(code, begin, end, id);
    }
}
