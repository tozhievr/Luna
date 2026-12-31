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
        Member(w, type, field, 0);
        AppendNode(w, first, last, value);
        return field;
    }

    auto Closure(Workspace& w) noexcept -> Id
    {
        Id type = NewType(w, RecordType, 0, 1);
        auto& shape = w.Shapes[type];
        Id outer = w.ScopeId;
        shape.Scope = NewScope(w, outer);
        w.Regions[shape.Scope].Record = type;
        Need(w, '[');
        bool refs = Kind(w) == '&' && w.Stream[w.Position + 1].Kind != Identifier;
        bool all = refs || Kind(w) == '=';
        if (all) ++w.Position;
        bool self = false;
        Id first = 0;
        Id last = 0;
        while (Kind(w) && Kind(w) != ']')
        {
            Take(w, ',');
            bool reference = Take(w, '&');
            if (Eat(w, "this")) self = true;
            else
            {
                Id name = Name(w);
                Id id = Lookup(w, outer, name);
                if (!id) return Fail(w, "unknown lambda capture");
                Capture(w, type, name, Variable(w, id), reference, first, last);
            }
        }
        Need(w, ']');
        w.ScopeId = shape.Scope;
        Signature(w, type, OperatorBase + '(', Auto, ClosureBody);
        w.ScopeId = outer;
        Id symbol = Find(w, shape.Scope, OperatorBase + '(');
        auto& fn = w.Routines[w.Names[symbol].Offset];
        if (all)
        {
            for (Id i = fn.Body + 1; i < fn.End && !w.Status; ++i)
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
        shape.Size = shape.Size ? Align(shape.Size, shape.Align) : 1;
        Id node = Make(w, ListNode, type, first);
        w.Tree[node].Slot = FrameSpace(w, type);
        w.Tree[node].Right = symbol;
        if (!first && !all) fn.Owner = 0;
        return node;
    }
}
