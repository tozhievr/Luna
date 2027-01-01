/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Declarations;

export namespace luna::native
{
    auto Abbreviated(Workspace& w, Id symbol) noexcept -> bool
    {
        if (w.Names[symbol].Kind != Routine) return false;
        const auto& fn = w.Routines[w.Names[symbol].Offset];
        for (Id i = 0; i < fn.Count; ++i)
        {
            Id type = Plain(w, w.Arguments[fn.First + i].TypeId);
            if (type == Auto || (w.Shapes[type].Kind == PointerType &&
                w.Shapes[type].Base == Auto)) return true;
        }
        return false;
    }

    // Each distinct use of an abbreviated function or generic lambda owns
    // its parameter types and deduced return, with the same capture layout.
    auto BindAuto(Workspace& w, Id symbol, Id args) noexcept -> Id
    {
        const auto& original = w.Names[symbol];
        auto& fn = w.Routines[original.Offset];
        Id resolved[ArgumentLimit]{};
        Id value = args;
        for (Id i = 0; i < fn.Count; ++i)
        {
            Id type = w.Arguments[fn.First + i].TypeId;
            Id actual = DeductionType(w, value);
            if (w.Shapes[actual].Kind == ArrayType && w.Shapes[type].Kind != ReferenceType)
                actual = PointerTo(w, WithQualifiers(w, w.Shapes[actual].Base, PointedQualifiers(w, value)));
            if (type == Auto) type = Decay(w, actual);
            else if (Plain(w, type) == Auto) type = ReferenceTo(w, actual);
            else if (w.Shapes[type].Kind == PointerType && w.Shapes[type].Base == Auto)
                type = Decay(w, actual);
            if (!type) return Fail(w, "cannot deduce abbreviated parameter type");
            Id constraint = w.Arguments[fn.First + i].Constraint;
            if (constraint)
            {
                Word keys[GenericLimit]{};
                keys[0] = Plain(w, type);
                Id test = Instantiate(w, w.Names[constraint].Offset, keys);
                if (!w.Names[test].Value)
                    return Fail(w, "abbreviated parameter constraint is not satisfied");
            }
            resolved[i] = type;
            value = w.Tree[value].Next;
        }
        for (Id id = fn.Variants; id; id = w.Routines[id].Variants)
        {
            const auto& prior = w.Routines[id];
            Id i = 0;
            while (i < fn.Count && resolved[i] == w.Arguments[prior.First + i].TypeId) ++i;
            if (i == fn.Count) return prior.SymbolId;
        }
        if (w.Functions + 1 >= FunctionLimit || w.Parameters + fn.Count >= ParameterLimit)
            return Limit(w, "abbreviated function storage exhausted");
        Id index = ++w.Functions;
        auto& variant = w.Routines[index];
        variant = fn;
        fn.Variants = index;
        variant.First = w.Parameters + 1;
        variant.Label = 0;
        Id local = NewScope(w, original.Scope);
        Id copy = Declare(w, local, original.Name, Routine, original.TypeId, original.Flags);
        w.Names[copy].ModuleId = original.ModuleId;
        w.Names[copy].TokenId = original.TokenId;
        w.Names[copy].Offset = index;
        variant.SymbolId = copy;
        for (Id i = 0; i < fn.Count; ++i)
        {
            auto& arg = w.Arguments[++w.Parameters];
            arg = w.Arguments[fn.First + i];
            arg.TypeId = resolved[i];
        }
        return copy;
    }
}
