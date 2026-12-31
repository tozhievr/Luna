/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Indirection;

export namespace luna::sema
{
    template <class Context>
    auto NamespaceScope(Context& e, Cursor name, Id parent) noexcept -> Id
    {
        auto& s = e.store;
        auto spelling = e.tree.Spelling(name);
        Id id = parent == none ? s.Lookup(spelling, s.current, name.begin) : s.Local(spelling, parent, name.begin);
        if (id != none && s.symbols[id].kind == NameKind::Type && (GetRecord(s.symbols[id].type) || GetEnumeration(s.symbols[id].type))
            && !Indirect(s.symbols[id].type) && s.symbols[id].members == none)
            id = RecordId(s.symbols[id].type);
        if (id == none || s.symbols[id].members == none)
        {
            e.Problem(Code::NameLookupUnknownNamespace, name);
            return none;
        }
        s.Refer(name.begin, e.End(name), id);
        return s.symbols[id].members;
    }

    template <class Context>
    auto QualifierScope(Context& e, Cursor c) noexcept -> Id
    {
        Cursor components[64];
        Id size = 0;
        Id parent = none;
        while (e.store.Step())
        {
            Id count = e.tree.nodes[c.id].count;
            if (count == 1 && e.Is(c, text("::")))
            {
                parent = 0;
                break;
            }
            if (size == 64)
            {
                e.store.status = Status::Limit;
                return none;
            }
            if (count == 2)
            {
                components[size++] = e.Child(c, 0);
                break;
            }
            if (count != 3 || e.GetKind(e.Child(c, 0)) != Kind::NestedNameSpecifier)
            {
                e.store.Unsupported();
                return none;
            }
            components[size++] = e.Child(c, 1);
            c = e.Child(c, 0);
        }
        while (size)
        {
            parent = NamespaceScope(e, components[--size], parent);
            if (parent == none) break;
        }
        return parent;
    }

    template <class Context>
    auto OpenNamespace(Context& e, Cursor name, Id finish) noexcept -> bool
    {
        auto& s = e.store;
        auto spelling = e.tree.Spelling(name);
        Id prior = s.Local(spelling, s.current, name.begin);
        // A namespace may be opened independently in two modules. Share
        // its scope, but keep a declaration at each module's export point.
        if (!s.visibility.scopes.empty())
        {
            if (prior == none)
            {
                Id other = s.Local(spelling, s.current, none);
                if (other != none && s.symbols[other].kind == NameKind::Namespace) prior = other;
            }
            if (prior != none && s.symbols[prior].kind == NameKind::Namespace
                && s.visibility.Owner(s.symbols[prior].point) != s.visibility.Owner(name.begin))
            {
                Declaration opening{};
                opening.kind = NameKind::Namespace;
                opening.name = spelling;
                opening.point = name.begin;
                opening.definition = name.begin;
                opening.members = s.symbols[prior].members;
                prior = Insert(s, opening);
                if (prior == none) return false;
            }
        }
        if (prior != none)
        {
            if (s.symbols[prior].kind != NameKind::Namespace)
            {
                s.Report(Code::DeclarationConflictingDeclaration, name.begin, e.End(name), prior);
                return false;
            }
            s.Refer(name.begin, e.End(name), prior);
            s.current = s.symbols[prior].members;
            s.scopes[s.current].end = finish;
            return true;
        }
        Id id = Declare(s, spelling, name.begin, Type::Invalid, NameKind::Namespace);
        if (id == none || !s.Enter(name.begin, finish)) return false;
        s.symbols[id].members = s.current;
        s.scopes[s.current].named = true;
        return true;
    }

    template <class Context>
    auto OpenEnclosing(Context& e, Cursor part, Id finish) noexcept -> bool
    {
        Cursor components[64];
        Id size = 0;
        while (e.store.Step())
        {
            Id count = e.tree.nodes[part.id].count;
            if (size == 64)
            {
                e.store.status = Status::Limit;
                return false;
            }
            if (count == 1)
            {
                components[size++] = e.Child(part, 0);
                break;
            }
            if (count != 3 || !e.Is(e.Child(part, 1), text("::")))
            {
                e.store.Unsupported();
                return false;
            }
            components[size++] = e.Child(part, 2);
            part = e.Child(part, 0);
        }
        while (size)
            if (!OpenNamespace(e, components[--size], finish)) return false;
        return true;
    }

    template <class Context>
    auto NamespaceAlias(Context& e, Cursor name, Cursor target) noexcept -> void
    {
        auto count = e.tree.nodes[target.id].count;
        if (!count || count > 2)
        {
            e.store.Unsupported();
            return;
        }
        Id parent = none;
        if (count == 2)
        {
            parent = QualifierScope(e, e.Child(target, 0));
            if (parent == none) return;
        }
        Id members = NamespaceScope(e, e.Child(target, count - 1), parent);
        if (members == none) return;
        Id id = Declare(e.store, e.tree.Spelling(name), name.begin, Type::Invalid, NameKind::NamespaceAlias);
        if (id != none) e.store.symbols[id].members = members;
    }

    template <class Context>
    auto LookupExpression(Context& e, Cursor& c) noexcept -> Id
    {
        Id scope = none;
        if (e.tree.nodes[c.id].count == 1 && e.GetKind(e.Child(c, 0)) == Kind::QualifiedId)
        {
            auto qualified = e.Child(c, 0);
            if (e.tree.nodes[qualified.id].count != 2)
            {
                e.store.Unsupported();
                return none;
            }
            scope = QualifierScope(e, e.Child(qualified, 0));
            if (scope == none) return none;
            Id owner = e.store.scopes[scope].owner;
            if (owner != none && e.store.active_class != none)
            {
                Type receiver = RecordType(e.store.scopes[e.store.active_class].owner);
                if (!e.store.CheckBase(receiver, RecordType(owner), c.begin, e.End(c))) return none;
            }
            c = e.Child(qualified, 1);
        }
        Id before = e.store.issue_count;
        Id id = scope == none ? e.store.Lookup(e.tree.Spelling(c), e.store.current, c.begin)
                              : e.store.Member(e.tree.Spelling(c), scope, c.begin);
        if (id == none && before == e.store.issue_count) e.Problem(Code::NameLookupUndeclaredIdentifier, c);
        return id;
    }
}
