/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.TemplateValues;
export import Semantics.Partials;
import Semantics.TemplateNames;

export namespace luna::sema
{
    struct ClassParameters
    {
        Cursor names[parameter_limit];
        Cursor defaults[parameter_limit];
        Cursor value_types[parameter_limit];
        Cursor constraints[parameter_limit];
        Id count = 0;

        auto Read(Expressions& e, Cursor c) noexcept -> bool
        {
            if (!e.store.Step()) return false;
            Id n = e.tree.nodes[c.id].count;
            if (e.GetKind(c) == Kind::TemplateParameterList)
            {
                for (Id i = 0; i < n; i += 2)
                    if (!Read(e, e.Child(c, i))) return false;
                return true;
            }
            if (e.GetKind(c) == Kind::TemplateParameter && n == 1) return Read(e, e.Child(c, 0));
            bool numeric = e.GetKind(c) == Kind::ParameterDeclaration;
            if ((!numeric && e.GetKind(c) != Kind::TypeParameter) || (n != 2 && n != 4)) return false;
            if (count == parameter_limit)
            {
                e.store.status = Status::Limit;
                return false;
            }
            Cursor name = e.Child(c, 1);
            value_types[count] = Cursor{};
            constraints[count] = Cursor{};
            if (e.GetKind(e.Child(c, 0)) == Kind::TypeConstraint) constraints[count] = e.Child(c, 0);
            if (numeric)
            {
                value_types[count] = c;
                while (e.store.Step())
                {
                    Id parts = e.tree.nodes[name.id].count;
                    if (parts == 1) name = e.Child(name, 0);
                    else if (parts == 2 && e.GetKind(e.Child(name, 0)) == Kind::PtrOperator)
                        name = e.Child(name, 1);
                    else break;
                }
                if (e.GetKind(name) != Kind::Token) return false;
            }
            for (Id i = 0; i < count; ++i)
                if (e.Is(name, e.tree.Spelling(names[i])))
                {
                    e.Problem(Code::TemplateDuplicateTemplateParameter, name);
                    return false;
                }
            names[count] = name;
            defaults[count] = Cursor{};
            if (n == 4) defaults[count] = e.Child(c, 3);
            else if (count && defaults[count - 1].id != none)
            {
                e.Problem(Code::TemplateInvalidTemplateParameter, name);
                return false;
            }
            ++count;
            return true;
        }
    };

    // An array argument must preserve both its element and its extent.
    // Do not decay to a pointer when matching a partial specialization.
    auto ArrayArgument(Expressions& e, Cursor c, Type& out) noexcept -> bool
    {
        auto& store = e.store;
        Specifiers element{};
        if (!element.Read(e, e.Child(c, 0))) return false;
        auto array = e.Child(c, 1);
        while (e.tree.nodes[array.id].count == 1) array = e.Child(array, 0);
        if (e.GetKind(array) != Kind::NoptrAbstractDeclarator || e.tree.nodes[array.id].count != 3
            || !e.Is(e.Child(array, 0), text("[")) || !e.Is(e.Child(array, 2), text("]"))) return false;
        Cursor bound = e.Child(array, 1);
        auto name = e.tree.Spelling(bound);
        Id id = store.Lookup(name, store.current, bound.begin);
        Type size = Type::Invalid;
        if (id != none && store.symbols[id].kind == NameKind::Parameter
            && Base(store.symbols[id].type) == Type::Dependent) size = store.symbols[id].type;
        else
        {
            auto value = e.Evaluate(bound);
            auto number = FoldBound(store, e.tree, bound);
            if (!Integral(value.type) || !number.known) return false;
            if (number.value <= 0)
            {
                e.Problem(Code::TypeSystemNonPositiveArrayBound, bound);
                return false;
            }
            size = store.InternValue(e.long32 ? Type::ULongLong : Type::ULong, number.value);
            if (size == Type::Invalid) return false;
        }
        Type item = element.type;
        if (element.readonly) item = static_cast<Type>(Bits(item) | Qualifier(Depth(item)));
        // Canonicalize array arguments in the session's value pool. The
        // Array tag keeps them distinct from integral non-type arguments.
        for (Id i = store.value_head; i != none; i = store.symbols[i].previous)
        {
            if (!store.Step()) return false;
            const auto& slot = store.symbols[i];
            if (slot.type == Type::Array && slot.element_type == item && slot.argument == size)
            {
                out = static_cast<Type>((static_cast<unsigned long long>(i) << 32) | Bits(Type::Array));
                return true;
            }
        }
        if (store.symbol_count == store.symbols.size())
        {
            store.status = Status::Limit;
            return false;
        }
        Id index = store.symbol_count++;
        Declaration slot{};
        slot.type = Type::Array;
        slot.kind = NameKind::TemplateValue;
        slot.element_type = item;
        slot.argument = size;
        slot.previous = store.value_head;
        store.symbols[index] = slot;
        store.value_head = index;
        out = static_cast<Type>((static_cast<unsigned long long>(index) << 32) | Bits(Type::Array));
        return true;
    }

    auto ClassArguments(Expressions& e, Cursor c, Signature& args) noexcept -> bool
    {
        if (!e.store.Step()) return false;
        Id n = e.tree.nodes[c.id].count;
        if (e.GetKind(c) == Kind::TemplateArgumentList)
        {
            for (Id i = 0; i < n; i += 2)
                if (!ClassArguments(e, e.Child(c, i), args)) return false;
            return true;
        }
        if (e.GetKind(c) == Kind::TemplateArgument && n == 1) c = e.Child(c, 0);
        if (args.count == parameter_limit)
        {
            e.store.status = Status::Limit;
            return false;
        }
        if (e.GetKind(c) != Kind::TypeId)
        {
            Type value = ValueArgument(e, c);
            if (value == Type::Invalid) return false;
            args.types[args.count++] = value;
            return true;
        }
        if (e.tree.nodes[c.id].count == 2)
        {
            auto part = e.Child(c, 1);
            while (e.tree.nodes[part.id].count == 1) part = e.Child(part, 0);
            if (e.GetKind(part) == Kind::NoptrAbstractDeclarator)
            {
                Type array = Type::Invalid;
                if (!ArrayArgument(e, c, array)) return false;
                args.types[args.count++] = array;
                return true;
            }
        }
        Specifiers spec{};
        if (!spec.Read(e, c)) return false;
        Type type = spec.type;
        if (spec.readonly) type = static_cast<Type>(Bits(type) | Qualifier(Depth(type)));
        args.types[args.count++] = type;
        return true;
    }

    // Use the same converted value in a partial specialization and in its
    // lookup key. Earlier type parameters may determine the declared type.
    auto NormalizePattern(Expressions& e, const ClassParameters& params, Signature& pattern, Cursor use) noexcept -> bool
    {
        auto& s = e.store;
        for (Id i = 0; i < params.count; ++i)
        {
            Type& arg = pattern.types[i];
            Cursor parameter = params.value_types[i];
            if (parameter.id == none)
            {
                Cursor name = params.names[i];
                if (Declare(s, e.tree.Spelling(name), name.begin, GetObject(arg), NameKind::Type, Constant(arg)) == none)
                    return false;
            }
            else if (Base(arg) == Type::TemplateValue && !NormalizeValue(e, parameter, use, arg)) return false;
        }
        return true;
    }

    auto DeclarePartial(Expressions& e, Cursor use, Cursor params, Cursor body, ClassParameters& list) noexcept -> bool
    {
        if (e.tree.nodes[use.id].count != 4) return false;
        auto& s = e.store;
        Cursor name = e.Child(use, 0);
        Id id = s.Local(e.tree.Spelling(name), s.current, name.begin);
        if (id == none || s.symbols[id].kind != NameKind::ClassTemplate)
        {
            e.Problem(Code::TemplateInvalidPartialSpecialization, use);
            return true;
        }
        auto& primary = s.symbols[id];
        if (!s.Enter(params.begin, e.End(body))) return false;
        for (Id i = 0; i < list.count; ++i)
        {
            if (list.defaults[i].id != none) e.Problem(Code::TemplateInvalidTemplateParameter, list.names[i]);
            NameKind kind = list.value_types[i].id == none ? NameKind::Type : NameKind::Parameter;
            Declare(s, e.tree.Spelling(list.names[i]), list.names[i].begin, ParameterType(i), kind);
        }
        Signature pattern{};
        bool ok = ClassArguments(e, e.Child(use, 2), pattern);
        s.Leave();
        if (!ok) return false;
        ClassParameters original;
        original.count = 0;
        if (!original.Read(e, primary.template_head)) return false;
        if (pattern.count != original.count)
        {
            e.Problem(Code::TemplateTemplateArityMismatch, use);
            return true;
        }
        for (Id i = 0; i < pattern.count; ++i)
            if (Base(pattern.types[i]) == Type::TemplateValue)
            {
                if (!s.Enter(primary.point, e.End(body))) return false;
                bool normalized = NormalizePattern(e, original, pattern, use);
                s.Leave();
                if (!normalized) return false;
                break;
            }
        Signature generic{};
        for (Id i = 0; i < original.count; ++i) generic.types[generic.count++] = ParameterType(i);
        Signature bindings{};
        if (MatchArguments(s, pattern, generic, bindings))
        {
            e.Problem(Code::TemplateInvalidPartialSpecialization, use);
            return true;
        }
        for (Id i = 0; i < list.count; ++i)
        {
            bool used = false;
            for (Id j = 0; j < pattern.count; ++j)
            {
                Type part = pattern.types[j];
                if (Base(part) == Type::Array)
                {
                    const auto& array = s.symbols[RecordId(part)];
                    if (array.argument == ParameterType(i)) used = true;
                    part = array.element_type;
                }
                if (Base(part) == Type::Dependent && RecordId(part) == i + 1) used = true;
            }
            if (!used)
            {
                e.Problem(Code::TemplateInvalidPartialSpecialization, list.names[i]);
                return true;
            }
        }
        for (Id i = primary.overload; i != none && s.Step(); i = s.symbols[i].overload)
            if (pattern.Same(s.signatures[s.symbols[i].signature]))
            {
                s.Report(Code::DeclarationRedefinition, use.begin, e.End(use), i);
                return true;
            }
        for (Id i = primary.instances; i != none && s.Step(); i = s.symbols[i].overload)
            if (s.symbols[i].template_head.id == none && MatchArguments(s, pattern, s.signatures[s.symbols[i].signature], bindings))
            {
                e.Problem(Code::TemplateSpecializationAfterInstantiation, use);
                return true;
            }
        if (s.signature_count == s.signatures.size())
        {
            s.status = Status::Limit;
            return false;
        }
        Declaration part{};
        part.kind = NameKind::ClassTemplate;
        part.name = e.tree.Spelling(use);
        part.point = use.begin;
        part.signature = s.signature_count;
        s.signatures[s.signature_count++] = pattern;
        part.body = body;
        part.template_head = params;
        part.overload = primary.overload;
        primary.overload = Insert(s, part);
        return primary.overload != none;
    }

    auto ClassTemplate(Expressions& e, Cursor c) noexcept -> bool
    {
        if (e.tree.nodes[c.id].count != 2) return false;
        Cursor declaration = e.Child(c, 1);
        while (e.tree.nodes[declaration.id].count == 1) declaration = e.Child(declaration, 0);
        if (e.GetKind(declaration) != Kind::SimpleDeclaration || e.tree.nodes[declaration.id].count != 2) return false;
        Cursor body = e.Child(declaration, 0);
        while (e.tree.nodes[body.id].count == 1) body = e.Child(body, 0);
        bool forward = e.GetKind(body) == Kind::ElaboratedTypeSpecifier;
        if (!forward && e.GetKind(body) != Kind::ClassSpecifier) return false;
        Cursor head = e.Child(c, 0);
        if (e.tree.nodes[head.id].count != 4 && e.tree.nodes[head.id].count != 5) return false;
        Cursor params = e.Child(head, 2);
        ClassParameters list;
        list.count = 0;
        if (!list.Read(e, params)) return false;
        Cursor key = forward ? body : e.Child(body, 0);
        if (e.tree.nodes[key.id].count < 2) return false;
        Cursor name = e.Child(key, 1);
        if (forward)
        {
            if (e.tree.nodes[key.id].count != 2 || e.GetKind(name) != Kind::Token
                || (!e.Is(e.Child(key, 0), text("struct")) && !e.Is(e.Child(key, 0), text("class"))))
                return false;
        }
        else
        {
            if (e.GetKind(name) != Kind::ClassHeadName || !e.tree.nodes[name.id].count) return false;
            TemplateNames names{};
            names.Check(e, body, params);
            if (e.GetKind(e.Child(name, 0)) == Kind::SimpleTemplateId)
                return DeclarePartial(e, e.Child(name, 0), params, body, list);
        }
        // Keep the primary symbol so partial specializations registered
        // between declaration and definition still refer to the same owner.
        Id id = e.store.Local(e.tree.Spelling(name), e.store.current, name.begin);
        if (id != none && e.store.symbols[id].kind == NameKind::ClassTemplate
            && (forward || e.GetKind(e.store.symbols[id].body) == Kind::ElaboratedTypeSpecifier))
        {
            auto& original = e.store.symbols[id];
            ClassParameters prior{};
            if (!prior.Read(e, original.template_head)) return false;
            if (prior.count != list.count)
            {
                e.Problem(Code::TemplateTemplateArityMismatch, name);
                return true;
            }
            if (original.constraint.id != none || e.tree.nodes[head.id].count == 5) return false;
            for (Id i = 0; i < list.count; ++i)
            {
                if (prior.value_types[i].id != none || list.value_types[i].id != none
                    || prior.defaults[i].id != none || list.defaults[i].id != none
                    || prior.constraints[i].id != none || list.constraints[i].id != none) return false;
            }
            if (forward) return true;
        }
        else id = Declare(e.store, e.tree.Spelling(name), name.begin, Type::Dependent, NameKind::ClassTemplate);
        if (id != none)
        {
            e.store.symbols[id].template_head = params;
            if (e.tree.nodes[head.id].count == 5) e.store.symbols[id].constraint = e.Child(head, 4);
            e.store.symbols[id].body = body;
        }
        return true;
    }

    struct ClassInstantiator
    {
        Id depth = 0;

        auto Instantiate(Expressions& e, Cursor use, Id pattern, Signature& args, Cursor replacement) noexcept -> Id
        {
            auto& s = e.store;
            auto& model = s.symbols[pattern];
            ClassParameters params;
            params.count = 0;
            if (!params.Read(e, model.template_head)) return none;
            if (args.count > params.count || (args.count < params.count && params.defaults[args.count].id == none))
            {
                e.Problem(Code::TemplateTemplateArityMismatch, use);
                return none;
            }
            if (args.count == params.count && replacement.id == none)
            {
                Id known = ClassInstance(s, pattern, args);
                if (known != none) return known;
            }
            if (depth == 32 || s.signature_count == s.signatures.size())
            {
                s.status = Status::Limit;
                return none;
            }
            s.current = model.scope;
            if (!s.Enter(model.point, e.End(model.body))) return none;
            for (Id i = 0; i < params.count; ++i)
            {
                Cursor name = params.names[i];
                if (i == args.count)
                {
                    if (!ClassArguments(e, params.defaults[i], args)) return none;
                }
                if (!BindArgument(e, name, params.value_types[i], use, args.types[i])) return none;
            }
            Requirements checker{};
            for (Id i = 0; i < params.count; ++i)
                if (params.constraints[i].id != none && !checker.Named(e, params.constraints[i], args.types[i]))
                {
                    e.Problem(Code::ConstraintUnsatisfied, use);
                    return none;
                }
            if (model.constraint.id != none && !checker.Test(e, model.constraint))
            {
                e.Problem(Code::ConstraintUnsatisfied, use);
                return none;
            }
            Id known = ClassInstance(s, pattern, args);
            if (known != none)
            {
                if (replacement.id != none)
                {
                    e.Problem(s.symbols[known].template_head.id == none ? Code::TemplateSpecializationAfterInstantiation
                        : Code::DeclarationRedefinition, use);
                    return none;
                }
                return known;
            }
            if (replacement.id != none)
            {
                s.current = model.scope;
                if (!s.Enter(use.begin, e.End(replacement))) return none;
            }
            Id partial = none;
            if (replacement.id == none && !SelectPartial(e, pattern, args, use, partial)) return none;
            if (partial != none)
            {
                const auto& selected = s.symbols[partial];
                s.current = model.scope;
                if (!s.Enter(selected.point, e.End(selected.body))) return none;
                Signature bindings{};
                if (!MatchArguments(s, s.signatures[selected.signature], args, bindings)) return none;
                params.count = 0;
                if (!params.Read(e, selected.template_head) || params.count != bindings.count) return none;
                for (Id i = 0; i < params.count; ++i)
                {
                    Cursor name = params.names[i];
                    if (!BindArgument(e, name, params.value_types[i], use, bindings.types[i])) return none;
                }
            }
            Id id = Declare(s, model.name, model.point, RecordType(s.symbol_count), NameKind::Type);
            if (id == none) return none;
            auto& entry = s.symbols[id];
            entry.pattern = pattern;
            entry.specialization_name = e.tree.Spelling(use);
            entry.signature = s.signature_count;
            s.signatures[s.signature_count++] = args;
            entry.overload = model.instances;
            model.instances = id;
            // Publish the injected class name before substituting recursive types.
            ++depth;
            Cursor body = model.body;
            if (partial != none) body = s.symbols[partial].body;
            if (replacement.id != none)
            {
                entry.template_head = replacement;
                body = replacement;
            }
            if (e.GetKind(body) == Kind::ElaboratedTypeSpecifier)
            {
                --depth;
                s.Unsupported(text("incomplete class template instance"));
                return none;
            }
            // The generator must use the same partial specialization
            // as lookup, including repeated or reordered type parameters.
            entry.body = body;
            bool ok = Prepare(e, body);
            --depth;
            if (!ok) return none;
            Record definition{};
            definition.owner = id;
            if (!definition.Collect(e, body)) return none;
            return id;
        }

        auto Specialize(Expressions& e, Cursor c) noexcept -> bool
        {
            if (e.tree.nodes[c.id].count != 4) return false;
            Cursor decl = e.Child(c, 3);
            while (e.tree.nodes[decl.id].count == 1) decl = e.Child(decl, 0);
            if (e.GetKind(decl) != Kind::SimpleDeclaration || e.tree.nodes[decl.id].count != 2) return false;
            Cursor body = e.Child(decl, 0);
            while (e.tree.nodes[body.id].count == 1) body = e.Child(body, 0);
            if (e.GetKind(body) != Kind::ClassSpecifier) return false;
            auto head = e.Child(body, 0);
            if (e.tree.nodes[head.id].count < 2) return false;
            auto name = e.Child(head, 1);
            if (!e.tree.nodes[name.id].count) return false;
            auto use = e.Child(name, 0);
            if (e.GetKind(use) != Kind::SimpleTemplateId) return false;
            return Prepare(e, use, none, body);
        }

        auto Prepare(Expressions& e, Cursor c, Id qualifier = none, Cursor replacement = Cursor{}) noexcept -> bool
        {
            auto& s = e.store;
            if (!s.Step()) return false;
            auto kind = e.GetKind(c);
            if (kind == Kind::FunctionBody || kind == Kind::TemplateDeclaration || kind == Kind::ClassHeadName) return true;
            Id n = e.tree.nodes[c.id].count;
            for (Id i = 0; i < n; ++i)
            {
                auto part = e.Child(c, i);
                Id parent = kind == Kind::TypeName ? qualifier : none;
                if (i && e.GetKind(part) == Kind::TypeName && e.GetKind(e.Child(c, i - 1)) == Kind::NestedNameSpecifier
                    && e.tree.nodes[part.id].count && e.GetKind(e.Child(part, 0)) == Kind::SimpleTemplateId)
                {
                    parent = QualifierScope(e, e.Child(c, i - 1));
                    if (parent == none) return false;
                }
                if (!Prepare(e, part, parent)) return false;
            }
            if (kind != Kind::SimpleTemplateId || (n != 3 && n != 4)) return true;
            Cursor name = e.Child(c, 0);
            Id id = qualifier == none ? s.Lookup(e.tree.Spelling(name), s.current, name.begin)
                                      : s.Local(e.tree.Spelling(name), qualifier, name.begin);
            if (id == none) return true;
            if (s.symbols[id].kind == NameKind::Type && s.symbols[id].pattern != none) id = s.symbols[id].pattern;
            if (s.symbols[id].kind != NameKind::ClassTemplate) return true;
            Signature args{};
            if (n == 4 && !ClassArguments(e, e.Child(c, 2), args)) return false;
            Id saved = s.current;
            Id active = s.active_class;
            bool frozen = s.const_method;
            s.active_class = none;
            s.const_method = false;
            Id type = Instantiate(e, c, id, args, replacement);
            s.current = saved;
            s.active_class = active;
            s.const_method = frozen;
            if (type == none) return false;
            s.Refer(c.begin, e.End(c), type);
            return true;
        }
    };
}
