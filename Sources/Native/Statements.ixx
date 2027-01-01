/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Loops;

export namespace luna::native
{
    // A named jump may leave scopes, but may not enter a protected block
    // or skip a declaration with non-vacuous initialization. Track the path
    // independently of cleanup depth, since scalars can also block entry.
    auto JumpBarrier(Workspace& w) noexcept -> void
    {
        if (w.Barriers + 1 >= SymbolLimit)
        {
            Limit(w, "too many protected initializations");
            return;
        }
        auto& block = w.Regions[w.ScopeId];
        w.BarrierParents[++w.Barriers] = block.Barrier;
        block.Barrier = w.Barriers;
    }

    auto NamedTarget(Workspace& w, bool definition) noexcept -> void
    {
        if (w.JumpCount == 8192 || (!definition && w.JumpObjects + w.CleanupCount > 65536))
        {
            Limit(w, "too many named jumps");
            return;
        }
        auto& site = w.Jumps[w.JumpCount++];
        site.TokenId = w.Position;
        site.Name = Name(w);
        site.Label = LabelId(w);
        site.Barrier = w.Regions[w.ScopeId].Barrier;
        site.Depth = w.CleanupCount;
        site.Definition = definition;
        w.Leaf.Phase = LeafRejected;
        if (definition)
        {
            Need(w, ':');
            Here(w, site.Label);
        }
        else
        {
            Need(w, ';');
            site.First = w.JumpObjects;
            for (Id i = 0; i < w.CleanupCount; ++i) w.JumpCleanups[w.JumpObjects++] = w.Cleanups[i];
            Jump(w, site.Label);
        }
    }

    // Emit out-of-line exits once all forward destinations are known.
    auto ResolveJumps(Workspace& w) noexcept -> void
    {
        Id position = w.Position;
        for (Id i = 0; i < w.JumpCount && !w.Status; ++i)
        {
            const auto& site = w.Jumps[i];
            w.Position = site.TokenId;
            Id found = w.JumpCount;
            for (Id j = 0; j < w.JumpCount; ++j)
            {
                const auto& candidate = w.Jumps[j];
                if (!candidate.Definition || candidate.Name != site.Name) continue;
                if (found != w.JumpCount) Fail(w, "duplicate statement label");
                found = j;
            }
            if (site.Definition || w.Status) continue;
            if (found == w.JumpCount)
            {
                Fail(w, "undeclared statement label");
                break;
            }
            const auto& target = w.Jumps[found];
            Id barrier = site.Barrier;
            while (barrier && barrier != target.Barrier) barrier = w.BarrierParents[barrier];
            if (barrier != target.Barrier || site.Depth < target.Depth)
            {
                Fail(w, "goto enters a protected scope or bypasses initialization");
                break;
            }
            Here(w, site.Label);
            for (Id j = 0; j < site.Depth; ++j) w.Cleanups[j] = w.JumpCleanups[site.First + j];
            w.CleanupCount = site.Depth;
            Cleanup(w, target.Depth, false);
            w.CleanupCount = 0;
            Jump(w, target.Label);
        }
        w.Position = position;
    }

    auto BindLocal(Workspace& w, Id name, Id type, Id alignment = 0, bool initialized = true) noexcept -> Id
    {
        if (name && !Is(w, name, "_") && Find(w, w.ScopeId, name))
            return Fail(w, "duplicate local declaration");
        if (initialized || NeedsInitialization(w, type) || Nontrivial(w, type)) JumpBarrier(w);
        Id id = Declare(w, w.ScopeId, name, Local, type, 0);
        w.Names[id].Offset = FrameSpace(w, type, alignment);
        return id;
    }

    auto InitializeLocal(Workspace& w, Id local, Id value) noexcept -> void;

    // A tuple-like object can have private storage unrelated to its
    // logical elements. Decompose it using tuple_size and get<I> found
    // on the object or in its associated namespace.
    auto TupleBindings(Workspace& w, BindingList& bindings, Id type, Id object) noexcept -> bool
    {
        Id file = w.File;
        const auto& shape = w.Shapes[type];
        Id declaration = shape.Declaration;
        if (!declaration) return false;
        w.File = w.Names[declaration].ModuleId;
        Id standard = Named(w, 1, "std");
        Id sizes = standard ? Named(w, Region(w, standard), "tuple_size") : 0;
        Id member = MemberNamed(w, type, "get");
        if (member && (w.Names[member].Kind != GenericFunction ||
            !w.Patterns[w.Names[member].Offset].Owner)) member = 0;
        Id accessor = member ? member : Named(w, AssociatedScope(w, type), "get");
        if (!sizes || !accessor || w.Names[sizes].Kind != GenericRecord)
        {
            w.File = file;
            return false;
        }
        ReflectedArguments keys{};
        keys.Count = 1;
        keys.Values[0] = ReflectType(w, type);
        Id trait = w.Names[Specialize(w, sizes, 0, &keys)].TypeId;
        Complete(w, trait);
        Id count = MemberNamed(w, trait, "value");
        if (!count)
        {
            w.File = file;
            return false;
        }
        w.File = file;
        SizeBindings(w, bindings, static_cast<Id>(w.Names[count].Value));
        w.File = w.Names[declaration].ModuleId;
        Id values[GenericLimit]{};
        for (Id i = 0; i < bindings.Count && !w.Status; ++i)
        {
            Id arg = Variable(w, object);
            Id args = member ? 0 : arg;
            Id receiver = member ? AddressOf(w, arg) : 0;
            Id candidate = BestTemplate(w, accessor, args, Constant);
            if (!candidate)
            {
                Fail(w, "missing indexed accessor for structured binding");
                break;
            }
            Id key = w.Patterns[w.Names[candidate].Offset].Types[0];
            keys.Values[0] = TypedKey(w, key == Auto ? ULong : key, i);
            Id instance = Specialize(w, candidate, args, &keys);
            values[i] = Call(w, instance, receiver, args);
        }
        w.File = file;
        Id first = w.Symbols + 1;
        for (Id i = 0; i < bindings.Count && !w.Status; ++i)
        {
            Id value = values[i];
            Id element = w.Tree[value].TypeId;
            if (w.Tree[value].Flags & LValue) element = ReferenceTo(w, element);
            Id alias = BindLocal(w, bindings.Names[i], element);
            w.Names[alias].ObjectCv = w.Names[object].ObjectCv | ObjectQualifiers(w, value);
            w.Names[alias].IndirectValue = w.Shapes[element].Kind == ReferenceType;
            InitializeLocal(w, alias, value);
        }
        FinishBindings(w, bindings, first);
        return true;
    }

    // Keep the hidden object alive for the whole scope. Each binding is
    // an alias to a member, even for a decomposition by value.
    auto BindMembers(Workspace& w, Id begin, Id object) noexcept -> void
    {
        Id resume = w.Position;
        Id type = Plain(w, w.Names[object].TypeId);
        const auto& record = w.Shapes[type];
        bool array = record.Kind == ArrayType;
        if ((!array && record.Kind != RecordType) || (record.Flags & UnionType))
        {
            Fail(w, "decomposition requires a record or array");
            return;
        }
        w.Position = begin;
        BindingList bindings{};
        BindingNames(w, bindings);
        if (!array && TupleBindings(w, bindings, Unqualified(w, type), object))
        {
            w.Position = resume;
            return;
        }
        ExpandBindings(w, bindings, type);
        Id field = record.First;
        Id first = w.Symbols + 1;
        for (Id i = 0; i < bindings.Count && !w.Status; ++i)
        {
            Id element = array ? record.Base : w.Names[field].TypeId;
            Id value = 0;
            if (array)
                value = Dereference(w, Binary(w, '+', Variable(w, object), Value(w, UInt, i)));
            else
            {
                Id address = AddressOf(w, Variable(w, object));
                value = Direct(w, MemberNode, element, address, field);
                field = w.Names[field].Member;
            }
            Id alias = BindLocal(w, bindings.Names[i], ReferenceTo(w, Plain(w, element)));
            w.Names[alias].ObjectCv = ObjectQualifiers(w, value);
            if (w.Shapes[element].Kind != ReferenceType)
            {
                w.Names[alias].IndirectValue = true;
                w.Names[alias].ObjectCv |= w.Names[object].ObjectCv;
            }
            InitializeLocal(w, alias, value);
        }
        FinishBindings(w, bindings, first);
        w.Position = resume;
    }

    // ConstObject packs scalar fields into a single word. A small array
    // still needs element initialization, even if it happens to fit.
    auto ScalarRecord(Workspace& w, Id type) noexcept -> bool
    {
        const auto& shape = w.Shapes[type];
        if (shape.Kind != RecordType || shape.Size > 8 || shape.Base || shape.Inherited ||
            shape.DispatchCount || (shape.Flags & UnionType)) return false;
        for (Id id = shape.First; id; id = w.Names[id].Member)
        {
            Id field = w.Names[id].TypeId;
            if (w.Shapes[field].Kind == ArrayType || w.Shapes[field].Kind == RecordType) return false;
        }
        return true;
    }

    auto ReferenceBinding(Workspace& w, Id type, Id value, Id& cv, bool deduced) noexcept -> void
    {
        const auto& source = w.Tree[value];
        if (!value)
        {
            Fail(w, "reference requires an initializer");
            return;
        }
        bool lvalue = Stable(w, value);
        Id original = ObjectQualifiers(w, value);
        if (deduced) cv |= original;
        if (original & ~cv) Fail(w, "reference binding discards qualifiers");
        if (RValueReference(w, type))
        {
            if (lvalue) Fail(w, "rvalue reference cannot bind to an lvalue");
        }
        else if (cv != 1)
        {
            if (!lvalue) Fail(w, "mutable lvalue reference requires an lvalue");
            Id target = Unqualified(w, Plain(w, type));
            Id actual = Unqualified(w, source.TypeId);
            if (target != actual && !DerivedFrom(w, actual, target) &&
                w.Shapes[actual].Conversion != target)
                Fail(w, "incompatible reference types");
        }
    }

    auto LocalDeclaration(Workspace& w, Id base, Id flags, Id alignment = 0, Id baseCv = 0,
                          Id* decision = nullptr) noexcept -> void
    {
        if (flags || alignment || decision) w.Iteration = nullptr;
        do
        {
            Id cv = baseCv;
            Id pointedCv = 0;
            Id type = Declarator(w, base, false, &cv, &pointedCv);
            if (type == Auto && Kind(w) == '[' && (flags & Immediate))
            {
                ConstBindings(w, flags);
                return;
            }
            Id binding = Kind(w) == '[' && Plain(w, type) == Auto ? w.Position : 0;
            if (binding)
            {
                w.Iteration = nullptr;
                Group(w);
            }
            Id name = 0;
            if (CallbackDeclarator(w))
            {
                type = Callback(w, type, name);
                if (!name) Fail(w, "missing local callback name");
            }
            else if (!binding) name = DeclaredName(w);
            type = Dimensions(w, type);
            if ((flags & Immediate) && type != Auto && type <= ULong && Take(w, '='))
            {
                Word number = ConstExpr(w, 2);
                JumpBarrier(w);
                Id constant = Declare(w, w.ScopeId, name, Constant, type, 0);
                w.Names[constant].Value = Truncate(w, number, type);
                continue;
            }
            if (flags & Static)
            {
                Id global = Declare(w, w.ScopeId, name, Global, type, flags);
                w.Names[global].Alignment = alignment;
                w.Names[global].ObjectCv = cv | ((flags & Immediate) ? 1 : 0);
                w.Names[global].PointedCv = pointedCv;
                if (Take(w, '=') || Kind(w) == '{')
                {
                    w.Names[global].Init = w.Position;
                    InferBound(w, type);
                    SkipValue(w);
                }
                StaticLocal(w, global);
                continue;
            }
            Id init = 0;
            Id initializer = 0;
            if (Take(w, '=') || Kind(w) == '{')
            {
                initializer = w.Position;
                Id element = w.Shapes[type].Base;
                bool infer = w.Shapes[type].Kind == ArrayType && !w.Shapes[type].Count &&
                    Kind(w) == '{' && !((element == Char || element == SChar || element == UChar) &&
                    w.Stream[w.Position + 1].Kind == String);
                if (!infer) InferBound(w, type);
                const auto& shape = w.Shapes[type];
                bool callback = shape.Kind == FunctionType ||
                    (shape.Kind == MemberPointerType && w.Shapes[shape.Base].Kind == FunctionType);
                init = callback ? CallbackAddress(w, type) : Expression(w, 1);
                if (infer)
                {
                    Id count = 0;
                    Id first = 0;
                    Id last = 0;
                    Id next = w.Tree[init].Left;
                    while (next && !w.Status)
                    {
                        Id value = TakeElement(w, element, next);
                        AppendNode(w, first, last, value);
                        ++count;
                    }
                    w.Tree[init].Left = first;
                    if (!count) Fail(w, "empty initializer cannot determine array extent");
                    type = ArrayOf(w, w.Shapes[type].Base, count);
                }
            }
            else if (Kind(w) == '(') init = Construct(w, type);
            if (base == Auto)
            {
                if (!init || !w.Tree[init].TypeId)
                {
                    Fail(w, "auto requires a typed initializer");
                    return;
                }
                if (w.Shapes[type].Kind == ReferenceType)
                {
                    bool moving = RValueReference(w, type) && (cv || !Stable(w, init));
                    type = ReferenceTo(w, w.Tree[init].TypeId, moving);
                }
                else type = binding ? w.Tree[init].TypeId : Decay(w, w.Tree[init].TypeId);
            }
            if (w.Shapes[type].Kind == ReferenceType && w.Shapes[w.Tree[init].TypeId].Conversion == type)
            {
                Id method = Find(w, w.Shapes[w.Tree[init].TypeId].Scope, ConversionBase + type);
                if (w.Names[method].Flags & ExplicitMember)
                {
                    Fail(w, "explicit reference conversion requires a cast");
                    return;
                }
                init = Call(w, method, AddressOf(w, init), 0);
            }
            CheckInitializer(w, type, init);
            if (w.Shapes[type].Kind == ReferenceType) ReferenceBinding(w, type, init, cv, base == Auto);
            if (w.Shapes[type].Kind == PointerType && base != Auto &&
                !PointerQualification(w, type, pointedCv, init))
                Fail(w, "pointer initialization discards qualifiers");
            bool folded = initializer && (flags & Immediate) && ScalarRecord(w, type)
                && w.Stream[initializer].Kind != '{';
            Word value = 0;
            if (folded)
            {
                Id resume = w.Position;
                w.Position = initializer;
                value = ConstExpr(w, 2);
                if (w.Position != resume) Fail(w, "invalid constexpr initializer");
                w.Position = resume;
            }
            Id local = BindLocal(w, name, type, alignment, init != 0);
            w.Names[local].PointedCv = base == Auto ? PointedQualifiers(w, init) : pointedCv;
            w.Names[local].ObjectCv = cv | ((flags & Immediate) ? 1 : 0);
            if (folded)
            {
                w.Names[local].Flags |= Immediate;
                w.Names[local].Value = value;
            }
            if (w.Iteration)
            {
                if (cv & 2) w.Iteration = nullptr;
                else IterationValue(w, local, init);
            }
            auto& plan = w.Leaf;
            if (plan.Count < 2 && !flags && !binding && !alignment && init && plan.Phase == plan.Count)
            {
                plan.Local[plan.Count] = local;
                plan.Initial[plan.Count++] = init;
            }
            else plan.Phase = LeafRejected;
            Id element = type;
            while (w.Shapes[element].Kind == ArrayType) element = w.Shapes[element].Base;
            if (init || w.Shapes[element].Kind == RecordType)
            {
                FrameAddress(w, w.Names[local].Offset);
                if (w.Shapes[type].Kind == ReferenceType) w.Extending = init;
                Initialize(w, type, init, true);
                w.Extending = 0;
                FinishExpression(w);
                Track(w, local);
                if (binding)
                {
                    if (decision) *decision = local;
                    BindMembers(w, binding, local);
                }
            }
        }
        while (Take(w, ','));
    }

    auto Simple(Workspace& w) noexcept -> void
    {
        if (Take(w, ';')) return;
        Id first = w.Position;
        Id flags = 0;
        Id alignment = 0;
        Decorators(w, flags, alignment);
        Id cv = 0;
        Id base = BaseType(w, false, &cv);
        if (base) Decorators(w, flags, alignment);
        if (!base && Kind(w) == Identifier)
        {
            Id symbol = Qualified(w);
            if (w.Names[symbol].Kind == GenericRecord && Kind(w) == Identifier &&
                (w.Stream[w.Position + 1].Kind == '(' || w.Stream[w.Position + 1].Kind == '{'))
            {
                Id name = Name(w);
                w.Iteration = nullptr;
                Id init = Construct(w, 0, symbol);
                Id type = w.Tree[init].TypeId;
                Id local = BindLocal(w, name, type, alignment);
                FrameAddress(w, w.Names[local].Offset);
                Initialize(w, type, init, true);
                FinishExpression(w);
                Track(w, local);
                Need(w, ';');
                return;
            }
        }
        bool callback = CallbackDeclarator(w);
        if (base && (callback || Kind(w) != '(') && Kind(w) != '{')
            LocalDeclaration(w, base, flags, alignment, cv);
        else
        {
            w.Position = first;
            do
            {
                Id value = Expression(w, 1);
                IterationValue(w, 0, value);
                if (w.Leaf.Phase == LeafBody && !w.Leaf.Update) w.Leaf.Update = value;
                else w.Leaf.Phase = LeafRejected;
                Generate(w, value);
            }
            while (Take(w, ','));
            FinishExpression(w);
        }
        Need(w, ';');
    }

    auto Statement(Workspace& w, bool protectedBlock = false, Id label = 0) noexcept -> void;

    // One cleanup routine per non-trivial payload. This code follows an
    // unconditional exceptional transfer, outside normal control flow.
    auto ExceptionDestructor(Workspace& w, Id type) noexcept -> void
    {
        auto& shape = w.Shapes[type];
        if (shape.ExceptionDestructor || !Nontrivial(w, type) || w.Status) return;
        shape.ExceptionDestructor = LabelId(w);
        Here(w, shape.ExceptionDestructor);
        FrameStart(w);
        Emit(w, 0xf88948, 3); // mov rax,rdi
        Destroy(w, type);
        Emit(w, 0xc3c9, 2);
    }

    auto LocalThrow(Workspace& w) noexcept -> void
    {
        if (Take(w, ';'))
        {
            if (!w.CaughtHandler)
            {
                Terminate(w);
                return;
            }
            const auto& caught = w.Handlers[w.CaughtHandler];
            FrameLoad(w, ULong, caught.TypeSlot);
            Emit(w, 0xc28948, 3);
            FrameLoad(w, ULong, caught.Object);
            w.Rethrowing = w.CaughtHandler;
            TransferException(w);
            w.Rethrowing = 0;
            return;
        }
        Id value = Expression(w, 1);
        Need(w, ';');
        if (!w.ActiveHandler && !w.ExceptionTarget)
        {
            Generate(w, value);
            FinishExpression(w);
            Terminate(w);
            return;
        }
        Id type = Unqualified(w, Decay(w, w.Tree[value].TypeId));
        if (type == VoidType || !type || w.Shapes[type].Align > 16)
        {
            Fail(w, "invalid or over-aligned exception type");
            return;
        }
        Id object = FrameSpace(w, type);
        Id ready = LabelId(w);
        if (!w.ActiveHandler)
        {
            FrameLoad(w, ULong, w.ExceptionTarget);
            Branch(w, ready, true);
        }
        FrameAddress(w, object);
        Here(w, ready);
        Push(w);
        Initialize(w, type, value, true);
        Pop(w, 0);
        FinishExpression(w, true);
        Id size = w.Shapes[type].Size;
        w.Shapes[type].Thrown = true;
        if (w.ExceptionBytes < size) w.ExceptionBytes = size;
        Emit(w, 0xba48, 2);
        Emit(w, type, 4);
        Emit(w, size, 4);
        TransferException(w);
        ExceptionDestructor(w, type);
    }

    auto Throw(Workspace& w) noexcept -> void
    {
        if (!w.Personality)
        {
            LocalThrow(w);
            return;
        }
        if (!w.AllocateException || !w.ThrowException)
        {
            Fail(w, "incomplete exception runtime");
            return;
        }
        Id value = Expression(w, 1);
        Need(w, ';');
        Id type = w.Tree[value].TypeId;
        Id descriptor = TypeDescriptor(w, type);
        if (Nontrivial(w, type)) Fail(w, "exception needs a destructor callback");
        if (w.Status) return;
        One(w, 0xbf);
        Emit(w, w.Shapes[type].Size, 4);
        One(w, 0xe8);
        Relative(w, w.AllocateException);
        Push(w);
        Initialize(w, type, value, true);
        FinishExpression(w);
        Pop(w, 7);
        Emit(w, 0x358d48, 3);
        Relative(w, descriptor);
        Emit(w, 0xd231, 2);
        Id site = w.CodeSize;
        One(w, 0xe8);
        Relative(w, w.ThrowException);
        Landing(w, site);
        Emit(w, 0x0b0f, 2);
    }

    auto Try(Workspace& w) noexcept -> void
    {
        bool runtime = w.Personality != 0;
        if (!runtime && (w.Active.Handle || w.FrameStates))
        {
            Fail(w, "try requires an exception runtime for this frame");
            return;
        }
        if (runtime && (!w.BeginCatch || !w.EndCatch || !w.Resume))
        {
            Fail(w, "incomplete exception runtime");
            return;
        }
        if (w.HandlerCount == 63)
        {
            Limit(w, "too many handlers in one function");
            return;
        }
        Id parent = w.ActiveHandler;
        Id end = LabelId(w);
        Id id = ++w.HandlerCount;
        w.ActiveHandler = id;
        auto& handler = w.Handlers[id];
        handler.Label = LabelId(w);
        handler.Depth = w.CleanupCount;
        handler.Spill = 0;
        if (Kind(w) != '{') Fail(w, "try requires a block");
        Statement(w, true);
        w.ActiveHandler = parent;
        Jump(w, end);
        Here(w, handler.Label);
        if (!runtime)
        {
            handler.Object = FrameSpace(w, ULong);
            handler.TypeSlot = FrameSpace(w, ULong);
            FrameStore(w, ULong, handler.Object);
            Emit(w, 0xd08948, 3);
            FrameStore(w, ULong, handler.TypeSlot);
            FrameLoad(w, ULong, handler.Object);
        }
        handler.Count = 0;
        handler.First = w.FilterCount + 1;
        bool all = false;
        while (!w.Status && Eat(w, "catch"))
        {
            if (all) Fail(w, "catch-all must be last");
            if (w.FilterCount == 63 || w.CleanupCount == 4096)
            {
                Limit(w, "too many exception filters or live objects");
                return;
            }
            Id next = LabelId(w);
            Id index = ++w.FilterCount;
            ++handler.Count;
            Id scope = w.ScopeId;
            w.ScopeId = NewScope(w, scope);
            Id local = 0;
            Need(w, '(');
            all = Take(w, Dots);
            w.Filters[index] = 0;
            if (!all)
            {
                Id type = TypeName(w);
                Id plain = Unqualified(w, Plain(w, type));
                Id object = w.Shapes[plain].Kind == PointerType ? w.Shapes[plain].Base : plain;
                Complete(w, object);
                if (!plain || plain == VoidType || RValueReference(w, type) ||
                    (w.Shapes[object].Kind == RecordType && !w.Shapes[object].Size))
                    Fail(w, "invalid or incomplete exception handler type");
                if (Kind(w) != ')') local = BindLocal(w, Name(w), type);
                if (runtime)
                {
                    if (w.Shapes[type].Kind != ReferenceType)
                        Fail(w, "expected catch by reference");
                    w.Filters[index] = TypeDescriptor(w, plain);
                    Emit(w, 0xfa83, 2);
                    One(w, static_cast<Byte>(index));
                }
                else if (w.Shapes[plain].Kind == RecordType)
                {
                    auto& match = w.Shapes[plain].CatchMatch;
                    if (!match) match = LabelId(w);
                    One(w, 0xe8);
                    Relative(w, match);
                }
                else
                {
                    Emit(w, 0xfa81, 2);
                    Emit(w, plain, 4);
                }
                Emit(w, 0x850f, 2);
                Relative(w, next);
            }
            Need(w, ')');
            if (runtime)
            {
                Emit(w, 0xc78948, 3);
                One(w, 0xe8);
                Relative(w, w.BeginCatch);
                w.Cleanups[w.CleanupCount++] = 0;
            }
            else w.Cleanups[w.CleanupCount++] = CatchCleanup | id;
            if (local)
            {
                const auto& item = w.Names[local];
                if (w.Shapes[item.TypeId].Kind == ReferenceType) FrameStore(w, ULong, item.Offset);
                else
                {
                    Id pointer = SavedObject(w, PointerTo(w, item.TypeId));
                    FrameStore(w, ULong, w.Names[pointer].Offset);
                    FrameAddress(w, item.Offset);
                    Initialize(w, item.TypeId, Dereference(w, Variable(w, pointer)), true);
                    Track(w, local);
                }
            }
            if (Kind(w) != '{') Fail(w, "catch requires a block");
            Id previous = w.CaughtHandler;
            w.CaughtHandler = id;
            Statement(w, true);
            w.CaughtHandler = previous;
            Cleanup(w, handler.Depth, true);
            w.ScopeId = scope;
            Jump(w, end);
            Here(w, next);
        }
        if (!handler.Count) Fail(w, "expected catch after try");
        if (!all && !runtime) TransferException(w);
        else if (!all)
        {
            Emit(w, 0xc78948, 3);
            One(w, 0xe8);
            Relative(w, w.Resume);
            Emit(w, 0x0b0f, 2);
        }
        Here(w, end);
    }

    auto Body(Workspace& w) noexcept -> void
    {
        Id outer = w.ScopeId;
        w.ScopeId = NewScope(w, outer);
        Id depth = w.CleanupCount;
        Statement(w);
        Cleanup(w, depth, true);
        w.ScopeId = outer;
    }

    auto Epilogue(Workspace& w) noexcept -> void
    {
        if (w.ExceptionTarget) Emit(w, 0xd231, 2);
        RestoreNonvolatile(w);
        One(w, 0xc9);
        FrameState(w, 0);
        One(w, 0xc3);
        FrameState(w, 2);
    }

    // A failed predicate terminates execution. Save the result across calls
    // in postconditions and resolve names outside the function body's locals.
    auto ContractExpression(Workspace& w) noexcept -> Id
    {
        bool saved = w.Predicate;
        w.Predicate = true;
        Id value = Truth(w, Expression(w, 1));
        w.Predicate = saved;
        if (w.Tree[value].TypeId == VoidType) Fail(w, "contract requires a boolean condition");
        Need(w, ')');
        return value;
    }

    auto ContractCheck(Workspace& w) noexcept -> void
    {
        Id valid = LabelId(w);
        Generate(w, ContractExpression(w));
        FinishExpression(w, true);
        Branch(w, valid, true);
        Emit(w, 0x0b0f, 2);
        Here(w, valid);
    }

    auto Contracts(Workspace& w, bool post) noexcept -> void
    {
        const auto& fn = w.Routines[w.Current];
        if (!fn.Contracts || w.Status) return;
        Id scope = w.ScopeId;
        Id resume = w.Position;
        Id type = w.Names[fn.SymbolId].TypeId;
        if (w.Shapes[type].Kind == RecordType) type = ReferenceTo(w, type);
        w.Position = fn.Contracts;
        Id slot = 0;
        Id name = 0;
        while (Predicate(w, post, name))
        {
            if (post && !slot && type != VoidType)
            {
                slot = FrameSpace(w, ULong);
                FrameStore(w, ULong, slot);
            }
            w.ScopeId = ContractScope(w, fn, w.ParameterScope);
            if (name)
            {
                Id local = Declare(w, w.ScopeId, name, Local, type, ReadOnly);
                w.Names[local].Offset = slot;
            }
            ContractCheck(w);
        }
        if (slot) FrameLoad(w, ULong, slot);
        w.Position = resume;
        w.ScopeId = scope;
    }

    auto CheckReturn(Workspace& w, Id type, Id value) noexcept -> void
    {
        auto& fn = w.Routines[w.Current];
        Id source = value ? Unqualified(w, w.Tree[value].TypeId) : VoidType;
        if (fn.PlaceholderResult)
        {
            source = Decay(w, source);
            if (!source || (fn.DeducedResult && fn.DeducedResult != source))
                Fail(w, "inconsistent deduced return type");
            fn.DeducedResult = source;
        }
        else if (type == VoidType && source != VoidType)
            Fail(w, "a void function cannot return a value");
        else if (w.Shapes[type].Kind == ReferenceType)
        {
            Id expected = Unqualified(w, w.Shapes[type].Base);
            if (!SameValueType(w, source, expected) && expected != Auto && !DerivedFrom(w, source, expected) &&
                w.Shapes[source].Kind != RecordType)
                Fail(w, "return would bind a reference to a temporary");
        }
        if (value && !fn.PlaceholderResult) CheckInitializer(w, type, value);
    }

    auto Return(Workspace& w) noexcept -> void
    {
        Id type = w.Names[w.Routines[w.Current].SymbolId].TypeId;
        if (Kind(w) != ';')
        {
            Id value = Expression(w, 1);
            CheckReturn(w, type, value);
            if (!w.Leaf.Result && (w.Leaf.Phase == LeafEntry || w.Leaf.Phase == LeafExit)) w.Leaf.Result = value;
            else w.Leaf.Phase = LeafRejected;
            if (w.Shapes[type].Kind == RecordType)
            {
                // An automatic object returned by name is move eligible.
                // Invoke the move before the cleanup of the local scope.
                if (w.Tree[value].Op == VariableNode)
                {
                    const auto& local = w.Names[w.Tree[value].Left];
                    if (local.Kind == Local && (w.Shapes[local.TypeId].Kind != ReferenceType ||
                        RValueReference(w, local.TypeId))) w.Tree[value].Flags |= Expiring;
                }
                Generate(w, Variable(w, w.Result));
                Push(w);
                Initialize(w, type, value, true);
                Pop(w, 0);
            }
            else if (w.Shapes[type].Kind == ReferenceType) Location(w, value);
            else
            {
                Generate(w, Scalar(w, value));
                Normalize(w, type);
            }
        }
        else if (type != VoidType && type != Auto) Fail(w, "missing return value");
        else CheckReturn(w, type, 0);
        Need(w, ';');
        FinishExpression(w, true);
        if (w.CleanupCount)
        {
            Push(w);
            Cleanup(w, 0, false);
            Pop(w, 0);
        }
        Contracts(w, true);
        if (Floating(type)) Emit(w, 0xc06e0f4866ull, 5);
        Epilogue(w);
    }

    auto Condition(Workspace& w) noexcept -> Id
    {
        Id position = w.Position;
        Id base = BaseType(w);
        if (base)
        {
            Id point = w.Position;
            Declarator(w, base);
            if (base == Auto && Kind(w) == '[')
            {
                Id object = 0;
                w.Position = point;
                w.ScopeId = NewScope(w, w.ScopeId);
                LocalDeclaration(w, base, 0, 0, 0, &object);
                return Truth(w, Variable(w, object));
            }
            if (Kind(w) == Identifier && (w.Stream[w.Position + 1].Kind == '='
                || w.Stream[w.Position + 1].Kind == '{'))
            {
                Id name = Name(w);
                w.Position = point;
                w.ScopeId = NewScope(w, w.ScopeId);
                LocalDeclaration(w, base, 0);
                return Truth(w, Variable(w, Lookup(w, w.ScopeId, name)));
            }
        }
        w.Position = position;
        return Truth(w, Expression(w, 1));
    }

    auto Conditional(Workspace& w) noexcept -> void
    {
        if (At(w, "consteval") || (Kind(w) == '!' && Is(w, w.Position + 1, "consteval")))
        {
            bool runtime = Take(w, '!');
            Eat(w, "consteval");
            if (runtime) Body(w);
            else Discard(w);
            if (Eat(w, "else"))
            {
                if (runtime) Discard(w);
                else Body(w);
            }
            return;
        }
        if (Eat(w, "constexpr"))
        {
            Need(w, '(');
            bool take = ConstExpr(w, 2) != 0;
            Need(w, ')');
            if (take) Body(w);
            else Discard(w);
            if (Eat(w, "else"))
            {
                if (take) Discard(w);
                else Body(w);
            }
            return;
        }
        Id depth = w.CleanupCount;
        Id scope = w.ScopeId;
        Need(w, '(');
        if (HeaderHas(w, ';'))
        {
            w.ScopeId = NewScope(w, scope);
            Simple(w);
        }
        Id condition = Condition(w);
        if (w.Iteration)
        {
            w.Iteration->Guard = condition;
            w.Iteration->GuardAt = w.Iteration->Count;
            w.Iteration->Continue = w.Position + 1;
        }
        if (w.Leaf.Phase == LeafBody && !w.Leaf.Guard && !w.Leaf.Update) w.Leaf.Guard = condition;
        else w.Leaf.Phase = LeafRejected;
        Need(w, ')');
        Generate(w, condition);
        FinishExpression(w, true);
        Id alternate = LabelId(w);
        Branch(w, alternate, false);
        Body(w);
        if (w.Iteration && At(w, "else")) w.Iteration = nullptr;
        if (w.Leaf.Guard && !w.Leaf.Update) w.Leaf.Phase = LeafRejected;
        if (Eat(w, "else"))
        {
            Id end = LabelId(w);
            Jump(w, end);
            Here(w, alternate);
            Body(w);
            Here(w, end);
        }
        else Here(w, alternate);
        Cleanup(w, depth, true);
        w.ScopeId = scope;
    }

    auto InitializeLocal(Workspace& w, Id local, Id value) noexcept -> void
    {
        FrameAddress(w, w.Names[local].Offset);
        Initialize(w, w.Names[local].TypeId, value, true);
        FinishExpression(w);
    }

    auto ExpansionLoop(Workspace& w) noexcept -> void
    {
        ExpansionList list{};
        if (!ReadExpansion(w, list, true)) return;
        Id before = w.CleanupCount;
        Id object = 0;
        if (list.Source)
        {
            w.Position = list.Source;
            Id value = Expression(w, 1);
            Id type = Stable(w, value) ? ReferenceTo(w, list.Record) : list.Record;
            object = BindLocal(w, 0, type);
            InitializeLocal(w, object, value);
            Track(w, object);
        }
        w.Leaf.Phase = LeafRejected;
        Id saved = w.Expansion;
        Id outer = w.ScopeId;
        Id depth = w.CleanupCount;
        Id exitDepth = w.BreakCleanup;
        Id nextDepth = w.ContinueCleanup;
        Id exit = w.BreakLabel;
        Id next = w.ContinueLabel;
        w.BreakLabel = LabelId(w);
        w.BreakCleanup = depth;
        w.ContinueCleanup = depth;
        for (Id i = 0; i < list.Count && !w.Status; ++i)
        {
            w.ContinueLabel = LabelId(w);
            if (list.Reflected || list.ConstantElements) BindExpansion(w, list, i);
            else
            {
                Id value = 0;
                if (object)
                {
                    Id field = list.First[i];
                    Id self = AddressOf(w, Variable(w, object));
                    value = Direct(w, MemberNode, w.Names[field].TypeId, self, field);
                }
                else
                {
                    w.Expansion = list.Position[i];
                    w.Position = list.First[i];
                    value = Expression(w, 1);
                    if (w.Position != list.Limit[i]) Fail(w, "invalid template for element");
                    w.Expansion = saved;
                }
                w.ScopeId = NewScope(w, outer);
                Id type = list.TypeId;
                if (Plain(w, type) == Auto)
                {
                    Id element = w.Tree[value].TypeId;
                    type = type == Auto ? Decay(w, element) : ReferenceTo(w, element);
                }
                Id local = BindLocal(w, list.Name, type);
                InitializeLocal(w, local, value);
                Track(w, local);
            }
            w.Position = list.Body;
            Body(w);
            Cleanup(w, depth, true);
            Here(w, w.ContinueLabel);
            w.ScopeId = outer;
        }
        Here(w, w.BreakLabel);
        Cleanup(w, before, true);
        w.BreakCleanup = exitDepth;
        w.ContinueCleanup = nextDepth;
        w.BreakLabel = exit;
        w.ContinueLabel = next;
        w.Position = list.After;
    }

    // Named transfers may leave nested scopes. Remember the cleanup depth
    // of each enclosing target, including any for-initializer or range.
    auto ControlBody(Workspace& w, Id label, bool loop) noexcept -> void
    {
        if (label)
        {
            if (w.TargetCount == 128)
            {
                Limit(w, "too many nested labelled statements");
                return;
            }
            auto& target = w.Targets[w.TargetCount++];
            target.Name = label;
            target.Exit = w.BreakLabel;
            target.Next = loop ? w.ContinueLabel : 0;
            target.ExitDepth = w.BreakCleanup;
            target.NextDepth = w.ContinueCleanup;
        }
        Body(w);
        if (label) --w.TargetCount;
    }

    auto ControlTransfer(Workspace& w) noexcept -> void
    {
        bool exit = At(w, "break");
        ++w.Position;
        Id depth = exit ? w.BreakCleanup : w.ContinueCleanup;
        Id target = exit ? w.BreakLabel : w.ContinueLabel;
        if (archives.Draft && Kind(w) == Identifier)
        {
            Id name = Name(w);
            target = 0;
            for (Id i = w.TargetCount; i; --i)
            {
                const auto& entry = w.Targets[i - 1];
                if (entry.Name != name) continue;
                depth = exit ? entry.ExitDepth : entry.NextDepth;
                target = exit ? entry.Exit : entry.Next;
                break;
            }
        }
        if (!target) Fail(w, "missing enclosing break or continue target");
        Need(w, ';');
        Cleanup(w, depth, false);
        Jump(w, target);
    }

    auto RangeLoop(Workspace& w, Id top, Id label) noexcept -> void
    {
        Id declared = TypeName(w);
        Id binding = Kind(w) == '[' && Plain(w, declared) == Auto ? w.Position : 0;
        if (binding) Group(w);
        Id name = binding ? 0 : DeclaredName(w);
        Need(w, ':');
        Id range = Expression(w, 1);
        Need(w, ')');
        Id type = w.Tree[range].TypeId;
        if (!type && w.Tree[range].Op == ListNode)
        {
            Id head = w.Tree[range].Left;
            Id element = Decay(w, w.Tree[head].TypeId);
            Id n = 0;
            for (Id value = head; value; value = w.Tree[value].Next)
            {
                if (!element || element != Decay(w, w.Tree[value].TypeId))
                    Fail(w, "range initializer has inconsistent element types");
                ++n;
            }
            if (!n) Fail(w, "empty range has no element type");
            type = ArrayOf(w, element, n);
            w.Tree[range].TypeId = type;
            w.Tree[range].Slot = FrameSpace(w, type);
        }
        const auto& array = w.Shapes[type];
        Id iterator = Decay(w, type);
        Id first = w.Tree[range].Op == ListNode && array.Kind == ArrayType
            ? Make(w, ReinterpretNode, iterator, range) : range;
        Id last = 0;
        Id entryDepth = w.CleanupCount;
        if (array.Kind == RecordType)
        {
            Id begin = MemberNamed(w, type, "begin");
            Id finish = MemberNamed(w, type, "end");
            if (!begin || !finish)
            {
                Fail(w, "range requires begin and end methods");
                return;
            }
            // The range owns a prvalue until loop exit. An lvalue range
            // stays borrowed, including noncopyable generators.
            Id storage = (w.Tree[range].Flags & LValue) ? ReferenceTo(w, type) : type;
            Id object = BindLocal(w, 0, storage);
            InitializeLocal(w, object, range);
            Track(w, object);
            first = Call(w, begin, AddressOf(w, Variable(w, object)), 0);
            last = Call(w, finish, AddressOf(w, Variable(w, object)), 0);
            iterator = w.Tree[first].TypeId;
        }
        else if (array.Kind != ArrayType || !array.Count)
        {
            Fail(w, "range requires an array of known size");
            return;
        }
        Id cursor = BindLocal(w, 0, iterator);
        InitializeLocal(w, cursor, first);
        Track(w, cursor);
        if (!last) last = Binary(w, '+', Variable(w, cursor), Value(w, ULong, array.Count));
        Id end = BindLocal(w, 0, w.Tree[last].TypeId);
        InitializeLocal(w, end, last);
        Track(w, end);
        w.BreakCleanup = w.CleanupCount;
        w.ContinueCleanup = w.CleanupCount;
        bool pointer = w.Shapes[iterator].Kind == PointerType;
        Here(w, top);
        Generate(w, Combine(w, Different, Variable(w, cursor), Variable(w, end)));
        FinishExpression(w, true);
        Branch(w, w.BreakLabel, false);
        Id value = 0;
        if (pointer) value = Dereference(w, Variable(w, cursor));
        else
        {
            Id read = Find(w, w.Shapes[iterator].Scope, OperatorBase + '*');
            value = Call(w, read, AddressOf(w, Variable(w, cursor)), 0);
        }
        if (Plain(w, declared) == Auto)
        {
            Id element = w.Tree[value].TypeId;
            declared = declared == Auto ? element : ReferenceTo(w, element);
        }
        Id item = BindLocal(w, name, declared);
        InitializeLocal(w, item, value);
        Track(w, item);
        if (binding) BindMembers(w, binding, item);
        ControlBody(w, label, true);
        Cleanup(w, w.ContinueCleanup, true);
        Here(w, w.ContinueLabel);
        if (pointer) Generate(w, Make(w, PrefixNode, iterator, Variable(w, cursor), PlusPlus));
        else
        {
            Id step = Find(w, w.Shapes[iterator].Scope, OperatorBase + PlusPlus);
            Generate(w, Call(w, step, AddressOf(w, Variable(w, cursor)), 0));
            FinishExpression(w);
        }
        Jump(w, top);
        Here(w, w.BreakLabel);
        Cleanup(w, entryDepth, true);
    }

    auto Loop(Workspace& w, bool counted, bool after, Id label) noexcept -> void
    {
        Id outer = w.ScopeId;
        w.ScopeId = NewScope(w, outer);
        Id depth = w.CleanupCount;
        Id exitDepth = w.BreakCleanup;
        Id nextDepth = w.ContinueCleanup;
        w.BreakCleanup = depth;
        w.ContinueCleanup = depth;
        Id savedBreak = w.BreakLabel;
        Id savedContinue = w.ContinueLabel;
        LoopTrace trace{};
        trace.Labels = w.LabelCount;
        w.Iteration = counted && w.Optimization >= 2 && !w.FrameStates && !w.Active.Handle &&
            !w.SiteCount && !label ? &trace : nullptr;
        Id top = LabelId(w);
        w.ContinueLabel = LabelId(w);
        w.BreakLabel = LabelId(w);
        Id increment = 0;
        if (!after)
        {
            Need(w, '(');
            if (counted && w.Leaf.Phase == LeafEntry && w.Leaf.Count == 1) w.Leaf.Phase = LeafHeader;
            else w.Leaf.Phase = LeafRejected;
            if (counted && HeaderHas(w, ';')) Simple(w);
            if (trace.Count != 1 || !trace.Locals[0]) w.Iteration = nullptr;
            w.BreakCleanup = w.CleanupCount;
            w.ContinueCleanup = w.CleanupCount;
            if (counted && !HeaderHas(w, ';') && HeaderHas(w, ':'))
            {
                w.Leaf.Phase = LeafRejected;
                w.Iteration = nullptr;
                RangeLoop(w, top, label);
                Cleanup(w, depth, true);
                w.BreakCleanup = exitDepth;
                w.ContinueCleanup = nextDepth;
                w.ScopeId = outer;
                w.BreakLabel = savedBreak;
                w.ContinueLabel = savedContinue;
                return;
            }
        }
        trace.Begin = w.CodeSize;
        trace.Fixups = w.Fixups;
        Here(w, top);
        if (!after)
        {
            if (!counted || Kind(w) != ';')
            {
                Id test = counted ? Truth(w, Expression(w, 1)) : Condition(w);
                trace.Test = test;
                if (w.Leaf.Phase == LeafHeader && w.Leaf.Count == 2)
                {
                    w.Leaf.Test = test;
                    w.Leaf.Phase = LeafBody;
                }
                Generate(w, test);
                FinishExpression(w, true);
                Branch(w, w.BreakLabel, false);
            }
            if (counted)
            {
                Need(w, ';');
                increment = w.Position;
                while (!w.Status && Kind(w) != ')') Group(w);
            }
            Need(w, ')');
        }
        ControlBody(w, label, true);
        Here(w, w.ContinueLabel);
        if (after)
        {
            if (!Eat(w, "while")) Fail(w, "do loop requires while");
            Need(w, '(');
            Id test = Expression(w, 1);
            Need(w, ')');
            Need(w, ';');
            Generate(w, Truth(w, test));
            FinishExpression(w, true);
            Branch(w, top, true);
        }
        else
        {
            if (increment)
            {
                Id end = w.Position;
                w.Position = increment;
                if (Kind(w) != ')')
                {
                    do
                    {
                        Id value = Expression(w, 1);
                        if (trace.Step) w.Iteration = nullptr;
                        trace.Step = value;
                        if (w.Leaf.Phase == LeafBody && w.Leaf.Update)
                        {
                            w.Leaf.Step = value;
                            w.Leaf.Phase = LeafExit;
                        }
                        else w.Leaf.Phase = LeafRejected;
                        Generate(w, value);
                        FinishExpression(w);
                    }
                    while (Take(w, ','));
                }
                Need(w, ')');
                w.Position = end;
            }
            Jump(w, top);
        }
        Here(w, w.BreakLabel);
        if (w.Iteration == &trace && w.CleanupCount == depth && !w.Status)
            OptimizeIteration(w, trace);
        w.Iteration = nullptr;
        Cleanup(w, depth, true);
        w.BreakCleanup = exitDepth;
        w.ContinueCleanup = nextDepth;
        w.ScopeId = outer;
        w.BreakLabel = savedBreak;
        w.ContinueLabel = savedContinue;
    }

    auto Switch(Workspace& w, Id label) noexcept -> void
    {
        Id scope = w.ScopeId;
        Id depth = w.CleanupCount;
        w.ScopeId = NewScope(w, scope);
        Need(w, '(');
        if (HeaderHas(w, ';')) Simple(w);
        Id value = Condition(w);
        Need(w, ')');
        Id exitDepth = w.BreakCleanup;
        w.BreakCleanup = w.CleanupCount;
        Id outerBreak = w.BreakLabel;
        Id outerBase = w.CaseBase;
        Id outerDefault = w.SwitchDefault;
        Id outerType = w.SwitchType;
        w.BreakLabel = LabelId(w);
        w.CaseBase = w.CaseCount;
        w.SwitchDefault = 0;
        w.SwitchType = Common(w, w.Tree[value].TypeId, Int);
        Id dispatch = LabelId(w);
        Generate(w, value);
        FinishExpression(w, true);
        Normalize(w, w.SwitchType);
        Jump(w, dispatch);
        ControlBody(w, label, false);
        Jump(w, w.BreakLabel);

        // Placing the tests after the body lets us preserve source-order
        // fallthrough without a separate scan for arbitrarily nested labels.
        Here(w, dispatch);
        for (Id i = w.CaseBase; i < w.CaseCount; ++i)
        {
            Emit(w, 0xb948, 2);
            Emit(w, w.Cases[i], 8);
            Emit(w, 0xc83948, 3);
            Emit(w, 0x840f, 2);
            Relative(w, w.CaseLabels[i]);
        }
        if (w.SwitchDefault) Jump(w, w.SwitchDefault);
        Here(w, w.BreakLabel);
        w.CaseCount = w.CaseBase;
        w.BreakLabel = outerBreak;
        w.BreakCleanup = exitDepth;
        w.CaseBase = outerBase;
        w.SwitchDefault = outerDefault;
        w.SwitchType = outerType;
        Cleanup(w, depth, true);
        w.ScopeId = scope;
    }

    auto Case(Workspace& w) noexcept -> void
    {
        if (!w.SwitchType)
        {
            Fail(w, "case outside switch");
            return;
        }
        Id label = LabelId(w);
        if (Eat(w, "default"))
        {
            if (w.SwitchDefault) Fail(w, "duplicate default");
            w.SwitchDefault = label;
        }
        else
        {
            ++w.Position;
            Word key = Truncate(w, ConstExpr(w, 2), w.SwitchType);
            for (Id i = w.CaseBase; i < w.CaseCount; ++i)
            {
                if (w.Cases[i] == key) Fail(w, "duplicate case");
            }
            if (w.CaseCount == 8192)
            {
                Limit(w, "case storage exhausted");
                return;
            }
            w.Cases[w.CaseCount] = key;
            w.CaseLabels[w.CaseCount++] = label;
        }
        Need(w, ':');
        Here(w, label);
    }

    auto Statement(Workspace& w, bool protectedBlock, Id label) noexcept -> void
    {
        if (w.Status) return;
        bool simpleLoop = Kind(w) == '{' || (w.Iteration && w.Position == w.Iteration->Continue && At(w, "continue"));
        if (w.Iteration && At(w, "if") && w.Stream[w.Position + 1].Kind == '(' && !w.Iteration->Guard)
        {
            Id next = w.Stream[w.Position + 1].Link + 1;
            simpleLoop = Is(w, next, "continue") && w.Stream[next + 1].Kind == ';';
        }
        if (w.Iteration && (Kind(w) == '[' || (At(w, "if") && !simpleLoop))) w.Iteration = nullptr;
        while (Kind(w) == '[' && w.Stream[w.Position + 1].Kind == '['
            && (Is(w, w.Position + 2, "likely") || Is(w, w.Position + 2, "unlikely")
            || Is(w, w.Position + 2, "fallthrough"))) Group(w);
        if (Kind(w) == '[' && w.Stream[w.Position + 1].Kind == '[' && Is(w, w.Position + 2, "assume"))
        {
            // The operand is checked but never evaluated.
            w.Position += 3;
            Need(w, '(');
            Id test = Truth(w, Expression(w, 1));
            if (w.Tree[test].TypeId == VoidType) Fail(w, "assume requires a boolean condition");
            Need(w, ')');
            Need(w, ']');
            Need(w, ']');
            Need(w, ';');
            return;
        }
        // Only straight-line expressions and one counted loop are eligible.
        if (w.Leaf.Result || (Kind(w) != '{' && !At(w, "return") && !At(w, "for")
            && !At(w, "if") && !At(w, "long") && !At(w, "unsigned")
            && Kind(w) != Identifier)) w.Leaf.Phase = LeafRejected;
        if (Take(w, '{'))
        {
            Id outer = w.ScopeId;
            w.ScopeId = NewScope(w, outer);
            if (protectedBlock) JumpBarrier(w);
            Id depth = w.CleanupCount;
            while (Kind(w) && Kind(w) != '}') Statement(w);
            Cleanup(w, depth, true);
            Need(w, '}');
            w.ScopeId = outer;
        }
        else if (Eat(w, "goto")) NamedTarget(w, false);
        else if (Kind(w) == Identifier && w.Stream[w.Position + 1].Kind == ':' && !At(w, "default"))
        {
            Id name = w.Stream[w.Position].Link;
            NamedTarget(w, true);
            if (Kind(w) != '}') Statement(w, false, name);
        }
        else if (Eat(w, "contract_assert"))
        {
            Need(w, '(');
            ContractCheck(w);
            Need(w, ';');
        }
        else if (Eat(w, "try")) Try(w);
        else if (Eat(w, "throw")) Throw(w);
        else if (Eat(w, "co_return"))
        {
            Id value = Kind(w) == ';' ? 0 : Expression(w, 1);
            Need(w, ';');
            CoroutineReturn(w, value);
        }
        else if (Eat(w, "co_yield"))
        {
            Id value = Expression(w, 1);
            Need(w, ';');
            Id yield = Protocol(w, w.Active.Promise, "yield_value", value);
            Generate(w, Await(w, yield));
        }
        else if (Eat(w, "return"))
        {
            if (w.Active.Handle) Fail(w, "use co_return in a coroutine");
            else Return(w);
        }
        else if (Eat(w, "switch")) Switch(w, label);
        else if (At(w, "case") || At(w, "default")) Case(w);
        else if (Eat(w, "if")) Conditional(w);
        else if (Eat(w, "while")) Loop(w, false, false, label);
        else if (Eat(w, "for")) Loop(w, true, false, label);
        else if (Eat(w, "template")) ExpansionLoop(w);
        else if (Eat(w, "do")) Loop(w, false, true, label);
        else if (At(w, "break") || At(w, "continue")) ControlTransfer(w);
        else if (Eat(w, "using")) Using(w, 0);
        else if (Eat(w, "typedef")) Typedef(w, 0);
        else if (Eat(w, "enum")) Enumeration(w, 0);
        else if (At(w, "struct") || At(w, "class") || At(w, "union"))
        {
            Id type = Record(w, 0, 0);
            if (type)
            {
                LocalDeclaration(w, type, 0);
                Need(w, ';');
            }
        }
        else if (Eat(w, "static_assert")) StaticAssertion(w);
        else
        {
            simpleLoop = true;
            Simple(w);
        }
        if (!simpleLoop) w.Iteration = nullptr;
        if (w.Depth) Fail(w, "statement left unbalanced temporary storage");
    }
}
