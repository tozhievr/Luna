/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Templates;

export namespace luna::native
{
    // Keep lookup private to each translation unit. Only declarations that
    // describe the same external entity share a body or a storage label.
    auto UnitSymbol(Workspace& w, const Symbol& item) noexcept -> bool
    {
        if (!item.Name || (item.Flags & Static) || !w.Files[item.ModuleId].Input ||
            w.Regions[item.Scope].Record) return false;
        if (item.Kind == Global)
            return !(item.Flags & (ReadOnly | Immediate)) || (item.Flags & (External | Inline));
        if (item.Kind != Routine || (item.Flags & External)) return false;
        const auto& fn = w.Routines[item.Offset];
        return !fn.Owner && !fn.Origin && !Abbreviated(w, fn.SymbolId);
    }

    auto SameParameters(Workspace& w, Id a, Id b) noexcept -> bool
    {
        const auto& left = w.Routines[a];
        const auto& right = w.Routines[b];
        if (left.Count != right.Count || ((left.Flags ^ right.Flags) & Variadic)) return false;
        for (Id p = 0; p < left.Count; ++p)
            if (w.Arguments[left.First + p].TypeId != w.Arguments[right.First + p].TypeId) return false;
        return true;
    }

    auto BindUnits(Workspace& w) noexcept -> bool
    {
        Id main = 0;
        for (Id i = 1; i <= w.Symbols; ++i)
        {
            auto& symbol = w.Names[i];
            if (!UnitSymbol(w, symbol)) continue;
            w.File = symbol.ModuleId;
            w.Position = symbol.TokenId;
            if (symbol.Kind == Routine && symbol.Scope == 1 && Is(w, symbol.Name, "main") &&
                w.Routines[symbol.Offset].Body)
            {
                if (main) return Fail(w, "duplicate main definition");
                main = i;
            }
            Id definition = 0;
            for (Id j = w.Buckets[Hash(symbol.Scope, symbol.Name)]; j; j = w.Names[j].Next)
            {
                const auto& other = w.Names[j];
                if (other.Scope != symbol.Scope || other.Name != symbol.Name ||
                    other.Kind != symbol.Kind || !UnitSymbol(w, other)) continue;
                if (symbol.ModuleId != other.ModuleId &&
                    (w.Files[symbol.ModuleId].Named || w.Files[other.ModuleId].Named)) continue;
                if (symbol.Kind == Routine && !SameParameters(w, symbol.Offset, other.Offset)) continue;
                if (symbol.TypeId != other.TypeId || ((symbol.Flags ^ other.Flags) & MsAbi))
                    return Fail(w, "incompatible external definition");
                if (other.Kind == Routine ? !w.Routines[other.Offset].Body :
                    (other.Flags & External) && !other.Init) continue;
                if (definition)
                {
                    Id merge = Inline | (symbol.Kind == Routine ? Immediate : 0);
                    if (!(other.Flags & merge) || !(w.Names[definition].Flags & merge) ||
                        w.Names[definition].ModuleId == other.ModuleId)
                        return Fail(w, "duplicate external definition");
                }
                definition = j;
            }
            if (definition != i) symbol.Linked = definition;
        }
        return true;
    }
}
