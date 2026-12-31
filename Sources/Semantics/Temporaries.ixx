/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Special;
export import Semantics.Specifiers;

export namespace luna::sema
{
    template <class Context>
    auto ImplicitDestructor(Context& e, Cursor name, Type type) noexcept -> bool
    {
        if (!GetRecord(type) || Pointer(type) || RecordId(type) >= e.store.symbol_count) return false;
        const auto& owner = e.store.symbols[RecordId(type)];
        if (e.store.scopes[owner.members].destructor != none) return false;
        auto spelling = e.tree.Spelling(name);
        return spelling.size() > 1 && spelling[0] == '~' && Equal(spelling.sub(1, spelling.size() - 1), owner.name);
    }

    template <class Context>
    auto ConstructExplicit(Context& e, Type type, Cursor name, Cursor init, bool copy_list = false) noexcept -> bool
    {
        if (!GetRecord(type) || Pointer(type) || GetReference(type)) return false;
        const auto& owner = e.store.symbols[RecordId(type)];
        Id head = e.store.Local(owner.name, owner.members, none);
        if (head == none || e.store.symbols[head].kind != NameKind::Function) return false;
        Signature args{};
        if (init.id != none)
        {
            if (e.GetKind(init) == Kind::TypeConversionExpression)
            {
                if (e.tree.nodes[init.id].count == 4 && !e.GetArguments(e.Child(init, 2), args)) return true;
            }
            else
            {
                if (e.GetKind(init) != Kind::BracedInitList && e.GetKind(init) != Kind::Initializer) return false;
                if (e.tree.nodes[init.id].count > 2 && !e.GetArguments(e.Child(init, 1), args)) return true;
            }
            if (args.count == 1 && GetObject(args.types[0]) == type)
            {
                if (GetReference(args.types[0])) CopyObject(e.store, type, args.types[0], name.begin, e.End(name), false);
                return true;
            }
        }
        auto selected = ResolveCall(e.store, head, name.begin, e.End(name), args);
        if (copy_list && selected.symbol != none && e.store.symbols[selected.symbol].explicit_specifier)
            e.Problem(Code::InitializationNoMatchingConstructor, name, type);
        return true;
    }

    template <class Context>
    auto ExplicitCast(Context& e, Cursor target, Cursor operand) noexcept -> Value
    {
        Specifiers spec{};
        if (!spec.Read(e, target) || Base(spec.type) < Type::Void) return e.Unsupported();
        Type type = spec.type;
        auto value = e.Evaluate(operand);
        if (value.type == Type::Invalid) return Value{};
        if (GetRecord(type) && !Pointer(type) && !GetReference(type) && type != value.type)
        {
            const auto& owner = e.store.symbols[RecordId(type)];
            Id head = e.store.Local(owner.name, owner.members, none);
            if (head != none && e.store.symbols[head].kind == NameKind::Function)
            {
                Signature args{};
                args.types[args.count++] = value.GetArgument();
                auto selected = ResolveCall(e.store, head, operand.begin, e.End(operand), args);
                if (selected.symbol == none) return Value{};
                return Value{type};
            }
        }
        bool from_void = GetObject(Pointee(value.type)) == Type::Void && Pointer(type)
            && !GetReference(type) && (!Constant(Pointee(value.type)) || Constant(Pointee(type)));
        bool move = Rref(type) && value.type == GetObject(type) && (!value.readonly || Constant(type));
        bool enum_cast = (GetEnumeration(type) && !Pointer(type) && Integral(value.type))
            || (GetEnumeration(value.type) && !Pointer(value.type) && Integral(type));
        if (type != Type::Void && !enum_cast && !from_void && !move && !Converted(e.store, value.GetArgument(), type, operand.begin, e.End(operand), true))
            return e.Problem(Code::ConversionNoExplicitConversion, operand, value.type, type);
        return Value{GetObject(type), GetReference(type) ? value.symbol : none, Lref(type), Constant(type), false, Rref(type), value.origin};
    }

    template <class Context>
    auto Temporary(Context& e, Cursor c) noexcept -> Value
    {
        Id count = e.tree.nodes[c.id].count;
        if (count < 2 || count > 4) return e.Unsupported();
        Cursor name = e.Child(c, 0);
        Specifiers spec{};
        if (!spec.Read(e, name)) return e.Unsupported();
        Type type = spec.type;
        if (!GetRecord(type))
        {
            if (count == 4) return e.Cast(name, e.Child(c, 2));
            if (count == 3 && type != Type::Auto) return Value{type};
            return e.Unsupported();
        }
        const auto& owner = e.store.symbols[RecordId(type)];
        if (owner.abstract) return e.Problem(Code::ClassAbstractClassInstantiation, name, type);
        if (!DestroyObject(e.store, type, name.begin, e.End(name))) return Value{};
        if (count == 2 && e.GetKind(e.Child(c, 1)) == Kind::BracedInitList) return e.Initialized(type, e.Child(c, 1));
        if (e.ConstructorCall(type, name, c) || count == 3) return Value{type};
        Id field = owner.first_field;
        e.Aggregate(e.Child(c, 2), field, name, true);
        return Value{type};
    }
}
