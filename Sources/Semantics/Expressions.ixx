/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Exceptions;
export import Semantics.Specifiers;
export import Semantics.Special;
import Semantics.Temporaries;
export import Semantics.Namespaces;
export import Semantics.Constants;
import Semantics.Operators;
import Semantics.Literals;

export namespace luna::sema
{
    struct Expressions
    {
        Store store;
        ast::Tree tree;
        bool long32 = false;

        auto End(Cursor c) const noexcept -> Id { return c.begin + tree.nodes[c.id].width; }
        auto GetKind(Cursor c) const noexcept -> Kind { return tree.nodes[c.id].kind; }
        auto Child(Cursor c, Id i) const noexcept -> Cursor { return tree.Child(c, i); }
        auto Is(Cursor c, Text s) const noexcept -> bool { return Equal(tree.Spelling(c), s); }

        auto Problem(Code code, Cursor c, Type a = Type::Invalid, Type b = Type::Invalid) noexcept -> Value
        {
            store.Report(code, c.begin, End(c), none, a, b);
            return Value{};
        }

        auto Unsupported() noexcept -> Value
        {
            store.Unsupported();
            return Value{};
        }

        auto Subarray(Value value) const noexcept -> bool
        {
            return value.extent && value.symbol < store.symbol_count
                && value.dimension + 1 < store.symbols[value.symbol].rank;
        }

        auto GetArguments(Cursor c, Signature& args) noexcept -> bool
        {
            if (!store.Step()) return false;
            auto n = tree.nodes[c.id].count;
            if (GetKind(c) == Kind::InitializerClause)
            {
                if (args.count == parameter_limit)
                {
                    store.status = Status::Limit;
                    return false;
                }
                auto value = Evaluate(c);
                if (Subarray(value))
                {
                    store.Unsupported();
                    return false;
                }
                args.types[args.count++] = value.GetArgument();
                return value.type != Type::Invalid;
            }
            if (GetKind(c) != Kind::ExpressionList && GetKind(c) != Kind::InitializerList)
            {
                store.Unsupported();
                return false;
            }
            bool ok = true;
            for (Id i = 0; i < n; ++i)
            {
                auto part = Child(c, i);
                if (!Is(part, text(",")) && !GetArguments(part, args)) ok = false;
            }
            return ok;
        }

        auto Member(Cursor& name, Value& receiver) noexcept -> Id
        {
            if (tree.nodes[name.id].count != 3)
            {
                store.Unsupported();
                return none;
            }
            auto op = Child(name, 1);
            receiver = Evaluate(Child(name, 0));
            name = Child(name, 2);
            if (receiver.type == Type::Invalid) return none;
            if (Is(op, text("->")))
            {
                auto target = Element(receiver.type);
                if (target.type == Type::Invalid)
                {
                    Problem(Code::ExpressionInvalidMemberAccess, op, receiver.type);
                    return none;
                }
                target.symbol = receiver.origin;
                target.through_pointer = receiver.symbol != none;
                receiver = target;
            }
            CheckAlive(store, receiver.symbol, name.begin, End(name));
            Type type = receiver.type;
            if (!GetRecord(type) || Pointer(type) || RecordId(type) >= store.symbol_count)
            {
                Problem(Code::ExpressionInvalidMemberAccess, op, type);
                return none;
            }
            Id scope = store.symbols[RecordId(type)].members;
            if (ImplicitDestructor(*this, name, type)) return none;
            Id before = store.issue_count;
            Id id = store.Member(tree.Spelling(name), scope, name.begin);
            if (id == none && before == store.issue_count) Problem(Code::NameLookupUnknownMember, name, type);
            return id;
        }

        auto GetField(Cursor c) noexcept -> Value
        {
            Value receiver{};
            Id id = Member(c, receiver);
            if (id == none) return Value{};
            const auto& item = store.symbols[id];
            if (!store.Accessible(id, store.symbols[RecordId(receiver.type)].members, c.begin, End(c))) return Value{};
            if (item.kind != NameKind::Variable) return Unsupported();
            store.Refer(c.begin, End(c), id);
            bool readonly = item.readonly || (receiver.readonly && !GetReference(item.type)) || Constant(item.type);
            if (item.extent) return Value{Address(item.element_type, readonly), id, false, false, false, false, id, item.extent};
            bool left = receiver.lvalue || GetReference(item.type);
            Value result{GetObject(item.type), receiver.symbol, left, readonly, false, !left};
            result.through_pointer = receiver.through_pointer;
            return result;
        }

        auto Call(Cursor c) noexcept -> Value
        {
            Cursor name = Child(c, 0);
            while (GetKind(name) != Kind::IdExpression && tree.nodes[name.id].count == 1)
                name = Child(name, 0);
            if (Is(name, text("__builtin_trap")))
            {
                if (tree.nodes[c.id].count != 3) return Problem(Code::OverloadNoViableFunction, c);
                return Value{Type::Void};
            }
            // std::move changes the value category without evaluating
            // a constructor. Keep the cv qualifiers for overload selection.
            if (Is(name, text("std::move")) && store.visibility.Utility(name.begin))
            {
                if (tree.nodes[c.id].count != 4) return Unsupported();
                auto argument = Child(c, 2);
                while (tree.nodes[argument.id].count == 1 && GetKind(argument) != Kind::InitializerClause)
                    argument = Child(argument, 0);
                if (GetKind(argument) != Kind::InitializerClause) return Unsupported();
                auto value = Evaluate(argument);
                if (value.type == Type::Void) return Unsupported();
                value.lvalue = false;
                value.xvalue = true;
                return value;
            }
            Signature args{};
            Type supplied = Type::Invalid;
            Id head = none;
            Id context = none;
            Value receiver{};
            if (GetKind(name) == Kind::ClassMemberAccessExpression)
            {
                head = Member(name, receiver);
                if (head == none)
                {
                    if (!ImplicitDestructor(*this, name, receiver.type)) return Value{};
                    if (tree.nodes[c.id].count != 3) return Problem(Code::ClassDestructorParameters, name);
                    EndLifetime(store, receiver, name.begin);
                    return Value{Type::Void};
                }
                context = store.symbols[RecordId(receiver.type)].members;
                args.ref = receiver.lvalue ? RefQualifier::Lvalue : RefQualifier::Rvalue;
                args.method_const = receiver.readonly && store.scopes[context].destructor != head;
            }
            else if (GetKind(name) == Kind::IdExpression)
            {
                Cursor target = name;
                while (tree.nodes[target.id].count == 1) target = Child(target, 0);
                if (GetKind(target) == Kind::SimpleTemplateId)
                {
                    if (tree.nodes[target.id].count != 4) return Unsupported();
                    Cursor type = Child(target, 2);
                    while (GetKind(type) != Kind::TypeId && tree.nodes[type.id].count == 1) type = Child(type, 0);
                    Specifiers spec{};
                    if (GetKind(type) != Kind::TypeId || !spec.Read(*this, type) || spec.readonly || GetReference(spec.type))
                        return Unsupported();
                    supplied = spec.type;
                    name = Child(target, 0);
                }
                head = LookupExpression(*this, name);
                if (head != none)
                {
                    auto scope = store.symbols[head].scope;
                    if (store.scopes[scope].owner != none)
                    {
                        context = store.active_class;
                        if (!store.Paths(context, scope, false)) return Problem(Code::ClassNonStaticMemberWithoutObject, name);
                        args.method_const = store.const_method;
                    }
                }
            }
            else return Unsupported();
            if (tree.nodes[c.id].count == 4 && !GetArguments(Child(c, 2), args)) return Value{};
            Requirements checker{};
            Candidates candidates;
            candidates.count = 0;
            checker.Filter(*this, head, name.begin, args, supplied, candidates);
            auto result = Invoke(store, head, name.begin, End(name), args, supplied, context, candidates);
            if (context != none && result.symbol != none && store.scopes[context].destructor == result.symbol)
                EndLifetime(store, receiver, name.begin);
            return result;
        }

        auto Condition(Cursor c) noexcept -> void
        {
            auto value = Evaluate(c);
            if (value.type == Type::Void || ((GetRecord(value.type) || GetEnumeration(value.type)) && !Pointer(value.type)
                && !Converted(store, value.GetArgument(), Type::Bool, c.begin, End(c), true)))
                Problem(Code::ControlFlowNonBooleanCondition, c);
        }

        auto Increment(Cursor c, bool prefix) noexcept -> Value
        {
            auto op = Child(c, prefix ? 0 : 1);
            auto value = Evaluate(Child(c, prefix ? 1 : 0));
            if (value.type == Type::Invalid) return value;
            if (((GetRecord(value.type) || GetEnumeration(value.type)) && !Pointer(value.type)) || value.type == Type::Void || value.type == Type::Bool
                || (Indirect(value.type) && Element(value.type).type == Type::Invalid))
                return Problem(Code::ExpressionInvalidOperand, op, value.type);
            if (!value.lvalue || value.readonly) return Problem(Code::ConversionModifiableLvalueRequired, op);
            return prefix ? value : Value{value.type};
        }

        auto ConstructorCall(Type type, Cursor name, Cursor init, bool copy_list = false) noexcept -> bool
        {
            return ConstructExplicit(*this, type, name, init, copy_list);
        }

        auto Aggregate(Cursor c, Id& field, Cursor name, bool parens = false) noexcept -> void
        {
            if (!store.Step()) return;
            if (GetKind(c) == Kind::InitializerList || GetKind(c) == Kind::ExpressionList)
            {
                for (Id i = 0; i < tree.nodes[c.id].count; i += 2)
                    Aggregate(Child(c, i), field, name, parens);
                return;
            }
            if (field == none)
            {
                Problem(Code::InitializationTooManyInitializers, name);
                return;
            }
            const auto& member = store.symbols[field];
            if (member.hidden || member.extent || GetKind(c) != Kind::InitializerClause)
            {
                store.Unsupported();
                return;
            }
            auto value = Initialized(member.type, c);
            if (value.type != Type::Invalid)
            {
                if (!Converted(store, value.GetArgument(), member.type, c.begin, End(c)))
                    Problem(Code::ConversionNoImplicitConversion, c, value.type, member.type);
                else if (!parens && value.type >= Type::Float && value.type <= Type::LongDouble && Integral(member.type))
                    Problem(Code::ConversionNarrowingConversion, c, value.type, member.type);
            }
            field = member.next_field;
        }

        auto InitializerValue(Type target, Cursor clause) noexcept -> Value
        {
            Cursor init = clause;
            if (GetKind(init) == Kind::BraceOrEqualInitializer)
                init = Child(init, tree.nodes[init.id].count - 1);
            if (GetKind(init) == Kind::InitializerClause && tree.nodes[init.id].count == 1) init = Child(init, 0);
            Value value{};
            if (GetKind(init) == Kind::BracedInitList && (!GetRecord(target) || Pointer(target)))
            {
                if (tree.nodes[init.id].count == 2) value.type = GetObject(target);
                else
                {
                    auto list = Child(init, 1);
                    if (tree.nodes[list.id].count != 1) Problem(Code::InitializationTooManyInitializers, init);
                    else value = Evaluate(Child(list, 0));
                    if (value.type >= Type::Float && value.type <= Type::LongDouble && Integral(GetObject(target)))
                        Problem(Code::ConversionNarrowingConversion, init, value.type, target);
                }
            }
            else value = Initialized(target, init);
            return value;
        }

        // Defaulting on the first declaration inherits the exception specification
        // of the operations actually used for the bases and members.
        auto DefaultedException(Id scope, bool construct, bool copy, bool move, Id level = 0, bool aggregate_init = false) noexcept -> bool
        {
            auto& s = store;
            if (level >= 64 || s.probing >= 64) s.status = Status::Limit;
            if (!s.Step()) return false;
            for (Id i = Subobjects(s, scope, s.symbols[s.scopes[scope].owner].abstract);
                 i != none && s.Step(); i = s.symbols[i].next_field)
            {
                const auto& part = s.symbols[i];
                if (construct && !copy && part.body.id != none)
                {
                    Cursor init = part.body;
                    if (tree.nodes[init.id].count == 2 && Is(Child(init, 0), text("=")))
                        init = Child(init, 1);
                    if (FoldBound(s, tree, init).known) continue;
                    Probe probe{};
                    probe.Begin(s);
                    s.current = scope;
                    auto value = InitializerValue(part.type, init);
                    bool safe = value.type != Type::Invalid && NonthrowingCalls(s, probe.references);
                    if (!probe.Finish(s, safe)) return false;
                    continue;
                }
                Type type = part.rank ? part.element_type : part.type;
                if (!GetRecord(type) || Pointer(type) || GetReference(type)) continue;
                const auto& sub = s.symbols[RecordId(type)];
                Id member_scope = sub.members;
                Id head = construct ? s.Local(sub.name, member_scope, none) : s.scopes[member_scope].assignment;
                Id selected = none;
                if (copy)
                {
                    if (move) selected = SpecialOverload(s, head, type, true);
                    if (selected == none) selected = SpecialOverload(s, head, type, false);
                }
                else
                {
                    for (Id j = head; j != none && s.Step(); j = s.symbols[j].overload)
                    {
                        const auto& fn = s.symbols[j];
                        if (fn.kind == NameKind::Function && s.signatures[fn.signature].AcceptsCount(0))
                        {
                            selected = j;
                            break;
                        }
                    }
                }
                if (selected != none)
                {
                    const auto& fn = s.symbols[selected];
                    if (!fn.nonthrowing) return false;
                    if (aggregate_init && s.signatures[fn.signature].throwing_defaults) return false;
                }
                else if (!DefaultedException(member_scope, construct, copy, move, level + 1, aggregate_init)) return false;
            }
            return true;
        }

        auto Initialized(Type type, Cursor c) noexcept -> Value
        {
            if (!GetRecord(type) || Pointer(type) || GetReference(type)) return Evaluate(c);
            Cursor init = c;
            while (tree.nodes[init.id].count == 1 && GetKind(init) != Kind::TypeConversionExpression)
                init = Child(init, 0);
            if (GetKind(init) != Kind::BracedInitList) return Evaluate(c);
            if (!ConstructorCall(type, init, init))
            {
                Id field = store.symbols[RecordId(type)].first_field;
                if (tree.nodes[init.id].count > 2) Aggregate(Child(init, 1), field, init);
            }
            return Value{type};
        }

        auto Cast(Cursor target, Cursor operand) noexcept -> Value
        {
            return ExplicitCast(*this, target, operand);
        }

        auto Subscript(Value array, Cursor index) noexcept -> Value
        {
            if (array.extent && array.extent != none)
            {
                auto folded = FoldBound(store, tree, index);
                if (folded.known && (folded.value < 0 || folded.value >= array.extent))
                    Problem(Code::MemoryOutOfBounds, index);
            }
            if (array.extent && array.symbol < store.symbol_count)
            {
                const auto& item = store.symbols[array.symbol];
                if (array.dimension + 1 < item.rank)
                {
                    ++array.dimension;
                    array.extent = item.dimensions[array.dimension];
                    return array;
                }
            }
            CheckAlive(store, array.origin, index.begin, End(index));
            auto result = Element(array.type);
            result.symbol = array.origin;
            result.through_pointer = array.symbol != none;
            if (Pointer(result.type)) result.origin = PointerOrigin(store, result.symbol);
            return result;
        }

        auto Evaluate(Cursor c) noexcept -> Value
        {
            while (c.id < tree.nodes.size() && store.Step())
            {
                const auto& n = tree.nodes[c.id];
                if (n.kind == Kind::NoexceptExpression) return NoexceptExpression(*this, c);
                if (n.kind == Kind::ClassMemberAccessExpression) return GetField(c);
                if (n.kind == Kind::Token && Is(c, text("this")) && store.active_class != none)
                    return Value{Address(RecordType(store.scopes[store.active_class].owner), store.const_method)};
                if (n.kind == Kind::RequiresExpression || n.kind == Kind::SimpleTemplateId || n.kind == Kind::IdExpression)
                {
                    Cursor target = c;
                    while (tree.nodes[target.id].count == 1 && store.Step()) target = Child(target, 0);
                    if (GetKind(target) == Kind::RequiresExpression || GetKind(target) == Kind::SimpleTemplateId)
                    {
                        Requirements checker{};
                        return checker.Evaluate(*this, target);
                    }
                }
                if (n.kind == Kind::IdExpression)
                {
                    Id id = LookupExpression(*this, c);
                    if (id == none) return Value{};
                    const auto& item = store.symbols[id];
                    bool field_name = store.scopes[item.scope].owner != none;
                    if (field_name && !store.Paths(store.active_class, item.scope, false))
                        return Problem(Code::ClassNonStaticMemberWithoutObject, c);
                    if (field_name && !store.Accessible(id, store.active_class, c.begin, End(c))) return Value{};
                    if (item.kind == NameKind::Function || item.members != none) return Unsupported();
                    if (item.kind == NameKind::Type) return Problem(Code::ExpressionInvalidOperand, c, item.type);
                    if (Base(item.type) == Type::Auto) return Problem(Code::TypeSystemAutoDeductionFailed, c);
                    store.Refer(c.begin, End(c), id);
                    bool frozen = store.const_method && field_name && !GetReference(item.type);
                    if (item.kind == NameKind::Enumerator) return Value{item.type, id};
                    if (item.extent)
                        return Value{Address(item.element_type, item.readonly || frozen), id, false, false, false, false, id, item.extent};
                    return Value{GetObject(item.type), id, true, frozen || item.readonly || Constant(item.type),
                                 false, false, PointerOrigin(store, id)};
                }
                if (n.kind == Kind::PointerLiteral) return Value{Type::Null};
                if (n.kind == Kind::BooleanLiteral) return Value{Type::Bool};
                if (n.kind == Kind::CharacterLiteral) return Value{Type::Char};
                if (n.kind == Kind::FloatingPointLiteral)
                {
                    auto token = tree.Spelling(c);
                    char last = token[token.size() - 1];
                    if (last == 'l' || last == 'L') return Value{Type::LongDouble};
                    if (last >= '0' && last <= '9')
                        for (Id i = 1; i <= 3 && i < token.size(); ++i)
                            if (token[token.size() - i - 1] == 'f' || token[token.size() - i - 1] == 'F') return Unsupported();
                    return Value{last == 'f' || last == 'F' ? Type::Float : Type::Double};
                }
                if (n.kind == Kind::UnaryExpression && n.count == 2 && Is(Child(c, 0), text("sizeof")))
                {
                    auto operand = Evaluate(Child(c, 1));
                    if (operand.type == Type::Invalid) return Value{};
                    if (operand.type == Type::Void) return Unsupported();
                    return Value{long32 ? Type::ULongLong : Type::ULong};
                }
                if (n.kind == Kind::IntegerLiteral)
                {
                    Type type = IntegerType(tree.Spelling(c), long32);
                    if (type == Type::Invalid) return Problem(Code::LexerIntegerLiteralOverflow, c);
                    return Value{type, none, false, false, ZeroLiteral(tree.Spelling(c))};
                }
                if (n.kind == Kind::SubscriptExpression && n.count == 4)
                {
                    auto a = Evaluate(Child(c, 0));
                    auto b = Evaluate(Child(c, 2));
                    if (a.type == Type::Invalid || b.type == Type::Invalid) return Value{};
                    if (GetRecord(a.type) && !Pointer(a.type))
                    {
                        auto bracket = Child(c, 1);
                        CheckAlive(store, a.symbol, bracket.begin, End(c));
                        Id scope = store.symbols[RecordId(a.type)].members;
                        Id before = store.issue_count;
                        Id head = store.Member(text("operator[]"), scope, bracket.begin);
                        if (head != none)
                        {
                            Signature args{};
                            args.ref = a.lvalue ? RefQualifier::Lvalue : RefQualifier::Rvalue;
                            args.method_const = a.readonly;
                            args.types[0] = b.GetArgument();
                            args.count = 1;
                            return ResolveCall(store, head, bracket.begin, End(c), args, Type::Invalid, scope);
                        }
                        if (store.issue_count != before) return Value{};
                    }
                    if (!BuiltinOperand(*this, Child(c, 0), a, false) || !BuiltinOperand(*this, Child(c, 2), b, false))
                        return Value{};
                    if (Integral(b.type) && Element(a.type).type != Type::Invalid) return Subscript(a, Child(c, 2));
                    if (Integral(a.type) && Element(b.type).type != Type::Invalid) return Subscript(b, Child(c, 0));
                    return Problem(Code::ExpressionInvalidSubscript, c);
                }
                if (n.kind == Kind::PostfixExpression && n.count == 7 && Is(Child(c, 0), text("static_cast")))
                    return Cast(Child(c, 2), Child(c, 5));
                if (n.kind == Kind::TypeConversionExpression) return Temporary(*this, c);
                if (n.kind == Kind::FunctionCallExpression) return Call(c);
                if (n.count == 1)
                {
                    c = Child(c, 0);
                    continue;
                }
                if (n.count == 2 && Is(Child(c, 0), text("="))) return Evaluate(Child(c, 1));
                if (n.kind == Kind::ConditionalExpression && n.count == 5) return Conditional(*this, c);
                if (n.count == 2 && (n.kind == Kind::PostIncrementExpression || n.kind == Kind::PostDecrementExpression))
                    return Increment(c, false);
                if (n.count == 2 && n.kind == Kind::UnaryExpression)
                {
                    auto op = Child(c, 0);
                    if (Is(op, text("++")) || Is(op, text("--"))) return Increment(c, true);
                    auto value = Evaluate(Child(c, 1));
                    return Unary(*this, op, value);
                }
                if (n.count == 3)
                {
                    if (Is(Child(c, 0), text("(")) && Is(Child(c, 2), text(")"))) return Evaluate(Child(c, 1));
                    auto left = Evaluate(Child(c, 0));
                    bool logical = n.kind == Kind::LogicalAndExpression || n.kind == Kind::LogicalOrExpression;
                    BranchFlow flow{};
                    if (logical) flow.Begin(store);
                    auto right = Evaluate(Child(c, 2));
                    if (logical) flow.Join(store, false, false);
                    return Binary(*this, n.kind, Child(c, 1), left, right);
                }
                return Unsupported();
            }
            return Value{};
        }
    };
}
