/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Constructors;

export namespace luna::sema
{
    auto ConstructorBody(Expressions& e, Cursor body, Id method) noexcept -> Cursor
    {
        auto& s = e.store;
        Id count = e.tree.nodes[body.id].count;
        if (count == 2)
        {
            auto init = e.Child(body, 0);
            if (e.GetKind(init) == Kind::CtorInitializer && e.tree.nodes[init.id].count == 2)
                MemberInitializers(e, e.Child(init, 1), method);
            else s.Unsupported();
        }
        if (s.symbols[method].initialized_by != none || s.status != Status::Valid) return e.Child(body, count - 1);
        Id owner = s.scopes[s.active_class].owner;
        for (Id i = Subobjects(s, s.active_class, s.symbols[owner].abstract); i != none && s.Step(); i = s.symbols[i].next_field)
        {
            const auto& part = s.symbols[i];
            if (part.initialized_by == method || part.body.id != none) continue;
            Type type = part.rank ? part.element_type : part.type;
            if (GetReference(type) || (part.readonly && !GetRecord(type)))
                s.Report(Code::InitializationMissingInitializer, part.point, part.point + part.name.size(), method);
            else ConstructObject(e, type, body, Cursor{}, part.kind == NameKind::Base);
        }
        return e.Child(body, count - 1);
    }

    template <class Context>
    auto DefineFunction(Context& context, Expressions& e, Cursor c) noexcept -> void
    {
        auto& s = e.store;
        Id count = e.tree.nodes[c.id].count;
        Id first = FunctionAttributes(e, c);
        if (count != first + 2 && count != first + 3)
        {
            s.Unsupported();
            return;
        }
        Specifiers spec{};
        if (count == first + 2) spec.type = Type::Void;
        else if (e.GetKind(e.Child(c, first)) != Kind::DeclSpecifierSeq || !spec.Read(e, e.Child(c, first)))
        {
            s.Unsupported();
            return;
        }
        if (spec.is_virtual)
        {
            e.Problem(Code::InheritanceInvalidVirtual, e.Child(c, first));
            return;
        }
        Declarator d;
        if (!d.Read(e, e.Child(c, count - 2), spec) || d.parameters.id == none)
        {
            s.Unsupported();
            return;
        }
        Id owner = d.target == none ? none : s.scopes[d.target].owner;
        bool ctor = owner != none && e.Is(d.name, s.symbols[owner].name);
        auto name = e.tree.Spelling(d.name);
        bool dtor = owner != none && name.size() && name[0] == '~';
        if (count == first + 2 && !ctor && !dtor)
        {
            s.Unsupported();
            return;
        }
        if (count == first + 3 && (ctor || dtor))
        {
            e.Problem(ctor ? Code::ClassConstructorReturnType : Code::ClassInvalidDestructor, d.name);
            return;
        }
        auto body = e.Child(c, count - 1);
        Id parts = e.tree.nodes[body.id].count;
        bool deleted = parts == 1 && e.GetKind(e.Child(body, 0)) == Kind::DeletedFunctionBody;
        bool defaulted = parts == 3 && e.Is(e.Child(body, 1), text("default"));
        if (!deleted && !defaulted && (!parts || parts > (ctor ? 2 : 1)
            || e.GetKind(e.Child(body, parts - 1)) != Kind::CompoundStatement))
        {
            s.Unsupported();
            return;
        }
        Id outer_scope = s.current;
        Id outer_class = s.active_class;
        bool was_const = s.const_method;
        if (d.target != none) s.current = d.target;
        if (!d.Install(e, true, e.End(c)) || d.symbol == none)
        {
            s.current = outer_scope;
            if (s.status == Status::Valid) s.Unsupported();
            return;
        }
        auto& entry = s.symbols[d.symbol];
        if (owner != none)
        {
            s.active_class = d.target;
            s.const_method = d.signature.method_const;
        }
        if (deleted)
        {
            if (entry.point != d.name.begin) e.Problem(Code::FunctionInvalidDeletedFunction, d.name);
            MarkDeleted(e, entry, body);
        }
        else if (defaulted)
        {
            if (d.signature.defaults) e.Problem(Code::FunctionInvalidDefaultArgument, d.name);
            if (!dtor && !(ctor && (!d.signature.count || SelfParameter(d.signature, RecordType(owner))))
                && !(owner != none && s.scopes[d.target].assignment == d.symbol))
                e.Problem(Code::FunctionInvalidDefaultedFunction, d.name);
            entry.defaulted = true;
        }
        else
        {
            Type outer = context.result;
            Id previous = context.deducing;
            context.deducing = Base(d.declared.type) == Type::Auto ? d.symbol : none;
            context.result = d.declared.type;
            Cursor compound = e.Child(body, 0);
            if (ctor) compound = ConstructorBody(e, body, d.symbol);
            bool returns = context.GetBlock(e, compound, false);
            if (context.deducing != none && Base(context.result) == Type::Auto && s.status == Status::Valid)
                context.Deduce(e, d.name, Value{Type::Void});
            context.deducing = previous;
            if (!returns && context.result != Type::Void && !e.Is(d.name, text("main"))
                && s.status == Status::Valid) e.Problem(Code::ControlFlowMissingReturn, d.name);
            context.result = outer;
        }
        s.current = outer_scope;
        s.active_class = outer_class;
        s.const_method = was_const;
    }
}
