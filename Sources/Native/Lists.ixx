/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Intrinsics;

export namespace luna::native
{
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

    auto Narrowing(Workspace& w, Id target, Id node) noexcept -> bool
    {
        Id source = Underlying(w, Decay(w, w.Tree[node].TypeId));
        target = Underlying(w, target);
        if (!source || target == source) return false;
        if (target == Boolean && (w.Shapes[source].Kind == PointerType ||
            w.Shapes[source].Kind == MemberPointerType || w.Shapes[source].Kind == FunctionType))
            return true;
        if ((source > ULong && !Floating(source)) || (target > ULong && !Floating(target)))
            return false;
        Word value = 0;
        bool known = ConstantNumber(w, node, value);
        if (Floating(source))
        {
            if (!Floating(target)) return true;
            if (target != Float) return false;
            // Since C++23 rounding a finite constant is permitted if the
            // destination format can hold it without overflow.
            if (!known) return true;
            Word exponent = (value >> 52) & 2047;
            Word converted = ConstantCast(w, value, source, Float);
            return exponent != 2047 && ((converted >> 23) & 255) == 255;
        }
        if (Floating(target))
        {
            if (!known) return true;
            Word n = IsSigned(w, source) && (value >> 63) ? 0 - value : value;
            while (n && !(n & 1)) n >>= 1;
            return n >> (target == Float ? 24 : 53);
        }
        bool fromSigned = IsSigned(w, source);
        bool toSigned = IsSigned(w, target);
        if (known)
        {
            if (fromSigned != toSigned && (value >> 63)) return true;
            return value != Truncate(w, value, target);
        }
        if (source == Boolean) return false;
        if (target == Boolean || (fromSigned && !toSigned)) return true;
        return w.Shapes[source].Size + (fromSigned != toSigned ? 1 : 0) > w.Shapes[target].Size;
    }

    auto CheckList(Workspace& w, Id type, Id first, bool own) noexcept -> Id;

    // Walk the clauses without rewriting links. Code generation still needs
    // the original order for brace elision and default member initializers.
    auto CheckElement(Workspace& w, Id type, Id value) noexcept -> Id
    {
        const auto& node = w.Tree[value];
        const auto& shape = w.Shapes[type];
        if (node.Op == ListNode && !node.TypeId) CheckList(w, type, node.Left, true);
        else if (node.Op == DesignatedNode) Fail(w, "mixed designated and positional initializers");
        else if (node.TypeId != type && node.Op != ListNode && w.Shapes[node.TypeId].Conversion != type &&
            !(shape.Kind == ArrayType && node.Op == StringNode) && AggregateElements(w, type))
            return CheckList(w, type, value, false);
        else if (Narrowing(w, type, value)) Fail(w, "narrowing conversion in list initialization");
        return node.Next;
    }

    auto CheckList(Workspace& w, Id type, Id first, bool own) noexcept -> Id
    {
        if (!first || w.Status) return 0;
        type = Plain(w, type);
        Complete(w, type);
        const auto& shape = w.Shapes[type];
        bool named = w.Tree[first].Op == DesignatedNode;
        Id next = first;
        if (shape.Kind == RecordType)
        {
            if (shape.Constructor || shape.Inherited || shape.DispatchCount)
            {
                if (named) Fail(w, "designators require an aggregate");
                return 0;
            }
            if (shape.Base)
            {
                if (named && archives.Draft) next = CheckList(w, shape.Base, next, false);
                else if (!named)
                {
                    next = CheckElement(w, shape.Base, next);
                    if (archives.Draft) named = w.Tree[next].Op == DesignatedNode;
                }
            }
            Id field = shape.First;
            while (next && field && !w.Status)
            {
                const auto& member = w.Names[field];
                const auto& arg = w.Tree[next];
                if (named)
                {
                    if (arg.Op != DesignatedNode) return Fail(w, "mixed designated and positional initializers");
                    Id target = Find(w, shape.Scope, arg.Right);
                    if (member.Name != arg.Right && w.Names[target].AnonymousUnion != field)
                    {
                        field = member.Member;
                        continue;
                    }
                    CheckElement(w, w.Names[target].TypeId, arg.Left);
                    next = arg.Next;
                }
                else next = CheckElement(w, member.TypeId, next);
                if (shape.Flags & UnionType) break;
                field = member.Member;
            }
        }
        else if (shape.Kind == ArrayType)
        {
            if (w.Tree[first].Op == StringNode) next = w.Tree[first].Next;
            else for (Id i = 0; i < shape.Count && next && !w.Status; ++i)
                next = CheckElement(w, shape.Base, next);
        }
        else next = CheckElement(w, type, first);
        if (own && next)
            Fail(w, named ? "unknown, repeated or out-of-order designator" : "too many initializers");
        return next;
    }

    auto CheckInitializer(Workspace& w, Id type, Id value) noexcept -> void
    {
        if (!value) return;
        const auto& node = w.Tree[value];
        bool list = node.Op == ListNode && (node.Flags & Braced) && !node.TypeId;
        Id source = list ? w.Tree[node.Left].TypeId : node.TypeId;
        if (w.Shapes[source].Kind == PointerType && w.Shapes[source].Base == ReflectionInfo)
            Fail(w, "reflection pointers must remain constant expressions");
        if (ScopedEnumeration(w, source) && (type <= ULong || Floating(type)))
            Fail(w, "scoped enumeration requires an explicit conversion");
        if (w.Shapes[type].Kind == PointerType && w.Shapes[source].Kind == PointerType)
        {
            Id from = Unqualified(w, w.Shapes[source].Base);
            Id to = Unqualified(w, w.Shapes[type].Base);
            if (w.Shapes[from].Kind == RecordType && w.Shapes[to].Kind == RecordType &&
                from != to && DerivedFrom(w, from, to)) CheckBasePath(w, from, to);
        }
        if (list) CheckList(w, type, node.Left, true);
    }
}
