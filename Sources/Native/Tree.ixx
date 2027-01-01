/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Templates;

export namespace luna::native
{
    auto FrameSpace(Workspace& w, Id type, Id alignment = 0) noexcept -> Id
    {
        Complete(w, type);
        const auto& t = w.Shapes[type];
        if (alignment < t.Align) alignment = t.Align;
        if (!t.Size || alignment > 65536) return Fail(w, "invalid automatic object layout");
        if (t.Size + alignment > 4 * 1024 * 1024 - w.Frame) return Limit(w, "automatic storage exhausted");
        if (alignment > 16)
        {
            // RBP is only 16-byte aligned. Reserve enough room to round
            // the actual address down, keeping all neighboring slots clear.
            Id offset = w.Frame + t.Size;
            w.Frame = offset + alignment - 1;
            Id bits = 0;
            while (alignment > 1)
            {
                ++bits;
                alignment >>= 1;
            }
            return offset | (bits << 24);
        }
        w.Frame = Align(w.Frame + t.Size, alignment);
        return w.Frame;
    }

    auto Make(Workspace& w, Id op, Id type, Id left = 0, Id right = 0) noexcept -> Id
    {
        if (w.Nodes + 1 >= NodeLimit) return Limit(w, "expression storage exhausted");
        Id id = ++w.Nodes;
        auto& node = w.Tree[id];
        node.Op = op;
        node.TypeId = Plain(w, type);
        node.Left = left;
        node.Right = right;
        node.Third = 0;
        node.Slot = 0;
        node.Next = 0;
        node.Flags = w.Shapes[type].Kind == ReferenceType ? LValue : 0;
        if (op == CallNode && RValueReference(w, type)) node.Flags |= Expiring;
        node.Value = 0;
        return id;
    }

    auto Direct(Workspace& w, Id op, Id type, Id left, Id right = 0) noexcept -> Id
    {
        Id node = Make(w, op, type, left, right);
        w.Tree[node].Flags |= LValue;
        return node;
    }

    auto ConstantNumber(Workspace& w, Id node, Word& value) noexcept -> bool
    {
        const auto& item = w.Tree[node];
        if (item.Op == VariableNode && (w.Names[item.Left].Flags & Immediate) &&
            w.Names[item.Left].Kind == Local && item.TypeId <= Double)
        {
            value = w.Names[item.Left].Value;
            return true;
        }
        if (item.Op == ImmediateNode)
        {
            value = item.Value;
            return true;
        }
        if (item.Op != NegateNode && item.Op != InvertNode && item.Op != ConvertNode) return false;
        if (!ConstantNumber(w, item.Left, value)) return false;
        Id type = item.TypeId;
        if (item.Op == ConvertNode)
            value = ConstantCast(w, value, w.Tree[item.Left].TypeId, type);
        else if (item.Op == NegateNode && Floating(type))
            value ^= 1ull << (type == Float ? 31 : 63);
        else value = Truncate(w, item.Op == NegateNode ? 0 - value : ~value, type);
        return true;
    }

    auto Value(Workspace& w, Id type, Word value) noexcept -> Id
    {
        if (w.Shapes[type].Kind == PointerType && StaticTarget(w, value))
            return Make(w, StaticObjectNode, type, StaticTarget(w, value));
        Id id = Make(w, ImmediateNode, type);
        w.Tree[id].Value = Truncate(w, value, type);
        return id;
    }

    // Count every subobject, including inaccessible paths. A conversion to
    // a base must select exactly one subobject through public inheritance.
    auto CheckBasePath(Workspace& w, Id actual, Id expected) noexcept -> bool
    {
        actual = Unqualified(w, actual);
        expected = Unqualified(w, expected);
        if (actual == expected) return true;
        Id matches = 0;
        Id offset = PublicBasePosition(w, actual, expected, true, matches, true);
        if (matches > 1) return Fail(w, "ambiguous base class subobject");
        if (offset == 0xffffffffu) return Fail(w, "base class is inaccessible in this context");
        return true;
    }

    // Preserve null pointers during both upcasts and CRTP downcasts.
    // The offset is relative to the subobject owning the selected member.
    auto AdjustPointer(Workspace& w, Id pointer, Id owner) noexcept -> Id
    {
        Id source = w.Shapes[w.Tree[pointer].TypeId].Base;
        if (!source || !owner || source == owner) return pointer;
        Id result = PointerTo(w, owner);
        auto path = LocateBase(w, source, owner);
        Id delta = path.Offset;
        if (path.Shared)
        {
            Id link = SharedSlot(w, path.Root, path.Shared);
            if (!link || path.Matches != 1) return Fail(w, "ambiguous virtual base adjustment");
            Id node = Make(w, AdjustNode, result, pointer, delta - w.Names[link].Offset);
            w.Tree[node].Value = link;
            return node;
        }
        if (!path.Matches)
        {
            auto back = LocateBase(w, owner, source);
            if (back.Shared) return Fail(w, "invalid downcast through a virtual base");
            delta = back.Matches ? 0u - back.Offset : 0;
        }
        if (!delta) return Make(w, ReinterpretNode, result, pointer);
        return Make(w, AdjustNode, result, pointer, delta);
    }

    auto Receiver(Workspace& w, Id owner) noexcept -> Id
    {
        if (!w.Self) return Fail(w, "missing implicit object");
        Id pointer = w.Names[w.Self].TypeId;
        Id value = Direct(w, VariableNode, pointer, w.Self);
        Id type = w.Shapes[pointer].Base;
        while (type != owner && w.Shapes[type].Enclosing)
        {
            Id parent = w.Shapes[type].Enclosing;
            pointer = w.Names[parent].TypeId;
            value = Direct(w, MemberNode, pointer, value, parent);
            type = w.Shapes[pointer].Base;
        }
        return AdjustPointer(w, value, owner);
    }

    auto Variable(Workspace& w, Id symbol) noexcept -> Id
    {
        const auto& item = w.Names[symbol];
        if (item.Kind == Constant)
        {
            const auto& shape = w.Shapes[item.TypeId];
            if (shape.Kind == MemberPointerType && w.Shapes[shape.Base].Kind == FunctionType && item.Value)
            {
                if (item.Value > w.Functions || w.Routines[item.Value].Owner != shape.Enclosing)
                    return Fail(w, "invalid constant member function pointer");
                return Make(w, FunctionNode, item.TypeId, static_cast<Id>(item.Value));
            }
            if (shape.Kind == RecordType && w.Regions[shape.Scope].ClosureScope)
            {
                Id node = Make(w, ListNode, item.TypeId, 0);
                w.Tree[node].Slot = FrameSpace(w, item.TypeId);
                w.Tree[node].Right = Find(w, shape.Scope, OperatorBase + '(');
                return node;
            }
            if (shape.Kind == PointerType && shape.Base == ReflectionInfo && item.Value && !StaticTarget(w, item.Value))
            {
                if (item.Value > w.Symbols || w.Names[item.Value].TypeId != ReflectionInfo)
                    return Fail(w, "invalid reflection constant pointer");
                Id target = Direct(w, VariableNode, ReflectionInfo, static_cast<Id>(item.Value));
                return Make(w, AddressNode, item.TypeId, target);
            }
            if (shape.Kind == PointerType && PointerObject(w, item.Value))
            {
                Id id = PointerObject(w, item.Value);
                if (!ConstantLifetime(w, id)) return 0;
                Id object = Direct(w, VariableNode, w.Names[id].TypeId, id);
                Id address = Make(w, AddressNode, item.TypeId, object);
                Id index = PointerIndex(item.Value);
                if (!index) return address;
                Id offset = Make(w, '+', item.TypeId, address, Value(w, ULong, index));
                w.Tree[offset].Third = item.TypeId;
                return offset;
            }
            Id value = Value(w, item.TypeId, item.Value);
            // Preserve the identity of a named constant when & is applied.
            if (w.Tree[value].Op == ImmediateNode && item.Init) w.Tree[value].Slot = symbol;
            return value;
        }
        if (item.Kind == Local)
        {
            for (Id scope = w.ScopeId; scope && scope != item.Scope; scope = w.Regions[scope].Parent)
                if (w.Regions[scope].ClosureScope)
                    return Fail(w, "use of an uncaptured local");
        }
        if (item.Kind == GlobalBinding)
        {
            Id object = item.Member;
            Id type = w.Names[object].TypeId;
            Id storage = Direct(w, VariableNode, type, object);
            Id pointer = Make(w, AddressNode, PointerTo(w, type), storage);
            return Direct(w, MemberNode, item.TypeId, pointer, symbol);
        }
        if (item.Kind == Global || item.Kind == Local)
            return Direct(w, VariableNode, item.TypeId, symbol);
        if (item.Kind == Field && w.Self)
        {
            auto base = Receiver(w, w.Regions[item.Scope].Record);
            return Direct(w, MemberNode, item.TypeId, base, symbol);
        }
        return Fail(w, "expected an object");
    }

    auto Dereference(Workspace& w, Id pointer) noexcept -> Id
    {
        Id type = Decay(w, w.Tree[pointer].TypeId);
        if (w.Shapes[type].Kind != PointerType) return Fail(w, "expected pointer operand");
        return Direct(w, IndirectNode, w.Shapes[type].Base, pointer);
    }

    constexpr Id ExplicitAddress = 8;

    auto AddressOf(Workspace& w, Id operand) noexcept -> Id
    {
        if (w.Tree[operand].Op == FunctionNode)
        {
            w.Tree[operand].Flags |= ExplicitAddress;
            return operand;
        }
        if (w.Tree[operand].Op == MemberNode && w.Names[w.Tree[operand].Right].BitWidth)
            return Fail(w, "cannot take the address of a bit-field");
        Id type = w.Tree[operand].TypeId;
        Id result = PointerTo(w, type);
        if (w.Tree[operand].Op == ImmediateNode && w.Tree[operand].Slot)
            operand = Direct(w, VariableNode, type, w.Tree[operand].Slot);
        if (w.Tree[operand].Op == IndirectNode) return w.Tree[operand].Left;
        if (!(w.Tree[operand].Flags & LValue) && w.Shapes[type].Kind != RecordType)
        {
            Id temp = Make(w, TemporaryNode, type, operand);
            w.Tree[temp].Slot = FrameSpace(w, type);
            operand = temp;
        }
        return Make(w, AddressNode, result, operand);
    }

    // An alias can carry pointee qualifiers in its type while a spelled
    // parameter carries them on its declarator. Check qualification at
    // overload selection and preserve the caller's pointer slot at binding.
    auto SamePointerBase(Workspace& w, Id a, Id b) noexcept -> bool
    {
        return w.Shapes[a].Kind == PointerType && w.Shapes[b].Kind == PointerType &&
               SameValueType(w, w.Shapes[a].Base, w.Shapes[b].Base);
    }

    auto Convert(Workspace& w, Id type, Id operand) noexcept -> Id
    {
        if (w.Shapes[type].Kind == ReferenceType)
        {
            Id target = w.Shapes[type].Base;
            Id source = w.Tree[operand].TypeId;
            // A converting scalar binding materializes the *target* type.
            // Reinterpreting &int(0) as a const size_t& also reads the
            // next four stack bytes, corrupting caller-owned hash buckets.
            if (!SameValueType(w, source, target) && !SamePointerBase(w, source, target) &&
                w.Shapes[target].Kind != RecordType && w.Shapes[target].Kind != ArrayType && target != VoidType)
            {
                Id temp = Make(w, TemporaryNode, target, operand);
                w.Tree[temp].Slot = FrameSpace(w, target);
                return Make(w, AddressNode, PointerTo(w, target), temp);
            }
            return AdjustPointer(w, AddressOf(w, operand), target);
        }
        if (w.Shapes[type].Kind == PointerType && w.Shapes[w.Tree[operand].TypeId].Kind == PointerType)
            return AdjustPointer(w, operand, w.Shapes[type].Base);
        if (type == w.Tree[operand].TypeId) return operand;
        if (Floating(type) || Floating(w.Tree[operand].TypeId)) return Make(w, ConvertNode, type, operand);
        if (w.Tree[operand].Op == ImmediateNode) return Value(w, type, w.Tree[operand].Value);
        return Make(w, ConvertNode, type, operand);
    }

    auto Binary(Workspace& w, Id op, Id left, Id right) noexcept -> Id
    {
        Id a = Decay(w, w.Tree[left].TypeId);
        Id b = Decay(w, w.Tree[right].TypeId);
        Id level = Precedence(op);
        if (level == 1)
        {
            if (!(w.Tree[left].Flags & LValue)) return Fail(w, "assignment requires a destination");
            return Make(w, op, w.Tree[left].TypeId, left, right);
        }
        if (!ArithmeticOperands(w, level, a, b)) return 0;
        if ((level == 8 || level == 9) && w.Shapes[w.Tree[left].TypeId].Kind == ArrayType &&
            w.Shapes[w.Tree[right].TypeId].Kind == ArrayType)
            return Fail(w, "direct comparison of arrays");
        Id type = Common(w, a, b);
        if (level == 10) type = Common(w, a, Int);
        bool compare = level == 3 || level == 4 || level == 8 || level == 9;
        Id result = compare ? Boolean : type;
        bool pa = w.Shapes[a].Kind == PointerType;
        bool pb = w.Shapes[b].Kind == PointerType;
        if ((op == '+' || op == '-') &&
            ((pa && w.Shapes[b].Kind == RecordType) ||
             (pb && w.Shapes[a].Kind == RecordType)))
            return Fail(w, "pointer offset must be integral");
        if (op == '-' && pa && pb) result = Long;
        if (!Floating(type) && !pa && !pb && w.Tree[left].Op == ImmediateNode && w.Tree[right].Op == ImmediateNode)
        {
            Word x = Truncate(w, w.Tree[left].Value, type);
            Word y = Truncate(w, w.Tree[right].Value, type);
            if (!((op == '/' || op == '%') && !y))
                return Value(w, result, Fold(w, op, x, y, IsSigned(w, type)));
        }
        Id node = Make(w, op, result, left, right);
        w.Tree[node].Third = type;
        return node;
    }

    auto AppendNode(Workspace& w, Id& first, Id& last, Id node) noexcept -> void
    {
        if (last) w.Tree[last].Next = node;
        else first = node;
        last = node;
    }

    auto DerivedFrom(Workspace& w, Id type, Id parent) noexcept -> bool
    {
        return BasePosition(w, type, parent) != 0xffffffffu;
    }

    auto DisplayName(Workspace& w, Id name) noexcept -> void
    {
        if (name && name < TokenLimit && w.Stream[name].Kind == Identifier)
        {
            const auto& token = w.Stream[name];
            Print(w, w.Source + token.Begin, token.Length);
        }
        else if (name == OperatorBase + '{') Say(w, "constructor");
        else if (name == OperatorBase + '=') Say(w, "operator=");
        else Decimal(w, name);
    }

    auto DisplayType(Workspace& w, Id type) noexcept -> void
    {
        const auto& shape = w.Shapes[type];
        if (shape.Kind == ArrayType || shape.Kind == ReferenceType || shape.Kind == PointerType)
        {
            DisplayType(w, shape.Base);
            Say(w, shape.Kind == ArrayType ? "[]" : shape.Kind == ReferenceType ? "&" : "*");
            return;
        }
        if (shape.Declaration) DisplayName(w, w.Names[shape.Declaration].Name);
        Say(w, "#");
        Decimal(w, type);
    }

    auto Select(Workspace& w, Id symbol, Id args, bool required = true, Id receiver = 0) noexcept -> Id
    {
        const auto& decl = w.Names[symbol];
        Id best = 0;
        Id score = 0xffffffffu;
        bool ambiguous = false;
        Id arity = 0;
        for (Id value = args; value; value = w.Tree[value].Next) ++arity;
        for (Id id = symbol; id; id = w.Names[id].Next)
        {
            const auto& item = w.Names[id];
            if (item.Scope != decl.Scope || item.Name != decl.Name || item.Kind != Routine
                || (id != symbol && !Visible(w, id))) continue;
            const auto& fn = w.Routines[item.Offset];
            if ((fn.Flags & Deleted) && !fn.DeleteToken) continue;
            if ((fn.Count < arity && !(fn.Flags & Variadic)) ||
                (arity < fn.Count && !w.Arguments[fn.First + arity].Init)) continue;
            Id rank = fn.Origin ? 1 : 0;
            if (arity > fn.Count) rank += 1024;
            if (receiver && fn.Owner && !(fn.Flags & Static))
            {
                Id object = w.Shapes[Decay(w, w.Tree[receiver].TypeId)].Base;
                const auto& pointer = w.Tree[receiver];
                bool stable = pointer.Op != AddressNode || Stable(w, pointer.Left);
                if (stable && (fn.Flags & RValueMethod)) continue;
                if (!stable && (fn.Flags & LValueMethod))
                {
                    if (!(fn.Flags & ReadOnly)) continue;
                    ++rank;
                }
                if ((w.Shapes[object].Cv | PointedQualifiers(w, receiver)) & 1)
                {
                    if (!(fn.Flags & ReadOnly)) continue;
                }
                else if (fn.Flags & ReadOnly) rank += 2;
            }
            Id value = args;
            Id i = 0;
            for (; i < fn.Count; ++i)
            {
                const auto& parameter = w.Arguments[fn.First + i];
                if (!value)
                {
                    if (!parameter.Init) break;
                    continue;
                }
                Id a = Unqualified(w, Decay(w, parameter.TypeId));
                Id b = Unqualified(w, Decay(w, w.Tree[value].TypeId));
                if (SamePointerBase(w, a, b)) b = a;
                if (a == b && w.Shapes[parameter.TypeId].Kind == ReferenceType)
                {
                    bool moving = RValueReference(w, parameter.TypeId);
                    if (moving && Stable(w, value)) break;
                    Id cv = ObjectQualifiers(w, value);
                    if (cv & ~parameter.ObjectCv) break;
                    if (parameter.ObjectCv != cv) rank += 2;
                    if (!moving && !Stable(w, value))
                    {
                        if (!(parameter.ObjectCv & 1)) break;
                        ++rank;
                    }
                }
                if (a == b && w.Shapes[a].Kind == PointerType)
                {
                    Id cv = PointedQualifiers(w, value);
                    Id expected = parameter.PointedCv | w.Shapes[w.Shapes[a].Base].Cv;
                    Id plain = Plain(w, parameter.TypeId);
                    if (w.Shapes[plain].Kind == ArrayType) expected |= parameter.ObjectCv | w.Shapes[plain].Cv;
                    if (cv & ~expected) break;
                    if (expected != cv)
                    {
                        if (w.Shapes[parameter.TypeId].Kind == ReferenceType && !(parameter.ObjectCv & 1) &&
                            !RValueReference(w, parameter.TypeId)) break;
                        rank += 2;
                    }
                }
                if (a != b)
                {
                    if (w.Shapes[a].Kind == RecordType)
                    {
                        if ((b || w.Tree[value].Op != ListNode) && !DerivedFrom(w, b, a) &&
                            w.Shapes[b].Conversion != a)
                        {
                            Id arg = w.Tree[value].TypeId;
                            bool nested = !(fn.Flags & Constructor) || fn.Owner != a;
                            if (!Constructible(w, a, &arg, 1, false, false, nested, true)) break;
                            rank += 8;
                        }
                    }
                    else if (w.Shapes[b].Kind == RecordType && !w.Shapes[b].Conversion) break;
                    if (w.Shapes[a].Kind == PointerType && w.Shapes[b].Kind == PointerType)
                    {
                        Id target = Unqualified(w, w.Shapes[a].Base);
                        Id source = Unqualified(w, w.Shapes[b].Base);
                        bool null = source == VoidType && w.Tree[value].Op == ImmediateNode && !w.Tree[value].Value;
                        if (!null)
                        {
                            Id expected = parameter.PointedCv | w.Shapes[w.Shapes[a].Base].Cv;
                            Id cv = PointedQualifiers(w, value);
                            if (cv & ~expected) break;
                            if (target != VoidType && !(w.Shapes[target].Kind == RecordType &&
                                w.Shapes[source].Kind == RecordType && DerivedFrom(w, source, target))) break;
                            // Prefer a base pointer to void*, then prefer a
                            // conversion that adds no pointee qualifiers.
                            if (target == VoidType) rank += 2;
                            if (cv != expected) ++rank;
                        }
                    }
                    // A literal length must never bind the iterator-pair
                    // overload of span. Only an integral null pointer
                    // constant can cross this boundary implicitly.
                    if (w.Shapes[a].Kind == PointerType && w.Shapes[b].Kind != PointerType &&
                        w.Shapes[b].Kind != FunctionType && w.Shapes[b].Conversion != a)
                    {
                        if (w.Tree[value].Op != ImmediateNode || w.Tree[value].Value ||
                            Floating(b) || b == Boolean) break;
                        rank += 4;
                    }
                    if (w.Shapes[b].Kind == PointerType && w.Shapes[a].Kind != PointerType &&
                        w.Shapes[a].Kind != FunctionType && w.Shapes[a].Kind != RecordType &&
                        a != Boolean) break;
                    bool promotion = (b >= Boolean && b < Int && a == Int) || (b == Float && a == Double);
                    rank += promotion ? 2 : 4;
                }
                value = w.Tree[value].Next;
            }
            if ((value && !(fn.Flags & Variadic)) || i != fn.Count || rank > score) continue;
            if (rank == score)
            {
                if (!SameParameters(w, best, item.Offset)) ambiguous = true;
                else if (fn.Body && !w.Routines[best].Body) best = item.Offset;
                continue;
            }
            ambiguous = false;
            best = item.Offset;
            score = rank;
        }
        if (ambiguous) return required ? Fail(w, "ambiguous overloaded call") : 0;
        if (best && (w.Routines[best].Flags & Deleted))
            return required ? DeletedCall(w, w.Routines[best]) : 0;
        if (!best && required && !w.Status)
        {
            Id record = w.Regions[decl.Scope].Record;
            if (record)
            {
                DisplayType(w, record);
                Say(w, "::");
            }
            DisplayName(w, decl.Name);
            Say(w, "(");
            for (Id id = args; id; id = w.Tree[id].Next)
            {
                DisplayType(w, w.Tree[id].TypeId);
                if (w.Tree[id].Next) Say(w, ", ");
            }
            Say(w, ")\n");
            return Fail(w, "no matching callable signature");
        }
        return best;
    }
}
