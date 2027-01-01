/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Statements;

export namespace luna::native
{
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
