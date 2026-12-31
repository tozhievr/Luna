// Shared AST identity and syntax-role vocabulary. No dependency on Green/Red
// storage.
export module light.ast.types;
import std;
export import light.ast.catalog;
export import light.ast.source;
import light.lexer.types;

export namespace light::ast
{
    using TokenKind = light::lexer::TokenType;

    struct NodeId
    {
        std::uint64_t
            store = 0,
            slot  = 0;  // zero is invalid; never reuse IDs inside an arena

        explicit constexpr operator bool() const noexcept
        {
            return store != 0 && slot != 0;
        }

        friend constexpr auto operator<=>(NodeId, NodeId) = default;
    };

    static_assert(sizeof(NodeId) == 16);

    struct NodeIdHash
    {
        constexpr std::size_t operator()(NodeId id) const noexcept
        {
            auto h = id.store
                     ^ (id.slot + 0x9e37'79b9'7f4a'7c15ull + (id.store << 6)
                        + (id.store >> 2));
            return static_cast<std::size_t>(h);
        }
    };
    enum class Role : std::uint16_t
    {
        Unspecified,
        Token,
        Trivia,
        Item,
        Name,
        Qualifier,
        Specifier,
        Attribute,
        Annotation,
        Type,
        Declarator,
        Parameter,
        Argument,
        TemplateHead,
        TemplateParameter,
        TemplateArgument,
        Constraint,
        Requirement,
        Capture,
        Operator,
        Operand,
        Left,
        Right,
        Condition,
        Init,
        Increment,
        Then,
        Else,
        Body,
        Callee,
        Base,
        Member,
        Index,
        Value,
        Initializer,
        Result,
        Label,
        Target,
        Handler,
        Exception,
        Contract,
        ReturnType,
        Message,
        Bound,
        Pattern,
        Guard,
        Arm,
        Format,
        Text,
        Opening,
        Closing,
        Separator,
        Ellipsis,
        Designator,
        Module,
        Partition,
        Export,
        Recovery,
        Missing,
        Alternative,
        Count
    };

    // Role requirements are for normalized nodes, not a substitute for grammar
    // parsing. Grammar-level nodes accept ordered role-tagged edges (including
    // punctuation/trivia).
    constexpr std::array<Role, 3> RequiredRoles(NodeKind kind) noexcept
    {
        using K = NodeKind;
        using R = Role;
        switch (kind)
        {
            case K::BinaryExpression:
            case K::BinaryOperatorExpression:
            case K::ThreeWayComparisonExpression:
            case K::PointerToMemberExpression:
            case K::SimpleAssignmentExpression:
            case K::CompoundAssignmentExpression:
            case K::ImplicationExpression:
            case K::UnicodeOperatorExpression:
            case K::BacktickInfixExpression:
                return {R::Left, R::Operator, R::Right};
            case K::UnaryOperatorExpression:
                return {R::Operator, R::Operand, R::Unspecified};
            case K::TernaryExpression:
                return {R::Condition, R::Then, R::Else};
            case K::CallExpression:
            case K::PostfixCallExpression:
            case K::FunctionCallExpression:
                return {R::Callee, R::Unspecified, R::Unspecified};
            case K::SubscriptExpression:
            case K::PostfixSubscriptExpression:
                return {R::Base, R::Unspecified, R::Unspecified};
            case K::MemberAccessExpression:
            case K::ArrowMemberAccessExpression:
            case K::SplicedMemberAccessExpression:
            case K::SplicedArrowMemberAccessExpression:
            case K::PostfixMemberAccessExpression:
            case K::ClassMemberAccessExpression:
                return {R::Base, R::Member, R::Unspecified};
            case K::IfStatement:
            case K::IfConstexprStatement:
                return {R::Condition, R::Then, R::Unspecified};
            case K::IfElseStatement:
            case K::IfConstexprElseStatement:
                return {R::Condition, R::Then, R::Else};
            case K::WhileStatement:
            case K::DoWhileStatement:
            case K::SwitchStatement:
                return {R::Condition, R::Body, R::Unspecified};
            case K::ForStatement:
            case K::RangeForStatement:
            case K::ExpansionStatement:
                return {R::Body, R::Unspecified, R::Unspecified};
            case K::LabeledBreakStatement:
            case K::LabeledContinueStatement:
            case K::GotoStatement:
                return {R::Label, R::Unspecified, R::Unspecified};
            case K::ParenthesizedExpression:
            case K::CoAwaitExpression:
                return {R::Operand, R::Unspecified, R::Unspecified};
            case K::ContractAssertStatement:
            case K::Precondition:
            case K::Postcondition:
                return {R::Condition, R::Unspecified, R::Unspecified};
            default:
                return {};
        }
    }

    namespace identity_detail
    {
        inline std::atomic<std::uint64_t> next_store{1};

        inline std::uint64_t next_id(std::atomic<std::uint64_t>& counter)
        {
            auto n = counter.load(std::memory_order_relaxed);
            for (;;)
            {
                if (n == std::numeric_limits<std::uint64_t>::max())
                {
                    throw std::overflow_error("Light AST: identity exhausted");
                }
                if (counter.compare_exchange_weak(
                        n,
                        n + 1,
                        std::memory_order_relaxed
                    ))
                {
                    return n;
                }
            }
        }

        inline std::uint64_t allocate_store()
        {
            return next_id(next_store);
        }
    }  // namespace identity_detail
}  // namespace light::ast
