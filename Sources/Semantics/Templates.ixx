/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Declarations;

export namespace luna::sema
{
    auto TemplateFunction(Expressions& e, Cursor c, bool hidden = false, bool restricted = false) noexcept -> bool
    {
        if (e.tree.nodes[c.id].count != 2) return false;
        auto head = e.Child(c, 0);
        if (e.GetKind(head) != Kind::TemplateHead || (e.tree.nodes[head.id].count != 4 && e.tree.nodes[head.id].count != 5)) return false;
        Cursor param = e.Child(head, 2);
        while (e.tree.nodes[param.id].count == 1) param = e.Child(param, 0);
        if (e.GetKind(param) != Kind::TypeParameter || e.tree.nodes[param.id].count != 2) return false;
        auto key = e.Child(param, 0);
        if (e.GetKind(key) != Kind::TypeConstraint && !e.Is(key, text("typename")) && !e.Is(key, text("class"))) return false;
        Cursor name = e.Child(param, 1);
        Cursor fn = e.Child(c, 1);
        while (e.tree.nodes[fn.id].count == 1) fn = e.Child(fn, 0);
        if (e.GetKind(fn) != Kind::FunctionDefinition) return false;
        Id first = FunctionAttributes(e, fn);
        Id parts = e.tree.nodes[fn.id].count - first;
        if (parts != 3 && parts != 4) return false;
        auto body = e.Child(fn, e.tree.nodes[fn.id].count - 1);
        Cursor constraint{};
        Cursor trailing{};
        if (e.tree.nodes[head.id].count == 5) constraint = e.Child(head, 4);
        if (parts == 4) trailing = e.Child(fn, first + 2);
        if (e.tree.nodes[body.id].count != 1 || e.GetKind(e.Child(body, 0)) != Kind::CompoundStatement) return false;
        auto& s = e.store;
        if (!s.Enter(name.begin, e.End(c))) return false;
        Id alias = Declare(s, e.tree.Spelling(name), name.begin, Type::Dependent, NameKind::Type);
        Specifiers spec{};
        Declarator d;
        bool ok = alias != none && spec.Read(e, e.Child(fn, first))
            && d.Read(e, e.Child(fn, first + 1), spec) && d.parameters.id != none
            && Base(d.declared.type) != Type::Auto && d.target == none;
        if (ok)
        {
            Id count = e.tree.nodes[d.parameters.id].count;
            if (count > 3 && e.Is(e.Child(d.parameters, count - 1), text("noexcept"))) --count;
            if (count == 4 && e.Is(e.Child(d.parameters, 3), text("const"))
                && s.scopes[s.scopes[s.current].parent].owner != none)
            {
                d.signature.method_const = true;
                --count;
            }
            ok = count == 3 && d.Collect(e, e.Child(d.parameters, 1));
        }
        s.Leave();
        if (!ok) return false;
        d.signature.generic = true;
        Cursor shorthand{};
        if (e.GetKind(key) == Kind::TypeConstraint) shorthand = key;
        if (constraint.id != none || trailing.id != none || shorthand.id != none)
        {
            // The body does not participate in the identity of a declaration.
            d.signature.constraint = c.id;
            Id old = s.Local(e.tree.Spelling(d.name), s.current, d.name.begin);
            for (; old != none && s.Step(); old = s.symbols[old].overload)
            {
                const auto& previous = s.symbols[old];
                if (previous.kind == NameKind::Function && previous.template_head.id == shorthand.id
                    && previous.constraint.id == constraint.id && previous.trailing.id == trailing.id)
                {
                    d.signature.constraint = s.signatures[previous.signature].constraint;
                    break;
                }
            }
        }
        for (Id i = 0; i < d.signature.count; ++i)
            if (Base(d.signature.types[i]) == Type::Dependent && Rref(d.signature.types[i])) return false;
        Id id = GetFunction(s, e.tree.Spelling(d.name), d.name.begin, d.declared.type, d.signature, true);
        if (id == none) return true;
        s.symbols[id].hidden = hidden;
        s.symbols[id].restricted = restricted;
        s.symbols[id].pattern = alias;
        s.symbols[id].constraint = constraint;
        s.symbols[id].trailing = trailing;
        s.symbols[id].template_head = shorthand;
        s.symbols[id].body = fn;
        return true;
    }

    auto BindInstance(Expressions& e, Id id) noexcept -> bool
    {
        auto& s = e.store;
        const auto& instance = s.symbols[id];
        const auto& fn = s.symbols[instance.pattern];
        const auto& alias = s.symbols[fn.pattern];
        s.current = fn.scope;
        if (!s.Enter(alias.point, e.End(fn.body))) return false;
        if (Declare(s, alias.name, alias.point, GetObject(instance.argument), NameKind::Type, Constant(instance.argument)) == none)
            return false;
        Specifiers spec{};
        Declarator d;
        Id first = FunctionAttributes(e, fn.body);
        if (!spec.Read(e, e.Child(fn.body, first)) || !d.Read(e, e.Child(fn.body, first + 1), spec)
            || !d.Collect(e, e.Child(d.parameters, 1))) return false;
        for (Id i = 0; i < d.signature.count; ++i)
        {
            Cursor name = d.names[i];
            if (name.id != none)
                Declare(s, e.tree.Spelling(name), name.begin, d.signature.types[i], NameKind::Parameter, d.constants[i]);
        }
        return true;
    }
}
