/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Statements;

export namespace luna::native
{
    // A contract belongs to its declaration, even when a definition is
    // supplied by another unit. Check predicates without emitting a call.
    auto CheckContracts(Workspace& w) noexcept -> void
    {
        Id count = w.Functions;
        for (Id i = 1; i <= count && !w.Status; ++i)
        {
            const auto& fn = w.Routines[i];
            const auto& decl = w.Names[fn.SymbolId];
            if (!fn.Contracts || !w.Files[decl.ModuleId].Input || fn.ContractFirst ||
                Abbreviated(w, fn.SymbolId)) continue;
            w.Current = i;
            w.File = decl.ModuleId;
            w.Position = fn.Contracts;
            w.Nodes = 0;
            w.Frame = 0;
            Id scope = NewScope(w, decl.Scope);
            w.Self = fn.Owner ? Declare(w, scope, 0, Local, PointerTo(w, fn.Owner), 0) : 0;
            for (Id j = 0; j < fn.Count && !w.Status; ++j)
            {
                const auto& arg = w.Arguments[fn.First + j];
                if (!arg.Name) continue;
                Id id = Declare(w, scope, arg.Name, Local, arg.TypeId, 0);
                w.Names[id].ObjectCv = arg.ObjectCv;
                w.Names[id].PointedCv = arg.PointedCv;
            }
            for (Id phase = 0; phase < 2 && !w.Status; ++phase)
            {
                w.Position = fn.Contracts;
                Id result = 0;
                while (Predicate(w, phase == 1, result))
                {
                    w.ScopeId = NewScope(w, scope);
                    if (result) Declare(w, w.ScopeId, result, Local, decl.TypeId, ReadOnly);
                    ContractExpression(w);
                }
            }
        }
    }

    // Parse namespace initializers even for unreferenced objects. Emission
    // remains lazy, but a malformed initializer is always a source error.
    auto CheckGlobals(Workspace& w) noexcept -> bool
    {
        Id last = w.Symbols;
        CheckContracts(w);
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
            if (shape.Kind == ArrayType && CharacterArray(shape.Base) && w.Tree[value].Op == StringNode &&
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
                if (!PointerQualification(w, type, item.PointedCv, value))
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

    // Vela maps the segments at a common, unknown base. Prepare each
    // pointer in writable data with a pair of RIP-relative instructions
    // before any user initializer reads it. Code and constants stay read-only.
    auto InitializeAddresses(Workspace& w) noexcept -> void
    {
        Id data = 0;
        Id first = DataLimit - w.DataSize;
        Id count = w.Fixups;
        for (Id i = 0; i < count && !w.Status; ++i)
        {
            auto& fixup = w.References[i];
            if (!fixup.Section) continue;
            if (fixup.Section != DataSection || fixup.Site < first || fixup.Site > DataLimit - 8)
            {
                Fail(w, "Vela address initializer requires a writable pointer slot");
                return;
            }
            if (!data)
            {
                data = LabelId(w);
                Bind(w, data, DataSection, first);
            }
            Id offset = fixup.Site - first;
            Emit(w, 0x058d48, 3); // lea rax,[rip+target]
            fixup.Section = 0;
            fixup.Site = w.CodeSize;
            Emit(w, 0, 4);
            Emit(w, 0x058948, 3); // mov [rip+slot],rax
            Relative(w, data, offset);
        }
    }

    // Emitting a destructor can discover further functions and globals.
    // Queue each body before closing the work list. Shutdown can then call
    // them directly or follow the runtime order of successful initialization.
    auto Finalizers(Workspace& w) noexcept -> void
    {
        w.PendingCleanup = false;
        if (!w.FiniLabel) w.FiniLabel = LabelId(w);
        for (Id i = 1; i <= w.Symbols && !w.Status; ++i)
        {
            const auto& object = w.Names[i];
            Id label = object.FiniFunction;
            if (!label || w.Labels[label].Section) continue;
            Here(w, label);
            FrameStart(w);
            StaticAddress(w, object.Label);
            Id depth = w.Depth;
            w.Depth = 0;
            Destroy(w, object.TypeId);
            if (w.Depth) Fail(w, "unbalanced static destructor");
            w.Depth = depth;
            One(w, 0xc9);
            FrameState(w, 0);
            One(w, 0xc3);
        }
    }

    auto Shutdown(Workspace& w) noexcept -> void
    {
        if (!w.FiniLabel) return;
        Here(w, w.FiniLabel);
        FrameStart(w);
        if (w.FiniHead)
        {
            Id again = LabelId(w);
            Id done = LabelId(w);
            Here(w, again);
            Emit(w, 0x058b48, 3); // mov rax,[rip+head]
            Relative(w, w.FiniHead);
            Branch(w, done, false);
            Emit(w, 0x088b48, 3); // mov rcx,[rax]
            Emit(w, 0x0db10f48f0ull, 5); // lock cmpxchg [rip+head],rcx
            Relative(w, w.FiniHead);
            Emit(w, 0x850f, 2);
            Relative(w, again);
            Emit(w, 0x0850ff, 3); // call [rax+8]
            Jump(w, again);
            Here(w, done);
        }
        else
        {
            for (Id i = w.Symbols; i && !w.Status; --i)
            {
                Id label = w.Names[i].FiniFunction;
                if (!label) continue;
                One(w, 0xe8);
                Relative(w, label);
            }
        }
        One(w, 0xc9);
        FrameState(w, 0);
        One(w, 0xc3);
    }

    auto HasStartup(const Workspace& w) noexcept -> bool
    {
        return w.InitCount || (w.FiniHead && w.GlobalCleanup);
    }

    auto Startup(Workspace& w) noexcept -> void
    {
        Here(w, w.InitLabel);
        if ((w.Options & (PieFile | NextOSHost | ObjectFile)) == (PieFile | NextOSHost))
            InitializeAddresses(w);
        if (!HasStartup(w) && (w.Options & ObjectFile) && !(w.Options & FirmwareFile)) return;
        if (HasStartup(w))
        {
            FrameStart(w);
            for (Id i = 1; i <= w.Symbols && !w.Status; ++i)
            {
                const auto& object = w.Names[i];
                if (object.InitFunction)
                {
                    One(w, 0xe8);
                    Relative(w, object.InitFunction);
                }
                if (w.FiniHead && !object.BlockStatic) RegisterCleanup(w, object.FiniFunction);
            }
            One(w, 0xc9);
            FrameState(w, 0);
        }
        One(w, 0xc3);
    }
}
