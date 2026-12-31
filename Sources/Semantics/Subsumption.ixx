/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Specifiers;

export namespace luna::sema
{
    // A disjunction of conjunctions of atomic constraints. Use physical
    // occurrences, since identical spelling need not imply atomic identity.
    struct NormalForm
    {
        Id terms[64];
        Id count = 0;

        auto Implies(const NormalForm& other) const noexcept -> bool
        {
            for (Id i = 0; i < count; ++i)
            {
                bool found = false;
                for (Id j = 0; j < other.count; ++j)
                    if ((terms[i] & other.terms[j]) == other.terms[j]) found = true;
                if (!found) return false;
            }
            return true;
        }
    };

    struct Subsumption
    {
        Id atoms[32];
        Id count = 0;

        auto Combine(Store& s, NormalForm& form, Id start, Id middle) noexcept -> bool
        {
            NormalForm product{};
            for (Id i = start; i < middle; ++i)
                for (Id j = middle; j < form.count; ++j)
                {
                    if (!s.Step()) return false;
                    Id term = form.terms[i] | form.terms[j];
                    bool known = false;
                    for (Id k = 0; k < product.count; ++k)
                        if (product.terms[k] == term) known = true;
                    if (known) continue;
                    if (start + product.count == 64)
                    {
                        s.status = Status::Limit;
                        return false;
                    }
                    product.terms[product.count++] = term;
                }
            form.count = start;
            for (Id i = 0; i < product.count; ++i) form.terms[form.count++] = product.terms[i];
            return true;
        }

        template <class Context>
        auto Expand(Context& e, NormalForm& form, Cursor c, Text parameter, Id scope, Id level) noexcept -> bool
        {
            auto& s = e.store;
            if (level >= 64)
            {
                s.status = Status::Limit;
                return false;
            }
            while (s.Step())
            {
                auto kind = e.GetKind(c);
                Id n = e.tree.nodes[c.id].count;
                if (kind == Kind::RequiresClause || (n == 3 && e.Is(e.Child(c, 0), text("("))))
                {
                    c = e.Child(c, 1);
                    continue;
                }
                if (n == 3 && (e.Is(e.Child(c, 1), text("&&")) || e.Is(e.Child(c, 1), text("||"))))
                {
                    Id start = form.count;
                    if (!Expand(e, form, e.Child(c, 0), parameter, scope, level + 1)) return false;
                    Id middle = form.count;
                    if (!Expand(e, form, e.Child(c, 2), parameter, scope, level + 1)) return false;
                    return e.Is(e.Child(c, 1), text("||")) || Combine(s, form, start, middle);
                }
                // Expand a named concept only for the identity parameter mapping.
                if ((kind == Kind::TypeConstraint && n == 1)
                    || (kind == Kind::SimpleTemplateId && n == 4 && e.Is(e.Child(c, 2), parameter)))
                {
                    auto name = e.Child(c, 0);
                    Id id = s.Lookup(e.tree.Spelling(name), scope, name.begin);
                    if (id == none || s.symbols[id].kind != NameKind::Concept) return false;
                    const auto& model = s.symbols[id];
                    Cursor param = model.template_head;
                    while (e.tree.nodes[param.id].count == 1 && e.GetKind(param) != Kind::TypeParameter)
                        param = e.Child(param, 0);
                    if (e.GetKind(param) != Kind::TypeParameter) return false;
                    Text mapped{};
                    if (e.tree.nodes[param.id].count == 2) mapped = e.tree.Spelling(e.Child(param, 1));
                    return Expand(e, form, model.body, mapped, model.scope, level + 1);
                }
                if (n == 1)
                {
                    c = e.Child(c, 0);
                    continue;
                }
                Id i = 0;
                while (i < count && atoms[i] != c.begin) ++i;
                if (i == 32 || form.count == 64)
                {
                    s.status = Status::Limit;
                    return false;
                }
                if (i == count) atoms[count++] = c.begin;
                form.terms[form.count++] = 1u << i;
                return true;
            }
            return false;
        }

        template <class Context>
        auto Normalize(Context& e, NormalForm& form, const Declaration& fn) noexcept -> bool
        {
            Cursor clauses[3] = {fn.template_head, fn.constraint, fn.trailing};
            for (Id i = 0; i < 3; ++i)
            {
                if (clauses[i].id == none) continue;
                Id middle = form.count;
                if (!Expand(e, form, clauses[i], e.store.symbols[fn.pattern].name, fn.scope, 0)) return false;
                if (middle && !Combine(e.store, form, 0, middle)) return false;
            }
            return form.count != 0;
        }

        template <class Context>
        auto Stronger(Context& e, Id left, Id right) noexcept -> bool
        {
            const auto& a = e.store.symbols[left];
            const auto& b = e.store.symbols[right];
            const auto& x = e.store.signatures[a.signature];
            const auto& y = e.store.signatures[b.signature];
            if (x.count != y.count) return false;
            for (Id i = 0; i < x.count; ++i)
                if (x.types[i] != y.types[i]) return false;
            NormalForm first{};
            NormalForm second{};
            count = 0;
            return Normalize(e, first, a) && Normalize(e, second, b)
                && first.Implies(second) && !second.Implies(first);
        }
    };
}
