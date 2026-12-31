/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Records;

export namespace luna::sema
{
    // Unqualified value names that cannot depend on a template argument
    // must already be visible in the definition context.
    struct TemplateNames
    {
        Cursor body;
        Cursor params;

        auto Declares(Expressions& e, Cursor c, Text name, Id point, bool members) noexcept -> bool
        {
            if (!e.store.Step()) return false;
            Kind k = e.GetKind(c);
            if (members && (k == Kind::FunctionBody || k == Kind::ParameterDeclarationClause)) return false;
            if (k == Kind::DeclaratorId) return (members || c.begin < point) && e.Is(c, name);
            Id count = e.tree.nodes[c.id].count;
            if (k == Kind::TypeParameter && count >= 2) return e.Is(e.Child(c, 1), name);
            for (Id i = 0; i < count; ++i)
                if (Declares(e, e.Child(c, i), name, point, members)) return true;
            return false;
        }

        auto Visit(Expressions& e, Cursor c, Cursor function) noexcept -> void
        {
            if (!e.store.Step()) return;
            Kind k = e.GetKind(c);
            if (k == Kind::FunctionDefinition) function = c;
            if (k == Kind::DeclaratorId || k == Kind::NestedNameSpecifier || k == Kind::QualifiedId
                || k == Kind::SimpleTemplateId || k == Kind::TypeId) return;
            Id count = e.tree.nodes[c.id].count;
            if (k == Kind::FunctionCallExpression && count == 3
                && e.Is(e.Child(c, 0), text("__builtin_trap"))) return;
            if (k == Kind::IdExpression && function.id != none)
            {
                Cursor token = c;
                while (e.tree.nodes[token.id].count == 1) token = e.Child(token, 0);
                if (e.GetKind(token) != Kind::Token) return;
                auto spelling = e.tree.Spelling(token);
                if (Declares(e, function, spelling, c.begin, false) || Declares(e, body, spelling, c.begin, true)
                    || Declares(e, params, spelling, c.begin, true)) return;
                if (e.store.Lookup(spelling, e.store.current, c.begin) == none)
                    e.Problem(Code::NameLookupUndeclaredIdentifier, c);
                return;
            }
            // The object expression is looked up independently from the selected member.
            if (k == Kind::ClassMemberAccessExpression) count = 1;
            for (Id i = 0; i < count; ++i)
            {
                // A call with dependent arguments may find a function by ADL.
                if (k == Kind::FunctionCallExpression && count == 4 && !i) continue;
                Visit(e, e.Child(c, i), function);
            }
        }

        auto Check(Expressions& e, Cursor definition, Cursor parameters) noexcept -> void
        {
            body = definition;
            params = parameters;
            auto head = e.Child(body, 0);
            for (Id i = 0; i < e.tree.nodes[head.id].count; ++i)
                if (e.GetKind(e.Child(head, i)) == Kind::BaseClause) return;
            Visit(e, body, Cursor{});
        }
    };
}
