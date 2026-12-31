/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Subsumption;
export import Semantics.ConceptArguments;
import Semantics.Special;

export namespace luna::sema
{
    // Failed substitution discards its diagnostics and uses. Work already
    // consumed is never refunded, and exhaustion always escapes the probe.
    struct Probe
    {
        Id scope;
        Id scopes;
        Id symbols;
        Id values;
        Id references;
        Id issues;
        Status status;

        auto Begin(Store& s) noexcept -> void
        {
            scope = s.current;
            scopes = s.scope_count;
            symbols = s.symbol_count;
            values = s.value_head;
            references = s.reference_count;
            issues = s.issue_count;
            status = s.status;
            ++s.probing;
        }

        auto Finish(Store& s, bool ok) noexcept -> bool
        {
            --s.probing;
            bool valid = ok && !s.stopped && s.status == status && issues == s.issue_count;
            s.current = scope;
            s.scope_count = scopes;
            s.symbol_count = symbols;
            s.value_head = values;
            s.reference_count = references;
            s.issue_count = issues;
            if (s.status != Status::Limit)
            {
                s.stopped = false;
                s.status = status;
            }
            return valid;
        }
    };

    struct Requirements
    {
        template <class Context>
        auto Parameters(Context& e, Cursor c) noexcept -> bool
        {
            if (!e.store.Step()) return false;
            Id n = e.tree.nodes[c.id].count;
            if (e.GetKind(c) == Kind::ParameterDeclaration)
            {
                if (n != 2) return false;
                Specifiers spec{};
                if (!spec.Read(e, e.Child(c, 0))) return false;
                Cursor name = e.Child(c, 1);
                while (e.GetKind(name) != Kind::DeclaratorId && e.store.Step())
                {
                    Id count = e.tree.nodes[name.id].count;
                    if (count == 1) name = e.Child(name, 0);
                    else if (count == 2 && e.GetKind(e.Child(name, 0)) == Kind::PtrOperator)
                    {
                        if (!spec.Layer(e, e.Child(name, 0))) return false;
                        name = e.Child(name, 1);
                    }
                    else return false;
                }
                if (spec.type == Type::Void) return false;
                return Declare(e.store, e.tree.Spelling(name), name.begin, spec.type, NameKind::Parameter, spec.readonly) != none;
            }
            if (e.GetKind(c) != Kind::ParameterDeclarationClause && e.GetKind(c) != Kind::ParameterDeclarationList) return false;
            for (Id i = 0; i < n; i += 2)
                if (!Parameters(e, e.Child(c, i))) return false;
            return true;
        }

        template <class Context>
        auto Requirement(Context& e, Cursor c) noexcept -> bool
        {
            if (!e.store.Step()) return false;
            Id n = e.tree.nodes[c.id].count;
            auto kind = e.GetKind(c);
            if (kind == Kind::Requirement || kind == Kind::RequirementSeq)
            {
                for (Id i = 0; i < n; ++i)
                    if (!Requirement(e, e.Child(c, i))) return false;
                return true;
            }
            if (kind == Kind::SimpleRequirement && n == 2)
                return e.Evaluate(e.Child(c, 0)).type != Type::Invalid;
            if (kind == Kind::NestedRequirement && n == 3) return Test(e, e.Child(c, 1));
            if (kind == Kind::TypeRequirement && n == 4)
            {
                Id scope = QualifierScope(e, e.Child(c, 1));
                if (scope == none) return false;
                auto name = e.Child(c, 2);
                Id id = e.store.Member(e.tree.Spelling(name), scope, none);
                return id != none && e.store.symbols[id].kind == NameKind::Type
                    && e.store.Accessible(id, e.store.active_class, name.begin, e.End(name));
            }
            if (kind == Kind::CompoundRequirement && n >= 4)
            {
                Id start = e.store.reference_count;
                auto value = e.Evaluate(e.Child(c, 1));
                if (value.type == Type::Invalid) return false;
                for (Id i = 3; i + 1 < n; ++i)
                {
                    auto suffix = e.Child(c, i);
                    if (e.GetKind(suffix) == Kind::NoexceptSpecifier)
                    {
                        if (!NonthrowingCalls(e.store, start)) return false;
                    }
                    else if (e.GetKind(suffix) == Kind::ReturnTypeRequirement)
                    {
                        if (!Named(e, e.Child(suffix, 1), value.GetArgument())) return false;
                    }
                    else return false;
                }
                return true;
            }
            return false;
        }

        template <class Context>
        auto RequiresExpression(Context& e, Cursor c, bool dependent = true) noexcept -> bool
        {
            Probe probe{};
            auto& s = e.store;
            probe.Begin(s);
            Id count = e.tree.nodes[c.id].count;
            bool ok = s.Enter(c.begin, e.End(c));
            if (ok && count == 3) ok = Parameters(e, e.Child(e.Child(c, 1), 1));
            Cursor body = e.Child(c, count - 1);
            if (ok && e.tree.nodes[body.id].count == 3) ok = Requirement(e, e.Child(body, 1));
            else ok = false;
            if (!dependent && (!ok || s.issue_count != probe.issues))
            {
                --s.probing;
                s.current = probe.scope;
                if (s.issue_count == probe.issues) e.Problem(Code::ConstraintInvalidConstraintExpression, c);
                return false;
            }
            return probe.Finish(s, ok);
        }

        template <class Context>
        auto Named(Context& e, Cursor c, Type first = Type::Invalid) noexcept -> bool
        {
            auto& s = e.store;
            Id count = e.tree.nodes[c.id].count;
            if (count != 1 && count != 3 && count != 4) return false;
            auto name = e.Child(c, 0);
            Id id = s.Lookup(e.tree.Spelling(name), s.current, name.begin);
            if (id == none || s.symbols[id].kind != NameKind::Concept) return false;
            if (s.probing >= 32)
            {
                s.status = Status::Limit;
                return false;
            }
            const auto& model = s.symbols[id];
            if (model.type == Type::Invalid) return false;
            ConceptArguments actual{};
            if (first != Type::Invalid) actual.args.types[actual.args.count++] = first;
            Id issues = s.issue_count;
            if (count == 4 && !actual.Append(e, e.Child(c, 2)))
            {
                if (s.issue_count == issues) e.Problem(Code::ConstraintInvalidConceptArgument, c);
                return false;
            }
            Probe binding{};
            binding.Begin(s);
            Id active = s.active_class;
            bool frozen = s.const_method;
            s.current = model.scope;
            s.active_class = none;
            s.const_method = false;
            bool bound = s.Enter(model.point, e.End(model.body)) && actual.Bind(e, model.template_head)
                && actual.index == actual.args.count;
            if (!bound) e.Problem(Code::ConstraintInvalidConceptArgument, c);
            bool result = bound && Test(e, model.body);
            if (s.issue_count == binding.issues && !s.stopped) result = binding.Finish(s, result);
            else
            {
                --s.probing;
                s.current = binding.scope;
            }
            s.active_class = active;
            s.const_method = frozen;
            s.Refer(name.begin, e.End(name), id);
            return result;
        }

        template <class Context>
        auto Test(Context& e, Cursor c) noexcept -> bool
        {
            while (e.store.Step())
            {
                Id n = e.tree.nodes[c.id].count;
                auto kind = e.GetKind(c);
                if (kind == Kind::RequiresExpression) return RequiresExpression(e, c);
                if (kind == Kind::IdExpression)
                {
                    Cursor target = c;
                    while (e.tree.nodes[target.id].count == 1 && e.store.Step()) target = e.Child(target, 0);
                    if (e.GetKind(target) == Kind::SimpleTemplateId) return Named(e, target);
                }
                if (kind == Kind::SimpleTemplateId) return Named(e, c);
                if (kind == Kind::RequiresClause && n == 2)
                {
                    c = e.Child(c, 1);
                    continue;
                }
                if (n == 3 && e.Is(e.Child(c, 0), text("(")))
                {
                    c = e.Child(c, 1);
                    continue;
                }
                if (n == 3 && e.Is(e.Child(c, 1), text("&&"))) return Test(e, e.Child(c, 0)) && Test(e, e.Child(c, 2));
                if (n == 3 && e.Is(e.Child(c, 1), text("||"))) return Test(e, e.Child(c, 0)) || Test(e, e.Child(c, 2));
                if (n == 1 && kind != Kind::BooleanLiteral && kind != Kind::IdExpression && kind != Kind::IntegerLiteral)
                {
                    c = e.Child(c, 0);
                    continue;
                }
                auto value = e.Evaluate(c);
                if (value.type != Type::Bool)
                {
                    if (value.type != Type::Invalid) e.Problem(Code::ConstraintAtomicConstraintNotBool, c);
                    return false;
                }
                auto folded = FoldBound(e.store, e.tree, c);
                if (!folded.known) e.Problem(Code::ConstraintInvalidConstraintExpression, c);
                return folded.known && folded.value;
            }
            return false;
        }

        template <class Context>
        auto Trailing(Context& e, Cursor fn, Cursor clause) noexcept -> bool
        {
            Cursor decl = e.Child(fn, 1);
            while (e.store.Step())
            {
                Id n = e.tree.nodes[decl.id].count;
                if (n == 2 && e.GetKind(e.Child(decl, 1)) == Kind::ParametersAndQualifiers)
                    return Parameters(e, e.Child(e.Child(decl, 1), 1)) && Test(e, clause);
                if (n == 1 || n == 2) decl = e.Child(decl, n - 1);
                else return false;
            }
            return false;
        }

        template <class Context>
        auto Filter(Context& e, Id head, Id point, const Signature& args, Type supplied, Candidates& candidates) noexcept -> void
        {
            auto& s = e.store;
            for (Id i = head; i != none && s.Step(); i = s.NextCandidate(i, point))
            {
                auto& fn = s.symbols[i];
                if (fn.kind != NameKind::Function) return;
                if (s.signatures[fn.signature].constraint == none) continue;
                Signature sig{};
                Type arg = Type::Invalid;
                if (!Specialize(s, s.signatures[fn.signature], args, sig, arg, supplied) || !Viable(s, sig, args)) continue;
                if (s.probing >= 32)
                {
                    s.status = Status::Limit;
                    return;
                }
                Probe probe{};
                probe.Begin(s);
                const auto& alias = s.symbols[fn.pattern];
                s.current = fn.scope;
                bool ok = s.Enter(alias.point, e.End(fn.body))
                    && Declare(s, alias.name, alias.point, GetObject(arg), NameKind::Type, Constant(arg)) != none
                    && (fn.template_head.id == none || Named(e, fn.template_head, arg))
                    && (fn.constraint.id == none || Test(e, fn.constraint))
                    && (fn.trailing.id == none || Trailing(e, fn.body, fn.trailing));
                if (probe.Finish(s, ok))
                {
                    if (candidates.count == 64)
                    {
                        s.status = Status::Limit;
                        return;
                    }
                    candidates.accepted[candidates.count++] = i;
                }
            }
            Subsumption order{};
            for (Id i = 0; i < candidates.count && s.Step(); ++i)
            {
                for (Id j = 0; j < candidates.count && s.Step(); ++j)
                {
                    if (i == j || candidates.accepted[j] == none) continue;
                    if (order.Stronger(e, candidates.accepted[j], candidates.accepted[i]))
                    {
                        candidates.accepted[i] = none;
                        break;
                    }
                }
            }
        }

        template <class Context>
        auto Evaluate(Context& e, Cursor c) noexcept -> Value
        {
            bool ok = e.GetKind(c) == Kind::RequiresExpression ? RequiresExpression(e, c, e.store.probing != 0) : Test(e, c);
            Type key = e.store.InternValue(Type::Bool, ok ? 1 : 0);
            if (key == Type::Invalid) return Value{};
            e.store.Refer(c.begin, e.End(c), RecordId(key));
            return Value{Type::Bool};
        }
    };
}
