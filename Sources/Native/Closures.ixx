/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Tree;

export namespace luna::native
{
    // The closure is an ordinary record. Captured references are stored as
    // references, so copying the closure never duplicates the referred value.
    auto Capture(Workspace& w, Id type, Id name, Id value, bool reference,
        Id& first, Id& last) noexcept -> Id
    {
        auto& record = w.Shapes[type];
        Id fieldType = w.Tree[value].TypeId;
        if (reference) fieldType = ReferenceTo(w, fieldType);
        Id field = Declare(w, record.Scope, name, Field, fieldType, 0);
        if (reference) w.Names[field].ObjectCv = ObjectQualifiers(w, value);
        w.Names[field].PointedCv = PointedQualifiers(w, value);
        Member(w, type, field, 0);
        AppendNode(w, first, last, value);
        return field;
    }

    auto CapturePack(Workspace& w, Id type, Id name, bool reference, bool init,
        Id& first, Id& last, Id (*parse)(Workspace&, Id)) noexcept -> void
    {
        Id begin = init ? w.Position : w.Position - 2;
        Id pack = CaptureExpansion(w, w.Shapes[type].Scope, name, init);
        Id end = w.Position;
        Id saved = w.Expansion;
        Id count = static_cast<Id>(w.Names[pack].Value);
        Id values[KeyLimit]{};
        for (Id i = 0; i < count && !w.Status; ++i)
        {
            w.Position = begin;
            w.Expansion = i + 1;
            values[i] = parse(w, 1);
            if (reference && !Stable(w, values[i])) Fail(w, "reference capture requires an lvalue");
            if (w.Position != end - (init ? 0 : 1)) Fail(w, "invalid pack capture initializer");
        }
        w.Expansion = saved;
        w.Position = end;
        w.Names[pack].Offset = w.Symbols + 1;
        for (Id i = 0; i < count && !w.Status; ++i)
            Capture(w, type, 0, values[i], reference, first, last);
    }

    auto Closure(Workspace& w, Id (*parse)(Workspace&, Id)) noexcept -> Id
    {
        Id type = NewType(w, RecordType, 0, 1);
        auto& shape = w.Shapes[type];
        Id outer = w.ScopeId;
        shape.Scope = NewScope(w, outer);
        w.Regions[shape.Scope].Record = type;
        w.Regions[shape.Scope].ClosureScope = true;
        Need(w, '[');
        Id next = w.Stream[w.Position + 1].Kind;
        bool refs = Kind(w) == '&' && (next == ']' || next == ',');
        bool all = refs || Kind(w) == '=';
        if (all) ++w.Position;
        bool self = false;
        Id first = 0;
        Id last = 0;
        bool comma = all;
        while (Kind(w) && Kind(w) != ']')
        {
            if (comma && !Need(w, ',')) return 0;
            comma = true;
            bool reference = Take(w, '&');
            if (Eat(w, "this"))
            {
                if (self || reference || !w.Self) return Fail(w, "invalid capture of this");
                self = true;
                continue;
            }
            bool expansion = Take(w, Dots);
            Id name = Name(w);
            bool simplePack = Take(w, Dots);
            bool init = Take(w, '=');
            if (Find(w, shape.Scope, name) && !(init && Is(w, name, "_")))
                return Fail(w, "duplicate lambda capture");
            if (expansion || simplePack)
            {
                if (expansion != init || simplePack == init) return Fail(w, "invalid pack capture syntax");
                if (!init && all && reference == refs) return Fail(w, "capture repeats capture default");
                CapturePack(w, type, name, reference, init, first, last, parse);
                if (w.Status) return 0;
                continue;
            }
            Id value = 0;
            if (init)
            {
                // Initializers see the enclosing scope, not other captures.
                value = parse(w, 1);
                if (reference && !Stable(w, value)) return Fail(w, "reference capture requires an lvalue");
            }
            else
            {
                Id id = Lookup(w, outer, name);
                if (!id) return Fail(w, "unknown lambda capture");
                if (all && reference == refs) return Fail(w, "capture repeats capture default");
                value = Variable(w, id);
            }
            if (!value) return 0;
            Capture(w, type, name, value, reference, first, last);
        }
        Need(w, ']');
        Id symbol = ClosureMethod(w, type, 0);
        const auto& method = w.Names[symbol];
        bool generic = method.Kind == GenericFunction;
        auto& fn = w.Routines[generic ? 0 : method.Offset];
        Id body = generic ? w.Patterns[method.Offset].ClosureStart : fn.Body;
        if (all)
        {
            for (Id i = body + 1; i < w.Stream[body].Link && !w.Status; ++i)
            {
                if (w.Stream[i].Kind != Identifier || w.Stream[i - 1].Kind == '.'
                    || w.Stream[i - 1].Kind == Arrow || w.Stream[i - 1].Kind == Qualify) continue;
                Id name = w.Stream[i].Link;
                if (Find(w, shape.Scope, name)) continue;
                bool parameter = false;
                for (Id j = 0; j < fn.Count; ++j)
                {
                    if (w.Arguments[fn.First + j].Name == name) parameter = true;
                }
                if (parameter) continue;
                Id id = Lookup(w, outer, name);
                const auto& item = w.Names[id];
                if (item.Kind == Local)
                    Capture(w, type, name, Variable(w, id), refs, first, last);
                else if (item.Kind == Field || Is(w, i, "this")
                    || (item.Kind == Routine && w.Routines[item.Offset].Owner)) self = true;
            }
        }
        if (self && w.Self)
            shape.Enclosing = Capture(w, type, 0, Variable(w, w.Self), false, first, last);
        if (method.Flags & ReadOnly)
        {
            for (Id i = shape.First; i; i = w.Names[i].Member)
                if (w.Shapes[w.Names[i].TypeId].Kind != ReferenceType) w.Names[i].ObjectCv |= 1;
        }
        shape.Size = shape.Size ? Align(shape.Size, shape.Align) : 1;
        Id node = Make(w, ListNode, type, first);
        w.Tree[node].Slot = FrameSpace(w, type);
        w.Tree[node].Right = symbol;
        if (!generic && !first && !all && !fn.ObjectName) fn.Owner = 0;
        return node;
    }
}
