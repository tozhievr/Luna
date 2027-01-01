/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Constants;

export namespace luna::native
{
    // Reflections are values, independent of a particular token position.
    // Zero is invalid, one denotes the global namespace. The remaining
    // ranges distinguish types from named declarations in the workspace.
    constexpr Id ReflectedName = 0x10000000;

    auto ReflectedType(Workspace& w, Word info) noexcept -> Id
    {
        if (info > 1 && info - 1 <= w.Types) return static_cast<Id>(info - 1);
        if (info > ReflectedName && info - ReflectedName <= w.Symbols)
        {
            const auto& item = w.Names[info - ReflectedName];
            if (item.Kind == Alias) return item.TypeId;
        }
        return 0;
    }

    auto ReflectType(Workspace& w, Id type) noexcept -> Id
    {
        if (!type) return 0;
        const auto& item = w.Shapes[type];
        if (item.Kind == ArrayType)
        {
            // Array declarations keep distinct storage layouts. Equivalent
            // array types must still compare equal when reflected.
            for (Id id = 1; id < type; ++id)
            {
                Id a = id;
                Id b = type;
                while (a != b && w.Shapes[a].Kind == ArrayType && w.Shapes[b].Kind == ArrayType &&
                       w.Shapes[a].Count == w.Shapes[b].Count && w.Shapes[a].Cv == w.Shapes[b].Cv)
                {
                    a = w.Shapes[a].Base;
                    b = w.Shapes[b].Base;
                }
                if (a == b) return id + 1;
            }
        }
        return type + 1;
    }

    auto ReflectDeclaration(Workspace& w, Id id) noexcept -> Id
    {
        if (!id) return 0;
        const auto& item = w.Names[id];
        if (item.Kind == Alias && w.Shapes[item.TypeId].Declaration == id)
            return ReflectType(w, item.TypeId);
        if (item.Kind == Routine)
        {
            for (Id prior = item.Next; prior; prior = w.Names[prior].Next)
            {
                const auto& other = w.Names[prior];
                if (other.Scope == item.Scope && other.Name == item.Name &&
                    other.Kind == Routine && other.Offset != item.Offset)
                    return Fail(w, "reflection of an overload set is ambiguous");
            }
        }
        return ReflectedName + id;
    }
}
