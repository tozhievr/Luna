/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Arrays;
import Semantics.Defaults;

export namespace luna::sema
{
    auto FunctionAttributes(Expressions& e, Cursor c) noexcept -> Id
    {
        if (!e.tree.nodes[c.id].count) return 0;
        auto attributes = e.Child(c, 0);
        if (e.GetKind(attributes) != Kind::AttributeSpecifierSeq) return 0;
        if (e.Is(attributes, text("[[nodiscard]]"))) return 1;
        return 0;
    }

    struct Declarator
    {
        Cursor name;
        Cursor parameters;
        Id symbol;
        Id target;
        Shape shape;
        Specifiers declared;
        Signature signature{};
        Cursor names[parameter_limit];
        Cursor defaults[parameter_limit];

        auto Read(Expressions& e, Cursor c, const Specifiers& spec) noexcept -> bool
        {
            declared = spec;
            target = none;
            shape.rank = 0;
            parameters.id = none;
            signature.count = 0;
            signature.defaults = 0;
            signature.throwing_defaults = 0;
            signature.method_const = false;
            signature.ref = RefQualifier::Unqualified;
            signature.generic = false;
            while (c.id != none && e.store.Step())
            {
                const auto& node = e.tree.nodes[c.id];
                if (node.kind == Kind::Declarator && node.count == 3
                    && e.GetKind(e.Child(c, 1)) == Kind::ParametersAndQualifiers
                    && e.GetKind(e.Child(c, 2)) == Kind::TrailingReturnType)
                {
                    if (parameters.id != none || declared.type != Type::Auto || shape.rank) return false;
                    auto trailing = e.Child(c, 2);
                    Specifiers result{};
                    if (e.tree.nodes[trailing.id].count != 2
                        || !result.Read(e, e.Child(trailing, 1))) return false;
                    declared.type = result.type;
                    declared.readonly = result.readonly;
                    parameters = e.Child(c, 1);
                    c = e.Child(c, 0);
                    continue;
                }
                if (node.kind == Kind::PtrDeclarator && node.count == 2 && e.GetKind(e.Child(c, 0)) == Kind::PtrOperator)
                {
                    if (!declared.Layer(e, e.Child(c, 0))) return false;
                    c = e.Child(c, 1);
                    continue;
                }
                if (node.kind == Kind::NoptrDeclarator && node.count >= 3)
                {
                    if (parameters.id != none || !shape.Push(e, c)) return false;
                    c = e.Child(c, 0);
                    continue;
                }
                if (node.kind == Kind::DeclaratorId)
                {
                    name = c;
                    if (node.count == 1)
                    {
                        Cursor id = e.Child(c, 0);
                        if (e.GetKind(id) == Kind::IdExpression && e.tree.nodes[id.id].count == 1
                            && e.GetKind(e.Child(id, 0)) == Kind::QualifiedId)
                        {
                            auto qualified = e.Child(id, 0);
                            if (parameters.id == none || e.tree.nodes[qualified.id].count != 2) return false;
                            target = QualifierScope(e, e.Child(qualified, 0));
                            if (target == none) return false;
                            name = e.Child(qualified, 1);
                        }
                    }
                    return true;
                }
                if (node.count == 2 && node.kind == Kind::NoptrDeclarator
                    && e.GetKind(e.Child(c, 1)) == Kind::ParametersAndQualifiers)
                {
                    if (parameters.id != none || shape.rank) return false;
                    parameters = e.Child(c, 1);
                }
                else if (node.count != 1) return false;
                c = e.Child(c, 0);
            }
            return false;
        }

        auto Collect(Expressions& e, Cursor c) noexcept -> bool
        {
            if (!e.store.Step()) return false;
            auto count = e.tree.nodes[c.id].count;
            if (e.GetKind(c) == Kind::ParameterDeclaration)
            {
                bool has_default = count >= 3 && e.Is(e.Child(c, count - 2), text("="));
                if (has_default) count -= 2;
                if (!count || count > 2) return false;
                if (signature.count >= parameter_limit)
                {
                    e.store.status = Status::Limit;
                    return false;
                }
                Specifiers spec{};
                if (!spec.Read(e, e.Child(c, 0)) || spec.type == Type::Auto) return false;
                Id i = signature.count++;
                names[i] = Cursor{};
                defaults[i] = Cursor{};
                if (has_default)
                {
                    defaults[i] = e.Child(c, count + 1);
                    signature.defaults |= 1u << i;
                }
                if (count == 2)
                {
                    Cursor part = e.Child(c, 1);
                    Id bound = 0;
                    while (e.store.Step())
                    {
                        if (e.GetKind(part) == Kind::DeclaratorId)
                        {
                            names[i] = part;
                            break;
                        }
                        if (e.GetKind(part) == Kind::NoptrAbstractDeclarator)
                        {
                            if (!ArrayBound(e, part, 0, bound)) return false;
                            break;
                        }
                        if (e.GetKind(part) == Kind::PtrOperator)
                        {
                            if (!spec.Layer(e, part)) return false;
                            break;
                        }
                        if (e.GetKind(part) == Kind::NoptrDeclarator && e.tree.nodes[part.id].count >= 3)
                        {
                            if (!ArrayBound(e, part, 1, bound)) return false;
                            part = e.Child(part, 0);
                            continue;
                        }
                        if ((e.GetKind(part) == Kind::PtrDeclarator || e.GetKind(part) == Kind::PtrAbstractDeclarator)
                            && e.tree.nodes[part.id].count == 2)
                        {
                            if (!spec.Layer(e, e.Child(part, 0))) return false;
                            part = e.Child(part, 1);
                            continue;
                        }
                        if (e.tree.nodes[part.id].count != 1) return false;
                        part = e.Child(part, 0);
                    }
                    if (bound)
                    {
                        spec.type = AdjustedArray(e, part, spec.type, spec.readonly);
                        if (spec.type == Type::Invalid) return false;
                        spec.readonly = false;
                    }
                }
                signature.types[i] = spec.type;
                constants[i] = spec.readonly;
                return true;
            }
            if (e.GetKind(c) != Kind::ParameterDeclarationList && e.GetKind(c) != Kind::ParameterDeclarationClause)
                return false;
            for (Id i = 0; i < count; ++i)
            {
                auto part = e.Child(c, i);
                if (!e.Is(part, text(",")) && !Collect(e, part)) return false;
            }
            return true;
        }

        bool constants[parameter_limit];

        auto Install(Expressions& e, bool definition, Id finish) noexcept -> bool
        {
            if (parameters.id == none) return false;
            Id parts = e.tree.nodes[parameters.id].count;
            Cursor clause{};
            if (parts > 3 && e.GetKind(e.Child(parameters, parts - 1)) == Kind::NoexceptSpecifier)
                clause = e.Child(parameters, --parts);
            if (parts > 3 && e.GetKind(e.Child(parameters, parts - 1)) == Kind::RefQualifier)
            {
                if (e.store.scopes[e.store.current].owner == none) return false;
                signature.ref = e.Is(e.Child(parameters, --parts), text("&")) ? RefQualifier::Lvalue : RefQualifier::Rvalue;
            }
            if (parts == 4 && e.store.scopes[e.store.current].owner != none && e.Is(e.Child(parameters, 3), text("const")))
                signature.method_const = true;
            else if (parts != 3) return false;
            if (!Collect(e, e.Child(parameters, 1))) return false;
            if (signature.count == 1 && !signature.defaults && signature.types[0] == Type::Void && names[0].id == none)
                signature.count = 0;
            for (Id i = 0; i < signature.count; ++i)
                if (signature.types[i] == Type::Void)
                {
                    e.Problem(Code::TypeSystemInvalidVoidType, parameters);
                    return false;
                }
            if (target != none)
            {
                auto& s = e.store;
                if (s.current != target || !definition) return false;
                Id id = s.Local(e.tree.Spelling(name), target, name.begin);
                while (id != none && s.Step())
                {
                    const auto& entry = s.symbols[id];
                    if (entry.kind == NameKind::Function && signature.Same(s.signatures[entry.signature])) break;
                    id = entry.overload;
                }
                if (id == none)
                {
                    Id owner = s.scopes[target].owner;
                    if (owner != none) e.Problem(Code::NameLookupUnknownMember, name, s.symbols[owner].type);
                    else e.Problem(Code::NameLookupUndeclaredIdentifier, name);
                    return false;
                }
                // An out-of-class definition may add ordinary defaults but
                // cannot turn an existing constructor into a special member.
                if (signature.defaults && s.scopes[target].owner != none)
                {
                    Id owner = s.scopes[target].owner;
                    if (e.Is(name, s.symbols[owner].name))
                    {
                        const auto& prior = s.signatures[s.symbols[id].signature];
                        Signature merged = signature;
                        merged.defaults |= prior.defaults;
                        Type self = RecordType(owner);
                        if ((!prior.AcceptsCount(0) && merged.AcceptsCount(0))
                            || (!SelfParameter(prior, self) && SelfParameter(merged, self)))
                            e.Problem(Code::FunctionInvalidDefaultArgument, name);
                    }
                }
                s.Refer(name.begin, e.End(name), id);
            }
            Type result = declared.type;
            symbol = GetFunction(e.store, e.tree.Spelling(name), name.begin, result, signature, definition);
            if (!e.store.Enter(parameters.begin, finish)) return false;
            for (Id i = 0; i < signature.count; ++i)
                if (names[i].id != none)
                    Declare(e.store, e.tree.Spelling(names[i]), names[i].begin, signature.types[i],
                            NameKind::Parameter, constants[i]);
            if (symbol == none) return true;
            auto& fn = e.store.symbols[symbol];
            auto& merged = e.store.signatures[fn.signature];
            for (Id i = 0; i < signature.count; ++i)
                if (defaults[i].id != none)
                    DefaultArgument(e, defaults[i], signature.types[i], merged, i);
            bool safe = false;
            if (clause.id != none)
            {
                Id n = e.tree.nodes[clause.id].count;
                if (n == 1) safe = true;
                else if (n == 4)
                {
                    Cursor argument = e.Child(clause, 2);
                    auto value = e.Evaluate(argument);
                    auto flag = FoldBound(e.store, e.tree, argument);
                    if (value.type == Type::Invalid) return true;
                    if (!flag.known || !Integral(value.type) || (flag.value != 0 && flag.value != 1))
                    {
                        e.Problem(Code::FunctionInvalidNoexcept, argument);
                        return true;
                    }
                    safe = flag.value != 0;
                }
                else return false;
            }
            else if (fn.name.size() && fn.name[0] == '~')
            {
                Id owner = e.store.scopes[fn.scope].owner;
                if (owner != none) safe = e.store.symbols[owner].implicit_nonthrowing;
            }
            if (fn.point == name.begin)
            {
                fn.constexpr_function = declared.required_constant;
                fn.exception_specified = clause.id != none;
                fn.nonthrowing = safe;
            }
            else if (fn.constexpr_function != declared.required_constant)
                e.store.Report(Code::DeclarationInvalidConstexpr, name.begin, e.End(name), symbol);
            else if (fn.nonthrowing != safe || (fn.name.size() && fn.name[0] == '~'
                && fn.exception_specified != (clause.id != none)))
                e.store.Report(Code::FunctionInconsistentNoexcept, name.begin, e.End(name), symbol);
            return true;
        }
    };

}
