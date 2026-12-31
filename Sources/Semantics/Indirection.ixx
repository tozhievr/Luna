/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Calls;
export import Semantics.Lifetime;

export namespace luna::sema
{
    using Kind = ast::NodeKind;
    using Cursor = ast::Cursor;

    auto Element(Type type) noexcept -> Value
    {
        Type t = Pointee(type);
        if (t == Type::Invalid || GetObject(t) == Type::Void) return Value{};
        return Value{GetObject(t), none, true, Constant(t)};
    }

    auto Composite(Value a, Value b) noexcept -> Type
    {
        if (a.type == b.type && Indirect(a.type)) return a.type;
        if (Pointer(a.type) && GetConversion(b.GetArgument(), a.type) != Rank::Impossible) return a.type;
        if (Pointer(b.type) && GetConversion(a.GetArgument(), b.type) != Rank::Impossible) return b.type;
        return Type::Invalid;
    }

    auto PointerBinary(Kind kind, Text op, Value a, Value b, bool long32) noexcept -> Value
    {
        if (kind == Kind::LogicalAndExpression || kind == Kind::LogicalOrExpression)
        {
            if (a.type != Type::Void && b.type != Type::Void) return Value{Type::Bool};
            return Value{};
        }
        if (kind == Kind::EqualityExpression && Composite(a, b) != Type::Invalid) return Value{Type::Bool};
        if (kind == Kind::RelationalExpression && Pointer(a.type) && Pointer(b.type)
            && Composite(a, b) != Type::Invalid) return Value{Type::Bool};
        if (kind == Kind::AssignmentExpression)
        {
            if (Equal(op, text("=")) && GetConversion(b.GetArgument(), a.type) != Rank::Impossible) return a;
            if ((Equal(op, text("+=")) || Equal(op, text("-="))) && Integral(b.type)
                && Element(a.type).type != Type::Invalid) return a;
            return Value{};
        }
        if (kind != Kind::AdditiveExpression) return Value{};
        if (Integral(b.type) && Element(a.type).type != Type::Invalid)
            return Value{a.type, none, false, false, false, false, a.origin};
        if (Equal(op, text("+")) && Integral(a.type) && Element(b.type).type != Type::Invalid)
            return Value{b.type, none, false, false, false, false, b.origin};
        if (Equal(op, text("-")) && Element(a.type).type != Type::Invalid
            && Element(a.type).type == Element(b.type).type) return Value{long32 ? Type::LongLong : Type::Long};
        return Value{};
    }

    auto ZeroLiteral(Text token) noexcept -> bool
    {
        if (token.empty() || token[0] != '0') return false;
        for (Id i = 1; i < token.size(); ++i)
        {
            char c = token[i];
            if (i == 1 && (c == 'x' || c == 'X' || c == 'b' || c == 'B' || c == 'o' || c == 'O')) continue;
            if (c != '0' && c != 39 && c != 'u' && c != 'U' && c != 'l' && c != 'L' && c != 'z' && c != 'Z')
                return false;
        }
        return true;
    }
}
