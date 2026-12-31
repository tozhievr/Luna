/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Inheritance;
import Semantics.Templates;

export namespace luna::sema
{
    struct Record
    {
        Id owner = none;
        Id last = none;
        bool hidden = false;
        bool restricted = false;
        bool untyped = false;
        bool explicit_spec = false;

        auto Method(Expressions& e, Declarator& d, Cursor body, Id end, Cursor modifiers, bool pure) noexcept -> bool
        {
            auto& s = e.store;
            auto name = e.tree.Spelling(d.name);
            bool ctor = Equal(name, s.symbols[owner].name);
            bool dtor = name.size() && name[0] == '~';
            bool assignment = name.size() >= 9 && Equal(name.sub(0, 8), text("operator")) && name[name.size() - 1] == '=';
            if (assignment)
                for (Id i = 8; i + 1 < name.size(); ++i)
                    if (name[i] != ' ' && name[i] != 9 && name[i] != 10) assignment = false;
            Cursor conversion = d.name;
            while (e.tree.nodes[conversion.id].count == 1 && s.Step()) conversion = e.Child(conversion, 0);
            bool converting = e.GetKind(conversion) == Kind::ConversionFunctionId;
            if (untyped && !ctor && !dtor && !converting) return false;
            if (converting)
            {
                if (!untyped) e.Problem(Code::ClassInvalidMemberDeclaration, d.name);
                Cursor target = e.Child(conversion, 1);
                Specifiers type{};
                if (!type.Read(e, e.Child(target, 0))) return false;
                if (e.tree.nodes[target.id].count == 2)
                {
                    Cursor part = e.Child(target, 1);
                    while (s.Step())
                    {
                        if (!type.Layer(e, e.Child(part, 0))) return false;
                        if (e.tree.nodes[part.id].count == 1) break;
                        part = e.Child(part, 1);
                    }
                }
                d.declared.type = type.type;
            }
            bool deleted = false;
            bool defaulted = false;
            if (body.id != none && e.GetKind(body) == Kind::FunctionBody)
            {
                Id parts = e.tree.nodes[body.id].count;
                if (!parts) return false;
                deleted = e.GetKind(e.Child(body, 0)) == Kind::DeletedFunctionBody;
                defaulted = parts == 3 && e.Is(e.Child(body, 1), text("default"));
                if (!deleted && !defaulted)
                {
                    if (parts > 2 || e.GetKind(e.Child(body, parts - 1)) != Kind::CompoundStatement) return false;
                    if (!ctor)
                    {
                        if (parts != 1) return false;
                        body = e.Child(body, 0);
                    }
                }
            }
            if (!d.Install(e, body.id != none, end)) return false;
            if (d.symbol != none)
            {
                auto& entry = e.store.symbols[d.symbol];
                if (entry.point != d.name.begin)
                {
                    s.Report(deleted ? Code::FunctionInvalidDeletedFunction : Code::ClassDuplicateMember,
                             d.name.begin, e.End(d.name), d.symbol);
                    s.Leave();
                    return true;
                }
                if (deleted) MarkDeleted(e, entry, body);
                entry.defaulted = defaulted;
                entry.explicit_specifier = explicit_spec;
                const auto& sig = d.signature;
                Type self = RecordType(owner);
                bool copy = SelfParameter(sig, self);
                if (converting)
                {
                    if (sig.count) e.Problem(Code::ClassInvalidMemberDeclaration, d.name);
                    auto& scope = s.scopes[entry.scope];
                    for (Id i = scope.first_conversion; i != none && s.Step(); i = s.symbols[i].next_conversion)
                    {
                        const auto& old = s.symbols[i];
                        if (old.type == entry.type && sig.Same(s.signatures[old.signature]))
                            e.Problem(Code::ClassDuplicateMember, d.name);
                    }
                    entry.conversion_function = true;
                    entry.next_conversion = scope.first_conversion;
                    scope.first_conversion = d.symbol;
                }
                if (ctor)
                {
                    if (!untyped) e.Problem(Code::ClassConstructorReturnType, d.name);
                    else if (sig.method_const || sig.ref != RefQualifier::Unqualified || d.declared.is_virtual || modifiers.id != none
                        || (sig.count && sig.types[0] == self)) e.Problem(Code::ClassInvalidConstructor, d.name);
                }
                if (dtor)
                {
                    s.scopes[entry.scope].destructor = d.symbol;
                    Cursor part = d.name;
                    while (e.tree.nodes[part.id].count == 1) part = e.Child(part, 0);
                    if (!untyped || explicit_spec || sig.method_const || sig.ref != RefQualifier::Unqualified || e.tree.nodes[part.id].count != 2
                        || !e.Is(e.Child(part, 1), s.symbols[owner].name)) e.Problem(Code::ClassInvalidDestructor, d.name);
                    else if (sig.count) e.Problem(Code::ClassDestructorParameters, d.name);
                }
                if (assignment)
                {
                    s.scopes[entry.scope].assignment = d.symbol;
                    if (sig.count != 1) e.Problem(Code::ClassInvalidMemberDeclaration, d.name);
                }
                if (sig.defaults && (assignment || defaulted))
                    e.Problem(Code::FunctionInvalidDefaultArgument, d.name);
                if (defaulted && !dtor && !(ctor && (!sig.count || copy))
                    && !(assignment && copy && entry.type == BindType(self, true, false) && !sig.method_const))
                    e.Problem(Code::FunctionInvalidDefaultedFunction, d.name);
                if ((ctor || dtor || assignment) && copy && defaulted && Rref(sig.types[0]) && Constant(sig.types[0]))
                    e.Problem(Code::FunctionInvalidDefaultedFunction, d.name);
                if (deleted || defaulted) body = Cursor{};
                entry.hidden = hidden;
                entry.restricted = restricted;
                entry.pure = pure;
                bool marked = false;
                if (modifiers.id != none)
                {
                    if (e.GetKind(modifiers) != Kind::VirtSpecifierSeq) return false;
                    for (Id i = 0; i < e.tree.nodes[modifiers.id].count; ++i)
                    {
                        auto part = e.Child(modifiers, i);
                        if (e.Is(part, text("override")) && !marked) marked = true;
                        else if (e.Is(part, text("final")) && !entry.is_final) entry.is_final = true;
                        else e.Problem(Code::InheritanceInvalidOverride, part);
                    }
                }
                Id previous = e.store.active_class;
                e.store.active_class = entry.scope;
                bool inherited = !ctor && Overrides(e.store, entry.scope, entry);
                e.store.active_class = previous;
                entry.is_virtual = inherited || d.declared.is_virtual;
                if (marked && !inherited) e.Problem(Code::InheritanceInvalidOverride, d.name);
                else if (entry.is_final && !entry.is_virtual) e.Problem(Code::InheritanceInvalidVirtual, d.name);
                else if (pure && !entry.is_virtual) e.Problem(Code::InheritanceInvalidPureSpecifier, d.name);
                entry.body_scope = e.store.current;
                entry.body = body;
            }
            e.store.Leave();
            return true;
        }

        auto Fields(Expressions& e, Cursor c, const Specifiers& spec) noexcept -> bool
        {
            if (!e.store.Step()) return false;
            auto count = e.tree.nodes[c.id].count;
            if (e.GetKind(c) == Kind::MemberDeclaratorList)
            {
                for (Id i = 0; i < count; i += 2)
                    if (!Fields(e, e.Child(c, i), spec)) return false;
                return true;
            }
            Declarator d;
            if (!count || count > 3 || e.GetKind(c) != Kind::MemberDeclarator || !d.Read(e, e.Child(c, 0), spec))
                return false;
            if (d.parameters.id != none)
            {
                bool pure = count > 1 && e.GetKind(e.Child(c, count - 1)) == Kind::PureSpecifier;
                Cursor modifiers{};
                if (count > (pure ? 2 : 1)) modifiers = e.Child(c, 1);
                if (modifiers.id != none && e.GetKind(modifiers) == Kind::BraceOrEqualInitializer)
                {
                    e.Problem(Code::InheritanceInvalidPureSpecifier, modifiers);
                    return true;
                }
                return Method(e, d, Cursor{}, e.End(c), modifiers, pure);
            }
            if (untyped) return false;
            if (spec.is_virtual) e.Problem(Code::InheritanceInvalidVirtual, d.name);
            if (count > 2) return false;
            Type type = d.declared.type;
            if (GetRecord(type) && !Pointer(type) && !GetReference(type) && e.store.symbols[RecordId(type)].abstract)
            {
                e.Problem(Code::ClassAbstractClassInstantiation, d.name, type);
                return true;
            }
            if (type == Type::Void || Base(type) == Type::Auto || type == RecordType(owner))
            {
                e.Problem(Code::ClassInvalidMemberDeclaration, d.name);
                return true;
            }
            Id id = none;
            if (d.shape.rank)
            {
                if (count != 1 || d.shape.sizes[d.shape.rank - 1] == none) return false;
                Type adjusted = AdjustedArray(e, d.name, type, d.declared.readonly);
                if (adjusted == Type::Invalid) return false;
                id = Declare(e.store, e.tree.Spelling(d.name), d.name.begin, adjusted, NameKind::Variable, d.declared.readonly);
                if (id != none)
                {
                    d.shape.Install(e.store.symbols[id]);
                    e.store.symbols[id].element_type = type;
                }
            }
            else id = Declare(e.store, e.tree.Spelling(d.name), d.name.begin, type, NameKind::Variable, d.declared.readonly);
            if (id == none) return true;
            auto& field = e.store.symbols[id];
            field.hidden = hidden;
            field.restricted = restricted;
            if (last == none) e.store.symbols[owner].first_field = id;
            else e.store.symbols[last].next_field = id;
            last = id;
            if (count == 2) field.body = e.Child(c, 1);
            return true;
        }

        auto Members(Expressions& e, Cursor c) noexcept -> bool
        {
            if (!e.store.Step()) return false;
            auto count = e.tree.nodes[c.id].count;
            auto kind = e.GetKind(c);
            if (kind == Kind::MemberSpecification)
            {
                for (Id i = 0; i < count; ++i)
                {
                    auto part = e.Child(c, i);
                    if (e.GetKind(part) == Kind::AccessSpecifier)
                    {
                        hidden = !e.Is(part, text("public"));
                        restricted = e.Is(part, text("protected"));
                    }
                    else if (!e.Is(part, text(":")) && !Members(e, part)) return false;
                }
                return true;
            }
            if (kind == Kind::MemberDeclaration && count == 1)
                return e.Is(e.Child(c, 0), text(";")) || Members(e, e.Child(c, 0));
            if (kind == Kind::AliasDeclaration && count == 5)
            {
                Specifiers type{};
                if (!type.Read(e, e.Child(c, 3))) return false;
                Cursor name = e.Child(c, 1);
                Id id = Declare(e.store, e.tree.Spelling(name), name.begin, type.type, NameKind::Type, type.readonly);
                if (id != none)
                {
                    e.store.symbols[id].hidden = hidden;
                    e.store.symbols[id].restricted = restricted;
                }
                return true;
            }
            if (kind == Kind::TemplateDeclaration)
            {
                if (TemplateFunction(e, c, hidden, restricted)) return true;
                e.store.Unsupported(text("member template declaration"));
                return false;
            }
            if (kind != Kind::MemberDeclaration && kind != Kind::FunctionDefinition) return false;
            Specifiers spec{};
            Id index = FunctionAttributes(e, c);
            explicit_spec = false;
            // A constexpr constructor has a declaration modifier but
            // still has no declared result type.
            if (index < count && e.Is(e.Child(c, index), text("constexpr")))
            {
                spec.required_constant = true;
                ++index;
            }
            if (index >= count) return false;
            untyped = e.GetKind(e.Child(c, index)) != Kind::DeclSpecifierSeq;
            if (untyped)
            {
                spec.type = Type::Void;
                while (index < count && e.GetKind(e.Child(c, index)) == Kind::FunctionSpecifier)
                {
                    auto part = e.Child(c, index++);
                    if (e.Is(part, text("virtual"))) spec.is_virtual = true;
                    else if (e.Is(part, text("explicit"))) explicit_spec = true;
                    else if (e.tree.nodes[part.id].count == 1 && e.GetKind(e.Child(part, 0)) == Kind::ExplicitSpecifier)
                    {
                        Cursor clause = e.Child(part, 0);
                        if (e.tree.nodes[clause.id].count != 4) return false;
                        Cursor argument = e.Child(clause, 2);
                        Value value = e.Evaluate(argument);
                        auto flag = FoldBound(e.store, e.tree, argument);
                        if (!flag.known || !Integral(value.type) || (flag.value != 0 && flag.value != 1))
                            e.Problem(Code::ConstantEvaluationNotConstantExpression, argument);
                        else explicit_spec = flag.value != 0;
                    }
                    else return false;
                }
            }
            else if (!spec.Read(e, e.Child(c, index++))) return false;
            if (count < index + 2 || count > index + 3) return false;
            auto declaration = e.Child(c, index);
            if (kind == Kind::MemberDeclaration) return Fields(e, declaration, spec);
            Cursor modifiers{};
            if (count == index + 3) modifiers = e.Child(c, index + 1);
            Declarator d;
            return d.Read(e, declaration, spec) && d.parameters.id != none
                && Method(e, d, e.Child(c, count - 1), e.End(c), modifiers, false);
        }

        auto Collect(Expressions& e, Cursor c) noexcept -> bool
        {
            auto count = e.tree.nodes[c.id].count;
            if (count != 3 && count != 4) return false;
            auto head = e.Child(c, 0);
            Id parts = e.tree.nodes[head.id].count;
            if (parts < 2) return false;
            hidden = e.Is(e.Child(head, 0), text("class"));
            if (!hidden && !e.Is(e.Child(head, 0), text("struct"))) return false;
            auto name = e.Child(head, 1);
            if (e.GetKind(name) != Kind::ClassHeadName) return false;
            auto& s = e.store;
            if (owner == none)
                owner = Declare(s, e.tree.Spelling(name), name.begin, RecordType(s.symbol_count), NameKind::Type);
            if (owner == none || !s.Enter(name.begin, e.End(c))) return false;
            s.scopes[s.current].owner = owner;
            s.symbols[owner].members = s.current;
            for (Id i = 2; i < parts; ++i)
            {
                auto part = e.Child(head, i);
                if (e.GetKind(part) == Kind::ClassPropertySpecifierSeq && e.Is(part, text("final")))
                    s.symbols[owner].is_final = true;
                else if (e.GetKind(part) != Kind::BaseClause || !Bases(e, e.Child(part, 1), hidden)) return false;
            }
            if (count == 4 && !Members(e, e.Child(c, 2))) return false;
            // The base list is stored in reverse order. Prepend subobjects
            // to the aggregate sequence in their declaration order.
            for (Id i = s.scopes[s.current].first_base; i != none && s.Step(); i = s.symbols[i].next_base)
            {
                if (s.symbols[i].is_virtual) continue;
                s.symbols[i].next_field = s.symbols[owner].first_field;
                s.symbols[owner].first_field = i;
            }
            // Only a most-derived object initializes its shared base prefix.
            for (Id i = s.scopes[s.current].first_virtual; i != none && s.Step(); i = s.symbols[i].next_base)
            {
                Id next = s.symbols[i].next_base;
                s.symbols[i].next_field = next == none ? s.symbols[owner].first_field : next;
            }
            if (s.scopes[s.current].destructor == none)
            {
                for (Id i = s.scopes[s.current].first_base; i != none && s.Step(); i = s.symbols[i].next_base)
                {
                    Id destructor = s.scopes[s.symbols[i].members].destructor;
                    if (destructor != none && s.symbols[destructor].is_final)
                        s.Report(Code::InheritanceOverridesFinal, name.begin, e.End(name), destructor);
                }
            }
            AbstractCheck check{};
            s.symbols[owner].abstract = check.Analyze(s, s.current);
            CompleteExceptions(e, s.current);
            return true;
        }
    };
}
