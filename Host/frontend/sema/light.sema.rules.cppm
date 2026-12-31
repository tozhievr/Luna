// Decision DAG for built-in expression semantics and standard conversion
// ranking.
export module light.sema.rules;
import std;
export import light.sema.types;
import light.lexer.types;

export namespace light::sema
{
    using Token = lexer::TokenType;
    enum class Category : std::uint8_t
    {
        LValue,
        XValue,
        PRValue
    };

    struct Expr
    {
        TypeId        type;
        Category      category      = Category::PRValue;
        bool          null_constant = false;
        std::uint32_t overload_set  = 0;
    };
    enum class ConversionRank : std::uint8_t
    {
        Exact,
        Promotion,
        Conversion,
        UserDefined,
        Ellipsis,
        Impossible
    };

    struct Conversion
    {
        Status         status        = Status::Invalid;
        ConversionRank rank          = ConversionRank::Impossible;
        unsigned       qualification = 0;
        std::uint64_t  user_function = 0;
        ConversionRank after         = ConversionRank::Impossible;
    };

    inline bool dependent(Types& t, TypeId a)
    {
        return t.get(t.remove_reference(a)).kind == TypeKind::Dependent;
    }

    inline bool scalar(Types& t, TypeId a)
    {
        auto k = t.get(a).kind;
        return t.arithmetic(a) || k == TypeKind::Pointer
               || (k == TypeKind::Builtin
                   && t.get(a).builtin == Builtin::Nullptr);
    }

    inline bool is_nullptr(Types& t, TypeId a)
    {
        auto& x = t.get(a);
        return x.kind == TypeKind::Builtin && x.builtin == Builtin::Nullptr;
    }

    inline TypeId decay(Types& t, TypeId a)
    {
        a       = t.remove_reference(a);
        auto& x = t.get(a);
        if (x.kind == TypeKind::Array)
        {
            return t.pointer(x.element);
        }
        if (x.kind == TypeKind::Function)
        {
            return t.pointer(a);
        }
        return t.unqualify(a);
    }

    // Paths contain physical child-slot indices, not byte offsets. Access is
    // checked by lowering after selection; an inaccessible base must not make
    // a worse overload win. Static conversion to a repeated base is rejected;
    // dynamic dispatch uses the particular subobject occurrence.
    struct BasePath
    {
        Status                     status = Status::Invalid;
        std::vector<std::uint32_t> slots;
        bool                       accessible = true;
    };

    inline BasePath base_path(
        Types&      t,
        TypeId      derived,
        TypeId      base,
        std::size_t budget = 4096
    )
    {
        derived = t.unqualify(derived);
        base    = t.unqualify(base);

        // Physical identity is the last virtual anchor, if any, followed by
        // the nonvirtual suffix. Distinct syntactic paths to the same shared
        // base are not an ambiguous conversion.
        struct Entry
        {
            TypeId                     type;
            std::vector<std::uint32_t> path;
            bool                       access;
            TypeId                     anchor{};
            std::size_t                suffix = 0;
        };

        std::vector<Entry>         work{{derived, {}, true}};
        BasePath                   result;
        TypeId                     found_anchor{};
        std::vector<std::uint32_t> found_suffix;
        while (!work.empty())
        {
            if (!budget--)
            {
                return {Status::Limit};
            }
            auto current = std::move(work.back());
            work.pop_back();
            if (current.type == base)
            {
                std::vector<std::uint32_t> suffix(
                    current.path.begin() + current.suffix,
                    current.path.end()
                );
                if (result.status == Status::Valid)
                {
                    if (found_anchor != current.anchor
                        || found_suffix != suffix)
                    {
                        return {Status::Unsupported};
                    }
                    if (current.access && !result.accessible)
                    {
                        result = {Status::Valid, std::move(current.path), true};
                    }
                }
                else
                {
                    found_anchor = current.anchor;
                    found_suffix = std::move(suffix);
                    result       = {
                        Status::Valid,
                        std::move(current.path),
                        current.access
                    };
                }
                continue;
            }
            auto r = t.record(current.type);
            if (!r)
            {
                continue;
            }
            if (r->bases.size() > budget
                || work.size() > budget - r->bases.size())
            {
                return {Status::Limit};
            }
            for (std::size_t i = 0; i < r->bases.size(); ++i)
            {
                auto& edge = r->bases[i];
                auto  p    = current.path;
                p.push_back(std::uint32_t(i));
                auto suffix = edge.is_virtual ? p.size() : current.suffix;
                work.push_back(
                    {edge.type,
                     std::move(p),
                     current.access && edge.access == Access::Public,
                     edge.is_virtual ? edge.type : current.anchor,
                     suffix}
                );
            }
        }
        return result;
    }

    // Standard conversions only. User-defined sequences are supplied by the
    // source coordinator through overload_with, never by recursively invoking
    // constructors while ranking another constructor's parameter list.
    inline Conversion convert(Types& t, Expr from, TypeId to)
    {
        if (from.overload_set != 0)
        {
            return {};
        }
        auto& dst = t.get(to);
        auto  src = t.remove_reference(from.type);
        auto& st  = t.get(src);
        using K   = TypeKind;
        using R   = ConversionRank;
        auto yes  = [](R r, unsigned q = 0)
        {
            return Conversion{Status::Valid, r, q};
        };
        auto unknown = []()
        {
            return Conversion{Status::Unsupported};
        };
        if (dependent(t, src) || dependent(t, to))
        {
            return {Status::Pending};
        }
        if (t.reference(to))
        {
            auto  base   = dst.element;
            auto& bt     = t.get(base);
            bool  lvalue = from.category == Category::LValue;
            bool  same   = t.unqualify(src) == t.unqualify(base);
            bool  cv_ok  = contains(bt.cv, st.cv);
            if (same)
            {
                if (!cv_ok || (dst.kind == K::RReference && lvalue)
                    || (dst.kind == K::LReference && !lvalue
                        && (!contains(bt.cv, CV::Const)
                            || contains(bt.cv, CV::Volatile))))
                {
                    return {};
                }
                return yes(
                    R::Exact,
                    std::popcount(unsigned(bt.cv) ^ unsigned(st.cv))
                );
            }
            if (bt.kind == K::Record && st.kind == K::Record)
            {
                auto path = base_path(t, src, base);
                if (path.status == Status::Valid)
                {
                    if (!cv_ok || (dst.kind == K::RReference && lvalue)
                        || (dst.kind == K::LReference && !lvalue
                            && (!contains(bt.cv, CV::Const)
                                || contains(bt.cv, CV::Volatile))))
                    {
                        return {};
                    }
                    return yes(R::Conversion);
                }
                if (path.status != Status::Invalid)
                {
                    return {path.status};
                }
                return unknown();
            }
            // A converted scalar temporary may bind to const lvalue reference
            // or rvalue reference, but not a mutable/volatile lvalue reference.
            if (dst.kind == K::LReference
                && (!contains(bt.cv, CV::Const)
                    || contains(bt.cv, CV::Volatile)))
            {
                return {};
            }
            if (bt.kind == K::Record || st.kind == K::Record)
            {
                return unknown();
            }
            if (t.arithmetic(base) || bt.kind == K::Pointer)
            {
                return convert(t, from, t.unqualify(base));
            }
            return unknown();
        }
        auto  a = decay(t, src), b = t.unqualify(to);
        auto& at = t.get(a);
        auto& bt = t.get(b);
        if (a == b && !t.is_void(b))
        {
            return yes(R::Exact);
        }
        if (at.kind == K::Record && bt.kind == K::Record)
        {
            auto path = base_path(t, a, b);
            if (path.status == Status::Valid)
            {
                return yes(R::Conversion);
            }
            if (path.status != Status::Invalid)
            {
                return {path.status};
            }
            return unknown();
        }
        if (at.kind == K::Enum && t.unscoped_enum(a) && t.arithmetic(b))
        {
            if (t.promote(a) == b)
            {
                return yes(R::Promotion);
            }
            return yes(R::Conversion);
        }
        if (at.kind == K::Enum && !t.unscoped_enum(a) && bt.kind != K::Record)
        {
            return {};
        }
        if (bt.kind == K::Enum && at.kind != K::Record)
        {
            return {};
        }
        if (at.kind == K::Record || bt.kind == K::Record || at.kind == K::Enum
            || bt.kind == K::Enum)
        {
            return unknown();
        }
        if (t.arithmetic(a) && t.arithmetic(b))
        {
            if (t.integral(a) && t.promote(a) == b)
            {
                return yes(R::Promotion);
            }
            if (at.builtin == Builtin::Float && bt.builtin == Builtin::Double)
            {
                return yes(R::Promotion);
            }
            return yes(R::Conversion);
        }
        if (bt.kind == K::Builtin && bt.builtin == Builtin::Bool && scalar(t, a)
            && !is_nullptr(t, a))
        {
            return yes(R::Conversion);
        }
        if (bt.kind == K::Pointer)
        {
            if (is_nullptr(t, a) || (from.null_constant && t.integral(a)))
            {
                return yes(R::Conversion);
            }
            if (at.kind != K::Pointer)
            {
                return {};
            }
            auto  p = at.element, q = bt.element;
            auto& pt = t.get(p);
            auto& qt = t.get(q);
            if (t.unqualify(p) == t.unqualify(q) && contains(qt.cv, pt.cv))
            {
                return yes(
                    R::Exact,
                    std::popcount(unsigned(qt.cv) ^ unsigned(pt.cv))
                );
            }
            if (t.is_void(q) && pt.kind != K::Function
                && contains(qt.cv, pt.cv))
            {
                return yes(R::Conversion);
            }
            if (pt.kind == K::Function && qt.kind == K::Function
                && pt.element == qt.element && pt.parameters == qt.parameters
                && pt.msabi == qt.msabi && pt.variadic == qt.variadic && pt.noexcept_ && !qt.noexcept_)
            {
                return yes(R::Exact);
            }
            if (pt.kind == K::Record && qt.kind == K::Record)
            {
                auto path = base_path(t, p, q);
                if (path.status == Status::Valid)
                {
                    return contains(qt.cv, pt.cv)
                               ? yes(R::Conversion,
                                     std::popcount(
                                         unsigned(qt.cv) ^ unsigned(pt.cv)
                                     ))
                               : Conversion{};
                }
                return {path.status};
            }
            if (pt.kind == K::Pointer || qt.kind == K::Pointer)
            {
                // C++ [conv.qual]: multi-level qualification conversion.
                TypeId   cp = p, cq = q;
                bool     all_const = contains(qt.cv, CV::Const);
                unsigned qdiff =
                    std::popcount(unsigned(qt.cv) ^ unsigned(pt.cv));
                if (!contains(qt.cv, pt.cv))
                {
                    return {};
                }
                while (t.get(cp).kind == K::Pointer
                       && t.get(cq).kind == K::Pointer)
                {
                    cp        = t.get(cp).element;
                    cq        = t.get(cq).element;
                    auto& cpt = t.get(cp);
                    auto& cqt = t.get(cq);
                    if (!contains(cqt.cv, cpt.cv))
                    {
                        return {};
                    }
                    if (cqt.cv != cpt.cv)
                    {
                        if (!all_const)
                        {
                            return {};
                        }
                        qdiff +=
                            std::popcount(unsigned(cqt.cv) ^ unsigned(cpt.cv));
                    }
                    all_const = all_const && contains(cqt.cv, CV::Const);
                }
                if (t.get(cp).kind == K::Pointer
                    || t.get(cq).kind == K::Pointer)
                {
                    return unknown();
                }
                if (t.unqualify(cp) == t.unqualify(cq))
                {
                    return yes(R::Exact, qdiff);
                }
                if (t.is_void(cq) && t.get(cp).kind != K::Function)
                {
                    if (!all_const && t.get(cq).cv != t.get(cp).cv)
                    {
                        return {};
                    }
                    return yes(R::Conversion, qdiff);
                }
                return {};
            }
            return {};
        }
        return {};
    }
    enum class Operator : std::uint8_t
    {
        Add,
        Subtract,
        Multiply,
        Divide,
        Modulo,
        BitAnd,
        BitOr,
        BitXor,
        ShiftLeft,
        ShiftRight,
        Equal,
        NotEqual,
        Less,
        LessEqual,
        Greater,
        GreaterEqual,
        LogicalAnd,
        LogicalOr,
        Assign,
        Comma,
        AddAssign,
        SubtractAssign,
        MultiplyAssign,
        DivideAssign,
        ModuloAssign,
        BitAndAssign,
        BitOrAssign,
        BitXorAssign,
        ShiftLeftAssign,
        ShiftRightAssign,
        Count
    };
    enum class Test : std::uint8_t
    {
        Dependent,
        ClassOrEnum,
        ArithmeticPair,
        IntegralPair,
        ScalarPair,
        PointerInteger,
        CompatiblePointers,
        LeftModifiable,
        Assignable,
        Always
    };
    enum class Action : std::uint8_t
    {
        Reject,
        Defer,
        External,
        CommonArithmetic,
        PromotedLeft,
        Boolean,
        PointerAdd,
        PointerSubtract,
        PointerDifference,
        Assignment,
        Comma,
        CompoundAssignment
    };

    struct DecisionNode
    {
        Test          test;
        std::uint16_t yes, no;
    };

    // A terminal is tagged in the high bit. All edges point to higher test
    // indices or terminals. Shared nodes implement a decision DAG, not a table
    // that enumerates the Cartesian product of concrete types.
    constexpr std::uint16_t terminal(Action a)
    {
        return std::uint16_t(0x8000u | unsigned(a));
    }

    inline constexpr auto kReject     = terminal(Action::Reject),
                          kDefer      = terminal(Action::Defer),
                          kExternal   = terminal(Action::External),
                          kArithmetic = terminal(Action::CommonArithmetic),
                          kBool       = terminal(Action::Boolean);
    // BEGIN GENERATED DECISION DAG
    inline constexpr DecisionNode kDecisionTree[] = {
        {Test::Dependent, terminal(Action::Defer), 1},
        {Test::ClassOrEnum, terminal(Action::External), 2},
        {Test::ArithmeticPair, terminal(Action::CommonArithmetic), 3},
        {Test::PointerInteger,
         terminal(Action::PointerAdd),
         terminal(Action::Reject)},
        {Test::Dependent, terminal(Action::Defer), 5},
        {Test::ClassOrEnum, terminal(Action::External), 6},
        {Test::ArithmeticPair, terminal(Action::CommonArithmetic), 7},
        {Test::PointerInteger, terminal(Action::PointerSubtract), 8},
        {Test::CompatiblePointers,
         terminal(Action::PointerDifference),
         terminal(Action::Reject)},
        {Test::Dependent, terminal(Action::Defer), 10},
        {Test::ClassOrEnum, terminal(Action::External), 11},
        {Test::ArithmeticPair,
         terminal(Action::CommonArithmetic),
         terminal(Action::Reject)},
        {Test::Dependent, terminal(Action::Defer), 13},
        {Test::ClassOrEnum, terminal(Action::External), 14},
        {Test::IntegralPair,
         terminal(Action::CommonArithmetic),
         terminal(Action::Reject)},
        {Test::Dependent, terminal(Action::Defer), 16},
        {Test::ClassOrEnum, terminal(Action::External), 17},
        {Test::IntegralPair,
         terminal(Action::PromotedLeft),
         terminal(Action::Reject)},
        {Test::Dependent, terminal(Action::Defer), 19},
        {Test::ClassOrEnum, terminal(Action::External), 20},
        {Test::ArithmeticPair, terminal(Action::Boolean), 21},
        {Test::CompatiblePointers,
         terminal(Action::Boolean),
         terminal(Action::Reject)},
        {Test::Dependent, terminal(Action::Defer), 23},
        {Test::ClassOrEnum, terminal(Action::External), 24},
        {Test::ScalarPair, terminal(Action::Boolean), terminal(Action::Reject)},
        {Test::Dependent, terminal(Action::Defer), 26},
        {Test::ClassOrEnum, terminal(Action::External), 27},
        {Test::LeftModifiable, 28, terminal(Action::Reject)},
        {Test::Assignable,
         terminal(Action::Assignment),
         terminal(Action::Reject)},
        {Test::Dependent, terminal(Action::Defer), 30},
        {Test::ClassOrEnum,
         terminal(Action::External),
         terminal(Action::Comma)},
        {Test::Dependent, terminal(Action::Defer), 32},
        {Test::ClassOrEnum, terminal(Action::External), 33},
        {Test::LeftModifiable,
         terminal(Action::CompoundAssignment),
         terminal(Action::Reject)},
    };
    inline constexpr std::array<std::uint16_t, unsigned(Operator::Count)>
        kRoots = {0,  4,  9,  9,  12, 12, 12, 12, 15, 15, 18, 18, 18, 18, 18,
                  18, 22, 22, 25, 29, 31, 31, 31, 31, 31, 31, 31, 31, 31, 31};

    // END GENERATED DECISION DAG
    consteval bool validate_tree()
    {
        for (auto r : kRoots)
        {
            if (r >= std::size(kDecisionTree))
            {
                return false;
            }
        }
        for (std::size_t i = 0; i < std::size(kDecisionTree); ++i)
        {
            for (auto n : {kDecisionTree[i].yes, kDecisionTree[i].no})
            {
                if (n & 0x8000u)
                {
                    if ((n & 0x7fffu) > unsigned(Action::CompoundAssignment))
                    {
                        return false;
                    }
                }
                else if (n <= i || n >= std::size(kDecisionTree))
                {
                    return false;
                }
            }
        }
        return true;
    }

    static_assert(validate_tree());

    constexpr bool compound_assignment(Operator op) noexcept
    {
        return op >= Operator::AddAssign && op < Operator::Count;
    }

    constexpr Operator underlying(Operator op)
    {
        if (!compound_assignment(op))
        {
            throw std::invalid_argument("not compound assignment");
        }
        return Operator(unsigned(op) - unsigned(Operator::AddAssign));
    }

    struct RuleResult
    {
        Status status = Status::Invalid;
        Error  error  = Error::Type;
        Action action = Action::Reject;
        Expr   expression{};
        TypeId left{}, right{};
    };

    class RuleEngine final
    {
        Types& types_;

      public:

        explicit RuleEngine(Types& t)
            : types_(t)
        {}

        [[nodiscard]] RuleResult binary(Operator op, Expr x, Expr y)
        {
            auto& t = types_;
            if (op >= Operator::Count)
            {
                fail(Error::Type, "invalid semantic operator");
            }
            auto  a = decay(t, x.type), b = decay(t, y.type);
            auto& at  = t.get(a);
            auto& bt  = t.get(b);
            auto  ptr = [](Type const& z)
            {
                return z.kind == TypeKind::Pointer;
            };
            auto classlike = [](Type const& z)
            {
                return z.kind == TypeKind::Record || z.kind == TypeKind::Enum;
            };
            Conversion assign;
            if (op == Operator::Assign)
            {
                assign = convert(t, y, t.remove_reference(x.type));
            }
            auto complete_object = [&](TypeId p)
            {
                auto& z = t.get(p);
                return !t.is_void(p) && z.kind != TypeKind::Function
                       && (z.kind != TypeKind::Record || t.record(p) != nullptr)
                       && z.kind != TypeKind::Dependent
                       && (z.kind != TypeKind::Array || z.extent);
            };
            auto pointer_integer = [&]
            {
                return (ptr(at) && t.integral(b) && complete_object(at.element))
                       || (op == Operator::Add && ptr(bt) && t.integral(a)
                           && complete_object(bt.element));
            };
            auto equal = op == Operator::Equal || op == Operator::NotEqual;
            auto relation =
                op >= Operator::Less && op <= Operator::GreaterEqual;
            auto common_record_pointer = [&]() -> TypeId
            {
                if (!ptr(at) || !ptr(bt) || !t.record(at.element)
                    || !t.record(bt.element))
                {
                    return {};
                }
                auto p = at.element, q = bt.element;
                auto cv = merge(t.get(p).cv, t.get(q).cv);
                if (t.unqualify(p) == t.unqualify(q))
                {
                    return t.pointer(t.qualify(t.unqualify(p), cv));
                }
                if (base_path(t, p, q).status == Status::Valid)
                {
                    return t.pointer(t.qualify(t.unqualify(q), cv));
                }
                if (base_path(t, q, p).status == Status::Valid)
                {
                    return t.pointer(t.qualify(t.unqualify(p), cv));
                }
                return {};
            };
            auto compatible = [&]
            {
                if (ptr(at) && ptr(bt))
                {
                    auto p = at.element, q = bt.element;
                    if (op == Operator::Subtract)
                    {
                        return t.unqualify(p) == t.unqualify(q)
                               && complete_object(p);
                    }
                    if (relation
                        && (t.get(p).kind == TypeKind::Function
                            || t.get(q).kind == TypeKind::Function))
                    {
                        return false;
                    }
                    return t.unqualify(p) == t.unqualify(q)
                           || (equal && bool(common_record_pointer()))
                           || (equal && (t.is_void(p) || t.is_void(q))
                               && t.get(p).kind != TypeKind::Function
                               && t.get(q).kind != TypeKind::Function);
                }
                if (equal)
                {
                    return (ptr(at)
                            && (is_nullptr(t, b)
                                || (y.null_constant && t.integral(b))))
                           || (ptr(bt)
                               && (is_nullptr(t, a)
                                   || (x.null_constant && t.integral(a))))
                           || (is_nullptr(t, a) && is_nullptr(t, b));
                }
                return false;
            };
            auto modifiable = [&]
            {
                auto& z = t.get(t.remove_reference(x.type));
                return x.category == Category::LValue
                       && !contains(z.cv, CV::Const)
                       && z.kind != TypeKind::Array
                       && z.kind != TypeKind::Function
                       && !t.is_void(t.remove_reference(x.type));
            };
            auto test = [&](Test q)
            {
                switch (q)
                {
                    case Test::Dependent:
                        return dependent(t, x.type) || dependent(t, y.type);
                    case Test::ClassOrEnum:
                        return classlike(at) || classlike(bt);
                    case Test::ArithmeticPair:
                        return t.arithmetic(a) && t.arithmetic(b);
                    case Test::IntegralPair:
                        return bool(t.integral(a)) && bool(t.integral(b));
                    case Test::ScalarPair:
                        return scalar(t, a) && scalar(t, b);
                    case Test::PointerInteger:
                        return pointer_integer();
                    case Test::CompatiblePointers:
                        return compatible();
                    case Test::LeftModifiable:
                        return modifiable();
                    case Test::Assignable:
                        return assign.status == Status::Valid;
                    default:
                        return true;
                }
            };
            if ((op == Operator::Add || op == Operator::Subtract)
                && ((ptr(at)
                     && (t.get(at.element).kind == TypeKind::Dependent
                         || (t.get(at.element).kind == TypeKind::Record
                             && !t.record(at.element))))
                    || (ptr(bt)
                        && (t.get(bt.element).kind == TypeKind::Dependent
                            || (t.get(bt.element).kind == TypeKind::Record
                                && !t.record(bt.element))))))
            {
                return {
                    Status::Unsupported,
                    Error::Unsupported,
                    Action::External
                };
            }
            auto index = kRoots[unsigned(op)];
            while (!(index & 0x8000u))
            {
                auto n = kDecisionTree[index];
                index  = test(n.test) ? n.yes : n.no;
            }
            auto       action = Action(index & 0x7fffu);
            RuleResult r{Status::Valid, Error::None, action};
            auto       result = [&](TypeId id, Category c = Category::PRValue)
            {
                r.expression = {id, c, false};
            };
            switch (action)
            {
                case Action::Reject:
                    return {
                        op == Operator::Assign
                                && assign.status == Status::Unsupported
                                && modifiable()
                            ? Status::Unsupported
                            : Status::Invalid,
                        (op == Operator::Assign || compound_assignment(op))
                                && !modifiable()
                            ? Error::NotModifiable
                            : Error::Type,
                        action
                    };
                case Action::Defer:
                    return {Status::Pending, Error::Missing, action};
                case Action::External:
                    return {Status::Unsupported, Error::Unsupported, action};
                case Action::CommonArithmetic:
                    r.left = r.right = t.common_arithmetic(a, b);
                    result(r.left);
                    break;
                case Action::PromotedLeft:
                    r.left  = t.promote(a);
                    r.right = t.promote(b);
                    result(r.left);
                    break;
                case Action::Boolean:
                    if (t.arithmetic(a) && t.arithmetic(b)
                        && op != Operator::LogicalAnd
                        && op != Operator::LogicalOr)
                    {
                        r.left = r.right = t.common_arithmetic(a, b);
                    }
                    else if (equal && common_record_pointer())
                    {
                        r.left = r.right = common_record_pointer();
                    }
                    else
                    {
                        r.left  = a;
                        r.right = b;
                    }
                    result(t.builtin(Builtin::Bool));
                    break;
                case Action::PointerAdd:
                case Action::PointerSubtract:
                    r.left  = ptr(at) ? a : t.promote(a);
                    r.right = ptr(bt) ? b : t.promote(b);
                    result(ptr(at) ? a : b);
                    break;
                case Action::PointerDifference:
                {
                    r.left      = a;
                    r.right     = b;
                    auto target = t.target();
                    result(t.builtin(
                        target.pointer_bits == target.int_bits ? Builtin::Int
                        : target.pointer_bits == target.long_bits
                            ? Builtin::Long
                            : Builtin::LongLong
                    ));
                    break;
                }
                case Action::CompoundAssignment:
                {
                    auto inner = binary(underlying(op), x, y);
                    if (inner.status != Status::Valid)
                    {
                        return inner;
                    }
                    auto lhs  = t.remove_reference(x.type);
                    auto conv = convert(t, inner.expression, lhs);
                    if (conv.status != Status::Valid)
                    {
                        return {conv.status, Error::Conversion, action};
                    }
                    r.left  = inner.left;
                    r.right = inner.right;
                    result(lhs, Category::LValue);
                    break;
                }
                case Action::Assignment:
                    r.left  = t.remove_reference(x.type);
                    r.right = t.unqualify(r.left);
                    result(r.left, Category::LValue);
                    break;
                case Action::Comma:
                    r.expression               = y;
                    r.expression.null_constant = false;
                    break;
            }
            return r;
        }
    };

    inline std::optional<Operator> binary_operator(std::string_view s)
    {
        constexpr std::array names = {
            "+",  "-",  "*",  "/",  "%",  "&",  "|",  "^",  "<<",  ">>",
            "==", "!=", "<",  "<=", ">",  ">=", "&&", "||", "=",   ",",
            "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>="
        };
        for (unsigned i = 0; i < names.size(); ++i)
        {
            if (s == names[i])
            {
                return Operator(i);
            }
        }
        return {};
    }

    // No sum of ranks: a candidate must be no worse for every argument and
    // strictly better for one, or win a supported C++ tie breaker.
    struct Candidate
    {
        std::uint64_t       id = 0;
        std::vector<TypeId> parameters;
        Status              constraints = Status::Valid;
        bool        variadic = false, deleted = false, templated = false;
        std::size_t defaults = 0;
    };

    struct OverloadResult
    {
        Status        status    = Status::Invalid;
        Error         error     = Error::NoCandidate;
        std::uint64_t candidate = 0;
    };

    template <class Convert>
    inline OverloadResult overload_with(
        Types&                     t,
        std::span<Candidate const> candidates,
        std::span<Expr const>      args,
        Convert&&                  conversion,
        std::size_t                budget = 4096
    )
    {
        if (candidates.size() > budget || args.size() > budget)
        {
            return {Status::Limit, Error::Budget};
        }
        std::set<std::uint64_t> ids;

        struct Viable
        {
            Candidate const*        c;
            std::vector<Conversion> ranks;
        };

        std::vector<Viable> viable;
        bool                pending = false, unsupported = false;
        for (auto& c : candidates)
        {
            if (!c.id || !ids.insert(c.id).second
                || c.defaults > c.parameters.size())
            {
                fail(Error::Type, "invalid overload candidate");
            }
            if (c.constraints == Status::Invalid
                || args.size() < c.parameters.size() - c.defaults
                || (!c.variadic && args.size() > c.parameters.size()))
            {
                continue;
            }
            if (c.constraints == Status::Conflict)
            {
                return {Status::Conflict, Error::Conflict};
            }
            Viable v{&c, {}};
            bool   bad = false, wait = c.constraints == Status::Pending,
                   unknown = c.constraints == Status::Unsupported
                             || c.constraints == Status::Limit;
            for (std::size_t i = 0; i < args.size(); ++i)
            {
                auto rank =
                    i < c.parameters.size()
                        ? conversion(args[i], c.parameters[i])
                        : Conversion{Status::Valid, ConversionRank::Ellipsis};
                bad |= rank.status == Status::Invalid;
                wait |= rank.status == Status::Pending;
                unknown |= rank.status == Status::Unsupported
                           || rank.status == Status::Limit;
                v.ranks.push_back(rank);
            }
            if (bad)
            {
                continue;
            }
            if (wait)
            {
                pending = true;
                continue;
            }
            if (unknown)
            {
                unsupported = true;
                continue;
            }
            viable.push_back(std::move(v));
        }
        if (pending)
        {
            return {Status::Pending, Error::Missing};
        }
        if (unsupported)
        {
            return {Status::Unsupported, Error::Unsupported};
        }
        if (viable.empty())
        {
            return {};
        }
        auto better = [&](Viable const& a, Viable const& b)
        {
            bool strict = false;
            for (std::size_t i = 0; i < a.ranks.size(); ++i)
            {
                auto ar = a.ranks[i].rank, br = b.ranks[i].rank;
                if (ar > br)
                {
                    return false;
                }
                if (ar < br)
                {
                    strict = true;
                    continue;
                }
                if (ar == ConversionRank::UserDefined
                    && a.ranks[i].user_function
                    && a.ranks[i].user_function == b.ranks[i].user_function
                    && a.ranks[i].after != b.ranks[i].after)
                {
                    if (a.ranks[i].after > b.ranks[i].after)
                    {
                        return false;
                    }
                    strict = true;
                    continue;
                }
                if (i < a.c->parameters.size() && i < b.c->parameters.size())
                {
                    auto ap = a.c->parameters[i], bp = b.c->parameters[i];
                    if (t.reference(ap) && t.reference(bp))
                    {
                        auto& at = t.get(ap);
                        auto& bt = t.get(bp);
                        if (t.unqualify(at.element) == t.unqualify(bt.element))
                        {
                            if (args[i].category != Category::LValue
                                && at.kind != bt.kind)
                            {
                                if (at.kind == TypeKind::LReference)
                                {
                                    return false;
                                }
                                strict = true;
                                continue;
                            }
                            auto ac = t.get(at.element).cv,
                                 bc = t.get(bt.element).cv;
                            if (ac != bc)
                            {
                                if (!contains(bc, ac))
                                {
                                    return false;
                                }
                                strict = true;
                                continue;
                            }
                        }
                    }
                }
                if (ar == ConversionRank::Conversion
                    && i < a.c->parameters.size() && i < b.c->parameters.size())
                {
                    auto  ap = a.c->parameters[i], bp = b.c->parameters[i];
                    auto  source = decay(t, args[i].type);
                    auto& at     = t.get(ap);
                    auto& bt     = t.get(bp);
                    auto& st     = t.get(source);
                    if (st.kind == TypeKind::Pointer)
                    {
                        bool ab = at.kind == TypeKind::Builtin
                                  && at.builtin == Builtin::Bool,
                             bb = bt.kind == TypeKind::Builtin
                                  && bt.builtin == Builtin::Bool;
                        if (ab != bb)
                        {
                            if (ab)
                            {
                                return false;
                            }
                            strict = true;
                            continue;
                        }
                    }
                    if ((at.kind == TypeKind::Pointer
                         && bt.kind == TypeKind::Pointer
                         && st.kind == TypeKind::Pointer)
                        || (t.reference(ap) && t.reference(bp)
                            && t.record(source)))
                    {
                        auto x = at.element, y = bt.element;
                        if (at.kind == TypeKind::Pointer
                            && t.is_void(x) != t.is_void(y))
                        {
                            if (t.is_void(x))
                            {
                                return false;
                            }
                            strict = true;
                            continue;
                        }
                        if (t.record(x) && t.record(y)
                            && t.unqualify(x) != t.unqualify(y))
                        {
                            if (base_path(t, x, y).status == Status::Valid)
                            {
                                strict = true;
                                continue;
                            }
                            if (base_path(t, y, x).status == Status::Valid)
                            {
                                return false;
                            }
                        }
                    }
                    if (t.record(source) && at.kind == TypeKind::Record
                        && bt.kind == TypeKind::Record
                        && t.unqualify(ap) != t.unqualify(bp))
                    {
                        if (base_path(t, ap, bp).status == Status::Valid)
                        {
                            strict = true;
                            continue;
                        }
                        if (base_path(t, bp, ap).status == Status::Valid)
                        {
                            return false;
                        }
                    }
                }
                if (a.ranks[i].qualification != b.ranks[i].qualification)
                {
                    if ((ar == ConversionRank::Exact
                         || ar == ConversionRank::Conversion)
                        && i < a.c->parameters.size()
                        && i < b.c->parameters.size())
                    {
                        auto& at = t.get(a.c->parameters[i]);
                        auto& bt = t.get(b.c->parameters[i]);
                        if (at.kind == TypeKind::Pointer
                            && bt.kind == TypeKind::Pointer
                            && t.unqualify(at.element)
                                   == t.unqualify(bt.element))
                        {
                            auto ac = t.get(at.element).cv,
                                 bc = t.get(bt.element).cv;
                            if (!contains(bc, ac))
                            {
                                return false;
                            }
                            strict = true;
                            continue;
                        }
                    }
                    return false;
                }
            }
            return strict
                   || (!a.c->templated && b.c->templated
                       && a.c->parameters == b.c->parameters);
        };
        // A candidate that beats all others is the only accepted winner.
        std::size_t winner = 0;
        for (std::size_t i = 1; i < viable.size(); ++i)
        {
            if (better(viable[i], viable[winner]))
            {
                winner = i;
            }
        }
        for (std::size_t i = 0; i < viable.size(); ++i)
        {
            if (i != winner && !better(viable[winner], viable[i]))
            {
                return {Status::Invalid, Error::Ambiguous};
            }
        }
        auto& c = *viable[winner].c;
        return c.deleted ? OverloadResult{Status::Invalid, Error::Deleted, c.id}
                         : OverloadResult{Status::Valid, Error::None, c.id};
    }

    inline OverloadResult overload(
        Types&                     t,
        std::span<Candidate const> candidates,
        std::span<Expr const>      args,
        std::size_t                budget = 4096
    )
    {
        return overload_with(
            t,
            candidates,
            args,
            [&](Expr e, TypeId dst)
            {
                return convert(t, e, dst);
            },
            budget
        );
    }
    enum class ConstraintOp : std::uint8_t
    {
        Atom,
        And,
        Or
    };

    struct ConstraintNode
    {
        ConstraintOp  op   = ConstraintOp::Atom;
        std::uint32_t left = 0, right = 0;
        std::uint64_t atom = 0;
    };

    // Short-circuit substitution. Unknown LHS does not speculate on RHS;
    // invalid substitution is supplied as false by the immediate-context
    // caller.
    template <class Atom>
    Status constraint(
        std::span<ConstraintNode const> nodes,
        std::uint32_t                   root,
        Atom&&                          evaluate,
        std::uint64_t                   budget = 100'000
    )
    {
        if (root >= nodes.size())
        {
            fail(Error::Type, "constraint root");
        }
        for (std::size_t i = 0; i < nodes.size(); ++i)
        {
            auto n = nodes[i];
            if (n.op > ConstraintOp::Or
                || (n.op != ConstraintOp::Atom
                    && (n.left >= i || n.right >= i)))
            {
                fail(Error::Type, "invalid constraint DAG");
            }
        }

        struct Frame
        {
            std::uint32_t id;
            bool          rhs = false;
        };

        std::vector<Frame>    stack{{root}};
        std::optional<Status> result;
        while (!stack.empty())
        {
            if (!budget--)
            {
                return Status::Limit;
            }
            auto& f = stack.back();
            auto  n = nodes[f.id];
            if (n.op == ConstraintOp::Atom)
            {
                result = evaluate(n.atom);
                stack.pop_back();
                continue;
            }
            if (!f.rhs && !result)
            {
                stack.push_back({n.left});
                continue;
            }
            if (!f.rhs)
            {
                auto v = *result;
                if (v != Status::Valid && v != Status::Invalid)
                {
                    stack.pop_back();
                    continue;
                }
                if ((n.op == ConstraintOp::And && v == Status::Invalid)
                    || (n.op == ConstraintOp::Or && v == Status::Valid))
                {
                    stack.pop_back();
                    continue;
                }
                result.reset();
                f.rhs = true;
                stack.push_back({n.right});
                continue;
            }
            stack.pop_back();
        }
        return result.value_or(Status::Unsupported);
    }

    // P subsumes Q iff every DNF clause of P intersects every CNF clause
    // of Q in an identical atomic constraint. Atom IDs are identity keys
    // supplied by the caller (source expression + parameter mapping), never
    // a hash of expression spelling or of its evaluated truth value.
    inline bool constraint_subsumes(
        std::span<ConstraintNode const> nodes,
        std::uint32_t                   p,
        std::uint32_t                   q,
        std::size_t                     budget = 100'000
    )
    {
        if (p >= nodes.size() || q >= nodes.size())
        {
            fail(Error::Type, "constraint subsumption root");
        }
        auto debit = [&](std::size_t n = 1)
        {
            if (n > budget)
            {
                fail(Error::Budget, "constraint normalization budget");
            }
            budget -= n;
        };
        debit(nodes.size());
        for (std::size_t i = 0; i < nodes.size(); ++i)
        {
            auto n = nodes[i];
            if (n.op > ConstraintOp::Or
                || (n.op == ConstraintOp::Atom ? !n.atom
                                               : (n.left >= i || n.right >= i)))
            {
                fail(Error::Type, "invalid constraint identity DAG");
            }
        }
        using Clause = std::vector<std::uint64_t>;
        using Form   = std::vector<Clause>;
        auto form    = [&](std::uint32_t root, bool dnf)
        {
            debit(nodes.size());
            std::vector<bool> needed(nodes.size());
            needed[root] = true;
            for (std::size_t i = root + std::size_t(1); i--;)
            {
                if (needed[i] && nodes[i].op != ConstraintOp::Atom)
                {
                    needed[nodes[i].left]  = true;
                    needed[nodes[i].right] = true;
                }
            }
            debit(nodes.size());
            std::vector<Form> work(nodes.size());
            for (std::size_t i = 0; i <= root; ++i)
            {
                if (needed[i])
                {
                    auto  n    = nodes[i];
                    auto& dest = work[i];
                    if (n.op == ConstraintOp::Atom)
                    {
                        debit(2);
                        dest.push_back({n.atom});
                        continue;
                    }
                    auto& a       = work[n.left];
                    auto& b       = work[n.right];
                    bool  product = dnf ? n.op == ConstraintOp::And
                                        : n.op == ConstraintOp::Or;
                    if (!product)
                    {
                        for (auto& v : a)
                        {
                            debit();
                            debit(v.size());
                            dest.push_back(v);
                        }
                        for (auto& v : b)
                        {
                            debit();
                            debit(v.size());
                            dest.push_back(v);
                        }
                    }
                    else
                    {
                        if (!b.empty() && a.size() > budget / b.size())
                        {
                            fail(
                                Error::Budget,
                                "constraint normal form expansion"
                            );
                        }
                        for (auto& x : a)
                        {
                            for (auto& y : b)
                            {
                                debit();
                                debit(x.size());
                                debit(y.size());
                                Clause v;
                                std::ranges::set_union(
                                    x,
                                    y,
                                    std::back_inserter(v)
                                );
                                dest.push_back(std::move(v));
                            }
                        }
                    }
                }
            }
            return std::move(work[root]);
        };
        auto left = form(p, true), right = form(q, false);
        for (auto& a : left)
        {
            for (auto& b : right)
            {
                debit();
                bool        common = false;
                std::size_t i = 0, j = 0;
                while (i < a.size() && j < b.size())
                {
                    debit();
                    if (a[i] == b[j])
                    {
                        common = true;
                        break;
                    }
                    if (a[i] < b[j])
                    {
                        ++i;
                    }
                    else
                    {
                        ++j;
                    }
                }
                if (!common)
                {
                    return false;
                }
            }
        }
        return true;
    }

}  // namespace light::sema
