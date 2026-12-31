/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Special;

export namespace luna::sema
{
    template <class Context>
    auto BuiltinOperand(Context& e, Cursor op, Value& v, bool logical) noexcept -> bool
    {
        if (!GetRecord(v.type) || Pointer(v.type)) return true;
        Conversion sequence{};
        Type target = logical ? Type::Bool : Type::Auto;
        if (sequence.Select(e.store, v.GetArgument(), target, logical) == Rank::Impossible)
        {
            e.Problem(Code::ExpressionInvalidOperand, op, v.type);
            return false;
        }
        if (!logical) target = GetObject(e.store.symbols[sequence.function_id].type);
        if (!sequence.Apply(e.store, v.GetArgument(), target, op.begin, e.End(op))) return false;
        v = Value{target};
        return true;
    }

    template <class Context>
    auto ConditionalClass(Context& e, Cursor op, Value a, Value b) noexcept -> Value
    {
        Conversion left{};
        Conversion right{};
        bool to_right = left.Select(e.store, a.GetArgument(), b.type) != Rank::Impossible;
        bool to_left = right.Select(e.store, b.GetArgument(), a.type) != Rank::Impossible;
        if (to_right && to_left) return e.Problem(Code::ConversionAmbiguousConversion, op, a.type, b.type);
        if (to_right && left.Apply(e.store, a.GetArgument(), b.type, op.begin, e.End(op))) return Value{b.type};
        if (to_left && right.Apply(e.store, b.GetArgument(), a.type, op.begin, e.End(op))) return Value{a.type};
        if (to_right || to_left) return Value{};
        if (!BuiltinOperand(e, op, a, false) || !BuiltinOperand(e, op, b, false)) return Value{};
        Type type = Common(a.type, b.type, e.long32);
        if (type == Type::Invalid) return e.Problem(Code::ExpressionInvalidBinaryOperands, op, a.type, b.type);
        return Value{type};
    }

    template <class Context>
    auto Conditional(Context& e, Cursor c) noexcept -> Value
    {
        e.Condition(e.Child(c, 0));
        BranchFlow flow{};
        flow.Begin(e.store);
        auto a = e.Evaluate(e.Child(c, 2));
        flow.Alternate(e.store);
        auto b = e.Evaluate(e.Child(c, 4));
        flow.Join(e.store, false, false);
        if (a.type == Type::Invalid || b.type == Type::Invalid) return Value{};
        if (a.type == b.type)
            return Value{a.type, a.symbol == b.symbol ? a.symbol : none, a.lvalue && b.lvalue, a.readonly || b.readonly,
                         false, a.xvalue && b.xvalue, a.origin == b.origin ? a.origin : none};
        if ((GetRecord(a.type) && !Pointer(a.type)) || (GetRecord(b.type) && !Pointer(b.type)))
            return ConditionalClass(e, e.Child(c, 1), a, b);
        if (Pointer(a.type) && Pointer(b.type))
        {
            if (e.store.Convert(a.type, b.type) != Rank::Impossible) return Value{b.type};
            if (e.store.Convert(b.type, a.type) != Rank::Impossible) return Value{a.type};
        }
        auto t = Indirect(a.type) || Indirect(b.type) ? Composite(a, b) : Common(a.type, b.type, e.long32);
        if (t == Type::Invalid) return e.Problem(Code::ExpressionInvalidBinaryOperands, e.Child(c, 1), a.type, b.type);
        return Value{t};
    }

    template <class Context>
    auto Binary(Context& e, Kind k, Cursor op, Value a, Value b) noexcept -> Value
    {
        if (a.type == Type::Invalid || b.type == Type::Invalid) return Value{};
        if (e.Is(op, text(",")))
        {
            b.zero = false;
            return b;
        }
        if (k == Kind::AssignmentExpression && a.extent) return e.Problem(Code::ExpressionAssignmentToArray, op);
        if (a.extent && b.extent && (k == Kind::EqualityExpression || k == Kind::RelationalExpression))
            return e.Problem(Code::ExpressionArrayComparisonRemoved, op);
        if (e.Subarray(a) || e.Subarray(b)) return e.Unsupported();
        if (k != Kind::AssignmentExpression)
        {
            bool logical = k == Kind::LogicalAndExpression || k == Kind::LogicalOrExpression;
            if (!BuiltinOperand(e, op, a, logical) || !BuiltinOperand(e, op, b, logical)) return Value{};
        }
        else if (e.Is(op, text("=")) && !GetRecord(a.type) && GetRecord(b.type) && !Pointer(b.type))
        {
            if (!a.lvalue || a.readonly) return e.Problem(Code::ConversionModifiableLvalueRequired, op);
            if (Converted(e.store, b.GetArgument(), a.type, op.begin, e.End(op))) return a;
        }
        if (Indirect(a.type) || Indirect(b.type))
        {
            if (k == Kind::AssignmentExpression && (!a.lvalue || a.readonly))
                return e.Problem(Code::ConversionModifiableLvalueRequired, op);
            if (e.Is(op, text("=")) && e.store.Convert(b.GetArgument(), a.type) != Rank::Impossible)
            {
                AssignPointer(e.store, a, b);
                return a;
            }
            if ((k == Kind::EqualityExpression || k == Kind::RelationalExpression) && Pointer(a.type) && Pointer(b.type)
                && (e.store.Convert(a.type, b.type) != Rank::Impossible || e.store.Convert(b.type, a.type) != Rank::Impossible))
                return Value{Type::Bool};
            auto v = PointerBinary(k, e.tree.Spelling(op), a, b, e.long32);
            if (v.type != Type::Invalid) return v;
            return e.Problem(Code::ExpressionInvalidBinaryOperands, op, a.type, b.type);
        }
        if (GetEnumeration(a.type) && a.type == b.type && (k == Kind::EqualityExpression || k == Kind::RelationalExpression))
            return Value{Type::Bool};
        if (GetRecord(a.type) && e.Is(op, text("=")))
        {
            if (!a.lvalue || a.readonly) return e.Problem(Code::ConversionModifiableLvalueRequired, op);
            if (a.type == b.type) return CopyObject(e.store, a.type, b.GetArgument(), op.begin, e.End(op), true);
            Id op_id = e.store.scopes[e.store.symbols[RecordId(a.type)].members].assignment;
            if (op_id != none)
            {
                Signature args{};
                args.types[args.count++] = b.GetArgument();
                return ResolveCall(e.store, op_id, op.begin, e.End(op), args);
            }
        }
        if ((GetEnumeration(a.type) || GetRecord(a.type)) && e.Is(op, text("=")) && Converted(e.store, b.GetArgument(), a.type, op.begin, e.End(op)))
        {
            if (!a.lvalue || a.readonly) return e.Problem(Code::ConversionModifiableLvalueRequired, op);
            return a;
        }
        Type t = Common(a.type, b.type, e.long32);
        bool integral = t <= Type::ULongLong;
        bool bits = k == Kind::ShiftExpression || k == Kind::AndExpression || k == Kind::InclusiveOrExpression
            || k == Kind::ExclusiveOrExpression || e.Is(op, text("%")) || e.Is(op, text("%="))
            || e.Is(op, text("&=")) || e.Is(op, text("|=")) || e.Is(op, text("^="))
            || e.Is(op, text("<<=")) || e.Is(op, text(">>="));
        if (t == Type::Invalid || (bits && !integral))
            return e.Problem(Code::ExpressionInvalidBinaryOperands, op, a.type, b.type);
        if (k == Kind::AssignmentExpression)
        {
            if (!a.lvalue || a.readonly) return e.Problem(Code::ConversionModifiableLvalueRequired, op);
            return a;
        }
        if (k == Kind::LogicalOrExpression || k == Kind::LogicalAndExpression
            || k == Kind::RelationalExpression || k == Kind::EqualityExpression) t = Type::Bool;
        else if (k == Kind::ShiftExpression) t = Promote(a.type);
        else if (!bits && k != Kind::AdditiveExpression && k != Kind::MultiplicativeExpression)
            return e.Unsupported();
        return Value{t};
    }

    template <class Context>
    auto Unary(Context& e, Cursor op, Value value) noexcept -> Value
    {
        if (value.type == Type::Invalid) return value;
        if (e.Is(op, text("&")))
        {
            if (value.extent) return e.Unsupported();
            if (!value.lvalue) return e.Problem(Code::ExpressionInvalidAddressOf, op);
            if (Depth(value.type) == pointer_limit) e.store.status = Status::Limit;
            return Value{Address(value.type, value.readonly), none, false, false, false, false, value.symbol};
        }
        if (!BuiltinOperand(e, op, value, e.Is(op, text("!")))) return Value{};
        if (e.Is(op, text("*")))
        {
            auto result = Element(value.type);
            if (result.type == Type::Invalid) return e.Problem(Code::ExpressionInvalidDereference, op, value.type);
            CheckAlive(e.store, value.origin, op.begin, e.End(op));
            result.symbol = value.origin;
            result.through_pointer = value.symbol != none;
            if (Pointer(result.type)) result.origin = PointerOrigin(e.store, result.symbol);
            return result;
        }
        if ((GetRecord(value.type) || GetEnumeration(value.type)) && !Pointer(value.type))
            return e.Problem(Code::ExpressionInvalidOperand, op, value.type);
        if (Indirect(value.type) && !e.Is(op, text("!")) && !(Pointer(value.type) && e.Is(op, text("+"))))
            return e.Problem(Code::ExpressionInvalidOperand, op, value.type);
        if (value.type == Type::Void || (e.Is(op, text("~")) && value.type >= Type::Float))
            return e.Problem(Code::ExpressionInvalidOperand, op, value.type);
        if (e.Is(op, text("!"))) return Value{Type::Bool};
        if (e.Is(op, text("+")) || e.Is(op, text("-")) || e.Is(op, text("~"))) return Value{Promote(value.type)};
        return e.Unsupported();
    }
}
