/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.ClassIds;

export namespace luna::sema
{
    struct Specifiers
    {
        Type type = Type::Invalid;
        bool readonly = false;
        Id width = 0;
        Id qualified = none;
        bool narrow = false;
        bool required_constant = false;
        bool positive = false;
        bool negative = false;
        bool is_virtual = false;

        template <class Context>
        auto Layer(Context& e, Cursor part) noexcept -> bool
        {
            auto count = e.tree.nodes[part.id].count;
            if (!count || count > 2) return false;
            auto op = e.Child(part, 0);
            if (e.Is(op, text("*")))
            {
                if (GetReference(type))
                {
                    e.Problem(Code::TypeSystemInvalidPointerType, op, type);
                    return false;
                }
                if (Depth(type) == pointer_limit)
                {
                    e.store.status = Status::Limit;
                    return false;
                }
                type = Address(type, readonly);
                readonly = count == 2;
                return !readonly || e.Is(e.Child(part, 1), text("const"));
            }
            bool left = e.Is(op, text("&"));
            if (count != 1 || (!left && !e.Is(op, text("&&")))) return false;
            if (type == Type::Void)
            {
                e.Problem(Code::TypeSystemInvalidReferenceType, op, type);
                return false;
            }
            if (GetReference(type)) readonly = Constant(type);
            type = BindType(type, left || Lref(type), readonly);
            readonly = false;
            return true;
        }

        template <class Context>
        auto Abstract(Context& e, Cursor c) noexcept -> bool
        {
            if (!e.store.Step()) return false;
            if (e.GetKind(c) == Kind::PtrOperator) return Layer(e, c);
            if (e.GetKind(c) != Kind::AbstractDeclarator && e.GetKind(c) != Kind::PtrAbstractDeclarator
                && e.GetKind(c) != Kind::NofunDeclarator && e.GetKind(c) != Kind::PtrNofunDeclarator) return false;
            for (Id i = 0; i < e.tree.nodes[c.id].count; ++i)
                if (!Abstract(e, e.Child(c, i))) return false;
            return true;
        }

        template <class Context>
        auto Collect(Context& e, Cursor c) noexcept -> bool
        {
            if (!e.store.Step()) return false;
            if (e.GetKind(c) == Kind::DecltypeSpecifier)
            {
                if (type != Type::Invalid || e.tree.nodes[c.id].count != 4) return false;
                auto expression = e.Child(c, 2);
                // Only prvalues use their expression type directly. Do not
                // erase references or guess the type of a named entity.
                auto value = e.Evaluate(expression);
                if (value.type == Type::Invalid || value.lvalue || value.xvalue) return false;
                type = value.type;
                return true;
            }
            if (e.GetKind(c) == Kind::SimpleTemplateId)
            {
                if (type != Type::Invalid) return false;
                Id id = ClassBinding(e.store, c, e.End(c));
                if (id == none && e.tree.nodes[c.id].count == 4)
                {
                    // Member template parameters are visited before deduction.
                    // Preserve the enclosing template identity in C<T> so a
                    // different record with the same layout cannot match it.
                    auto& s = e.store;
                    auto arg = e.Child(c, 2);
                    Id alias = s.Lookup(e.tree.Spelling(arg), s.current, arg.begin);
                    if (alias == none || s.symbols[alias].kind != NameKind::Type) return false;
                    auto name = e.Child(c, 0);
                    Id model = qualified == none ? s.Lookup(e.tree.Spelling(name), s.current, name.begin)
                                                 : s.Local(e.tree.Spelling(name), qualified, name.begin);
                    if (model == none) return false;
                    if (s.symbols[model].kind == NameKind::Function)
                    {
                        Id owner = s.scopes[s.symbols[model].scope].owner;
                        if (owner == none || !Equal(s.symbols[owner].name, e.tree.Spelling(name))) return false;
                        model = owner;
                    }
                    if (s.symbols[model].kind == NameKind::Type) model = s.symbols[model].pattern;
                    if (model == none || s.symbols[model].kind != NameKind::ClassTemplate) return false;
                    auto value = s.symbols[alias].type;
                    if (value == Type::Dependent)
                    {
                        type = static_cast<Type>((static_cast<unsigned long long>(model + parameter_limit + 1) << 32)
                            | Bits(Type::Dependent));
                        qualified = none;
                        return true;
                    }
                    Signature args{};
                    args.count = 1;
                    args.types[0] = value;
                    id = ClassInstance(s, model, args);
                }
                if (id == none) return false;
                type = e.store.symbols[id].type;
                qualified = none;
                return true;
            }
            if (e.GetKind(c) == Kind::NestedNameSpecifier)
            {
                qualified = QualifierScope(e, c);
                return qualified != none;
            }
            if (e.GetKind(c) != Kind::Token)
            {
                for (Id i = 0; i < e.tree.nodes[c.id].count; ++i)
                    if (!Collect(e, e.Child(c, i))) return false;
                return true;
            }
            auto name = e.tree.Spelling(c);
            if (e.Is(c, text("virtual"))) is_virtual = true;
            else if (e.Is(c, text("const"))) readonly = true;
            else if (e.Is(c, text("constexpr"))) required_constant = true;
            else if (e.Is(c, text("long"))) ++width;
            else if (e.Is(c, text("short")) && !narrow) narrow = true;
            else if (e.Is(c, text("unsigned")) && !positive) positive = true;
            else if (e.Is(c, text("signed")) && !negative) negative = true;
            else
            {
                if (type != Type::Invalid) return false;
                type = Builtin(name);
                if (type == Type::Invalid)
                {
                    Id id = qualified == none ? e.store.Lookup(name, e.store.current, c.begin)
                                              : e.store.Local(name, qualified, c.begin);
                    if (id == none && !e.store.visibility.scopes.empty() && qualified == none)
                    {
                        auto hidden = e.store.Local(name, 0, none);
                        if (hidden != none && e.store.symbols[hidden].kind == NameKind::Type
                            && !e.store.visibility.Allows(c.begin, e.store.symbols[hidden].point))
                        {
                            e.Problem(Code::NameLookupUnknownType, c);
                            return false;
                        }
                    }
                    if (qualified != none && id == none)
                    {
                        e.Problem(Code::NameLookupUndeclaredIdentifier, c);
                        return false;
                    }
                    qualified = none;
                    if (id != none && e.store.symbols[id].kind == NameKind::Function)
                    {
                        Id owner = e.store.scopes[e.store.symbols[id].scope].owner;
                        if (owner != none && Equal(e.store.symbols[owner].name, name)) id = owner;
                    }
                    if (id == none || e.store.symbols[id].kind != NameKind::Type) return false;
                    const auto& alias = e.store.symbols[id];
                    type = alias.type;
                    readonly = readonly || alias.readonly;
                    e.store.Refer(c.begin, e.End(c), id);
                }
            }
            return true;
        }

        template <class Context>
        auto Read(Context& e, Cursor c) noexcept -> bool
        {
            if ((e.GetKind(c) == Kind::DefiningTypeId || e.GetKind(c) == Kind::TypeId
                 || e.GetKind(c) == Kind::NofunTypeId) && e.tree.nodes[c.id].count == 2)
                return Read(e, e.Child(c, 0)) && Abstract(e, e.Child(c, 1));
            if (!Collect(e, c) || (positive && negative)) return false;
            if (width > 2 || (narrow && width)) return false;
            if (type == Type::Char && !width && !narrow)
            {
                if (positive) type = Type::UChar;
                if (negative) type = Type::SChar;
                return true;
            }
            if (type == Type::Double && width == 1 && !positive && !negative)
            {
                type = Type::LongDouble;
                return true;
            }
            if (width || narrow || positive || negative)
            {
                if (type != Type::Invalid && type != Type::Int) return false;
                type = positive ? Type::UInt : Type::Int;
                if (narrow) type = positive ? Type::UShort : Type::Short;
                if (width == 1) type = positive ? Type::ULong : Type::Long;
                if (width == 2) type = positive ? Type::ULongLong : Type::LongLong;
            }
            return type != Type::Invalid;
        }
    };
}
