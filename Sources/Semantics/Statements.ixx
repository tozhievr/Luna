/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.ClassTemplates;
import Semantics.Enumerations;
import Semantics.Concepts;
import Semantics.Definitions;

export namespace luna::sema
{
    struct Statements
    {
        Type result = Type::Invalid;
        Id loops = 0;
        Id deducing = none;

        auto Deduce(Expressions& e, Cursor c, Value value) noexcept -> bool
        {
            auto& fn = e.store.symbols[deducing];
            Type inner = Type::Invalid;
            Type type = Substitute(fn.placeholder, value, inner);
            if (type == Type::Invalid)
            {
                e.Problem(Code::TypeSystemAutoDeductionFailed, c);
                return false;
            }
            if (Base(result) == Type::Auto)
            {
                result = type;
                fn.type = type;
            }
            else if (result != type)
            {
                e.Problem(Code::TypeSystemInconsistentAutoDeduction, c, result, type);
                return false;
            }
            return true;
        }

        // Since C++23 a move-eligible (possibly parenthesized) id-expression
        // in a return operand is an xvalue. A field access is not such an id.
        auto ReturnCategory(Expressions& e, Cursor c, Value& value) noexcept -> void
        {
            if (!value.lvalue || value.symbol >= e.store.symbol_count) return;
            const auto& item = e.store.symbols[value.symbol];
            if (item.scope == 0 || item.scope >= e.store.scope_count || Lref(item.type)
                || item.kind == NameKind::Function || e.store.scopes[item.scope].named
                || e.store.scopes[item.scope].owner != none) return;
            while (e.GetKind(c) != Kind::IdExpression && e.store.Step())
            {
                auto count = e.tree.nodes[c.id].count;
                if (count == 1) c = e.Child(c, 0);
                else if (count == 3 && e.Is(e.Child(c, 0), text("(")) && e.Is(e.Child(c, 2), text(")")))
                    c = e.Child(c, 1);
                else return;
            }
            if (e.GetKind(c) != Kind::IdExpression) return;
            value.lvalue = false;
            value.xvalue = true;
        }

        auto Jump(Expressions& e, Cursor c) noexcept -> bool
        {
            auto keyword = e.Child(c, 0);
            if (e.Is(keyword, text("break")) || e.Is(keyword, text("continue")))
            {
                if (!loops) e.Problem(e.Is(keyword, text("break")) ? Code::ControlFlowBreakOutsideLoopOrSwitch
                                                                  : Code::ControlFlowContinueOutsideLoop, keyword);
                return false;
            }
            if (!e.Is(keyword, text("return")))
            {
                e.store.Unsupported();
                return false;
            }
            auto n = e.tree.nodes[c.id].count;
            if (result == Type::Invalid) e.Problem(Code::ControlFlowReturnOutsideFunction, keyword);
            else if (n == 2)
            {
                if (deducing != none) Deduce(e, keyword, Value{Type::Void});
                else if (result != Type::Void) e.Problem(Code::ControlFlowMissingReturnValue, keyword);
            }
            else if (n == 3)
            {
                Cursor expr = e.Child(c, 1);
                auto value = e.Initialized(result, expr);
                if (value.type == Type::Invalid) return true;
                if (e.Subarray(value)) return Reject(e);
                ReturnCategory(e, expr, value);
                if (deducing != none && !Deduce(e, expr, value)) return true;
                if (GetRecord(result) && !Pointer(result) && !GetReference(result) && result == value.type && (value.lvalue || value.xvalue))
                    CopyObject(e.store, result, value.GetArgument(), expr.begin, e.End(expr), false);
                if (result == Type::Void && value.type != Type::Void) e.Problem(Code::ControlFlowReturnValueFromVoid, expr);
                else
                {
                    Conversion sequence{};
                    if (sequence.Select(e.store, value.GetArgument(), result) == Rank::Impossible)
                    {
                        if (GetReference(result)) e.Problem(Code::ConversionInvalidReferenceBinding, expr, result, value.GetArgument());
                        else e.Problem(Code::ConversionNoImplicitConversion, expr, value.type, result);
                        return true;
                    }
                    if (!sequence.Apply(e.store, value.GetArgument(), result, expr.begin, e.End(expr))) return true;
                    if (sequence.rank == Rank::User)
                    {
                        const auto& fn = e.store.symbols[sequence.function_id];
                        Type type = fn.conversion_function ? fn.type : GetObject(result);
                        value = Value{GetObject(type), sequence.function_id, Lref(type), Constant(type), false, Rref(type)};
                    }
                    if (GetReference(result) && ((!value.lvalue && !value.xvalue)
                        || (value.type != GetObject(result) && (!GetRecord(result) || Pointer(result)))))
                        e.Problem(Code::LifetimeReturnReferenceToTemporary, expr);
                }
                if (e.store.status == Status::Valid && (Pointer(result) || GetReference(result)))
                    CheckEscape(e.store, result, value, expr.begin, e.End(expr));
            }
            else e.store.Unsupported();
            return true;
        }

        auto GetBlock(Expressions& e, Cursor c, bool nested) noexcept -> bool
        {
            if (nested && !e.store.Enter(c.begin, e.End(c))) return false;
            bool returns = false;
            for (Id i = 0; i < e.tree.nodes[c.id].count; ++i)
            {
                auto item = e.Child(c, i);
                if (e.GetKind(item) != Kind::Token && Visit(e, item)) returns = true;
            }
            if (nested) e.store.Leave();
            return returns;
        }

        auto LoopBody(Expressions& e, Cursor body) noexcept -> void
        {
            ++loops;
            Visit(e, body);
            --loops;
        }

        auto Branch(Expressions& e, Cursor c) noexcept -> bool
        {
            auto keyword = e.Child(c, 0);
            auto count = e.tree.nodes[c.id].count;
            if (e.Is(keyword, text("do")) && count == 7)
            {
                LoopBody(e, e.Child(c, 1));
                e.Condition(e.Child(c, 4));
                return false;
            }
            bool counting = e.Is(keyword, text("for"));
            bool loop = e.Is(keyword, text("while"));
            if ((!counting && !loop && !e.Is(keyword, text("if"))) || count < 5
                || !e.Is(e.Child(c, 1), text("(")))
            {
                e.store.Unsupported();
                return false;
            }
            Id i = 2;
            if (e.GetKind(e.Child(c, i)) == Kind::InitStatement) Visit(e, e.Child(c, i++));
            Bound condition{};
            if (e.GetKind(e.Child(c, i)) == Kind::Condition)
            {
                Cursor test = e.Child(c, i++);
                TestCondition(e, test);
                if (!loop && !counting) condition = FoldBound(e.store, e.tree, test);
            }
            else if (!counting) return Reject(e);
            Cursor update{};
            if (counting)
            {
                if (!e.Is(e.Child(c, i), text(";"))) return Reject(e);
                ++i;
                if (i + 3 == count) update = e.Child(c, i++);
            }
            if ((i + 2 != count && i + 4 != count) || !e.Is(e.Child(c, i), text(")"))) return Reject(e);
            BranchFlow flow{};
            flow.Begin(e.store);
            if (counting || loop)
            {
                LoopBody(e, e.Child(c, i + 1));
                if (update.id != none) e.Evaluate(update);
                flow.Join(e.store, false, false);
                return false;
            }
            bool first = false;
            bool second = false;
            for (Id j = i + 1; j < count; j += 2)
            {
                auto body = e.Child(c, j);
                if (!e.store.Enter(body.begin, e.End(body))) break;
                bool returns = Visit(e, body);
                e.store.Leave();
                if (j == i + 1)
                {
                    first = returns;
                    flow.Alternate(e.store);
                }
                else second = returns;
            }
            flow.Join(e.store, first || (condition.known && !condition.value),
                      second || (condition.known && condition.value));
            return first && second;
        }

        auto Reject(Expressions& e, Text reason = Text{}) noexcept -> bool
        {
            e.store.Unsupported(reason);
            return false;
        }

        auto CheckMember(Expressions& e, Id i) noexcept -> void
        {
            auto& s = e.store;
            auto& item = s.symbols[i];
            if (item.checked || item.body.id == none) return;
            // Patterns have no concrete parameter scope until deduction.
            if (item.kind == NameKind::Function && s.signatures[item.signature].generic) return;
            item.checked = true;
            Id scope = item.scope;
            Id outer = s.current;
            Id previous = s.active_class;
            bool was_const = s.const_method;
            s.active_class = scope;
            s.current = scope;
            s.const_method = false;
            if (item.kind == NameKind::Variable)
            {
                auto v = e.InitializerValue(item.type, item.body);
                if (v.type != Type::Invalid && !Converted(s, v.GetArgument(), item.type, item.body.begin, e.End(item.body)))
                    e.Problem(Code::ConversionNoImplicitConversion, item.body, v.type, item.type);
            }
            else if (item.kind == NameKind::Function)
            {
                s.current = item.body_scope;
                s.const_method = s.signatures[item.signature].method_const;
                Type saved = result;
                Id prior = deducing;
                Id depth = loops;
                loops = 0;
                result = item.type;
                deducing = item.placeholder != Type::Invalid ? i : none;
                Cursor body = item.body;
                if (e.GetKind(body) == Kind::FunctionBody) body = ConstructorBody(e, body, i);
                bool returns = GetBlock(e, body, false);
                if (!returns && s.status == Status::Valid)
                {
                    if (Base(result) == Type::Auto) Deduce(e, item.body, Value{Type::Void});
                    else if (result != Type::Void)
                        s.Report(Code::ControlFlowMissingReturn, item.point, item.point + item.name.size());
                }
                result = saved;
                deducing = prior;
                loops = depth;
            }
            s.active_class = previous;
            s.const_method = was_const;
            s.current = outer;
        }

        auto RecordDefinition(Expressions& e, Cursor c) noexcept -> void
        {
            auto& s = e.store;
            Id outer = s.current;
            Record definition{};
            if (!definition.Collect(e, c))
            {
                s.current = outer;
                s.Unsupported();
                return;
            }
            Id scope = s.current;
            Id limit = s.symbol_count;
            for (Id i = definition.owner + 1; i < limit && s.Step(); ++i)
                if (s.symbols[i].scope == scope) CheckMember(e, i);
            s.current = outer;
        }

        auto Visit(Expressions& e, Cursor c) noexcept -> bool
        {
            if (!e.store.Step()) return false;
            const auto& n = e.tree.nodes[c.id];
            Kind k = n.kind;
            if (k == Kind::SimpleDeclaration || k == Kind::FunctionDefinition || k == Kind::AliasDeclaration
                || k == Kind::ExpressionStatement || k == Kind::JumpStatement || k == Kind::StaticAssertDeclaration)
            {
                ClassInstantiator classes{};
                if (!classes.Prepare(e, c)) return Reject(e, text("class template instantiation"));
            }
            if (k == Kind::StaticAssertDeclaration)
            {
                if (n.count != 5 && n.count != 7) return Reject(e);
                Cursor condition = e.Child(c, 2);
                Id before = e.store.issue_count;
                auto value = e.Evaluate(condition);
                if (value.type == Type::Invalid || e.store.issue_count != before) return false;
                auto folded = FoldBound(e.store, e.tree, condition);
                if (!Integral(value.type) || !folded.known)
                {
                    if (value.lvalue || value.type == Type::Void) e.Problem(Code::DeclarationInvalidStaticAssertCondition, condition);
                    else return Reject(e);
                }
                else if (!folded.value)
                    e.Problem(Code::DeclarationStaticAssertionFailed, n.count == 7 ? e.Child(c, 4) : condition);
                return false;
            }
            if (k == Kind::ExplicitSpecialization)
            {
                ClassInstantiator classes{};
                if (!classes.Specialize(e, c)) return Reject(e, text("class template specialization"));
                return false;
            }
            if (k == Kind::TemplateDeclaration)
            {
                if (!ConceptDefinition(e, c) && !ClassTemplate(e, c) && !TemplateFunction(e, c))
                    return Reject(e, text("template declaration"));
                return false;
            }
            if (k == Kind::NamespaceAliasDefinition && n.count == 5)
            {
                NamespaceAlias(e, e.Child(c, 1), e.Child(c, 3));
                return false;
            }
            if (k == Kind::NamedNamespaceDefinition || k == Kind::NestedNamespaceDefinition)
            {
                bool nested = k == Kind::NestedNamespaceDefinition;
                if (n.count != (nested ? 7 : 5)) return Reject(e);
                Id outer = e.store.current;
                if ((!nested || OpenEnclosing(e, e.Child(c, 1), e.End(c)))
                    && OpenNamespace(e, e.Child(c, n.count - 4), e.End(c)))
                    Visit(e, e.Child(c, n.count - 2));
                e.store.current = outer;
                return false;
            }
            if (k == Kind::NamespaceDefinition || k == Kind::NamespaceBody || k == Kind::InitStatement || k == Kind::StatementSeq || k == Kind::DeclarationSeq || k == Kind::TranslationUnit
                || k == Kind::SpecialDeclaration || k == Kind::OrdinaryTranslationUnit || k == Kind::NameDeclaration || k == Kind::Declaration
                || k == Kind::BlockDeclaration || k == Kind::DeclarationStatement || k == Kind::Statement)
                return GetBlock(e, c, false);
            if (k == Kind::CompoundStatement) return GetBlock(e, c, true);
            if (k == Kind::JumpStatement) return Jump(e, c);
            if (k == Kind::SelectionStatement || k == Kind::IterationStatement)
            {
                if (!e.store.Enter(c.begin, e.End(c))) return false;
                bool returns = Branch(e, c);
                e.store.Leave();
                return returns;
            }
            if (k == Kind::ExpressionStatement)
            {
                if (n.count == 2) e.Evaluate(e.Child(c, 0));
                return false;
            }
            if (k == Kind::EmptyDeclaration) return false;
            Specifiers spec{};
            if (k == Kind::SimpleDeclaration && n.count == 2)
            {
                auto part = e.Child(c, 0);
                while (e.tree.nodes[part.id].count == 1) part = e.Child(part, 0);
                if (e.GetKind(part) == Kind::EnumSpecifier)
                {
                    Enumeration enumeration{};
                    enumeration.Define(e, part);
                    return false;
                }
                if (e.GetKind(part) == Kind::ClassSpecifier)
                {
                    RecordDefinition(e, part);
                    return false;
                }
            }
            if (k == Kind::AliasDeclaration && n.count == 5)
            {
                if (!spec.Read(e, e.Child(c, 3))) return Reject(e, text("type alias declarator"));
                Cursor alias = e.Child(c, 1);
                Declare(e.store, e.tree.Spelling(alias), alias.begin, spec.type, NameKind::Type, spec.readonly);
                return false;
            }
            if (k == Kind::FunctionDefinition)
            {
                DefineFunction(*this, e, c);
                return false;
            }
            if (k == Kind::SimpleDeclaration && n.count == 3
                && e.GetKind(e.Child(c, 0)) == Kind::DeclSpecifierSeq && spec.Read(e, e.Child(c, 0)))
            {
                if (spec.is_virtual) e.Problem(Code::InheritanceInvalidVirtual, e.Child(c, 0));
                else
                {
                    Type inferred = Type::Invalid;
                    Initialize(e, e.Child(c, 1), spec, inferred);
                }
                return false;
            }
            e.store.Unsupported();
            return false;
        }
    };

    auto Analyze(Expressions& e, const ast::Tree& tree, Id budget = 1000000,
                 const Interface* retained = nullptr) noexcept -> Status
    {
        e.store.Reset(budget);
        e.tree = tree;
        if (tree.status != ast::Status::Ok || tree.root.id >= tree.nodes.size())
            return e.store.status = Status::Invalid;
        const auto& root = tree.nodes[tree.root.id];
        if (root.flags) return e.store.status = root.state == ast::State::Deferred ? Status::Pending : Status::Invalid;
        if (root.height > 512) return e.store.status = Status::Limit;
        if (!e.store.Enter(0, tree.source.size())) return e.store.status;
        // Retained declarations own no AST handles or local scopes. The
        // first free slot in each table follows the last imported function.
        if (retained)
        {
            if (retained->symbols > e.store.symbols.size() || retained->signatures > e.store.signatures.size()
                || retained->scopes > e.store.scopes.size()) return e.store.status = Status::Limit;
            e.store.symbol_count = retained->symbols;
            e.store.signature_count = retained->signatures;
            e.store.scope_count = retained->scopes;
            e.store.scopes[0].head = retained->head;
        }
        Statements statements{};
        statements.Visit(e, tree.root);
        // A body may add further specializations. Scan the growing table once,
        // without recursive instantiation on the host stack.
        auto& s = e.store;
        Id saved = s.current;
        Id symbol = retained ? retained->symbols : 0;
        Id use = 0;
        while ((symbol < s.symbol_count || use < s.reference_count) && s.Step())
        {
            if (use < s.reference_count)
            {
                Id id = s.references[use++].symbol;
                const auto& item = s.symbols[id];
                if (item.kind != NameKind::Function || item.body.id == none || item.checked) continue;
                Id owner = s.scopes[item.scope].owner;
                if (owner != none && s.symbols[owner].pattern != none) statements.CheckMember(e, id);
                continue;
            }
            Id i = symbol++;
            const auto& entry = s.symbols[i];
            if (entry.kind == NameKind::Variable && entry.body.id != none)
            {
                Id owner = s.scopes[entry.scope].owner;
                if (owner != none && s.symbols[owner].pattern != none) statements.CheckMember(e, i);
            }
            if (entry.kind == NameKind::Function && entry.body.id != none)
            {
                Id owner = s.scopes[entry.scope].owner;
                if (owner != none && s.symbols[owner].template_head.id != none) statements.CheckMember(e, i);
            }
            if (entry.kind != NameKind::Specialization) continue;
            if (!BindInstance(e, i))
            {
                s.Unsupported();
                break;
            }
            auto fn = s.symbols[entry.pattern].body;
            Cursor body = e.Child(e.Child(fn, e.tree.nodes[fn.id].count - 1), 0);
            Id previous = s.active_class;
            bool was_const = s.const_method;
            if (s.scopes[entry.scope].owner != none)
            {
                s.active_class = entry.scope;
                s.const_method = s.signatures[s.symbols[entry.pattern].signature].method_const;
            }
            Statements check{};
            check.result = entry.type;
            if (!check.GetBlock(e, body, false) && entry.type != Type::Void && s.status == Status::Valid)
                s.Report(Code::ControlFlowMissingReturn, entry.point, entry.point + entry.name.size());
            s.active_class = previous;
            s.const_method = was_const;
            s.current = saved;
        }
        s.current = saved;
        return e.store.status;
    }
}
