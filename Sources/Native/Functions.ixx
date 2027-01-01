/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.BitcodeEmit;

export namespace luna::native
{
    // The first six integer slots are passed in RDI, RSI, RDX, RCX, R8,
    // R9. A record parameter refers to its private copy in the caller.
    auto Incoming(Workspace& w, Id name, Id type, Id index) noexcept -> Id
    {
        bool indirect = w.Shapes[type].Kind == RecordType;
        if (indirect) type = ReferenceTo(w, type);
        Id id = Declare(w, w.ScopeId, name, Local, type, 0);
        w.Names[id].IndirectValue = indirect;
        Id slot = FrameSpace(w, ULong);
        w.Names[id].Offset = slot;
        if (index >= VectorLocation)
        {
            Emit(w, 0xd60f66, 3); // movq [rbp-disp32],xmmN
            One(w, static_cast<Byte>(0x85 + (index - VectorLocation) * 8));
        }
        else if (w.Routines[w.Current].Flags & MsAbi)
        {
            if (index == 0) Emit(w, 0x8d8948, 3);
            else if (index == 1) Emit(w, 0x958948, 3);
            else if (index == 2) Emit(w, 0x85894c, 3);
            else if (index == 3) Emit(w, 0x8d894c, 3);
            else
            {
                // RBP + 16 is the start of the caller's four home slots.
                Emit(w, 0x858b48, 3);
                Emit(w, 16 + index * 8, 4);
                Emit(w, 0x858948, 3);
            }
        }
        else if (index == 0) Emit(w, 0xbd8948, 3);
        else if (index == 1) Emit(w, 0xb58948, 3);
        else if (index == 2) Emit(w, 0x958948, 3);
        else if (index == 3) Emit(w, 0x8d8948, 3);
        else if (index == 4) Emit(w, 0x85894c, 3);
        else if (index == 5) Emit(w, 0x8d894c, 3);
        else
        {
            Emit(w, 0x858b48, 3);
            Emit(w, 16 + (index - 6) * 8, 4);
            Emit(w, 0x858948, 3);
        }
        Emit(w, 0u - slot, 4);
        return id;
    }

    auto BaseInitializer(Workspace& w, const Function& fn, Id type) noexcept -> Id
    {
        if (!fn.Initializers) return 0;
        Id saved = w.Expansion;
        Id init = 0;
        w.Position = fn.Initializers;
        do
        {
            Id start = w.Position;
            Id arguments = SkipInitializer(w);
            if (!arguments) return 0;
            Id resume = w.Position;
            bool expand = w.Stream[resume - 1].Kind == Dots;
            Id pack = expand ? PackIn(w, start, arguments) : 0;
            Id count = expand ? static_cast<Id>(w.Names[pack].Value) : 1;
            for (Id i = 0; i < count && !w.Status; ++i)
            {
                if (expand) w.Expansion = i + 1;
                w.Position = start;
                if (TypeName(w) != type || w.Position != arguments) continue;
                if (init) return Fail(w, "duplicate base initializer");
                bool braces = Kind(w) == '{';
                ++w.Position;
                init = Make(w, ListNode, 0, Arguments(w, braces ? '}' : ')'));
            }
            w.Expansion = saved;
            w.Position = resume;
        }
        while (Take(w, ','));
        return init;
    }

    auto SetDispatch(Workspace& w, Id owner) noexcept -> void
    {
        if (!w.Shapes[owner].DispatchCount) return;
        Generate(w, Variable(w, w.Self));
        Emit(w, 0xc78948, 3); // mov rdi,rax
        StaticAddress(w, DispatchTable(w, owner));
        Store(w, ULong);
    }

    // Evaluate the member initializers in declaration order. A later
    // initializer may read members already initialized by this constructor.
    auto InitializeMembers(Workspace& w, const Function& fn) noexcept -> void
    {
        Id saved = w.Position;
        const auto& record = w.Shapes[fn.Owner];
        if (fn.Initializers && w.Stream[fn.Initializers].Link == w.Regions[record.Scope].Owner &&
            (w.Stream[fn.Initializers + 1].Kind == '(' || w.Stream[fn.Initializers + 1].Kind == '{'))
        {
            w.Position = fn.Initializers + 1;
            Id close = Kind(w) == '(' ? ')' : '}';
            ++w.Position;
            Id args = Arguments(w, close);
            Id ctor = Find(w, record.Scope, OperatorBase + '{');
            Id call = Call(w, ctor, Variable(w, w.Self), args);
            if (!call || w.Status) return;
            Id target = w.Tree[call].Left;
            for (Id i = target; i; i = w.Routines[i].Delegates)
            {
                if (i != w.Current) continue;
                Fail(w, "cyclic constructor delegation");
                return;
            }
            Generate(w, call);
            w.Routines[w.Current].Delegates = target;
            w.ConstructedBase = true;
            FinishExpression(w);
            w.Position = saved;
            return;
        }
        if (record.VirtualBases)
        {
            Id done = SkipSharedBases(w, fn.Owner);
            for (Id i = record.VirtualBases; i && !w.Status; i = w.Names[i].Member)
            {
                const auto& entry = w.Names[i];
                Id init = BaseInitializer(w, fn, entry.TypeId);
                Generate(w, Variable(w, w.Self));
                Offset(w, entry.Offset);
                Initialize(w, entry.TypeId, init, false, true);
                w.ConstructedVirtual = i;
                FinishExpression(w);
            }
            Here(w, done);
        }
        if (record.Base && !record.VirtualBase)
        {
            Id init = BaseInitializer(w, fn, record.Base);
            Generate(w, Variable(w, w.Self));
            Initialize(w, record.Base, init, false, true);
            w.ConstructedBase = true;
            FinishExpression(w);
            SetDispatch(w, fn.Owner);
        }
        for (Id id = record.First; id && !w.Status; id = w.Names[id].Member)
        {
            const auto& field = w.Names[id];
            if (field.Flags & SecondaryBase)
            {
                if (field.VirtualBase) continue;
                Id init = BaseInitializer(w, fn, field.TypeId);
                Generate(w, Variable(w, w.Self));
                Offset(w, field.Offset);
                Initialize(w, field.TypeId, init, false, true);
                w.ConstructedField = id;
                FinishExpression(w);
                continue;
            }
            Id position = field.Init;
            Id selected = field.AnonymousUnion ? static_cast<Id>(field.Value) : id;
            bool found = false;
            if (fn.Initializers)
            {
                w.Position = fn.Initializers;
                do
                {
                    Id start = w.Position;
                    Id arguments = SkipInitializer(w);
                    if (arguments != start + 1) continue;
                    Id name = w.Stream[start].Link;
                    Id member = field.Name == name ? id : 0;
                    if (field.AnonymousUnion)
                    {
                        Id target = Find(w, field.Scope, name);
                        if (w.Names[target].AnonymousUnion == id) member = target;
                    }
                    if (member)
                    {
                        if (found) Fail(w, "multiple initializers for the same subobject");
                        found = true;
                        selected = member;
                        position = arguments;
                    }
                }
                while (Take(w, ','));
            }
            if (!selected) continue;
            Id type = w.Names[selected].TypeId;
            if (!position && w.Shapes[type].Kind != RecordType && !NeedsInitialization(w, type))
                continue;
            Id init = 0;
            if (position)
            {
                w.Position = position;
                if (Take(w, '(')) init = Make(w, ListNode, 0, Arguments(w, ')'));
                else init = Expression(w, 1);
            }
            Generate(w, Variable(w, w.Self));
            Offset(w, w.Names[selected].Offset);
            InitializeMember(w, w.Names[selected], init, true);
            w.ConstructedField = id;
            FinishExpression(w);
        }
        w.Position = saved;
    }

    auto CompileFunction(Workspace& w, Id index) noexcept -> void
    {
        auto& fn = w.Routines[index];
        const auto& item = w.Names[fn.SymbolId];
        w.File = item.ModuleId;
        w.Position = fn.Body;
        w.ScopeId = NewScope(w, item.Scope);
        w.Current = index;
        w.Active = Coroutine{};
        w.Self = 0;
        w.Result = 0;
        // Reserve Win64's saved RDI and RSI before allocating the slot
        // for a direct call's hidden exception receiver in R10.
        w.Frame = (fn.Flags & MsAbi) ? 16 : 0;
        w.Nodes = 0;
        w.Depth = 0;
        w.CleanupCount = 0;
        w.JumpCount = 0;
        w.JumpObjects = 0;
        w.Barriers = 0;
        w.Regions[w.ScopeId].Barrier = 0;
        w.ActiveHandler = 0;
        w.CaughtHandler = 0;
        w.HandlerCount = 0;
        w.FilterCount = 0;
        w.SiteCount = 0;
        w.ReturnLabel = 0;
        Here(w, fn.Label);
        w.ExceptionTarget = 0;
        w.ConstructedField = 0;
        w.ConstructedVirtual = 0;
        w.ConstructedBase = false;
        if (ProtectedCall(w, fn))
        {
            Emit(w, 0xd23145, 3); // xor r10d,r10d
            Here(w, ProtectedEntry(w, fn));
            w.ExceptionTarget = FrameSpace(w, ULong);
        }
        Id savedLabels = w.LabelCount;
        Id savedFixups = w.Fixups;
        w.Leaf = LeafPlan{};
        Id frames = w.FrameCount;
        FrameStart(w);
        if (fn.Flags & MsAbi)
        {
            // RDI and RSI are nonvolatile for firmware callers.
            Emit(w, 0x5657, 2);
        }
        Emit(w, 0xec8148, 3);
        Id framePatch = w.CodeSize;
        fn.FramePatch = framePatch;
        Emit(w, 0, 4);
        if (w.ExceptionTarget)
        {
            Emit(w, 0x95894c, 3); // mov [rbp-slot],r10
            Emit(w, 0u - w.ExceptionTarget, 4);
        }
        Id param = 0;
        CallLayout layout;
        Id hidden = fn.Owner ? 1 : 0;
        if (w.Shapes[item.TypeId].Kind == RecordType) ++hidden;
        Classify(w, fn, hidden, layout);
        if (w.Shapes[item.TypeId].Kind == RecordType)
            w.Result = Incoming(w, 0, PointerTo(w, item.TypeId), layout.Location[param++]);
        if (fn.Owner)
        {
            w.Self = Incoming(w, 0, PointerTo(w, fn.Owner), layout.Location[param++]);
            if (fn.Flags & ReadOnly) w.Names[w.Self].PointedCv = 1;
        }
        if (fn.ObjectName)
        {
            Id object = Declare(w, w.ScopeId, fn.ObjectName, Local, ReferenceTo(w, fn.Owner), 0);
            w.Names[object].Offset = w.Names[w.Self].Offset;
        }
        for (Id i = 0; i < fn.Count; ++i)
        {
            const auto& arg = w.Arguments[fn.First + i];
            Id local = Incoming(w, arg.Name, arg.TypeId, layout.Location[param++]);
            w.Names[local].ObjectCv = arg.ObjectCv;
            w.Names[local].PointedCv = arg.PointedCv;
            if (bitcode.Bound[index]) micro.Parameters[i] = w.Names[local].Offset;
            if (i == 0) w.Leaf.First = local;
            if (i == 1) w.Leaf.Second = local;
            if (i == 2) w.Leaf.Third = local;
        }
        if (fn.PackName)
        {
            Id start = w.Symbols + 1 - fn.PackCount;
            Id pack = Declare(w, w.ScopeId, fn.PackName, PackArgument, 0, 0);
            w.Names[pack].Value = fn.PackCount;
            w.Names[pack].Offset = start;
        }
        if ((w.Options & FirmwareFile) && (fn.Flags & External) && (fn.Flags & MsAbi))
        {
            One(w, 0xe8);
            Relative(w, w.InitLabel);
        }
        bool coroutine = fn.Body && IsCoroutine(w, fn);
        if (w.FrameStates && coroutine)
        {
            Fail(w, "coroutine unwind is unavailable for this target");
            return;
        }
        Id incoming = Align(w.Frame, 16);
        if (coroutine) BeginCoroutine(w, fn);
        BeginLifetimes(w);
        w.ParameterScope = w.ScopeId;
        Contracts(w, false);
        if (fn.Flags & Constructor) InitializeMembers(w, fn);
        if (fn.Flags & Destructor) SetDispatch(w, fn.Owner);
        if (bitcode.Bound[index]) CompileBitcode(w, bitcode.Routines[bitcode.Bound[index]]);
        else if (fn.Body) Statement(w);
        if (w.Status) return;
        if (!bitcode.Bound[index] && w.Position != fn.End) Fail(w, "function boundary mismatch");
        if (coroutine) EndCoroutine(w);
        else if (item.TypeId == VoidType || Is(w, item.Name, "main"))
        {
            Emit(w, 0xc031, 2);
            Contracts(w, true);
            Epilogue(w);
        }
        else Emit(w, 0x0b0f, 2); // unreachable if all paths return
        if (w.JumpCount) ResolveJumps(w);
        EndLifetimes(w);
        fn.CodeEnd = w.CodeSize;
        if (w.SiteCount) ExceptionTable(w, fn);
        fn.LocalBytes = coroutine ? incoming : Align(w.Frame, 16);
        Little(w.Image + framePatch, fn.LocalBytes - ((fn.Flags & MsAbi) ? 16 : 0), 4);
        if (!coroutine && !fn.Contracts && !w.ExceptionTarget && !fn.SpillCount)
            OptimizeLeaf(w, fn, savedLabels, savedFixups);
        if (fn.Frameless) w.FrameCount = frames;
        else FrameState(w, 0);
    }

    auto EntryPoint(Workspace& w, const char* name, Id parameters) noexcept -> Id
    {
        for (Id i = 1; i <= w.Functions; ++i)
        {
            const auto& fn = w.Routines[i];
            const auto& symbol = w.Names[fn.SymbolId];
            if (fn.Body && (symbol.ModuleId == 1 || w.Files[symbol.ModuleId].Input)
                && symbol.Scope == 1 && symbol.Name < TokenLimit
                && fn.Count == parameters && Is(w, symbol.Name, name)) return i;
        }
        return 0;
    }

    // A method pointer has a single address even for a virtual call. Load
    // its slot from the live receiver and keep the caller's arguments intact.
    auto VirtualThunks(Workspace& w) noexcept -> void
    {
        for (Id i = 1; i <= w.Functions && !w.Status; ++i)
        {
            const auto& fn = w.Routines[i];
            if (!fn.VirtualThunk) continue;
            Here(w, fn.VirtualThunk);
            bool result = w.Shapes[w.Names[fn.SymbolId].TypeId].Kind == RecordType;
            if (fn.Flags & MsAbi) Emit(w, result ? 0x1a8b4c : 0x198b4c, 3); // rdx or rcx
            else Emit(w, result ? 0x1e8b4c : 0x1f8b4c, 3); // rsi or rdi
            Emit(w, 0xa3ff41, 3); // jmp [r11+slot]
            Emit(w, (fn.VirtualSlot - 1) * 8, 4);
        }
    }

    // Each emitted table identifies one concrete type in the linked image.
    // Share one lookup per pair of static types, including null preservation.
    auto CastMatchers(Workspace& w) noexcept -> void
    {
        for (Id i = 0; i < w.CastCount && !w.Status; ++i)
        {
            const auto& cast = w.Casts[i];
            Here(w, cast.Label);
            Id none = LabelId(w);
            Branch(w, none, false);
            Emit(w, 0xc18948, 3); // mov rcx,rax
            Emit(w, 0x108b48, 3); // mov rdx,[rax]
            for (Id type = 1; type <= w.Types && !w.Status; ++type)
            {
                const auto& shape = w.Shapes[type];
                if (!shape.VTable || shape.Unqualified) continue;
                Id count = 0;
                Id source = PublicBasePosition(w, type, cast.Source, true, count);
                if (source || count != 1) continue;
                count = 0;
                Id target = PublicBasePosition(w, type, cast.Destination, true, count);
                if (target == 0xffffffffu || count != 1) continue;
                Id next = LabelId(w);
                StaticAddress(w, shape.VTable);
                Emit(w, 0xc23948, 3); // cmp rdx,rax
                Emit(w, 0x850f, 2);
                Relative(w, next);
                Emit(w, 0x818d48, 3); // lea rax,[rcx+target]
                Emit(w, target, 4);
                One(w, 0xc3);
                Here(w, next);
            }
            Here(w, none);
            Emit(w, 0xc031, 2);
            One(w, 0xc3);
        }
    }

    // Return the comparison flags and adjust only the catch variable's
    // pointer. Rethrow and cleanup use the complete object's original address.
    auto CatchMatchers(Workspace& w) noexcept -> void
    {
        for (Id type = 1; type <= w.Types && !w.Status; ++type)
        {
            const auto& shape = w.Shapes[type];
            if (!shape.CatchMatch || shape.Unqualified) continue;
            Here(w, shape.CatchMatch);
            for (Id i = 1; i <= w.Types && !w.Status; ++i)
            {
                const auto& candidate = w.Shapes[i];
                if (!candidate.Thrown || candidate.Kind != RecordType || candidate.Unqualified || i == type)
                    continue;
                Id matches = 0;
                Id offset = PublicBasePosition(w, i, type, true, matches);
                if (matches != 1 || offset == 0xffffffffu) continue;
                Id next = LabelId(w);
                Emit(w, 0xfa81, 2);
                Emit(w, i, 4);
                Emit(w, 0x850f, 2);
                Relative(w, next);
                if (offset)
                {
                    Emit(w, 0x808d48, 3); // lea rax,[rax+offset] preserves ZF
                    Emit(w, offset, 4);
                }
                One(w, 0xc3);
                Here(w, next);
            }
            Emit(w, 0xfa81, 2);
            Emit(w, type, 4);
            One(w, 0xc3);
        }
    }

    // The set of thrown types is known after processing the work queue.
    // Reserve one aligned buffer per lexical handler, sized to the largest
    // payload actually emitted, outside the ordinary automatic variables.
    auto ExceptionFrames(Workspace& w) noexcept -> void
    {
        if (w.ReleaseException)
        {
            CatchMatchers(w);
            Here(w, w.ReleaseException);
            for (Id i = 1; i <= w.Types; ++i)
            {
                Id release = w.Shapes[i].ExceptionDestructor;
                if (!release || w.Shapes[i].Unqualified) continue;
                Emit(w, 0xfa81, 2);
                Emit(w, i, 4);
                Emit(w, 0x840f, 2);
                Relative(w, release);
            }
            One(w, 0xc3);
        }
        Id size = Align(w.ExceptionBytes, 16);
        if (!size || !w.ExceptionSites) return;
        for (Id i = 0; i < w.ExceptionSites; ++i)
        {
            const auto& spill = w.ExceptionSpills[i];
            const auto& fn = w.Routines[spill.FunctionId];
            if (spill.Area > (4 * 1024 * 1024 - fn.LocalBytes) / size)
            {
                Limit(w, "exception storage exceeds frame limit");
                return;
            }
            Little(w.Image + spill.Site, 0u - fn.LocalBytes - size * spill.Area, 4);
        }
        for (Id i = 1; i <= w.Functions; ++i)
        {
            auto& fn = w.Routines[i];
            if (!fn.SpillCount) continue;
            fn.LocalBytes += size * fn.SpillCount;
            Little(w.Image + fn.FramePatch, fn.LocalBytes - ((fn.Flags & MsAbi) ? 16 : 0), 4);
        }
    }

    auto FinishProgram(Workspace& w) noexcept -> bool
    {
        if (!w.Personality && !w.FrameStates && !w.LibraryTarget)
        {
            for (Id i = 1; i <= w.Tokens; ++i)
                if (Is(w, i, "try"))
                {
                    w.NativeHandlers = true;
                    break;
                }
        }
        while ((w.Compiled < w.Pending || w.Initialized < w.InitCount ||
                w.DestructionCount || w.PendingCleanup) && !w.Status)
        {
            if (w.Compiled < w.Pending)
            {
                Id index = w.Queue[w.Compiled++];
                auto& fn = w.Routines[index];
                if (fn.Flags & ContextRoutine) ContextFunction(w, fn);
                else CompileFunction(w, index);
                if (!(w.Compiled & 127u)) Cooperate(w);
            }
            else if (w.Initialized < w.InitCount) InitializeGlobal(w, w.Initializers[w.Initialized++]);
            else if (w.PendingCleanup) Finalizers(w);
            else
            {
                // An internal call uses RAX for both the object and result.
                // Destroy can itself schedule further member functions.
                Id type = w.Destructions[--w.DestructionCount];
                Here(w, w.Shapes[type].CompleteDestructor);
                Id depth = w.Depth;
                w.Depth = 1;
                Destroy(w, type);
                // Return the actual object's alignment alongside its address.
                One(w, 0xba); // mov edx,align
                Emit(w, w.Shapes[type].Align, 4);
                w.Depth = depth;
                One(w, 0xc3);
            }
        }
        if (!w.Status) VirtualThunks(w);
        if (!w.Status) CastMatchers(w);
        if (!w.Status) ExceptionFrames(w);
        if (!w.Status) Startup(w);
        if (!w.Status) Shutdown(w);
        return !w.Status;
    }

    auto SetEntryName(Workspace& w, const char* name, Id length) noexcept -> bool
    {
        if (!length || length >= sizeof(w.EntryName) || w.EntryName[0]) return false;
        for (Id i = 0; i < length; ++i)
        {
            char c = name[i];
            if (!Letter(c) && (!i || !Digit(c))) return false;
            w.EntryName[i] = c;
        }
        w.EntryName[length] = 0;
        return true;
    }

    auto SetPackage(Workspace& w, const char* name, Id length) noexcept -> bool
    {
        if (!length || length >= sizeof(w.Package) || w.PackageLength) return false;
        for (Id i = 0; i < length; ++i)
        {
            char c = name[i];
            if (!Letter(c) && !Digit(c) && c != '.' && c != '-') return false;
            w.Package[i] = c;
        }
        w.PackageLength = length;
        return true;
    }

    auto Program(Workspace& w, Id start = ObjectStart) noexcept -> bool
    {
        w.InitLabel = LabelId(w);
        if (w.Options & ObjectFile)
        {
            w.CodeSize = start;
            for (Id i = 1; i <= w.Functions; ++i)
            {
                const auto& fn = w.Routines[i];
                bool exported = fn.Flags & External;
                if ((fn.Flags & RayExport) && !(fn.Flags & Immediate)) exported = true;
                if (fn.Body && exported && !(fn.Flags & Static))
                {
                    Id label = Schedule(w, i);
                    Id name = w.Names[fn.SymbolId].Name;
                    w.Labels[label].Name = name;
                    if (Is(w, name, "__gxx_personality_v0")) w.Personality = label;
                    if (Is(w, name, "__cxa_allocate_exception")) w.AllocateException = label;
                    if (Is(w, name, "__cxa_throw")) w.ThrowException = label;
                    if (Is(w, name, "__cxa_begin_catch")) w.BeginCatch = label;
                    if (Is(w, name, "__cxa_end_catch")) w.EndCatch = label;
                    if (Is(w, name, "_Unwind_Resume")) w.Resume = label;
                }
            }
            Id defined = 0;
            for (Id i = 1; i <= w.Symbols && !w.Status; ++i)
            {
                const auto& symbol = w.Names[i];
                if (symbol.Kind != Global) continue;
                // Imported, zero-initialized inline data is emitted on use.
                // Merely importing a module should not allocate its buffers.
                if ((symbol.Flags & Inline) && (symbol.Flags & External) && symbol.Init &&
                    !w.Files[symbol.ModuleId].Input &&
                    EmptyInitializer(w, symbol.Init) && !NeedsInitialization(w, symbol.TypeId))
                    continue;
                if (((symbol.Flags & External) && symbol.Init) || RootGlobal(w, symbol))
                    defined = GlobalLabel(w, i);
            }
            if (!w.Pending && !defined) return Fail(w, "no exported definitions in object");
            return FinishProgram(w);
        }
        // Vela processes have no fixed load address. Keep pointer tables
        // writable until the initializer has installed their addresses.
        w.Options |= PieFile;
        // A named Vela entry receives exactly the same startup page as
        // start(). Never fall back to main() after an explicit selection.
        Id entry = EntryPoint(w, w.EntryName[0] ? w.EntryName : "start", 1);
        if (w.EntryName[0] && Length(w.EntryName) == 4 && Same(w.EntryName, "main", 4)) entry = EntryPoint(w, "main", 0);
        else if (!entry && w.EntryName[0]) return Fail(w, "named entry(void*) not found");
        if (!entry) entry = EntryPoint(w, "main", 0);
        // The LaunchV1 checker returns directly to its loader. Process
        // entries use the NPABI Exit gate instead.
        bool launch = !entry;
        if (launch) entry = EntryPoint(w, "main", 1);
        if (!entry) return Fail(w, "expected start(void*) or main()");
        const auto& fn = w.Routines[entry];
        if (fn.Count && w.Shapes[w.Arguments[fn.First].TypeId].Kind != PointerType)
            return Fail(w, "Vela entry must accept a startup pointer");
        w.CodeSize = w.PageSize ? w.PageSize : 4096;
        if (!launch) w.Gate = LabelId(w);
        w.Entry = w.CodeSize;
        // Ring 3 starts with the NPABI function entry alignment. A return
        // from either entry point must be converted into a process exit.
        One(w, 0x57);
        One(w, 0xe8);
        Relative(w, w.InitLabel);
        One(w, 0x5f);
        Emit(w, 0x08ec8348, 4);
        One(w, 0xe8);
        Relative(w, Schedule(w, entry));
        Emit(w, 0x08c48348, 4);
        if (launch)
        {
            One(w, 0xc3);
            return FinishProgram(w);
        }
        Emit(w, 0xf06348, 3);
        One(w, 0xbf);
        Emit(w, static_cast<Id>(next::abi::Syscall::Exit), 4);
        Emit(w, 0xc931d231, 4);
        Here(w, w.Gate);
        Emit(w, 0xf78948f88948ull, 6);
        Emit(w, 0xca8948d68948ull, 6);
        Emit(w, 0xc3050f, 3);
        return FinishProgram(w);
    }
}
