/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Declarations;

export namespace luna::native
{
    // Match the leading type of each parameter before instantiating the
    // candidate. Instantiating unrelated templates (e.g. a tag constructor)
    // eagerly would diagnose constraints which are not part of this call.
    auto Candidate(Workspace& w, Id symbol, Id args) noexcept -> Id
    {
        const auto& entry = w.Names[symbol];
        const auto& pattern = w.Patterns[entry.Offset];
        Id pos = pattern.Arguments + 1;
        Id end = w.Stream[pattern.Arguments].Link;
        Id score = 1;
        Id inferred[GenericLimit]{};
        if (pattern.Owner && Is(w, pos, "this"))
        {
            while (pos < end && w.Stream[pos].Kind != ',') ++pos;
            if (pos < end) ++pos;
        }
        while (pos < end)
        {
            while (Is(w, pos, "const") || Is(w, pos, "volatile")) ++pos;
            Id first = pos;
            bool optional = false;
            bool pack = false;
            Id angle = 0;
            Id binding = 0;
            while (pos < end)
            {
                Id op = w.Stream[pos].Kind;
                if (!angle && op == ',') break;
                if (op == '<') ++angle;
                if (op == '>' && angle) --angle;
                if (op == ShiftRight && angle >= 2) angle -= 2;
                if (op == '(' || op == '[' || op == '{') pos = w.Stream[pos].Link;
                if (!angle && !optional && (op == '&' || op == Both)) binding = op;
                if (op == '=') optional = true;
                if (op == Dots) pack = true;
                ++pos;
            }
            if (pack) return score;
            if (!args)
            {
                if (!optional) return 0;
                ++pos;
                continue;
            }
            Id key = w.Stream[first].Link;
            Id type = w.Tree[args].TypeId;
            if (!type)
            {
                // A braced initializer in a fixed parameter is checked after
                // deduction from the remaining typed arguments.
                ++pos;
                args = w.Tree[args].Next;
                continue;
            }
            Id token = w.Stream[first + 1].Kind;
            bool parameter = false;
            for (Id i = 0; i < pattern.Count; ++i)
            {
                if (pattern.Names[i] != key) continue;
                parameter = true;
                // Reject conflicts before scoring a template. Otherwise an
                // invalid candidate can hide an applicable sibling overload.
                if (pattern.Types[i] || binding || token == '(' || token == '<' || token == Qualify)
                    continue;
                Id deduced = Decay(w, type);
                if (token == '*') deduced = w.Shapes[deduced].Base;
                if (inferred[i] && inferred[i] != deduced) return 0;
                inferred[i] = deduced;
            }
            // A fixed-array reference is more specific than a forwarding
            // reference and preserves the extent used by non-type arguments.
            if (token == '(' && w.Stream[first + 2].Kind == '&' &&
                w.Stream[w.Stream[first + 1].Link + 1].Kind == '[')
            {
                if (w.Shapes[type].Kind != ArrayType) return 0;
                type = w.Shapes[type].Base;
                score += 8;
            }
            if (token == '*')
            {
                type = Decay(w, type);
                if (w.Shapes[type].Kind != PointerType) return 0;
                type = w.Shapes[type].Base;
                score += 2;
            }
            if (!parameter && w.Stream[first].Kind == Identifier)
            {
                Id declared = Lookup(w, entry.Scope, key);
                if (token == '<' && (w.Names[declared].Kind == GenericRecord ||
                    (w.Names[declared].Kind == Alias && w.Shapes[w.Names[declared].TypeId].Generic)))
                {
                    Id actualType = Decay(w, type);
                    if (w.Shapes[actualType].Kind == PointerType)
                        actualType = w.Shapes[actualType].Base;
                    Id instance = w.Shapes[actualType].Generic;
                    Id actual = w.Patterns[w.Instances[instance].PatternId].SymbolId;
                    if (!instance || w.Names[actual].Name != key) return 0;
                    score += 8;
                }
                else if (w.Names[declared].Kind == Alias)
                {
                    Id expected = w.Names[declared].TypeId;
                    if (expected == type) score += 8;
                    else if (w.Shapes[expected].Kind == RecordType)
                    {
                        Id source = Decay(w, type);
                        if (w.Shapes[source].Conversion != expected &&
                            !Constructible(w, expected, &source, 1, false, false)) return 0;
                    }
                }
            }
            if (binding == (Stable(w, args) ? '&' : Both)) ++score;
            ++score;
            ++pos;
            args = w.Tree[args].Next;
        }
        return args ? 0 : score;
    }

    auto BestTemplate(Workspace& w, Id symbol, Id args) noexcept -> Id
    {
        const auto& entry = w.Names[symbol];
        Id best = 0;
        Id score = 0;
        Id file = w.File;
        for (Id id = symbol; id; id = w.Names[id].Next)
        {
            const auto& item = w.Names[id];
            if (item.Name != entry.Name || item.Scope != entry.Scope ||
                item.Kind != GenericFunction ||
                (item.ModuleId != entry.ModuleId && !Visible(w, id))) continue;
            w.File = item.ModuleId;
            Id rank = Candidate(w, id, args);
            w.File = file;
            if (rank > score)
            {
                best = id;
                score = rank;
            }
        }
        return best;
    }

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
            Id actual = w.Tree[value].TypeId;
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

    auto Deduce(Workspace& w, Id symbol, Id args) noexcept -> Id
    {
        Id index = w.Names[symbol].Offset;
        if (w.Names[symbol].Kind == GenericRecord)
        {
            while (w.Patterns[index].Partial)
            {
                Id prior = w.Names[symbol].Next;
                while (prior && (w.Names[prior].Scope != w.Names[symbol].Scope ||
                    w.Names[prior].Name != w.Names[symbol].Name ||
                    w.Names[prior].Kind != GenericRecord)) prior = w.Names[prior].Next;
                if (!prior) return Fail(w, "missing primary class template");
                symbol = prior;
                index = w.Names[symbol].Offset;
            }
            if (w.Patterns[index].Guide) index = w.Patterns[index].Guide;
            if (!w.Patterns[index].Arguments) return Fail(w, "missing class template deduction guide");
        }
        const auto& pattern = w.Patterns[index];
        Id end = w.Stream[pattern.Arguments].Link;
        Id pos = pattern.Arguments + 1;
        Word keys[GenericLimit]{};
        if (pattern.Owner && Is(w, pos, "this"))
        {
            ++pos;
            for (Id i = 0; i < pattern.Count; ++i)
                if (pattern.Names[i] == w.Stream[pos].Link) keys[i] = pattern.Owner;
            while (pos < end && w.Stream[pos].Kind != ',') ++pos;
            if (pos < end) ++pos;
        }
        while (pos < end && args && !w.Status)
        {
            Id type = w.Tree[args].TypeId;
            Id depth = 0;
            Id argument = 0;
            while (pos < end && (depth || w.Stream[pos].Kind != ','))
            {
                const auto& token = w.Stream[pos];
                if (token.Kind == '<') ++depth;
                if (token.Kind == '>' && depth) --depth;
                if (token.Kind == ShiftRight && depth >= 2) depth -= 2;
                if (token.Kind == ',' && depth == 1) ++argument;
                if (token.Kind == Identifier)
                {
                    for (Id i = 0; i < pattern.Count; ++i)
                    {
                        if (token.Link != pattern.Names[i]) continue;
                        if (pattern.Pack == i + 1)
                        {
                            Id count = 0;
                            while (args)
                            {
                                if (pattern.Count + count >= GenericLimit)
                                    return Limit(w, "parameter pack too large");
                                Id item = w.Tree[args].TypeId;
                                if (w.Stream[pos + 1].Kind == Both && Stable(w, args))
                                    item = ReferenceTo(w, item);
                                keys[pattern.Count + count++] = item;
                                args = w.Tree[args].Next;
                            }
                            keys[i] = count;
                            break;
                        }
                        Word actual = type;
                        if (!depth && !pattern.Types[i] && w.Stream[pos + 1].Kind == Both &&
                            !Is(w, pos - 1, "const") && Stable(w, args)) actual = ReferenceTo(w, type);
                        if (!depth && !pattern.Types[i] && w.Shapes[type].Kind == ArrayType)
                        {
                            Id after = pos + 1;
                            while (Is(w, after, "const") || Is(w, after, "volatile")) ++after;
                            Id next = w.Stream[after].Kind;
                            // Array bound deduction on a reference keeps the
                            // extent. A by-value iterator instead decays to T*.
                            if (next != '(' && next != '&' && next != Both)
                                actual = Decay(w, type);
                        }
                        if (w.Stream[pos - 1].Kind == '[' && pattern.Types[i])
                        {
                            if (w.Shapes[type].Kind != ArrayType) return Fail(w, "expected an array argument");
                            actual = w.Shapes[type].Count;
                        }
                        if (w.Stream[pos + 1].Kind == '*') actual = w.Shapes[Decay(w, type)].Base;
                        if (depth == 1 && (w.Stream[pos - 1].Kind == '<' ||
                            w.Stream[pos - 1].Kind == ','))
                        {
                            Id record = type;
                            if (w.Shapes[record].Kind == PointerType) record = w.Shapes[record].Base;
                            Id instance = w.Shapes[record].Generic;
                            if (!instance) return Fail(w, "expected a template instance");
                            if (argument >= GenericLimit) return Fail(w, "invalid nested template argument");
                            actual = w.Instances[instance].Keys[argument];
                        }
                        if (keys[i] && keys[i] != actual) return Fail(w, "inconsistent template arguments");
                        keys[i] = actual;
                    }
                }
                ++pos;
            }
            ++pos;
            args = w.Tree[args].Next;
        }
        for (Id i = 0; i < pattern.Count; ++i)
        {
            if (pattern.Pack == i + 1) continue;
            if (!keys[i] && pattern.Defaults[i])
            {
                Id saved = w.Position;
                Id outer = w.ScopeId;
                Id file = w.File;
                const auto& decl = w.Names[pattern.SymbolId];
                w.ScopeId = NewScope(w, decl.Scope);
                w.File = decl.ModuleId;
                for (Id j = 0; j < i; ++j)
                {
                    if (pattern.Templates[j])
                    {
                        Id source = static_cast<Id>(keys[j]);
                        Id bound = Declare(w, w.ScopeId, pattern.Names[j], w.Names[source].Kind,
                            w.Names[source].TypeId, 0);
                        w.Names[bound].Offset = w.Names[source].Offset;
                    }
                    else if (!pattern.Types[j])
                        Declare(w, w.ScopeId, pattern.Names[j], Alias, static_cast<Id>(keys[j]), 0);
                    else
                    {
                        Id arg = Declare(w, w.ScopeId, pattern.Names[j], Constant, pattern.Types[j], 0);
                        w.Names[arg].Value = keys[j];
                    }
                }
                w.Position = pattern.Defaults[i];
                keys[i] = pattern.Templates[i] ? Qualified(w)
                    : pattern.Types[i] ? ConstExpr(w, 2, true) : TypeName(w);
                w.Position = saved;
                w.ScopeId = outer;
                w.File = file;
            }
            if (!keys[i]) return Fail(w, "cannot deduce template argument");
        }
        return Instantiate(w, index, keys);
    }
}
