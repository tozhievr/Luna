/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Constructors;
import Semantics.ConstantAddresses;

export namespace luna::sema
{
    auto Substitute(Type pattern, Value value, Type& deduction) noexcept -> Type
    {
        if (value.type == Type::Void && pattern != Type::Auto) return Type::Invalid;
        Type inner = value.type;
        for (Id i = 0; i < Depth(pattern); ++i) inner = Pointee(inner);
        if (inner == Type::Invalid) return Type::Invalid;
        Type target = value.type;
        for (Id i = 0; i < Depth(pattern); ++i)
            if (Bits(pattern) & Qualifier(i))
                target = static_cast<Type>(Bits(target) | Qualifier(i + Depth(inner)));
        if (GetReference(pattern))
        {
            bool forwarding = Rref(pattern) && !Constant(pattern) && !Pointer(pattern);
            bool left = Lref(pattern) || (forwarding && value.lvalue);
            target = BindType(target, left, Constant(pattern) || value.readonly);
        }
        deduction = inner;
        return target;
    }

    // Retain the initializer as a view into the current AST. Array fields
    // keep their declared bounds, including any implicit zero padding.
    auto ConstantAggregate(Expressions& e, Cursor variable, Cursor init, Id id, Type type) noexcept -> void
    {
        if (id == none) return;
        auto& store = e.store;
        const auto& owner = store.symbols[RecordId(type)];
        if (e.GetKind(init) != Kind::BracedInitList || owner.members == none
            || store.scopes[owner.members].first_virtual != none
            || store.Local(owner.name, owner.members, none) != none)
        {
            store.Unsupported(text("constexpr class constructor"));
            return;
        }
        auto elements = e.Child(init, 1);
        Id count = e.tree.nodes[init.id].count == 2 ? 0 : e.tree.nodes[elements.id].count;
        Id index = 0;
        for (Id field = owner.first_field; field != none && store.Step(); field = store.symbols[field].next_field)
        {
            const auto& member = store.symbols[field];
            if (member.hidden || member.restricted || member.kind != NameKind::Variable
                || member.body.id != none || index >= count)
            {
                store.Unsupported(text("constexpr class initialization"));
                return;
            }
            auto clause = e.Child(elements, index);
            index += 2;
            if (member.rank == 1 && member.element_type == Type::Char)
            {
                auto length = StringExtent(e, clause);
                if (!length)
                {
                    store.Unsupported(text("constexpr array member"));
                    return;
                }
                if (length > member.extent)
                {
                    e.Problem(Code::InitializationTooManyInitializers, clause);
                    return;
                }
            }
            else if (!member.rank && (member.type == Type::Int || member.type == Type::UInt
                                     || member.type == Type::Bool))
            {
                auto value = e.Initialized(member.type, clause);
                if (value.type == Type::Invalid) return;
                if (value.type != member.type)
                {
                    store.Unsupported(text("constexpr aggregate conversion"));
                    return;
                }
                if (!FoldBound(store, e.tree, clause).known)
                {
                    e.Problem(Code::ConstantEvaluationNotConstantExpression, clause);
                    return;
                }
            }
            else
            {
                store.Unsupported(text("constexpr aggregate member type"));
                return;
            }
        }
        if (index < count) e.Problem(Code::InitializationTooManyInitializers, variable);
        else store.symbols[id].body = init;
    }

    auto Scalar(Expressions& e, Cursor variable, Cursor init, const Specifiers& spec, Type& inferred) noexcept -> void
    {
        if (GetRecord(spec.type) && !Pointer(spec.type) && !GetReference(spec.type) && e.store.symbols[RecordId(spec.type)].abstract)
        {
            e.Problem(Code::ClassAbstractClassInstantiation, variable, spec.type);
            return;
        }
        if (spec.type == Type::Void)
        {
            e.Problem(Code::TypeSystemInvalidVoidType, variable);
            return;
        }
        if (spec.required_constant && spec.type != Type::Int && spec.type != Type::UInt
            && spec.type != Type::Bool && spec.type != Type::Auto && !Pointer(spec.type)
            && !(GetRecord(spec.type) && !GetReference(spec.type)))
        {
            e.store.Unsupported(text("constexpr variable type"));
            return;
        }
        if (!DestroyObject(e.store, spec.type, variable.begin, e.End(variable))) return;
        auto name = e.tree.Spelling(variable);
        Id id = Declare(e.store, name, variable.begin, spec.type, NameKind::Variable, spec.readonly || spec.required_constant);
        bool constantRecord = spec.required_constant && GetRecord(spec.type)
                           && !Pointer(spec.type) && !GetReference(spec.type);
        if (init.id == none)
        {
            if (constantRecord)
            {
                e.store.Unsupported(text("constexpr default construction"));
                return;
            }
            if (GetRecord(spec.type) && !Pointer(spec.type) && !GetReference(spec.type))
            {
                ConstructObject(e, spec.type, variable, Cursor{});
                return;
            }
            if (GetReference(spec.type)) e.Problem(Code::InitializationReferenceWithoutInitializer, variable);
            else if (Base(spec.type) == Type::Auto || spec.readonly || spec.required_constant) e.Problem(Code::InitializationMissingInitializer, variable);
            return;
        }
        bool copy = false;
        while (e.tree.nodes[init.id].count == 1 || e.GetKind(init) == Kind::BraceOrEqualInitializer)
        {
            if (e.GetKind(init) == Kind::BraceOrEqualInitializer && e.tree.nodes[init.id].count == 2)
            {
                copy = true;
                init = e.Child(init, 1);
            }
            else if (e.GetKind(init) == Kind::Initializer || e.GetKind(init) == Kind::BraceOrEqualInitializer
                     || e.GetKind(init) == Kind::InitializerClause) init = e.Child(init, 0);
            else break;
        }
        if (constantRecord)
        {
            ConstantAggregate(e, variable, init, id, spec.type);
            return;
        }
        if (GetRecord(spec.type) && !Pointer(spec.type) && !GetReference(spec.type)
            && e.GetKind(init) == Kind::BracedInitList && e.tree.nodes[init.id].count == 2)
        {
            const auto& owner = e.store.symbols[RecordId(spec.type)];
            if (e.store.scopes[owner.members].first_virtual != none || e.store.Local(owner.name, owner.members, none) != none)
            {
                ConstructObject(e, spec.type, variable, Cursor{});
                return;
            }
        }
        if (e.ConstructorCall(spec.type, variable, init, copy)) return;
        bool list = e.GetKind(init) == Kind::BracedInitList;
        bool direct = e.GetKind(init) == Kind::Initializer && e.tree.nodes[init.id].count == 3;
        if (list || direct)
        {
            if (GetRecord(spec.type) && !Pointer(spec.type) && !GetReference(spec.type))
            {
                const auto& item = e.store.symbols[RecordId(spec.type)];
                if (e.store.scopes[item.members].first_virtual != none)
                {
                    e.Problem(Code::InitializationNoMatchingConstructor, variable, spec.type);
                    return;
                }
                Id field = item.first_field;
                if (e.tree.nodes[init.id].count > 2) e.Aggregate(e.Child(init, 1), field, variable, direct);
                while (field != none && e.store.Step())
                {
                    const auto& part = e.store.symbols[field];
                    if (part.body.id == none)
                    {
                        if (GetReference(part.type)) e.Problem(Code::InitializationReferenceWithoutInitializer, variable);
                        else ConstructObject(e, part.type, variable, Cursor{}, part.kind == NameKind::Base);
                    }
                    field = e.store.symbols[field].next_field;
                }
                return;
            }
            if (copy && Base(spec.type) == Type::Auto)
            {
                e.store.Unsupported();
                return;
            }
            if (e.tree.nodes[init.id].count == 2)
            {
                if (Base(spec.type) == Type::Auto) e.Problem(Code::TypeSystemAutoDeductionFailed, variable);
                else if (GetReference(spec.type) && Lref(spec.type) && !Constant(spec.type))
                    e.Problem(Code::ConversionInvalidReferenceBinding, variable, spec.type, GetObject(spec.type));
                return;
            }
            init = e.Child(init, 1);
            if (e.GetKind(init) != Kind::InitializerList && e.GetKind(init) != Kind::ExpressionList)
            {
                e.store.Unsupported();
                return;
            }
            if (e.tree.nodes[init.id].count != 1)
            {
                e.Problem(Code::InitializationTooManyInitializers, variable);
                return;
            }
        }
        auto value = e.Evaluate(init);
        if (id == none) return;
        bool deducing = Base(spec.type) == Type::Auto;
        if (deducing) e.store.symbols[id].type = Type::Invalid;
        if (value.type == Type::Invalid) return;
        if (e.Subarray(value))
        {
            e.store.Unsupported();
            return;
        }
        Type target = spec.type;
        if (deducing)
        {
            Type deduction = Type::Invalid;
            target = Substitute(spec.type, value, deduction);
            if (target == Type::Invalid || target == Type::Void)
            {
                e.Problem(Code::TypeSystemAutoDeductionFailed, variable);
                return;
            }
            if (inferred != Type::Invalid && inferred != deduction)
            {
                e.Problem(Code::TypeSystemInconsistentAutoDeduction, variable, inferred, deduction);
                return;
            }
            inferred = deduction;
            e.store.symbols[id].type = target;
        }
        bool foldable = ((target == Type::Int || target == Type::Bool) && value.type == target)
                     || (target == Type::UInt && (value.type == Type::Int || value.type == Type::UInt));
        if (spec.required_constant && Indirect(target) && !GetReference(target))
        {
            auto address_value = PointerArgument(e, init);
            if (!address_value.known && value.zero && Pointer(target)) address_value = Bound{0, true};
            if (!address_value.known)
            {
                e.Problem(Code::ConstantEvaluationNotConstantExpression, init);
                return;
            }
            e.store.symbols[id].has_constant = true;
            e.store.symbols[id].constant_value = address_value.value;
        }
        else if (spec.required_constant && !foldable)
        {
            e.store.Unsupported();
            return;
        }
        if ((spec.readonly || spec.required_constant) && foldable)
        {
            auto folded = FoldBound(e.store, e.tree, init);
            if (spec.required_constant && !folded.known)
            {
                if (value.symbol != none && value.lvalue) e.Problem(Code::ConstantEvaluationNotConstantExpression, init);
                else e.store.Unsupported();
                return;
            }
            if (folded.known && target == Type::UInt)
                folded.value = static_cast<unsigned>(folded.value);
            e.store.symbols[id].has_constant = folded.known;
            e.store.symbols[id].constant_value = folded.value;
        }
        if (GetRecord(target) && !Pointer(target) && !GetReference(target))
        {
            if (deducing && !DestroyObject(e.store, target, variable.begin, e.End(variable))) return;
            if (target == value.type)
            {
                if (value.lvalue || value.xvalue)
                    CopyObject(e.store, target, value.GetArgument(), variable.begin, e.End(variable), false);
                return;
            }
        }
        Conversion sequence{};
        if (sequence.Select(e.store, value.GetArgument(), target, !copy && (direct || list)) == Rank::Impossible)
        {
            if (GetRecord(target) && !Pointer(target) && !GetReference(target))
            {
                const auto& owner = e.store.symbols[RecordId(target)];
                Id head = e.store.Local(owner.name, owner.members, none);
                if (head != none && e.store.symbols[head].kind == NameKind::Function)
                {
                    e.store.Report(Code::OverloadNoViableFunction, variable.begin, e.End(variable), head);
                    return;
                }
            }
            if (GetReference(target)) e.Problem(Code::ConversionInvalidReferenceBinding, init, target, value.GetArgument());
            else e.Problem(Code::ConversionNoImplicitConversion, init, value.type, target);
        }
        else if (sequence.Apply(e.store, value.GetArgument(), target, init.begin, e.End(init)))
        {
            TrackInitializer(e.store, id, value, sequence.function_id);
            if (!list) return;
            Type from = value.type;
            if (sequence.rank == Rank::User && e.store.symbols[sequence.function_id].conversion_function)
                from = GetObject(e.store.symbols[sequence.function_id].type);
            if (from >= Type::Float && from <= Type::LongDouble && Integral(GetObject(target)))
                e.Problem(Code::ConversionNarrowingConversion, init, from, target);
        }
    }

    auto TestCondition(Expressions& e, Cursor c) noexcept -> void
    {
        if (e.tree.nodes[c.id].count != 1 || e.GetKind(e.Child(c, 0)) != Kind::ConditionDeclaration)
        {
            e.Condition(c);
            return;
        }
        auto declaration = e.Child(c, 0);
        Specifiers spec{};
        Declarator d;
        if (e.tree.nodes[declaration.id].count != 3 || !spec.Read(e, e.Child(declaration, 0))
            || !d.Read(e, e.Child(declaration, 1), spec) || d.parameters.id != none)
        {
            e.store.Unsupported();
            return;
        }
        Type inferred = Type::Invalid;
        Scalar(e, d.name, e.Child(declaration, 2), d.declared, inferred);
    }

    auto Initialize(Expressions& e, Cursor c, const Specifiers& spec, Type& inferred) noexcept -> void
    {
        if (!e.store.Step()) return;
        auto count = e.tree.nodes[c.id].count;
        if (e.GetKind(c) == Kind::InitDeclaratorList)
        {
            for (Id i = 0; i < count; i += 2) Initialize(e, e.Child(c, i), spec, inferred);
            return;
        }
        Declarator d;
        if (e.GetKind(c) != Kind::InitDeclarator || !count || count > 2 || !d.Read(e, e.Child(c, 0), spec))
        {
            e.store.Unsupported();
            return;
        }
        if (d.parameters.id != none)
        {
            if (count != 1 || !d.Install(e, false, e.End(c))) e.store.Unsupported();
            else e.store.Leave();
            return;
        }
        Cursor init{};
        if (count == 2) init = e.Child(c, 1);
        if (d.shape.rank == 1 && d.declared.type == Type::Char && init.id != none)
        {
            Id length = StringExtent(e, init);
            if (length)
            {
                auto& extent = d.shape.sizes[0];
                if (extent == none) extent = length;
                if (extent < length) e.Problem(Code::InitializationTooManyInitializers, d.name);
                else
                {
                    bool readonly = d.declared.readonly || spec.required_constant;
                    DeclareArray(e, d.name, Type::Char, readonly, d.shape);
                }
                return;
            }
        }
        if (d.shape.rank && spec.required_constant) e.store.Unsupported(text("constexpr array initialization"));
        else if (d.shape.rank)
        {
            Type type = d.declared.type;
            if (!DestroyObject(e.store, type, d.name.begin, e.End(d.name))) return;
            if (init.id == none) ConstructObject(e, type, d.name, Cursor{});
            if (ArrayVariable(e, d.name, init, type, d.declared.readonly, d.shape))
                ConstructObject(e, type, d.name, Cursor{});
        }
        else Scalar(e, d.name, init, d.declared, inferred);
    }
}
