/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Constants;
export import Semantics.Specifiers;
import Semantics.IntegerRange;

export namespace luna::sema
{
    struct ConceptParameter
    {
        Cursor name;
        Cursor value_type;
        Cursor fallback;

        template <class Context>
        auto Read(Context& e, Cursor c) noexcept -> bool
        {
            Id n = e.tree.nodes[c.id].count;
            if (!n || n > 4) return false;
            if (e.GetKind(c) == Kind::ParameterDeclaration)
                value_type = e.Child(c, 0);
            else if (e.GetKind(c) != Kind::TypeParameter || e.GetKind(e.Child(c, 0)) != Kind::TypeParameterKey)
                return false;
            if (n >= 3)
            {
                if (!e.Is(e.Child(c, n - 2), text("="))) return false;
                fallback = e.Child(c, n - 1);
                n -= 2;
            }
            if (n == 1) return true;
            name = e.Child(c, 1);
            while (e.tree.nodes[name.id].count == 1 && e.store.Step()) name = e.Child(name, 0);
            return e.GetKind(name) == Kind::Token && !e.Is(name, text("..."));
        }
    };

    struct ConceptArguments
    {
        Signature args;
        Id index = 0;

        template <class Context>
        auto Append(Context& e, Cursor c) noexcept -> bool
        {
            auto& s = e.store;
            if (!s.Step()) return false;
            Id n = e.tree.nodes[c.id].count;
            if (e.GetKind(c) == Kind::TemplateArgumentList)
            {
                for (Id i = 0; i < n; i += 2)
                    if (!Append(e, e.Child(c, i))) return false;
                return true;
            }
            if (e.GetKind(c) == Kind::TemplateArgument && n == 1) c = e.Child(c, 0);
            if (args.count == parameter_limit)
            {
                s.status = Status::Limit;
                return false;
            }
            if (e.GetKind(c) == Kind::TypeId)
            {
                Specifiers spec{};
                if (!spec.Read(e, c)) return false;
                Type type = spec.type;
                if (spec.readonly) type = static_cast<Type>(Bits(type) | Qualifier(Depth(type)));
                args.types[args.count++] = type;
                return true;
            }
            auto value = e.Evaluate(c);
            if (!Integral(value.type) && !GetEnumeration(value.type)) return false;
            auto number = FoldBound(s, e.tree, c);
            if (!number.known) return false;
            Type key = s.InternValue(value.type, number.value);
            if (key == Type::Invalid) return false;
            args.types[args.count++] = key;
            return true;
        }

        template <class Context>
        auto Bind(Context& e, Cursor c) noexcept -> bool
        {
            auto& s = e.store;
            if (!s.Step()) return false;
            Id n = e.tree.nodes[c.id].count;
            if (e.GetKind(c) == Kind::TemplateParameterList || e.GetKind(c) == Kind::TemplateParameter)
            {
                for (Id i = 0; i < n; i += 2)
                    if (!Bind(e, e.Child(c, i))) return false;
                return true;
            }
            ConceptParameter param{};
            if (!param.Read(e, c)) return false;
            // Defaults are evaluated only after earlier parameters have been bound.
            if (index == args.count && (param.fallback.id == none || !Append(e, param.fallback))) return false;
            Type arg = args.types[index++];
            bool numeric = param.value_type.id != none;
            if (numeric != (Base(arg) == Type::TemplateValue)) return false;
            Cursor name = param.name;
            if (!numeric)
            {
                if (name.id == none) return true;
                return Declare(s, e.tree.Spelling(name), name.begin, GetReference(arg) ? arg : GetObject(arg),
                               NameKind::Type, Constant(arg)) != none;
            }
            Specifiers spec{};
            if (!spec.Read(e, param.value_type)) return false;
            const auto& value = s.symbols[RecordId(arg)];
            Type type = spec.type == Type::Auto ? value.type : spec.type;
            if (type != value.type && (!Integral(type) || !Integral(value.type))) return false;
            Type range = type;
            if (e.long32 && type == Type::Long) range = Type::Int;
            if (e.long32 && type == Type::ULong) range = Type::UInt;
            if (!FitsInteger(range, value.constant_value)) return false;
            if (name.id == none) return true;
            Id id = Declare(s, e.tree.Spelling(name), name.begin, type, NameKind::Enumerator, true);
            if (id == none) return false;
            s.symbols[id].has_constant = true;
            s.symbols[id].constant_value = value.constant_value;
            return true;
        }
    };
}
