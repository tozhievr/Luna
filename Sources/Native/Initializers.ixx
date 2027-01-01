/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Statements;

export namespace luna::native
{
    // Parse namespace initializers even for unreferenced objects. Emission
    // remains lazy, but a malformed initializer is always a source error.
    auto CheckGlobals(Workspace& w) noexcept -> bool
    {
        Id last = w.Symbols;
        for (Id id = 1; id <= last && !w.Status; ++id)
        {
            auto& item = w.Names[id];
            if (item.Kind != Global || !item.Name || !w.Files[item.ModuleId].Input ||
                ((item.Flags & Immediate) && (w.Shapes[item.TypeId].Kind != RecordType ||
                    !item.Init || w.Stream[item.Init].Kind != '{')) || w.Regions[item.Scope].Record ||
                (item.Scope != 1 && !w.Regions[item.Scope].Owner)) continue;
            Id type = item.TypeId;
            const auto& shape = w.Shapes[type];
            w.File = item.ModuleId;
            w.Position = item.Init ? item.Init : item.TokenId;
            w.ScopeId = item.Scope;
            if (!item.Init)
            {
                if (!(item.Flags & External) && shape.Constructor &&
                    (w.Routines[shape.Constructor].Flags & Deleted) && !w.Routines[shape.Constructor].Count)
                    Fail(w, "object requires a deleted default constructor");
                continue;
            }
            w.Current = 0;
            w.Self = 0;
            w.Frame = 0;
            w.Nodes = 0;
            Id value = 0;
            if (w.Stream[item.Init - 1].Kind != '=' && Take(w, '('))
                value = Make(w, ListNode, 0, Arguments(w, ')'));
            else if (shape.Kind == FunctionType) value = CallbackAddress(w, type);
            else value = Expression(w, 1);
            if (w.Status) break;
            if (Kind(w) != ';' && Kind(w) != ',') return Fail(w, "unexpected token in global initializer");
            CheckInitializer(w, type, value);
            if (w.Tree[value].Op == ListNode && !w.Tree[value].TypeId) value = w.Tree[value].Left;
            Id source = Decay(w, w.Tree[value].TypeId);
            if (shape.Kind == ArrayType && w.Tree[value].Op == StringNode &&
                (w.Shapes[w.Tree[value].TypeId].Size > shape.Size ||
                 w.Shapes[w.Shapes[w.Tree[value].TypeId].Base].Size != w.Shapes[shape.Base].Size))
                return Fail(w, "string exceeds array bound");
            if (type == Auto)
            {
                if (!source || source == VoidType) return Fail(w, "cannot deduce global object type");
                if (item.Previous && w.Names[item.Previous].TypeId != source)
                    return Fail(w, "inconsistent auto deduction in declaration");
                item.TypeId = source;
                item.PointedCv = PointedQualifiers(w, value);
            }
            else if (shape.Kind == PointerType && value)
            {
                if (PointedQualifiers(w, value) & ~item.PointedCv)
                    return Fail(w, "pointer initialization discards qualifiers");
                if (w.Tree[value].Op == ImmediateNode && w.Tree[value].Value &&
                    w.Shapes[source].Kind != PointerType)
                    return Fail(w, "nonzero integer is not a pointer");
            }
            if ((item.Flags & ConstInit) && w.Tree[value].Op == CallNode &&
                !(w.Routines[w.Tree[value].Left].Flags & Immediate))
                return Fail(w, "constinit requires a constant initializer");
        }
        w.Current = 0;
        w.Frame = 0;
        w.Nodes = 0;
        w.ScopeId = 1;
        return !w.Status;
    }

    // Each dynamic initializer has its own stack frame. Its calls may pull
    // more functions and globals into the live set, so emit the ordered
    // entry only after the ordinary work queue has reached a fixed point.
    auto InitializeGlobal(Workspace& w, Id id) noexcept -> void
    {
        auto& item = w.Names[id];
        w.File = item.ModuleId;
        w.Position = item.Init ? item.Init : item.TokenId;
        w.ScopeId = NewScope(w, item.Scope);
        w.Current = 0;
        w.ExceptionTarget = 0;
        w.Self = 0;
        w.Frame = 0;
        w.Nodes = 0;
        w.Depth = 0;
        w.CleanupCount = 0;
        item.InitFunction = LabelId(w);
        Here(w, item.InitFunction);
        FrameStart(w);
        Emit(w, 0xec8148, 3);
        Id patch = w.CodeSize;
        Emit(w, 0, 4);
        BeginLifetimes(w);
        Id init = 0;
        if (item.Init && w.Stream[item.Init - 1].Kind != '=' && Take(w, '('))
            init = Make(w, ListNode, 0, Arguments(w, ')'));
        else if (!EmptyInitializer(w, item.Init)) init = Expression(w, 1);
        StaticAddress(w, item.Label);
        Initialize(w, item.TypeId, init, false);
        if (w.Depth) Fail(w, "unbalanced static initializer");
        FinishExpression(w);
        Epilogue(w);
        FrameState(w, 0);
        EndLifetimes(w);
        Little(w.Image + patch, Align(w.Frame, 16), 4);
    }

    auto Startup(Workspace& w) noexcept -> void
    {
        Here(w, w.InitLabel);
        if (!w.InitCount && (w.Options & ObjectFile) && !(w.Options & FirmwareFile)) return;
        if (w.InitCount)
        {
            FrameStart(w);
            for (Id i = 1; i <= w.Symbols && !w.Status; ++i)
            {
                const auto& object = w.Names[i];
                if (!object.InitFunction) continue;
                One(w, 0xe8);
                Relative(w, object.InitFunction);
            }
            One(w, 0xc9);
            FrameState(w, 0);
        }
        One(w, 0xc3);
    }
}
