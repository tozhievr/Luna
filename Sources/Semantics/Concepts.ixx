/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Templates;

export namespace luna::sema
{
    struct ConceptParameters
    {
        Cursor names[parameter_limit];
        Cursor value_types[parameter_limit];
        Id count = 0;

        auto Check(Expressions& e, Cursor c) noexcept -> bool
        {
            if (!e.store.Step()) return false;
            Id n = e.tree.nodes[c.id].count;
            if (e.GetKind(c) == Kind::TemplateParameterList || e.GetKind(c) == Kind::TemplateParameter)
            {
                for (Id i = 0; i < n; i += 2)
                    if (!Check(e, e.Child(c, i))) return false;
                return true;
            }
            if (e.GetKind(c) == Kind::TypeParameter && n && e.GetKind(e.Child(c, 0)) == Kind::TypeConstraint)
            {
                e.Problem(Code::ConstraintInvalidConceptDeclaration, c);
                return false;
            }
            ConceptParameter param{};
            if (!param.Read(e, c))
            {
                e.store.Unsupported();
                return false;
            }
            if (count == parameter_limit)
            {
                e.store.status = Status::Limit;
                return false;
            }
            Cursor name = param.name;
            if (name.id != none)
            {
                for (Id i = 0; i < count; ++i)
                    if (names[i].id != none && e.Is(name, e.tree.Spelling(names[i])))
                    {
                        e.Problem(Code::TemplateDuplicateTemplateParameter, name);
                        return false;
                    }
            }
            value_types[count] = param.value_type;
            names[count++] = name;
            return true;
        }

        // Both sides of a conjunction or disjunction must be well-formed
        // even when satisfaction would short-circuit at the first operand.
        auto Validate(Expressions& e, Cursor c) const noexcept -> void
        {
            while (e.store.Step())
            {
                Id n = e.tree.nodes[c.id].count;
                auto kind = e.GetKind(c);
                if (kind == Kind::RequiresExpression || kind == Kind::SimpleTemplateId) return;
                if (kind == Kind::IdExpression)
                {
                    Cursor token = c;
                    while (e.tree.nodes[token.id].count == 1 && e.store.Step()) token = e.Child(token, 0);
                    if (e.GetKind(token) != Kind::Token) return;
                    for (Id i = 0; i < count; ++i)
                    {
                        if (names[i].id == none || !e.Is(c, e.tree.Spelling(names[i]))) continue;
                        if (value_types[i].id == none)
                            e.Problem(Code::ConstraintInvalidConstraintExpression, c);
                        else if (e.Is(value_types[i], text("int")) || e.Is(value_types[i], text("unsigned"))
                            || e.Is(value_types[i], text("long")) || e.Is(value_types[i], text("short"))
                            || e.Is(value_types[i], text("char")) || e.Is(value_types[i], text("signed")))
                            e.Problem(Code::ConstraintAtomicConstraintNotBool, c);
                        return;
                    }
                    auto value = e.Evaluate(c);
                    if (value.type != Type::Invalid && value.type != Type::Bool)
                        e.Problem(Code::ConstraintAtomicConstraintNotBool, c);
                    return;
                }
                if (kind == Kind::IntegerLiteral || kind == Kind::FloatingPointLiteral
                    || kind == Kind::CharacterLiteral || kind == Kind::PointerLiteral)
                {
                    e.Problem(Code::ConstraintAtomicConstraintNotBool, c);
                    return;
                }
                if (n == 3 && (e.Is(e.Child(c, 1), text("&&")) || e.Is(e.Child(c, 1), text("||"))))
                {
                    Validate(e, e.Child(c, 0));
                    c = e.Child(c, 2);
                }
                else if (n == 3 && e.Is(e.Child(c, 0), text("("))) c = e.Child(c, 1);
                else if (n == 1) c = e.Child(c, 0);
                else return;
            }
        }
    };

    auto ConceptDefinition(Expressions& e, Cursor c) noexcept -> bool
    {
        if (e.tree.nodes[c.id].count != 2) return false;
        Cursor def = e.Child(c, 1);
        if (e.GetKind(def) != Kind::ConceptDefinition || e.tree.nodes[def.id].count != 5) return false;
        Cursor head = e.Child(c, 0);
        Cursor name = e.Child(def, 1);
        auto& s = e.store;
        if (e.tree.nodes[head.id].count != 4)
        {
            e.Problem(Code::ConstraintInvalidConceptDeclaration, def);
            return true;
        }
        if (s.Local(e.tree.Spelling(name), s.current, name.begin) != none)
        {
            e.Problem(Code::ConstraintConceptRedefinition, name);
            return true;
        }
        ConceptParameters parameters;
        parameters.count = 0;
        if (!parameters.Check(e, e.Child(head, 2))) return true;
        Id before = s.issue_count;
        parameters.Validate(e, e.Child(def, 3));
        Type result = before == s.issue_count ? Type::Bool : Type::Invalid;
        Id id = Declare(s, e.tree.Spelling(name), name.begin, result, NameKind::Concept);
        if (id != none)
        {
            s.symbols[id].template_head = e.Child(head, 2);
            s.symbols[id].body = e.Child(def, 3);
        }
        return true;
    }
}
