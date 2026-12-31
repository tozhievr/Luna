/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Records;
import Semantics.IntegerRange;
import Semantics.ConstantAddresses;

export namespace luna::sema
{
    auto ValueArgument(Expressions& e, Cursor c) noexcept -> Type
    {
        auto value = e.Evaluate(c);
        if (value.type == Type::Invalid) return Type::Invalid;
        if (Base(value.type) == Type::Dependent) return value.type;
        Bound number{};
        if (Indirect(value.type)) number = PointerArgument(e, c);
        else if (Integral(value.type) || GetEnumeration(value.type)) number = FoldBound(e.store, e.tree, c);
        if (!number.known)
        {
            e.Problem(Code::TemplateInvalidNonTypeArgument, c);
            return Type::Invalid;
        }
        return e.store.InternValue(value.type, number.value);
    }

    auto NormalizeValue(Expressions& e, Cursor parameter, Cursor use, Type& argument) noexcept -> bool
    {
        auto& s = e.store;
        Specifiers spec{};
        if (!spec.Read(e, e.Child(parameter, 0))) return false;
        Cursor part = e.Child(parameter, 1);
        while (s.Step())
        {
            Id n = e.tree.nodes[part.id].count;
            if (n == 1) part = e.Child(part, 0);
            else if (n == 2 && e.GetKind(e.Child(part, 0)) == Kind::PtrOperator)
            {
                if (!spec.Layer(e, e.Child(part, 0))) return false;
                part = e.Child(part, 1);
            }
            else break;
        }
        const auto& value = s.symbols[RecordId(argument)];
        Type type = spec.type;
        if (Base(type) == Type::Auto)
        {
            Type deduction = Type::Invalid;
            type = Substitute(type, Value{value.type}, deduction);
        }
        Type range = type;
        if (e.long32 && type == Type::Long) range = Type::Int;
        if (e.long32 && type == Type::ULong) range = Type::UInt;
        bool allowed = type == value.type;
        if (Pointer(type) && !GetReference(type))
            allowed = value.type == Type::Null || (Pointer(value.type) && Compatible(value.type, type));
        else if (Integral(type)) allowed = Integral(value.type) && FitsInteger(range, value.constant_value);
        if (!allowed)
        {
            e.Problem(Code::TemplateInvalidNonTypeArgument, use);
            return false;
        }
        argument = s.InternValue(type, value.constant_value);
        return argument != Type::Invalid;
    }

    auto BindArgument(Expressions& e, Cursor name, Cursor parameter, Cursor use, Type& argument) noexcept -> bool
    {
        auto& s = e.store;
        if ((parameter.id != none) != (Base(argument) == Type::TemplateValue))
        {
            e.Problem(Code::TemplateWrongArgumentKind, use);
            return false;
        }
        if (parameter.id == none)
        {
            Type alias = GetReference(argument) ? argument : GetObject(argument);
            return Declare(s, e.tree.Spelling(name), name.begin, alias, NameKind::Type, Constant(argument)) != none;
        }
        if (!NormalizeValue(e, parameter, use, argument)) return false;
        const auto& value = s.symbols[RecordId(argument)];
        Id id = Declare(s, e.tree.Spelling(name), name.begin, value.type, NameKind::Enumerator, true);
        if (id == none) return false;
        s.symbols[id].has_constant = true;
        s.symbols[id].constant_value = value.constant_value;
        return true;
    }
}
