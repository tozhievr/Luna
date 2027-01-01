/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Lists;

export namespace luna::native
{
    auto Expression(Workspace& w, Id minimum) noexcept -> Id;

    auto Arguments(Workspace& w, Id close) noexcept -> Id
    {
        Id first = 0;
        Id last = 0;
        if (Take(w, close)) return 0;
        do
        {
            if (Kind(w) == close) break;
            if (close == '}' && Take(w, '.'))
            {
                Id member = Name(w);
                if (Kind(w) != '{') Need(w, '=');
                Id value = Expression(w, 1);
                AppendNode(w, first, last, Make(w, DesignatedNode, 0, value, member));
                continue;
            }
            Id start = w.Position;
            while (Kind(w) && Kind(w) != close && Kind(w) != ',' && Kind(w) != Dots) Group(w);
            bool expand = Kind(w) == Dots && (w.Stream[w.Position + 1].Kind == close
                || w.Stream[w.Position + 1].Kind == ',');
            Id limit = w.Position + 1;
            w.Position = start;
            if (expand)
            {
                Id saved = w.Expansion;
                for (Id i = 0; i < w.Routines[w.Current].PackCount && !w.Status; ++i)
                {
                    w.Position = start;
                    w.Expansion = i + 1;
                    Id argument = Expression(w, 1);
                    Need(w, Dots);
                    AppendNode(w, first, last, argument);
                }
                w.Expansion = saved;
                w.Position = limit;
            }
            else
            {
                Id argument = Expression(w, 1);
                AppendNode(w, first, last, argument);
            }
        }
        while (Take(w, ','));
        Need(w, close);
        return first;
    }

    auto DefaultExpression(Workspace& w, Id position, Id scope, Id file) noexcept -> Id
    {
        Id saved = w.Position;
        Id outer = w.ScopeId;
        Id unit = w.File;
        w.Position = position;
        w.ScopeId = scope;
        w.File = file;
        Id result = Expression(w, 1);
        w.Position = saved;
        w.ScopeId = outer;
        w.File = unit;
        return result;
    }

    auto FunctionValue(Workspace& w, Id symbol, bool member = false) noexcept -> Id
    {
        const auto& item = w.Names[symbol];
        const auto& fn = w.Routines[item.Offset];
        if (fn.Owner && !member) return Fail(w, "expected a static function");
        if (fn.Flags & ImmediateOnly) return Fail(w, "cannot store the address of an immediate function");
        Id type = AddressType(w, symbol);
        return Make(w, FunctionNode, type, item.Offset);
    }

    auto InferResult(Workspace& w, Id symbol) noexcept -> void;

    // Taking the address of an overload does not perform argument
    // conversions. Match the exact target type, including the result.
    auto FitsCallback(Workspace& w, Id type, Id symbol) noexcept -> bool
    {
        Id owner = w.Shapes[type].Kind == MemberPointerType ? w.Shapes[type].Enclosing : 0;
        const auto& shape = w.Shapes[owner ? w.Shapes[type].Base : type];
        const auto& requested = w.Routines[shape.Count];
        const auto& item = w.Names[symbol];
        if (item.Kind != Routine) return false;
        const auto& fn = w.Routines[item.Offset];
        if (fn.Owner != owner || (fn.Flags & Deleted) || fn.Count != requested.Count ||
            ((fn.Flags ^ requested.Flags) & MsAbi)) return false;
        if (owner && ((fn.Flags ^ requested.Flags) & ReadOnly)) return false;
        if (requested.Flags & ~fn.Flags & NoThrow) return false;
        for (Id i = 0; i < fn.Count; ++i)
            if (!SameParameter(w, w.Arguments[fn.First + i], w.Arguments[requested.First + i])) return false;
        if (item.TypeId == Auto) InferResult(w, symbol);
        return item.TypeId == shape.Base;
    }

    auto CallbackAddress(Workspace& w, Id type) noexcept -> Id
    {
        Id start = w.Position;
        Take(w, '&');
        Id symbol = Qualified(w);
        const auto& item = w.Names[symbol];
        if ((item.Kind != Routine && item.Kind != GenericFunction) ||
            (Kind(w) != ';' && Kind(w) != ','))
        {
            w.Position = start;
            return Expression(w, 1);
        }
        Id match = 0;
        for (Id id = symbol; id; id = w.Names[id].Next)
        {
            const auto& candidate = w.Names[id];
            if (candidate.Scope != item.Scope || candidate.Name != item.Name ||
                (id != symbol && !Visible(w, id)) || !FitsCallback(w, type, id)) continue;
            match = id;
            if (w.Routines[candidate.Offset].Body) break;
        }
        if (!match)
        {
            Id signature = w.Shapes[type].Kind == MemberPointerType ? w.Shapes[type].Base : type;
            const auto& requested = w.Routines[w.Shapes[signature].Count];
            Id first = 0;
            Id last = 0;
            for (Id i = 0; i < requested.Count; ++i)
                AppendNode(w, first, last, Value(w, w.Arguments[requested.First + i].TypeId, 0));
            Id generic = BestTemplate(w, symbol, first);
            if (generic) match = Deduce(w, generic, first);
            if (!match || !FitsCallback(w, type, match))
                return Fail(w, "no overload matches the function pointer signature");
        }
        if (w.Routines[w.Names[match].Offset].Flags & ImmediateOnly)
            return Fail(w, "cannot store the address of an immediate function");
        return Make(w, FunctionNode, type, w.Names[match].Offset);
    }

    auto MaterializeConstant(Workspace& w, Id type, Word value) noexcept -> Id
    {
        const auto& shape = w.Shapes[type];
        if (shape.Kind == PointerType && PointerObject(w, value))
        {
            const auto& source = w.Names[PointerObject(w, value)];
            if (source.Kind == Constant && !source.Name && source.Init && w.Stream[source.Init].Kind == String)
            {
                // An evaluator address is symbolic. Retain the literal in
                // read-only storage even if a view points into its middle.
                const auto& text = w.Shapes[source.TypeId];
                Id start = StaticWords(w, text.Count);
                if (w.Status) return 0;
                for (Id i = 0; i < text.Count; ++i)
                    w.StaticData[start + i] = w.Names[source.Offset + i].Value;
                Id address = Value(w, type, StaticPointer(w, text.Base, start, text.Count));
                Id index = PointerIndex(value);
                if (!index) return address;
                Id result = Make(w, '+', type, address, Value(w, ULong, index));
                w.Tree[result].Third = type;
                return result;
            }
            Id id = Declare(w, w.ScopeId, 0, Constant, type, Immediate);
            w.Names[id].Value = value;
            return Variable(w, id);
        }
        if (shape.Kind != RecordType && shape.Kind != ArrayType) return Value(w, type, value);
        Id first = 0;
        Id last = 0;
        if (shape.Kind == ArrayType)
        {
            Id storage = PointerObject(w, value);
            if (!storage) return Fail(w, "invalid constant array result");
            for (Id i = 0; i < shape.Count && !w.Status; ++i)
            {
                const auto& part = w.Names[w.Names[storage].Offset + i];
                AppendNode(w, first, last, MaterializeConstant(w, shape.Base, part.Value));
            }
        }
        else
        {
            bool stored = StoredRecord(w, type);
            for (Id id = shape.First; id && !w.Status; id = w.Names[id].Member)
            {
                const auto& field = w.Names[id];
                Word bits = stored ? w.Names[StoredField(w, value, id)].Value :
                    NarrowField(w, field, value >> (8 * field.Offset + field.BitShift));
                AppendNode(w, first, last, MaterializeConstant(w, field.TypeId, bits));
            }
        }
        Id result = Make(w, ListNode, type, first);
        w.Tree[result].Flags |= Evaluated;
        w.Tree[result].Slot = FrameSpace(w, type);
        return result;
    }

    auto ImmediateCall(Workspace& w, const Function& fn, Id args) noexcept -> Id
    {
        Word words[ArgumentLimit]{};
        Id count = 0;
        for (Id arg = args; arg && !w.Status; arg = w.Tree[arg].Next)
        {
            if (count >= fn.Count) return Fail(w, "too many immediate arguments");
            Id type = Plain(w, w.Arguments[fn.First + count].TypeId);
            const auto& node = w.Tree[arg];
            if (node.Op == StringNode && (w.Shapes[type].Kind == ArrayType || w.Shapes[type].Kind == PointerType))
                words[count] = ObjectPointer(ConstantText(w, node.Left, node.Right, node.TypeId));
            else
            {
                if (!ConstantNumber(w, arg, words[count]))
                    return Fail(w, "immediate function needs constant arguments");
                words[count] = ConstantCast(w, words[count], node.TypeId, type);
            }
            ++count;
        }
        Id before = w.LiveAllocations;
        ++w.EvaluationDepth;
        Word value = ConstInvoke(w, fn.SymbolId, words, count);
        --w.EvaluationDepth;
        if (w.LiveAllocations != before) return Fail(w, "allocation survives immediate invocation");
        if (w.Status)
        {
            if (w.DetailLength && w.ConstantFlow == ConstThrow && w.Tree[args].Op == StringNode)
            {
                w.LineToken = w.Tree[args].Left;
                w.ErrorModule = w.File;
            }
            return 0;
        }
        Id result = fn.Flags & Constructor ? fn.Owner : w.Names[fn.SymbolId].TypeId;
        return MaterializeConstant(w, result, value);
    }

    auto Call(Workspace& w, Id symbol, Id receiver, Id args, Id target = 0) noexcept -> Id
    {
        if (Abbreviated(w, symbol) && !target) symbol = BindAuto(w, symbol, args);
        if (w.Names[symbol].Kind == Routine && !target)
        {
            // A method template specialization lives in a private argument
            // scope. Unqualified calls can still select sibling overloads.
            const auto& item = w.Names[symbol];
            Id owner = w.Routines[item.Offset].Owner;
            Id origin = w.Routines[item.Offset].Origin;
            if (origin && !Select(w, symbol, args, false, receiver))
                symbol = Find(w, w.Names[origin].Scope, item.Name);
            else if (owner && w.Shapes[owner].Scope != item.Scope && !Select(w, symbol, args, false, receiver))
                symbol = Find(w, w.Shapes[owner].Scope, item.Name);
        }
        if (symbol && !target)
        {
            Id existing = Select(w, symbol, args, false, receiver);
            const auto& candidate = w.Routines[existing];
            Id extra = args;
            if (candidate.Flags & Variadic)
                for (Id i = 0; i < candidate.Count && extra; ++i) extra = w.Tree[extra].Next;
            if (!existing || ((candidate.Flags & Variadic) && extra))
            {
                Id match = DeduceCallable(w, symbol, args);
                if (match) symbol = match;
            }
        }
        Id signature = w.Tree[target].TypeId;
        Id index = target ? w.Shapes[signature].Count : Select(w, symbol, args, true, receiver);
        if (!index) return 0;
        const auto& fn = w.Routines[index];
        const auto& entry = w.Names[fn.SymbolId];
        if ((fn.Flags & ImmediateOnly) && (!fn.Owner || (fn.Flags & Constructor)) &&
            !(w.Routines[w.Current].Flags & ImmediateOnly))
            return ImmediateCall(w, fn, args);
        if (Plain(w, entry.TypeId) == Auto) InferResult(w, fn.SymbolId);
        if (!target && !receiver && (fn.Flags & Inline))
        {
            Id fence = InlineFence(w, fn, args);
            if (fence || w.Status) return fence;
        }
        if (fn.Owner && !receiver)
        {
            if (!w.Self) return Fail(w, "missing method receiver");
            receiver = Receiver(w, fn.Owner);
        }
        Id first = 0;
        Id last = 0;
        for (Id i = 0; i < fn.Count && !w.Status; ++i)
        {
            const auto& parameter = w.Arguments[fn.First + i];
            Id arg = args;
            if (arg) args = w.Tree[arg].Next;
            else if (parameter.Init) arg = DefaultExpression(w, parameter.Init, entry.Scope, entry.ModuleId);
            else return Fail(w, "missing callback argument");
            w.Tree[arg].Next = 0;
            Id type = parameter.TypeId;
            if (w.Tree[arg].Op == ListNode && !w.Tree[arg].TypeId)
            {
                Id object = Plain(w, type);
                w.Tree[arg].TypeId = object;
                if (type != object || w.Shapes[type].Kind != RecordType)
                    w.Tree[arg].Slot = FrameSpace(w, object);
            }
            if (w.Shapes[type].Kind == RecordType)
            {
                const auto& record = w.Shapes[w.Tree[arg].TypeId];
                if (record.Conversion == type)
                {
                    Id method = Find(w, record.Scope, ConversionBase + type);
                    arg = Call(w, method, AddressOf(w, arg), 0);
                }
                Id temp = Make(w, TemporaryNode, type, arg);
                w.Tree[temp].Slot = FrameSpace(w, type);
                arg = temp;
            }
            else
            {
                const auto& source = w.Shapes[w.Tree[arg].TypeId];
                Id expected = Plain(w, type);
                if (type != expected && w.Shapes[expected].Kind == RecordType &&
                    !DerivedFrom(w, w.Tree[arg].TypeId, expected))
                {
                    Id object = Make(w, TemporaryNode, expected, arg);
                    w.Tree[object].Slot = FrameSpace(w, expected);
                    arg = object;
                }
                if (source.Conversion && (w.Shapes[type].Kind != ReferenceType || source.Conversion == type))
                {
                    Id conversion = Find(w, source.Scope, ConversionBase + source.Conversion);
                    if (w.Names[conversion].Flags & ExplicitMember)
                        return Fail(w, "explicit conversion requires a cast");
                    arg = Call(w, conversion, AddressOf(w, arg), 0);
                }
                arg = Convert(w, type, arg);
            }
            AppendNode(w, first, last, arg);
        }
        // Default argument promotions apply to the unnamed suffix only.
        while (args && (fn.Flags & Variadic) && !w.Status)
        {
            Id arg = args;
            args = w.Tree[arg].Next;
            w.Tree[arg].Next = 0;
            Id type = Decay(w, w.Tree[arg].TypeId);
            if (type == Float) type = Double;
            else if (type >= Boolean && type < Int) type = Int;
            if (!type || type == VoidType || w.Shapes[type].Kind == RecordType)
                return Fail(w, "expected scalar variadic argument");
            AppendNode(w, first, last, Convert(w, type, arg));
        }
        if (args) return Fail(w, "extra callback arguments");
        Id type = target ? w.Shapes[signature].Base : entry.TypeId;
        // Resolve after filling defaults in the caller's declaration scope.
        if (!target && entry.Linked) index = w.Names[entry.Linked].Offset;
        Id result = Make(w, CallNode, type, index, first);
        w.Tree[result].Value = target;
        if (fn.Owner) w.Tree[result].Third = AdjustPointer(w, receiver, fn.Owner);
        else if (target && receiver) w.Tree[result].Third = receiver;
        if (w.Shapes[type].Kind == RecordType)
            w.Tree[result].Slot = FrameSpace(w, type);
        return result;
    }

    auto Scalar(Workspace& w, Id value) noexcept -> Id
    {
        const auto& type = w.Shapes[w.Tree[value].TypeId];
        if (!type.Conversion) return value;
        Id method = Find(w, type.Scope, ConversionBase + type.Conversion);
        return Call(w, method, AddressOf(w, value), 0);
    }

    auto Truth(Workspace& w, Id value) noexcept -> Id;

    auto OperatorCall(Workspace& w, Id method, Id left, Id right) noexcept -> Id
    {
        if (w.Names[method].Kind == Routine && !w.Routines[w.Names[method].Offset].Owner)
        {
            w.Tree[left].Next = right;
            return Call(w, method, 0, left);
        }
        return Call(w, method, AddressOf(w, left), right);
    }

    auto SavedObject(Workspace& w, Id type) noexcept -> Id;
    auto Combine(Workspace& w, Id op, Id left, Id right) noexcept -> Id;

    // Defaulted equality observes subobject values, including floating-point
    // rules and overloaded operators. Padding and object addresses are not
    // values. Array members are lowered to short-circuiting counted loops.
    auto EqualMember(Workspace& w, Id type, Id left, Id right) noexcept -> Id
    {
        const auto& shape = w.Shapes[type];
        if (shape.Kind != ArrayType) return Combine(w, Equal, left, right);
        if (!shape.Count) return Value(w, Boolean, 1);
        Id index = SavedObject(w, UInt);
        Id start = Binary(w, '=', Variable(w, index), Value(w, UInt, 0));
        Id a = Dereference(w, Binary(w, '+', left, Variable(w, index)));
        Id b = Dereference(w, Binary(w, '+', right, Variable(w, index)));
        Id match = EqualMember(w, shape.Base, a, b);
        Id next = Binary(w, '+', Variable(w, index), Value(w, UInt, 1));
        Id step = Binary(w, '=', Variable(w, index), next);
        Id loop = Make(w, CompareArrayNode, Boolean, start, match);
        w.Tree[loop].Third = Binary(w, '<', step, Value(w, UInt, shape.Count));
        return loop;
    }

    auto DefaultEquality(Workspace& w, Id left, Id right) noexcept -> Id
    {
        Id type = w.Tree[left].TypeId;
        if (w.Tree[right].TypeId != type)
            return Fail(w, "incompatible operands for defaulted equality");
        const auto& shape = w.Shapes[type];
        Id pointer = PointerTo(w, type);
        Id a = SavedObject(w, pointer);
        Id b = SavedObject(w, pointer);
        // Store each operand once, including temporaries returned by calls.
        Id saveA = Binary(w, '=', Variable(w, a), AddressOf(w, left));
        Id saveB = Binary(w, '=', Variable(w, b), AddressOf(w, right));
        Id match = 0;
        if (shape.Base)
        {
            Id x = Dereference(w, AdjustPointer(w, Variable(w, a), shape.Base));
            Id y = Dereference(w, AdjustPointer(w, Variable(w, b), shape.Base));
            match = EqualMember(w, shape.Base, x, y);
        }
        for (Id id = shape.First; id && !w.Status; id = w.Names[id].Member)
        {
            Id member = w.Names[id].TypeId;
            Id x = Direct(w, MemberNode, member, Variable(w, a), id);
            Id y = Direct(w, MemberNode, member, Variable(w, b), id);
            Id part = EqualMember(w, member, x, y);
            match = match ? Make(w, Both, Boolean, match, part) : part;
        }
        if (!match) match = Value(w, Boolean, 1);
        Id result = Make(w, SequenceNode, Boolean, saveB, match);
        return Make(w, SequenceNode, Boolean, saveA, result);
    }

    // Try both normal overloads and function templates in the associated
    // namespaces. Keep speculative argument links out of the built-in operator.
    auto FreeOperator(Workspace& w, Id op, Id left, Id right) noexcept -> Id
    {
        Id a = w.Tree[left].TypeId;
        Id b = w.Tree[right].TypeId;
        for (Id step = 1; step < 5; ++step)
        {
            Id symbol = BinaryCandidate(w, op, a, b, step);
            if (w.Names[symbol].Kind != Routine && w.Names[symbol].Kind != GenericFunction) continue;
            Id tail = w.Tree[left].Next;
            w.Tree[left].Next = right;
            Id candidate = Select(w, symbol, left, false);
            if (!candidate && (op == Equal || op == Different))
            {
                Id generic = BestTemplate(w, symbol, left);
                if (generic && !w.Patterns[w.Names[generic].Offset].Owner)
                {
                    Id match = Deduce(w, generic, left);
                    if (match) candidate = Select(w, match, left, false);
                }
            }
            if (candidate && !w.Routines[candidate].Owner)
                return Call(w, w.Routines[candidate].SymbolId, 0, left);
            w.Tree[left].Next = tail;
            if (w.Status) break;
        }
        return 0;
    }

    auto Combine(Workspace& w, Id op, Id left, Id right) noexcept -> Id
    {
        if (Precedence(op) == 1 && (ObjectQualifiers(w, left) & 1))
            return Fail(w, "assignment to a const object");
        if (op == '=' && w.Shapes[w.Tree[left].TypeId].Kind == PointerType &&
            !PointerQualification(w, w.Tree[left].TypeId, PointedQualifiers(w, left), right))
            return Fail(w, "pointer assignment discards qualifiers");
        const auto& shape = w.Shapes[w.Tree[left].TypeId];
        if (shape.Kind == RecordType)
        {
            Id method = Find(w, shape.Scope, OperatorBase + op);
            if (op == Equal || (op == Different && !method))
            {
                Id equal = Find(w, shape.Scope, OperatorBase + Equal);
                if (equal && w.Names[equal].Kind == Routine)
                {
                    Id flags = w.Routines[w.Names[equal].Offset].Flags;
                    if (flags & Deleted) return Fail(w, "use of deleted equality operator");
                    if (flags & Defaulted)
                    {
                        Id match = DefaultEquality(w, left, right);
                        if (op == Different) return Make(w, NotNode, Boolean, match);
                        return match;
                    }
                }
            }
            if (!method && op == Different)
            {
                Id equal = Find(w, shape.Scope, OperatorBase + Equal);
                if (equal && !(w.Routines[w.Names[equal].Offset].Flags & (Deleted | Defaulted)))
                {
                    Id match = OperatorCall(w, equal, left, right);
                    return Make(w, NotNode, Boolean, Truth(w, match));
                }
            }
            if (op == '=' && method && SameValueType(w, w.Tree[left].TypeId, w.Tree[right].TypeId))
            {
                // The first declaration can be an unrelated overload.
                // Only the chosen copy/move assignment can be defaulted.
                Id selected = Select(w, method, right, false);
                if (!selected) method = 0;
                else method = w.Routines[selected].SymbolId;
            }
            if (method && !(w.Routines[w.Names[method].Offset].Flags & (Deleted | Defaulted)))
                return OperatorCall(w, method, left, right);
            Id type = w.Tree[left].TypeId;
            Id source = w.Tree[right].TypeId;
            if (op == '=' && !AssignableMembers(w, type))
                return Fail(w, "implicit assignment to constant or reference member");
            // Braced assignment first constructs a value. Initializing over
            // the live destination would lose its owned fields and destroy
            // any input that refers back to the original object.
            if (op == '=' && w.Tree[right].Op == ListNode &&
                !(shape.Flags & UnionType))
            {
                right = Make(w, TemporaryNode, type, right);
                w.Tree[right].Slot = FrameSpace(w, type);
            }
            else if (op == '=' && w.Tree[right].Op != ListNode && source != type)
            {
                // A record assignment copies a value of the destination type.
                // Materialize the conversion before writing to the destination,
                // since the initializer can alias its previous contents.
                Id offset = BasePosition(w, source, type);
                if (offset == 0xffffffffu)
                {
                    if (!shape.Constructor && !shape.Inherited && w.Shapes[source].Conversion != type)
                        return Fail(w, "incompatible record assignment");
                    right = Make(w, TemporaryNode, type, right);
                    w.Tree[right].Slot = FrameSpace(w, type);
                }
                else if (!SameValueType(w, source, type))
                {
                    if (!CheckBasePath(w, source, type)) return 0;
                    right = Dereference(w, AdjustPointer(w, AddressOf(w, right), type));
                }
            }
        }
        if (Precedence(op) != 1 && (shape.Kind == RecordType ||
            w.Shapes[w.Tree[right].TypeId].Kind == RecordType))
        {
            Id match = FreeOperator(w, op, left, right);
            if (match || w.Status) return match;
            if (op == Equal || op == Different)
            {
                if (op == Different) match = FreeOperator(w, Equal, left, right);
                if (!match && !w.Status) match = FreeOperator(w, Equal, right, left);
                if (match && op == Different) return Make(w, NotNode, Boolean, Truth(w, match));
                if (match || w.Status) return match;
            }
        }
        if (Precedence(op) != 1) left = Scalar(w, left);
        if (Precedence(op) != 1 || shape.Kind != RecordType) right = Scalar(w, right);
        if (op == '=' && w.Tree[right].Op != ListNode && (Floating(w.Tree[left].TypeId) ||
            Floating(w.Tree[right].TypeId) || shape.Kind == PointerType))
            right = Convert(w, w.Tree[left].TypeId, right);
        return Binary(w, op, left, right);
    }

    auto Construct(Workspace& w, Id type, Id guide = 0) noexcept -> Id
    {
        bool braces = Take(w, '{');
        if (!braces) Need(w, '(');
        Id args = Arguments(w, braces ? '}' : ')');
        if (guide) type = w.Names[Deduce(w, guide, args)].TypeId;
        if (braces) CheckList(w, type, args, true);
        if (w.Shapes[type].Kind == RecordType)
        {
            Id node = Make(w, ListNode, type, args);
            if (braces) w.Tree[node].Flags |= Braced;
            w.Tree[node].Slot = FrameSpace(w, type);
            return node;
        }
        if (!args) return Value(w, type, 0);
        if (w.Tree[args].Next) return Fail(w, "too many scalar initializers");
        return Convert(w, type, args);
    }

    auto Truth(Workspace& w, Id value) noexcept -> Id
    {
        Id type = w.Tree[value].TypeId;
        if (w.Shapes[type].Kind != RecordType) return value;
        Id fn = Find(w, w.Shapes[type].Scope, ConversionBase + Boolean);
        if (!fn) return Fail(w, "missing conversion to bool");
        return Call(w, fn, AddressOf(w, value), 0);
    }

    auto Unary(Workspace& w) noexcept -> Id;

    auto Sequence(Workspace& w, Id first, Id last) noexcept -> Id
    {
        Id result = Make(w, SequenceNode, w.Tree[last].TypeId, first, last);
        w.Tree[result].Flags = w.Tree[last].Flags & (LValue | Expiring);
        return result;
    }

    auto FoldTree(Workspace& w, const FoldPlan& plan) noexcept -> Id
    {
        Id saved = w.Expansion;
        Id result = 0;
        if (plan.Initial)
        {
            w.Position = plan.Initial;
            result = Unary(w);
            if (w.Position != plan.InitialEnd) Fail(w, "invalid fold initializer");
        }
        for (Id i = 0; i < plan.Count && !w.Status; ++i)
        {
            w.Expansion = plan.Right ? plan.Count - i : i + 1;
            w.Position = plan.First;
            Id value = Unary(w);
            if (w.Position != plan.Limit) Fail(w, "invalid fold operand");
            if (!result) result = value;
            else if (plan.Op == ',')
                result = plan.Right ? Sequence(w, value, result) : Sequence(w, result, value);
            else
            {
                if (plan.Op == Both || plan.Op == Either)
                {
                    value = Truth(w, value);
                    result = Truth(w, result);
                }
                result = plan.Right ? Combine(w, plan.Op, value, result)
                                    : Combine(w, plan.Op, result, value);
            }
        }
        w.Expansion = saved;
        w.Position = plan.End + 1;
        if (result) return result;
        return Value(w, plan.Op == ',' ? VoidType : Boolean, plan.Op == Both);
    }

    // Deduced lambdas are type-checked in their own parameter scope. A
    // local named by the return expression may come from an if initializer.
    auto InferResult(Workspace& w, Id symbol) noexcept -> void
    {
        auto& entry = w.Names[symbol];
        const auto& fn = w.Routines[entry.Offset];
        if (Plain(w, entry.TypeId) != Auto) return;
        bool reference = entry.TypeId != Auto;
        Id outer = w.ScopeId;
        Id saved = w.Position;
        Id unit = w.File;
        w.File = entry.ModuleId;
        Id self = w.Self;
        Id frame = w.Frame;
        Id nodes = w.Nodes;
        w.ScopeId = NewScope(w, entry.Scope);
        w.Self = fn.Owner ? Declare(w, w.ScopeId, 0, Local, PointerTo(w, fn.Owner), 0) : 0;
        if (fn.ObjectName)
            Declare(w, w.ScopeId, fn.ObjectName, Local, ReferenceTo(w, fn.Owner), 0);
        for (Id i = 0; i < fn.Count; ++i)
        {
            const auto& arg = w.Arguments[fn.First + i];
            if (arg.Name) Declare(w, w.ScopeId, arg.Name, Local, arg.TypeId, 0);
        }
        entry.TypeId = VoidType;
        w.Position = fn.Body + 1;
        while (w.Position < fn.End && !w.Status)
        {
            if (Eat(w, "return"))
            {
                if (Kind(w) != ';')
                {
                    Id value = Expression(w, 1);
                    entry.TypeId = reference ? ReferenceTo(w, w.Tree[value].TypeId)
                                             : Decay(w, w.Tree[value].TypeId);
                }
                break;
            }
            if (Eat(w, "using"))
            {
                Using(w, 0);
                continue;
            }
            Id before = w.Position;
            if (Kind(w) == Identifier)
            {
                Id type = TypeName(w);
                if (type && Kind(w) == Identifier)
                {
                    Id name = Name(w);
                    type = Dimensions(w, type);
                    if ((Plain(w, type) == Auto || (w.Shapes[type].Kind == PointerType &&
                        w.Shapes[type].Base == Auto)) && Take(w, '='))
                    {
                        Id init = Expression(w, 1);
                        type = w.Shapes[type].Kind == ReferenceType ?
                            ReferenceTo(w, w.Tree[init].TypeId) : Decay(w, w.Tree[init].TypeId);
                    }
                    Declare(w, w.ScopeId, name, Local, type, 0);
                    continue;
                }
            }
            w.Position = before + 1;
        }
        w.File = unit;
        w.Frame = frame;
        w.Nodes = nodes;
        w.Self = self;
        w.ScopeId = outer;
        w.Position = saved;
    }

    auto SavedObject(Workspace& w, Id type) noexcept -> Id
    {
        Id id = Declare(w, w.ScopeId, 0, Local, type, 0);
        w.Names[id].Offset = FrameSpace(w, type);
        return id;
    }

    auto Protocol(Workspace& w, Id object, const char* name, Id args = 0) noexcept -> Id
    {
        Id type = Plain(w, w.Names[object].TypeId);
        Complete(w, type);
        Id method = MemberNamed(w, type, name);
        if (!method)
        {
            Say(w, "Missing protocol member ");
            Say(w, name);
            Say(w, "\n");
            return Fail(w, "incomplete coroutine protocol");
        }
        return Call(w, method, AddressOf(w, Variable(w, object)), args);
    }

    auto Await(Workspace& w, Id value, bool final = false) noexcept -> Id
    {
        if (!w.Active.Handle) return Fail(w, "suspension outside coroutine");
        if (w.Active.Count >= 1024) return Limit(w, "suspension storage exhausted");
        Id index = w.Active.Count++;
        auto& a = w.Awaits[index];
        a = Suspension{};
        Id type = w.Tree[value].TypeId;
        Complete(w, type);
        Id conversion = Find(w, w.Shapes[type].Scope, OperatorBase + 2105);
        a.Final = final;
        if (conversion)
        {
            a.Source = value;
            if (w.Tree[value].Flags & LValue) type = ReferenceTo(w, type);
            a.Object = SavedObject(w, type);
            value = Call(w, conversion, AddressOf(w, Variable(w, a.Object)), 0);
        }
        a.Prepare = value;
        type = w.Tree[value].TypeId;
        if (w.Tree[value].Flags & LValue) type = ReferenceTo(w, type);
        a.Awaiter = SavedObject(w, type);
        a.Ready = Protocol(w, a.Awaiter, "await_ready");
        a.Suspend = Protocol(w, a.Awaiter, "await_suspend", Variable(w, w.Active.Handle));
        a.Resume = Protocol(w, a.Awaiter, "await_resume");
        return Make(w, AwaitNode, w.Tree[a.Resume].TypeId, index);
    }

    // Use a visible replacement first. For an implicit operator only the
    // lookup and overload resolution run in the library module's scope.
    auto AllocationOperator(Workspace& w, Id action) noexcept -> Id
    {
        Id symbol = Find(w, 1, OperatorBase + action);
        if (symbol || !w.AllocationModule) return symbol;
        w.File = w.AllocationModule;
        return Find(w, 1, OperatorBase + action);
    }

    auto AlignmentType(Workspace& w) noexcept -> Id
    {
        Id standard = Named(w, 1, "std");
        if (!standard) return 0;
        return w.Names[Named(w, Region(w, standard), "align_val_t")].TypeId;
    }

    auto AlignedDelete(Workspace& w, Id symbol, Id pointer) noexcept -> Id
    {
        Id align = AlignmentType(w);
        if (!align) return 0;
        Id next = w.Tree[pointer].Next;
        w.Tree[pointer].Next = Value(w, align, 0);
        Id target = Select(w, symbol, pointer, false);
        w.Tree[pointer].Next = next;
        const auto& fn = w.Routines[target];
        if (fn.Count != 2 || w.Arguments[fn.First + 1].TypeId != align) return 0;
        return target;
    }

    // Lookup starts in class scope unless the new-expression is
    // explicitly global. The matching delete has the same trailing
    // parameter types, regardless of the placement expressions' types.
    auto AllocationCleanup(Workspace& w, Id type, Id allocation, bool global) noexcept -> Id
    {
        const auto& fn = w.Routines[w.Tree[allocation].Left];
        Id name = OperatorBase + 2101;
        Id symbol = global ? 0 : Find(w, w.Shapes[type].Scope, name);
        if (!symbol) symbol = Find(w, 1, name);
        Id scope = w.Names[symbol].Scope;
        Id best = 0;
        for (Id i = symbol; i && !w.Status; i = w.Names[i].Next)
        {
            const auto& item = w.Names[i];
            if (item.Scope != scope || item.Name != name || item.Kind != Routine || !Visible(w, i)) continue;
            const auto& other = w.Routines[item.Offset];
            if (!other.Count || fn.Count != other.Count) continue;
            Id j = 1;
            while (j < fn.Count && SameParameter(w, w.Arguments[fn.First + j], w.Arguments[other.First + j])) ++j;
            if (j == fn.Count && (!best || other.Body)) best = i;
        }
        if (!best || !CheckAccess(w, best)) return 0;
        const auto& item = w.Names[best];
        if (w.Routines[item.Offset].Flags & Deleted) return Fail(w, "matching placement delete is deleted");
        return w.Names[item.Linked ? item.Linked : best].Offset;
    }

    auto SaveAllocation(Workspace& w, Id node, Id cleanup) noexcept -> void
    {
        auto& allocation = w.Tree[node];
        Id storage = SavedObject(w, ULong);
        allocation.Slot = w.Names[storage].Offset;
        Id first = Variable(w, storage);
        Id last = first;
        // Save already converted argument values in the caller's frame.
        // Unwinding must not evaluate a placement expression twice.
        Id prior = w.Tree[allocation.Left].Right;
        while (prior && w.Tree[prior].Next && !w.Status)
        {
            Id argument = w.Tree[prior].Next;
            Id saved = SavedObject(w, ULong);
            Id store = Make(w, '=', ULong, Variable(w, saved), argument);
            w.Tree[store].Next = w.Tree[argument].Next;
            w.Tree[argument].Next = 0;
            w.Tree[prior].Next = store;
            prior = store;
            AppendNode(w, first, last, Variable(w, saved));
        }
        allocation.Value = Make(w, CallNode, VoidType, cleanup, first);
    }

    auto Allocate(Workspace& w, bool global) noexcept -> Id
    {
        Id placement = Take(w, '(') ? Arguments(w, ')') : 0;
        Id type = TypeName(w);
        if (!type) return Fail(w, "unknown allocation type");
        Complete(w, type);
        const auto& shape = w.Shapes[type];
        if (!shape.Size || type == VoidType) return Fail(w, "allocation of incomplete type");
        Id count = 0;
        if (Take(w, '['))
        {
            count = Expression(w, 1);
            Need(w, ']');
        }
        Id init = 0;
        if (Kind(w) == '(' || Kind(w) == '{')
        {
            bool braces = Kind(w) == '{';
            ++w.Position;
            Id list = Arguments(w, braces ? '}' : ')');
            init = Make(w, ListNode, type, list);
            if (braces) w.Tree[init].Flags |= Braced;
            if (count && list)
            {
                Id length = 0;
                for (Id next = list; next && !w.Status; ++length)
                    next = braces ? CheckElement(w, type, next) : w.Tree[next].Next;
                if (w.Tree[count].Op == ImmediateNode && w.Tree[count].Value < length)
                    return Fail(w, "too many array new initializers");
                w.Tree[init].Third = length;
            }
        }
        Id pointer = PointerTo(w, type);
        Id action = count ? 2102 : 2100;
        Id allocator = global || shape.Kind != RecordType ? 0 : Find(w, shape.Scope, OperatorBase + action);
        if (!allocator && placement && !w.Tree[placement].Next &&
            w.Shapes[Decay(w, w.Tree[placement].TypeId)].Kind == PointerType && !count)
            return Make(w, PlacementNode, pointer, placement, init);
        Id origin = w.File;
        if (!allocator) allocator = AllocationOperator(w, action);
        if (allocator && !CheckAccess(w, allocator)) return 0;
        if (!allocator) return Fail(w, "allocation operator is not visible");
        Id bytes = Value(w, ULong, shape.Size);
        Id local = 0;
        Id prefix = 0;
        if (count)
        {
            local = Declare(w, w.ScopeId, 0, Local, ULong, 0);
            w.Names[local].Offset = FrameSpace(w, ULong);
            bytes = Binary(w, '*', bytes, Variable(w, local));
            if (Nontrivial(w, type))
            {
                prefix = Align(8, shape.Align);
                bytes = Binary(w, '+', bytes, Value(w, ULong, prefix));
            }
        }
        if (shape.Align > 16 && (!placement ||
            w.Shapes[w.Tree[placement].TypeId].Kind == RecordType))
        {
            Id align = AlignmentType(w);
            if (align)
            {
                Id arg = Value(w, align, shape.Align);
                w.Tree[arg].Next = placement;
                placement = arg;
            }
        }
        w.Tree[bytes].Next = placement;
        Id allocate = Call(w, allocator, 0, bytes);
        Id cleanup = !count && allocate && shape.Kind == RecordType ?
            AllocationCleanup(w, type, allocate, global) : 0;
        w.File = origin;
        Id node = Make(w, AllocationNode, pointer, allocate, init);
        w.Tree[node].Third = count;
        w.Tree[node].Slot = w.Names[local].Offset;
        w.Tree[node].Value = prefix;
        if (cleanup) SaveAllocation(w, node, cleanup);
        return node;
    }

    // Lookup can return a non-template overload declared after the
    // template. An explicit argument list selects the template family.
    auto OverloadTemplate(Workspace& w, Id symbol) noexcept -> Id
    {
        const auto& decl = w.Names[symbol];
        if (decl.Kind != Routine || Kind(w) != '<') return symbol;
        for (Id i = symbol; i; i = w.Names[i].Next)
        {
            const auto& item = w.Names[i];
            if (item.Kind == GenericFunction && item.Name == decl.Name && item.Scope == decl.Scope &&
                (item.ModuleId == decl.ModuleId || Visible(w, i))) return i;
        }
        return symbol;
    }

    auto ExplicitFunction(Workspace& w, Id symbol, Id receiver) noexcept -> Id
    {
        Id begin = w.Position;
        Id depth = 1;
        ++w.Position;
        while (depth && Kind(w))
        {
            if (Take(w, '<')) ++depth;
            else if (Take(w, '>')) --depth;
            else if (Take(w, ShiftRight))
            {
                if (depth < 2) return Fail(w, "unexpected closing template bracket");
                depth -= 2;
            }
            else Group(w);
        }
        if (Kind(w) != '(')
        {
            w.Position = begin;
            return FunctionValue(w, Specialize(w, symbol));
        }
        ++w.Position;
        Id args = Arguments(w, ')');
        Id resume = w.Position;
        const auto& first = w.Stream[begin + 1];
        Id kind = 0;
        if (first.Kind == Literal || first.Kind == Character || first.Kind == '^' ||
            first.Kind == '-' || first.Kind == '&' || Is(w, begin + 1, "true") ||
            Is(w, begin + 1, "false")) kind = Constant;
        else if (first.Kind == Identifier && w.Stream[begin + 2].Kind != Qualify)
        {
            Id key = Lookup(w, w.ScopeId, first.Link);
            if (w.Names[key].Kind == Constant) kind = Constant;
            else if (w.Names[key].Kind == Alias) kind = Alias;
            else if (!key && (w.Stream[begin + 2].Kind == '>' || w.Stream[begin + 2].Kind == ','))
            {
                w.Position = begin + 1;
                if (BaseType(w)) kind = Alias;
            }
        }
        Id candidate = BestTemplate(w, symbol, args, kind);
        w.Position = begin;
        Id instance = Specialize(w, candidate ? candidate : symbol, args);
        if (instance && !Select(w, instance, args, false)) instance = 0;
        if (!instance && candidate && !w.Status)
        {
            const auto& entry = w.Names[symbol];
            for (Id other = symbol; other && !instance && !w.Status; other = w.Names[other].Next)
            {
                const auto& item = w.Names[other];
                if (other == candidate || item.Name != entry.Name || item.Scope != entry.Scope
                    || item.Kind != GenericFunction ||
                    (entry.ModuleId != item.ModuleId && !Visible(w, other))) continue;
                if (!CompatibleArgument(w.Patterns[item.Offset], kind)) continue;
                Id file = w.File;
                w.File = item.ModuleId;
                Id rank = Candidate(w, other, args);
                w.File = file;
                if (!rank) continue;
                w.Position = begin;
                instance = Specialize(w, other, args);
                if (instance && !Select(w, instance, args, false)) instance = 0;
            }
        }
        w.Position = resume;
        if (!instance) return Fail(w, "no viable constrained template");
        return Call(w, instance, receiver, args);
    }

    auto DynamicCast(Workspace& w) noexcept -> Id
    {
        Need(w, '<');
        Id type = TypeName(w, true);
        if (w.Shapes[type].Kind != PointerType) return Fail(w, "dynamic_cast requires a pointer target");
        Need(w, '>');
        Need(w, '(');
        Id value = Expression(w, 1);
        Need(w, ')');
        Id input = w.Tree[value].TypeId;
        if (w.Shapes[input].Kind != PointerType) return Fail(w, "dynamic_cast requires a pointer operand");
        Id from = w.Shapes[input].Base;
        Id to = w.Shapes[type].Base;
        if (PointedQualifiers(w, value) & ~w.Shapes[to].Cv) return Fail(w, "dynamic_cast removes cv qualification");
        Id source = Unqualified(w, from);
        Id target = Unqualified(w, to);
        Complete(w, source);
        Complete(w, target);
        if (w.Shapes[source].Kind != RecordType || !w.Shapes[source].Size ||
            (target != VoidType && (w.Shapes[target].Kind != RecordType || !w.Shapes[target].Size)))
            return Fail(w, "dynamic_cast requires complete class types");
        Id matches = 0;
        Id offset = PublicBasePosition(w, source, target, true, matches);
        if (matches)
        {
            if (matches != 1 || offset == 0xffffffffu) return Fail(w, "inaccessible or ambiguous base");
            return Make(w, ReinterpretNode, type, AdjustPointer(w, value, target));
        }
        if (!w.Shapes[source].DispatchCount) return Fail(w, "dynamic_cast requires a polymorphic source");
        // The primary base owns the sole virtual dispatch address point.
        if (target == VoidType) return Make(w, ReinterpretNode, type, value);
        return Make(w, DynamicCastNode, type, value, source);
    }

    auto RealBuiltinExpression(Workspace& w, Id op, Id type) noexcept -> Id
    {
        Need(w, '(');
        if (op >= RealInfinityValue) return Value(w, type, NonFinite(w, op, type));
        Id operand = Expression(w, 2);
        if (op <= RealSign) type = Decay(w, w.Tree[operand].TypeId);
        if (!Floating(type)) return Fail(w, "expected floating-point argument");
        Id bits = Make(w, ReinterpretNode, ULong, Convert(w, type, operand));
        Word sign = type == Float ? 0x80000000ull : 0x8000000000000000ull;
        Id magnitude = Binary(w, '&', bits, Value(w, ULong, sign - 1));
        if (op == RealCopySign)
        {
            Need(w, ',');
            Id other = Make(w, ReinterpretNode, ULong, Convert(w, type, Expression(w, 2)));
            magnitude = Binary(w, '|', magnitude, Binary(w, '&', other, Value(w, ULong, sign)));
        }
        Need(w, ')');
        if (op == RealSign)
            return Binary(w, Different, Binary(w, '&', bits, Value(w, ULong, sign)), Value(w, ULong, 0));
        if (op >= RealAbs) return Make(w, ReinterpretNode, type, magnitude);
        Word limit = type == Float ? 0x7f800000ull : 0x7ff0000000000000ull;
        if (op == RealNormal)
        {
            // Test both exponent boundaries with a single unsigned compare.
            Word minimum = type == Float ? 0x00800000ull : 0x0010000000000000ull;
            magnitude = Binary(w, '-', magnitude, Value(w, ULong, minimum));
            limit -= minimum;
        }
        return Binary(w, op == RealNan ? '>' : op == RealInfinite ? Equal : '<',
            magnitude, Value(w, ULong, limit));
    }

    auto Primary(Workspace& w) noexcept -> Id
    {
        Id op = Kind(w);
        if (Eat(w, "__luna_rounding"))
        {
            Need(w, '(');
            Need(w, ')');
            return Make(w, RoundingNode, Int);
        }
        if (At(w, "__luna_fma") || At(w, "__luna_round"))
        {
            bool fused = At(w, "__luna_fma");
            ++w.Position;
            Need(w, '(');
            Id a = Expression(w, 2);
            Id type = Decay(w, w.Tree[a].TypeId);
            if (type != Float && type != Double) return Fail(w, "expected float or double");
            Need(w, ',');
            if (!fused)
            {
                if (!(w.Features & CpuSse41)) return Fail(w, "rounding instruction requires SSE4.1");
                Word mode = ConstExpr(w, 2);
                Need(w, ')');
                if (mode > 4 && mode != 12) return Fail(w, "invalid rounding mode");
                return Make(w, RoundNode, type, a, static_cast<Id>(mode));
            }
            if (!(w.Features & CpuFma)) return Fail(w, "fused instruction requires FMA");
            Id b = Expression(w, 2);
            Need(w, ',');
            Id c = Expression(w, 2);
            Need(w, ')');
            if (Decay(w, w.Tree[b].TypeId) != type || Decay(w, w.Tree[c].TypeId) != type)
                return Fail(w, "FMA arguments must have the same precision");
            Id result = Make(w, FmaNode, type, a, b);
            w.Tree[result].Third = c;
            return result;
        }
        if (At(w, "__builtin_sqrtf") || At(w, "__builtin_sqrt"))
        {
            Id type = At(w, "__builtin_sqrtf") ? Float : Double;
            ++w.Position;
            Need(w, '(');
            Id value = Convert(w, type, Expression(w, 1));
            Need(w, ')');
            return Make(w, SquareRootNode, type, value);
        }
        Id realType = 0;
        Id real = RealBuiltin(w, realType);
        if (real) return RealBuiltinExpression(w, real, realType);
        if (op == '[' && !Splice(w))
        {
            Id lambda = Closure(w, Expression);
            Id symbol = w.Tree[lambda].Right;
            if (w.Names[symbol].Kind == GenericFunction || Abbreviated(w, symbol)) return lambda;
            InferResult(w, symbol);
            if (!w.Routines[w.Names[symbol].Offset].Owner) return FunctionValue(w, symbol);
            return lambda;
        }
        if (op == Character || op == Literal)
        {
            Id type = 0;
            auto number = Number(w, type);
            Id literal = LiteralSuffix(w, type);
            Id value = Value(w, type, number);
            return literal ? Call(w, literal, 0, value) : value;
        }
        if (Kind(w) == String)
        {
            Id first = w.Position;
            Id element = 0;
            Id size = StringLength(w, &element);
            Id text = Direct(w, StringNode, ArrayOf(w, element, size), first, w.Position);
            Id pointer = PointerTo(w, element);
            Id literal = LiteralSuffix(w, pointer);
            if (!literal) return text;
            w.Tree[text].Next = Value(w, ULong, size - 1);
            return Call(w, literal, 0, text);
        }
        if (Eat(w, "true")) return Value(w, Boolean, 1);
        if (Eat(w, "false")) return Value(w, Boolean, 0);
        if (Eat(w, "nullptr")) return Value(w, PointerTo(w, VoidType), 0);
        if (Eat(w, "this") && w.Self) return Receiver(w, 0);
        if (op == Qualify && (Is(w, w.Position + 1, "new") ||
            Is(w, w.Position + 1, "delete") || Is(w, w.Position + 1, "operator"))) ++w.Position;
        if (Eat(w, "new")) return Allocate(w, op == Qualify);
        if (Eat(w, "operator"))
        {
            Id name = OperatorName(w);
            Id symbol = Find(w, 1, name);
            Need(w, '(');
            return Call(w, symbol, 0, Arguments(w, ')'));
        }
        if (Eat(w, "delete"))
        {
            bool array = Take(w, '[');
            if (array) Need(w, ']');
            Id pointer = Unary(w);
            Id type = Decay(w, w.Tree[pointer].TypeId);
            if (w.Shapes[type].Kind != PointerType) return Fail(w, "delete requires a pointer");
            Id origin = w.File;
            Id object = w.Shapes[type].Base;
            Complete(w, object);
            const auto& pointee = w.Shapes[object];
            Id action = array ? 2103 : 2101;
            Id symbol = op == Qualify || pointee.Kind != RecordType ? 0 :
                Find(w, pointee.Scope, OperatorBase + action);
            if (!symbol) symbol = AllocationOperator(w, action);
            if (symbol && !CheckAccess(w, symbol)) return 0;
            if (object == VoidType || !pointee.Size ||
                (pointee.Kind == RecordType && !pointee.Generic && w.Names[pointee.Declaration].ModuleId == origin &&
                 pointee.DefinitionToken > w.Position))
                return Fail(w, "delete requires a complete object type");
            bool dynamic = !array && VirtualDestructor(w, object);
            Id aligned = dynamic || w.Shapes[object].Align > 16 ? AlignedDelete(w, symbol, pointer) : 0;
            Id target = aligned && !dynamic ? aligned : Select(w, symbol, pointer);
            w.File = origin;
            Id node = Make(w, DeallocationNode, VoidType, pointer, target);
            w.Tree[node].Third = array;
            w.Tree[node].Slot = aligned;
            return node;
        }
        if (Eat(w, "__builtin_is_constant_evaluated"))
        {
            Need(w, '(');
            Need(w, ')');
            return Value(w, Boolean, 0);
        }
        if (Eat(w, "__builtin_launder"))
        {
            Need(w, '(');
            Id pointer = Expression(w, 1);
            Need(w, ')');
            return pointer;
        }
        if (Eat(w, "__builtin_addressof"))
        {
            Need(w, '(');
            Id value = Expression(w, 1);
            Need(w, ')');
            return AddressOf(w, value);
        }
        if (Eat(w, "__builtin_bit_cast"))
        {
            Need(w, '(');
            Id type = TypeName(w);
            Need(w, ',');
            Id value = Expression(w, 1);
            Need(w, ')');
            if (!type || w.Shapes[type].Size != w.Shapes[w.Tree[value].TypeId].Size
                || w.Shapes[type].Size > 8) return Fail(w, "incompatible bit_cast");
            return Make(w, BitCastNode, type, value);
        }
        if (Kind(w) == '^') return Value(w, ReflectionInfo, ConstAtom(w));
        Id target = TargetQuery(w);
        if (target != 0xffffffffu) return Value(w, Int, target);
        Id order = AtomicOrder(w);
        if (order < 6) return Value(w, Int, order);
        Id builtin = Builtin(w);
        if (builtin)
        {
            Need(w, '(');
            return Intrinsic(w, builtin, Arguments(w, ')'));
        }
        if (Eat(w, "__builtin_coro_noop"))
        {
            Need(w, '(');
            Need(w, ')');
            return Make(w, NoopNode, PointerTo(w, VoidType));
        }
        if (Eat(w, "__builtin_coro_promise"))
        {
            Need(w, '(');
            Id address = Expression(w, 1);
            Need(w, ',');
            Word alignment = ConstExpr(w, 2);
            Need(w, ',');
            bool from = ConstExpr(w, 2) != 0;
            Need(w, ')');
            if (!alignment || alignment > 65536 || (alignment & (alignment - 1)))
                return Fail(w, "invalid promise alignment");
            Id offset = Align(16, static_cast<Id>(alignment));
            Id raw = Convert(w, ULong, address);
            Id translated = Binary(w, from ? '-' : '+', raw, Value(w, ULong, offset));
            return Convert(w, PointerTo(w, VoidType), translated);
        }
        if (At(w, "__builtin_coro_resume") || At(w, "__builtin_coro_done")
            || At(w, "__builtin_coro_destroy"))
        {
            Id action = At(w, "__builtin_coro_resume") ? ResumeNode :
                At(w, "__builtin_coro_done") ? DoneNode : DeleteFrameNode;
            ++w.Position;
            Need(w, '(');
            Id frame = Expression(w, 1);
            Need(w, ')');
            return Make(w, action, action == DoneNode ? Boolean : VoidType, frame);
        }
        if (At(w, "__builtin_memchr") || At(w, "__builtin_memcmp"))
        {
            bool compare = At(w, "__builtin_memcmp");
            ++w.Position;
            Need(w, '(');
            Id input = Expression(w, 2);
            Need(w, ',');
            Id other = Expression(w, 2);
            Need(w, ',');
            Id count = Expression(w, 2);
            Need(w, ')');
            Id a = Decay(w, w.Tree[input].TypeId);
            Id b = Underlying(w, Decay(w, w.Tree[other].TypeId));
            Id size = Underlying(w, Decay(w, w.Tree[count].TypeId));
            if ((w.Shapes[a].Kind != PointerType && a != NullPointer) ||
                (compare && w.Shapes[b].Kind != PointerType && b != NullPointer))
                return Fail(w, "byte search requires a pointer input");
            if ((!compare && (b < Boolean || b > ULong)) || size < Boolean || size > ULong)
                return Fail(w, "byte search requires an integer byte and count");
            Id type = compare ? Int : PointerTo(w, VoidType);
            Id operation = Make(w, compare ? CompareBytesNode : FindByteNode, type, input, other);
            w.Tree[operation].Third = count;
            return operation;
        }
        if (At(w, "__builtin_memcpy") || At(w, "__builtin_memset") || At(w, "__builtin_memmove"))
        {
            Id action = At(w, "__builtin_memcpy") ? CopyNode :
                At(w, "__builtin_memmove") ? MoveBytesNode : FillNode;
            ++w.Position;
            Need(w, '(');
            Id dst = Expression(w, 1);
            Need(w, ',');
            Id src = Expression(w, 1);
            Need(w, ',');
            Id bytes = Expression(w, 1);
            Need(w, ')');
            Id operation = Make(w, action, PointerTo(w, VoidType), dst, src);
            w.Tree[operation].Third = bytes;
            return operation;
        }
        if (Eat(w, "__builtin_frame_address"))
        {
            Need(w, '(');
            if (ConstExpr(w, 2)) return Fail(w, "only the current frame is accessible");
            Need(w, ')');
            return Make(w, FrameNode, PointerTo(w, VoidType));
        }
        if (Eat(w, "__luna_rdpkru"))
        {
            Need(w, '(');
            Need(w, ')');
            return Make(w, ReadPkruNode, UInt);
        }
        if (At(w, "__luna_wrpkru") || At(w, "__luna_cpuid_eax") || At(w, "__luna_cpuid_ebx")
            || At(w, "__luna_cpuid_ecx") || At(w, "__luna_xgetbv"))
        {
            Id op = At(w, "__luna_wrpkru") ? WritePkruNode : At(w, "__luna_xgetbv") ? XgetbvNode :
                At(w, "__luna_cpuid_ebx") ? CpuIdEbxNode : At(w, "__luna_cpuid_ecx") ? CpuIdEcxNode : CpuIdEaxNode;
            ++w.Position;
            Need(w, '(');
            Id value = Expression(w, 2);
            Need(w, ')');
            return Make(w, op, op == WritePkruNode ? VoidType : op == XgetbvNode ? ULong : UInt, value);
        }
        if (Eat(w, "__builtin_ia32_rdtsc"))
        {
            Need(w, '(');
            Need(w, ')');
            return Make(w, ClockNode, ULong);
        }
        if (Eat(w, "__builtin_ia32_pause") || Eat(w, "__luna_pause"))
        {
            Need(w, '(');
            Need(w, ')');
            return Make(w, PauseNode, VoidType);
        }
        if (Eat(w, "__luna_load_gs64"))
        {
            Need(w, '(');
            Id offset = Expression(w, 2);
            Need(w, ')');
            return Make(w, LoadGsNode, ULong, offset);
        }
        if (Eat(w, "__luna_call"))
        {
            Need(w, '(');
            Id args = Arguments(w, ')');
            Id count = 0;
            for (Id i = args; i; i = w.Tree[i].Next) ++count;
            if (!count || count > 7) return Fail(w, "luna_call expects a target and up to six arguments");
            return Make(w, HostCallNode, Long, args);
        }
        if (At(w, "__builtin_trap") || At(w, "__builtin_unreachable") || At(w, "__builtin_debugtrap"))
        {
            bool breakpoint = At(w, "__builtin_debugtrap");
            ++w.Position;
            Need(w, '(');
            Need(w, ')');
            return Make(w, TrapNode, VoidType, breakpoint ? 1 : 0);
        }
        if (At(w, "noexcept")) return Value(w, Boolean, ConstAtom(w));
        if (At(w, "__builtin_offsetof")) return Value(w, ULong, ConstAtom(w));
        if (At(w, "sizeof") && w.Stream[w.Position + 1].Kind == Dots)
            return Value(w, ULong, PackSize(w));
        if (At(w, "sizeof") || At(w, "alignof"))
        {
            bool size = At(w, "sizeof");
            ++w.Position;
            bool parens = Take(w, '(');
            Id type = 0;
            Id start = w.Position;
            if (parens) type = TypeName(w);
            if (type && (Kind(w) == '{' || Kind(w) == '('))
            {
                type = 0;
                w.Position = start;
            }
            if (type && Kind(w) == '[') type = Dimensions(w, type);
            if (!type)
            {
                Id expr = parens ? Expression(w, 1) : Unary(w);
                if (w.Tree[expr].Op == FunctionNode && !(w.Tree[expr].Flags & ExplicitAddress))
                    return Fail(w, "size of a function");
                type = w.Tree[expr].TypeId;
            }
            if (parens) Need(w, ')');
            return Value(w, ULong, TypeExtent(w, type, size));
        }
        if (Eat(w, "dynamic_cast")) return DynamicCast(w);
        if (Eat(w, "static_cast") || Eat(w, "reinterpret_cast") || Eat(w, "const_cast"))
        {
            Need(w, '<');
            bool changeCv = Is(w, w.Position - 2, "const_cast");
            Id objectCv = 0;
            Id pointedCv = 0;
            Id type = TypeName(w, false, &objectCv, &pointedCv);
            if (!type) return Fail(w, "missing cast type");
            if (pointedCv && w.Shapes[type].Kind == PointerType)
                type = PointerTo(w, WithQualifiers(w, w.Shapes[type].Base, pointedCv));
            if (CallbackDeclarator(w))
            {
                Id name = 0;
                type = Callback(w, type, name);
                if (name) return Fail(w, "unexpected name in callback cast");
            }
            Need(w, '>');
            Need(w, '(');
            Id value = Expression(w, 1);
            Need(w, ')');
            if (w.Shapes[type].Kind == ReferenceType)
            {
                Id cast = Direct(w, IndirectNode, w.Shapes[type].Base,
                    AdjustPointer(w, AddressOf(w, value), w.Shapes[type].Base));
                if (RValueReference(w, type)) w.Tree[cast].Flags |= Expiring;
                return cast;
            }
            if (w.Shapes[type].Kind == PointerType)
            {
                Id cv = w.Shapes[w.Shapes[type].Base].Cv;
                if (!changeCv && (PointedQualifiers(w, value) & ~cv))
                    return Fail(w, "cast discards pointee qualifiers");
                if (changeCv)
                {
                    Id source = Decay(w, w.Tree[value].TypeId);
                    Id target = type;
                    if (source == NullPointer || w.Shapes[source].Kind != PointerType)
                        return Fail(w, "const_cast requires a pointer");
                    while (w.Shapes[source].Kind == PointerType && w.Shapes[target].Kind == PointerType)
                    {
                        source = w.Shapes[source].Base;
                        target = w.Shapes[target].Base;
                    }
                    if (!SameValueType(w, source, target) || w.Shapes[source].Kind == FunctionType)
                        return Fail(w, "const_cast changes the pointed type");
                    return Make(w, ReinterpretNode, type, value);
                }
            }
            return Convert(w, type, value);
        }
        if (Kind(w) == '(')
        {
            FoldPlan plan{};
            if (ReadFold(w, plan)) return FoldTree(w, plan);
            ++w.Position;
            Id start = w.Position;
            Id type = TypeName(w);
            if (type && Take(w, ')')) return Convert(w, type, Unary(w));
            w.Position = start;
            Id value = Expression(w, 1);
            while (Take(w, ',')) value = Sequence(w, value, Expression(w, 1));
            Need(w, ')');
            return value;
        }
        if (Take(w, '{'))
        {
            Id list = Make(w, ListNode, 0, Arguments(w, '}'));
            w.Tree[list].Flags |= Braced;
            return list;
        }
        if (Eat(w, "decltype"))
        {
            Need(w, '(');
            Id nodes = w.Nodes;
            Id frame = w.Frame;
            Id value = Expression(w, 1);
            Id type = w.Tree[value].TypeId;
            w.Nodes = nodes;
            w.Frame = frame;
            Need(w, ')');
            if (!Take(w, Qualify)) return Construct(w, type);
            Id member = Find(w, w.Shapes[type].Scope, Name(w));
            if (!member) return Fail(w, "missing member of decltype");
            return Variable(w, member);
        }
        Id point = w.Position;
        Id symbol = Splice(w) ? SpliceName(w) : Qualified(w);
        if (MetaFunction(w, symbol) && (Kind(w) == '(' || Kind(w) == '<'))
        {
            Id type = 0;
            Word value = MetaCall(w, symbol, &type);
            return Value(w, type, value);
        }
        if (!symbol)
        {
            Id type = BaseType(w);
            if (type) return Construct(w, type);
            // Enumerators introduced by using enum do not import the
            // namespace of the argument. Search associated scopes on calls.
            if (Kind(w) == Identifier && w.Stream[w.Position + 1].Kind == '(')
            {
                Id name = Name(w);
                ++w.Position;
                Id args = Arguments(w, ')');
                for (Id arg = args; arg; arg = w.Tree[arg].Next)
                {
                    Id associated = Plain(w, w.Tree[arg].TypeId);
                    while (w.Shapes[associated].Kind == PointerType)
                        associated = w.Shapes[associated].Base;
                    Id hidden = HiddenFriend(w, associated, name);
                    if (hidden) return Call(w, hidden, 0, args);
                    Id scope = w.Regions[w.Shapes[associated].Scope].Parent;
                    while (scope)
                    {
                        Id function = Find(w, scope, name);
                        Id kind = w.Names[function].Kind;
                        if (kind == Routine || kind == GenericFunction)
                            return Call(w, function, 0, args);
                        if (!w.Regions[scope].Record) break;
                        scope = w.Regions[scope].Parent;
                    }
                }
                w.Position = point;
            }
            return Fail(w, "unresolved expression name");
        }
        symbol = OverloadTemplate(w, symbol);
        if (w.Names[symbol].Kind == GenericFunction && Kind(w) == '<')
            return ExplicitFunction(w, symbol, 0);
        const auto& item = w.Names[symbol];
        if (item.Kind == PackArgument)
        {
            Id position = PackPosition(w, symbol);
            if (!position) return Fail(w, "unexpanded argument pack");
            if (item.Member)
            {
                const auto& instance = w.Instances[item.Member];
                if (!item.TypeId) return Fail(w, "expected a value pack");
                Id type = item.TypeId;
                Word value = ArgumentValue(w, type, instance.Keys[item.Offset + position - 1]);
                return Value(w, type, value);
            }
            return Variable(w, item.Offset + position - 1);
        }
        if (item.Kind == GenericRecord) return Construct(w, 0, symbol);
        if (item.Kind == Alias) return Construct(w, item.TypeId);
        if (item.Kind == Routine || item.Kind == GenericFunction)
        {
            if (item.Kind == Routine && Kind(w) != '(') return FunctionValue(w, symbol);
            if (!Need(w, '(')) return 0;
            Id args = Arguments(w, ')');
            Id call = Call(w, symbol, 0, args);

            return call;
        }
        return Variable(w, symbol);
    }

    auto Increment(Workspace& w, Id value, Id op, bool postfix) noexcept -> Id
    {
        Id type = w.Tree[value].TypeId;
        const auto& shape = w.Shapes[type];
        if (shape.Kind != RecordType)
        {
            if (!Stable(w, value) || (ObjectQualifiers(w, value) & 1) || type == Boolean)
                return Fail(w, "increment or decrement requires a modifiable lvalue");
            if (shape.Kind == PointerType && (shape.Base == VoidType || !w.Shapes[shape.Base].Size))
                return Fail(w, "pointer arithmetic requires a complete object type");
            return Make(w, postfix ? PostfixNode : PrefixNode, type, value, op);
        }
        Id method = Find(w, shape.Scope, OperatorBase + op);
        if (!method) return Fail(w, "missing increment or decrement operator");
        Id address = AddressOf(w, value);
        Id args = postfix ? Value(w, Int, 0) : 0;
        Id selected = Select(w, method, args, true, address);
        if (!selected || !CheckAccess(w, w.Routines[selected].SymbolId)) return 0;
        if (!(w.Routines[selected].Flags & Defaulted)) return Call(w, method, address, args);

        // Save the address once, even for (*next())++. Initialize the old
        // value before invoking the prefix overload on the original object.
        Id pointer = PointerTo(w, type);
        Id saved = SavedObject(w, pointer);
        Id save = Binary(w, '=', Variable(w, saved), address);
        Id source = Make(w, SequenceNode, pointer, save, Variable(w, saved));
        Id update = Call(w, method, Variable(w, saved), 0);
        Id result = Make(w, TemporaryNode, type, Dereference(w, source), update);
        w.Tree[result].Slot = FrameSpace(w, type);
        return result;
    }

    auto Suffix(Workspace& w, Id base) noexcept -> Id
    {
        while (!w.Status)
        {
            Id op = Kind(w);
            if (Take(w, '('))
            {
                Id type = w.Tree[base].TypeId;
                Complete(w, type);
                Id fn = Find(w, w.Shapes[type].Scope, OperatorBase + '(');
                Id args = Arguments(w, ')');
                if (w.Tree[base].Op == BoundMethodNode)
                    base = Call(w, 0, w.Tree[base].Left, args, w.Tree[base].Right);
                else if (w.Shapes[type].Kind == FunctionType) base = Call(w, 0, 0, args, base);
                else base = Call(w, fn, AddressOf(w, base), args);
            }
            else if (Take(w, '['))
            {
                Id type = w.Tree[base].TypeId;
                if (w.Shapes[type].Kind == RecordType)
                {
                    Complete(w, type);
                    Id fn = Find(w, w.Shapes[type].Scope, OperatorBase + '[');
                    Id indices = Arguments(w, ']');
                    base = Call(w, fn, AddressOf(w, base), indices);
                }
                else
                {
                    Id index = Expression(w, 1);
                    Need(w, ']');
                    base = Dereference(w, Binary(w, '+', base, index));
                }
            }
            else if (Take(w, '.') || Take(w, Arrow))
            {
                Id pointer = op == Arrow ? base : AddressOf(w, base);
                for (Id depth = 0; op == Arrow &&
                    w.Shapes[w.Tree[pointer].TypeId].Kind == RecordType; ++depth)
                {
                    if (depth >= 32) return Fail(w, "recursive operator arrow");
                    Id scope = w.Shapes[w.Tree[pointer].TypeId].Scope;
                    Id method = Find(w, scope, OperatorBase + Arrow);
                    if (!method) return Fail(w, "missing arrow operator");
                    pointer = Call(w, method, AddressOf(w, pointer), 0);
                }
                Id type = w.Shapes[Decay(w, w.Tree[pointer].TypeId)].Base;
                if (Take(w, '*'))
                {
                    Id offset = Unary(w);
                    const auto& member = w.Shapes[w.Tree[offset].TypeId];
                    if (member.Kind != MemberPointerType || BasePosition(w, type, member.Enclosing) == 0xffffffffu)
                        return Fail(w, "expected a related member pointer");
                    Id receiver = AdjustPointer(w, pointer, member.Enclosing);
                    if (w.Shapes[member.Base].Kind == FunctionType)
                    {
                        if ((PointedQualifiers(w, pointer) & 1) && !(w.Shapes[member.Base].Flags & ReadOnly))
                            return Fail(w, "non-const method requires a mutable object");
                        Id address = Make(w, ReinterpretNode, member.Base, offset);
                        base = Make(w, BoundMethodNode, member.Base, receiver, address);
                        continue;
                    }
                    Id address = Convert(w, ULong, receiver);
                    Id delta = Binary(w, '-', Convert(w, ULong, offset), Value(w, ULong, 1));
                    base = Dereference(w, Convert(w, PointerTo(w, member.Base), Binary(w, '+', address, delta)));
                    continue;
                }
                if (Take(w, '~'))
                {
                    Id target = TypeName(w);
                    if (target != type) return Fail(w, "invalid destructor type");
                    Need(w, '(');
                    Need(w, ')');
                    base = Make(w, DestroyNode, VoidType, pointer, target);
                    continue;
                }
                Eat(w, "template");
                Id point = w.Position;
                Complete(w, type);
                while (Kind(w) == Identifier && w.Stream[w.Position + 1].Kind == Qualify)
                {
                    Id target = Lookup(w, w.ScopeId, Name(w));
                    if (w.Names[target].Kind != Alias) return Fail(w, "expected a base class name");
                    Id baseType = w.Names[target].TypeId;
                    if (!CheckBasePath(w, type, baseType)) return 0;
                    pointer = AdjustPointer(w, pointer, baseType);
                    type = baseType;
                    Need(w, Qualify);
                }
                Id symbol = Splice(w) ? SpliceName(w, type) :
                    Find(w, w.Shapes[type].Scope, Eat(w, "operator") ? OperatorName(w) : Name(w));
                Id name = w.Names[symbol].Name;
                symbol = OverloadTemplate(w, symbol);
                if (w.Names[symbol].Kind == GenericFunction && Kind(w) == '<')
                {
                    base = ExplicitFunction(w, symbol, pointer);
                    continue;
                }
                symbol = ObjectMethod(w, type, symbol);
                if (!CheckAccess(w, symbol)) return 0;
                const auto& member = w.Names[symbol];
                if (!symbol)
                {
                    w.Position = point;
                    return Fail(w, "unknown member");
                }
                if (member.Kind == Routine || member.Kind == GenericFunction)
                {
                    Need(w, '(');
                    Id args = Arguments(w, ')');
                    base = Call(w, symbol, pointer, args);

                }
                else if (member.Kind == Field)
                {
                    Id owner = w.Regions[member.Scope].Record;
                    if (owner && type != owner && !CheckBasePath(w, type, owner)) return 0;
                    base = Direct(w, MemberNode, member.TypeId, AdjustPointer(w, pointer, owner), symbol);
                }
                else base = Variable(w, symbol);
            }
            else if (Take(w, PlusPlus) || Take(w, MinusMinus))
            {
                base = Increment(w, base, op, true);
            }
            else break;
        }
        return base;
    }

    auto Unary(Workspace& w) noexcept -> Id
    {
        Id op = Kind(w);
        if (Eat(w, "co_await")) return Await(w, Unary(w));
        if (Take(w, '&'))
        {
            if (Kind(w) == Identifier && w.Stream[w.Position + 1].Kind == Qualify)
            {
                Id start = w.Position;
                Id symbol = Qualified(w);
                const auto& field = w.Names[symbol];
                if (field.Kind == Routine && w.Routines[field.Offset].Owner)
                    return FunctionValue(w, symbol, true);
                if (field.Kind == Field)
                {
                    if (field.BitWidth) return Fail(w, "cannot take the address of a bit-field");
                    Id owner = w.Regions[field.Scope].Record;
                    return Value(w, MemberPointerTo(w, owner, field.TypeId), field.Offset + 1);
                }
                w.Position = start;
            }
            return AddressOf(w, Unary(w));
        }
        if (Take(w, '*'))
        {
            Id value = Unary(w);
            const auto& type = w.Shapes[w.Tree[value].TypeId];
            if (type.Kind == RecordType)
            {
                Id method = Find(w, type.Scope, OperatorBase + '*');
                if (method) return Call(w, method, AddressOf(w, value), 0);
            }
            return Dereference(w, value);
        }
        if (Take(w, PlusPlus) || Take(w, MinusMinus))
        {
            Id value = Unary(w);
            return Increment(w, value, op, false);
        }
        if (Take(w, '!') || Take(w, '~') || Take(w, '-') || Take(w, '+'))
        {
            Id value = Unary(w);
            Id type = Common(w, w.Tree[value].TypeId, Int);
            if (op == '+') return Convert(w, type, value);
            if (op == '!') return Make(w, NotNode, Boolean, Truth(w, value));
            return Make(w, op == '-' ? NegateNode : InvertNode, type, value);
        }
        return Suffix(w, Primary(w));
    }

    auto Expression(Workspace& w, Id minimum) noexcept -> Id
    {
        if (++w.Recursion > 256) return Limit(w, "expression nesting too deep");
        Id left = Unary(w);
        while (!w.Status)
        {
            Id op = Kind(w);
            Id level = Precedence(op);
            if (level < minimum) break;
            ++w.Position;
            if (op == '?')
            {
                Id yes = Expression(w, 1);
                Need(w, ':');
                Id no = Expression(w, 1);
                Id a = w.Tree[yes].TypeId;
                Id b = w.Tree[no].TypeId;
                Id type = a == b ? a : Common(w, a, b);
                // A pointer and a view with a converting constructor must
                // yield a view. Copying the raw pointer as a record also
                // reads the unrelated word following the string literal.
                if (a != b && (w.Shapes[a].Kind == RecordType || w.Shapes[b].Kind == RecordType))
                {
                    bool toA = w.Shapes[a].Kind == RecordType &&
                        Constructible(w, a, &b, 1, false, false, false);
                    bool toB = w.Shapes[b].Kind == RecordType &&
                        Constructible(w, b, &a, 1, false, false, false);
                    if (toA && toB) return Fail(w, "ambiguous conversion in conditional expression");
                    if (toA || toB)
                    {
                        type = toA ? a : b;
                        Id arm = Make(w, ListNode, type, toA ? no : yes);
                        w.Tree[arm].Slot = FrameSpace(w, type);
                        if (toA) no = arm;
                        else yes = arm;
                    }
                }
                // A branch materializes only its selected operand. Convert
                // to the common floating representation before the paths
                // merge, while each operand still has its original type.
                if (a != b && Floating(type))
                {
                    yes = Convert(w, type, yes);
                    no = Convert(w, type, no);
                }
                left = Make(w, '?', type, Truth(w, left), yes);
                w.Tree[left].Third = no;
                if (a == b && (w.Tree[yes].Flags & w.Tree[no].Flags & LValue))
                    w.Tree[left].Flags |= LValue;
            }
            else
            {
                Id right = Expression(w, level == 1 ? 1 : level + 1);
                if (op == Both || op == Either)
                {
                    left = Truth(w, left);
                    right = Truth(w, right);
                }
                left = Combine(w, op, left, right);
            }
        }
        --w.Recursion;
        return left;
    }
}
