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
        const auto& file = w.Files[item.ModuleId];
        if (!item.Name || (item.Flags & Static) || (!file.Input && !file.Named) ||
            w.Regions[item.Scope].Record) return false;
        if (item.Kind == Global)
            return (!(item.Flags & (ReadOnly | Immediate)) && !(item.ObjectCv & 1)) ||
                (item.Flags & (External | Inline));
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
            if (!SameParameter(w, w.Arguments[left.First + p], w.Arguments[right.First + p])) return false;
        return true;
    }

    // The substituted parameter types alone cannot distinguish f<1>()
    // from f<2>(). Compare the template arguments as well as the signature.
    auto BindInstantiation(Workspace& w, Function& fn) noexcept -> bool
    {
        const auto& origin = w.Names[fn.Origin];
        const auto& instance = w.Instances[fn.InstanceId];
        const auto& pattern = w.Patterns[instance.PatternId];
        Id count = PackOffset(pattern, instance.Keys, pattern.Count);
        Id definition = 0;
        for (Id id = w.Buckets[Hash(origin.Scope, origin.Name)]; id; id = w.Names[id].Next)
        {
            const auto& other = w.Names[id];
            if (other.Scope != origin.Scope || other.Name != origin.Name || other.Kind != GenericFunction ||
                !w.Files[other.ModuleId].Input || (other.Flags & Static)) continue;
            if (other.ModuleId != origin.ModuleId &&
                (w.Files[other.ModuleId].Named || w.Files[origin.ModuleId].Named)) continue;
            const auto& primary = w.Patterns[other.Offset];
            if (primary.Count != pattern.Count || primary.Owner) continue;
            for (Id k = primary.First; k; k = w.Instances[k].Next)
            {
                const auto& candidate = w.Instances[k];
                const auto& entry = w.Names[candidate.Result];
                if (entry.Kind != Routine || !w.Routines[entry.Offset].ExplicitDefinition ||
                    PackOffset(primary, candidate.Keys, primary.Count) != count ||
                    !SameParameters(w, w.Names[fn.SymbolId].Offset, entry.Offset)) continue;
                Id i = 0;
                while (i < count && instance.Keys[i] == candidate.Keys[i]) ++i;
                if (i != count) continue;
                if (entry.TypeId != w.Names[fn.SymbolId].TypeId)
                    return Fail(w, "incompatible template definition");
                if (definition) return Fail(w, "duplicate template definition");
                definition = candidate.Result;
            }
        }
        if (definition != fn.SymbolId) w.Names[fn.SymbolId].Linked = definition;
        return true;
    }

    auto BindUnits(Workspace& w) noexcept -> bool
    {
        Id main = 0;
        for (Id i = 1; i <= w.Symbols; ++i)
        {
            auto& symbol = w.Names[i];
            if (symbol.Kind == Routine)
            {
                auto& fn = w.Routines[symbol.Offset];
                if (fn.ExplicitDeclaration || fn.ExplicitDefinition)
                {
                    w.File = symbol.ModuleId;
                    w.Position = symbol.TokenId;
                    if (!BindInstantiation(w, fn)) return false;
                    continue;
                }
            }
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
