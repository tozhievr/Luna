/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Declarations;

export namespace luna::sema
{
    // Follow defaulted constructors into bases and data members. Explicit
    // initializers and user-provided bodies are checked at their definitions.
    auto ConstructObject(Expressions& e, Type type, Cursor name, Cursor args,
                          bool base_part = false, Id level = 0) noexcept -> void
    {
        if (!GetRecord(type) || Pointer(type) || GetReference(type)) return;
        auto& s = e.store;
        if (!s.Step()) return;
        if (level == 64)
        {
            s.status = Status::Limit;
            return;
        }
        const auto& owner = s.symbols[RecordId(type)];
        Id scope = owner.members;
        Id head = s.Local(owner.name, scope, none);
        Signature values{};
        if (args.id != none && !e.GetArguments(args, values)) return;
        if (head != none && s.symbols[head].kind == NameKind::Function)
        {
            Id receiver = base_part ? s.active_class : scope;
            auto call = ResolveCall(s, head, name.begin, e.End(name), values, Type::Invalid, receiver);
            if (call.symbol == none || !s.symbols[call.symbol].defaulted || values.count) return;
        }
        else if (values.count)
        {
            s.Unsupported();
            return;
        }
        Id saved = s.active_class;
        s.active_class = scope;
        for (Id i = Subobjects(s, scope, base_part); i != none && s.Step(); i = s.symbols[i].next_field)
        {
            const auto& field = s.symbols[i];
            if (field.body.id != none) continue;
            Type part = field.rank ? field.element_type : field.type;
            if (GetReference(part) || (field.readonly && !GetRecord(part)))
            {
                DeletedMember(s, type, name.begin, e.End(name), i);
                break;
            }
            ConstructObject(e, part, name, Cursor{}, field.kind == NameKind::Base, level + 1);
            if (s.status != Status::Valid) break;
        }
        s.active_class = saved;
    }

    auto InitializerArgs(Expressions& e, Cursor c) noexcept -> Cursor
    {
        Id count = e.tree.nodes[c.id].count;
        if (count == 4) return e.Child(c, 2);
        if (count == 2 && e.tree.nodes[e.Child(c, 1).id].count > 2) return e.Child(e.Child(c, 1), 1);
        return Cursor{};
    }

    auto MemberInitializers(Expressions& e, Cursor c, Id method, bool multiple = false) noexcept -> void
    {
        if (!e.store.Step()) return;
        auto count = e.tree.nodes[c.id].count;
        if (e.GetKind(c) == Kind::MemInitializerList)
        {
            for (Id i = 0; i < count; i += 2) MemberInitializers(e, e.Child(c, i), method, multiple || count > 1);
            return;
        }
        if (e.GetKind(c) != Kind::MemInitializer || count < 2 || count > 4)
        {
            e.store.Unsupported();
            return;
        }
        auto name = e.Child(c, 0);
        auto& s = e.store;
        Id id = s.Local(e.tree.Spelling(name), s.active_class, name.begin);
        if (id != none && s.symbols[id].kind == NameKind::Function
            && e.Is(name, s.symbols[s.scopes[s.active_class].owner].name))
        {
            if (multiple)
            {
                e.Problem(Code::ClassInvalidDelegatingConstructor, name);
                return;
            }
            Cursor args = InitializerArgs(e, c);
            Signature values{};
            if (args.id != none && !e.GetArguments(args, values)) return;
            auto call = ResolveCall(s, id, name.begin, e.End(name), values);
            if (call.symbol == none) return;
            for (Id i = call.symbol; i != none && s.Step(); i = s.symbols[i].initialized_by)
                if (i == method)
                {
                    e.Problem(Code::ClassDelegationCycle, name);
                    return;
                }
            s.symbols[method].initialized_by = call.symbol;
            return;
        }
        if (id == none)
        {
            for (Id i = Subobjects(s, s.active_class, false); i != none && s.Step(); i = s.symbols[i].next_field)
            {
                auto& edge = s.symbols[i];
                if (edge.kind != NameKind::Base) break;
                Id owner = s.scopes[edge.members].owner;
                if (!e.Is(name, s.symbols[owner].name)) continue;
                if (edge.initialized_by == method)
                {
                    e.Problem(Code::InitializationDuplicateDesignator, name);
                    return;
                }
                edge.initialized_by = method;
                s.Refer(name.begin, e.End(name), owner);
                ConstructObject(e, edge.type, name, InitializerArgs(e, c), true);
                return;
            }
        }
        if (id == none || s.symbols[id].kind != NameKind::Variable)
        {
            e.Problem(Code::ClassInvalidMemberInitializer, name);
            return;
        }
        auto& field = s.symbols[id];
        if (field.initialized_by == method)
        {
            e.Problem(Code::InitializationDuplicateDesignator, name);
            return;
        }
        field.initialized_by = method;
        s.Refer(name.begin, e.End(name), id);
        if (GetRecord(field.type) && !GetReference(field.type) && !Pointer(field.type))
        {
            ConstructObject(e, field.type, name, InitializerArgs(e, c));
            return;
        }
        bool list = count == 2;
        if (count == 3 || (list && e.tree.nodes[e.Child(c, 1).id].count == 2)) return;
        auto init = list ? e.Child(e.Child(c, 1), 1) : e.Child(c, 2);
        auto value = e.Evaluate(init);
        if (value.type == Type::Invalid) return;
        if (!Converted(e.store, value.GetArgument(), field.type, c.begin, e.End(c)))
            e.Problem(Code::ConversionNoImplicitConversion, init, value.type, field.type);
        else if (list && value.type >= Type::Float && value.type <= Type::LongDouble && Integral(field.type))
            e.Problem(Code::ConversionNarrowingConversion, init, value.type, field.type);
    }
}
