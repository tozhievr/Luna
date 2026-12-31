// Speculation is pure: branch-local drafts contain no graph IDs or side
// effects.
export module light.parser.grammar;
import std;
export import light.parser.types;
import light.ast.catalog;

export namespace light::parser::grammar
{
    using Index                 = std::uint32_t;
    inline constexpr Index none = std::numeric_limits<Index>::max();

    struct Edge
    {
        Role  role;
        Index index;
    };

    struct Draft
    {
        NodeKind                 kind;
        ByteRange                range;
        std::optional<ByteRange> name;
        std::optional<T>         token;
        std::vector<Edge>        edges;
        std::size_t              height = 1;
    };

    struct Symbol
    {
        ByteRange   name;
        std::string identifier;
        NameClass   classification;
        Index       declaration;
    };

    struct Plan
    {
        std::vector<Draft>         nodes;
        Index                      root = none;
        std::vector<Symbol>        symbols;
        std::optional<std::string> type_probe;
        std::vector<Lexeme>        function_probes;
        std::vector<Symbol>        template_symbols;
    };

    struct Reject
    {};

    struct LimitExceeded : std::length_error
    {
        using std::length_error::length_error;
    };
    enum class Context
    {
        Unit,
        Namespace,
        Class,
        Block
    };
    enum class HeaderForm
    {
        Namespace,
        Class,
        Function,
        Block,
        Control,
        Else,
        Export,
        Consteval,
        Enum
    };

    struct Header
    {
        HeaderForm form;
        Plan       plan;
        Role       body_role       = Role::Body;
        bool       needs_semicolon = false;
    };

    class Reader final
    {
        std::span<Lexeme const>   ts_;
        ast::SourceText const&    src_;
        Limits const&             lim_;
        LanguageProfile           profile_;
        std::size_t               at_ = 0, steps_ = 0, depth_ = 0, edges_ = 0;
        Plan                      p_;
        bool                      direct_ = false;
        std::optional<ByteOffset> second_angle_;

        struct Depth
        {
            Reader& r;

            explicit Depth(Reader& x)
                : r(x)
            {
                if (r.depth_ >= r.lim_.max_expression_depth)
                {
                    throw LimitExceeded("parser recursion budget");
                }
                ++r.depth_;
            }

            ~Depth()
            {
                --r.depth_;
            }
        };

        void tick()
        {
            if (steps_ >= lim_.max_grammar_steps)
            {
                throw LimitExceeded("parser grammar work budget");
            }
            ++steps_;
        }

        [[nodiscard]] T peek(std::size_t off = 0) const noexcept
        {
            return second_angle_ ? (off == 0 ? T::Greater : T::EndOfFile)
                   : off < ts_.size() - at_ ? ts_[at_ + off].kind
                                            : T::EndOfFile;
        }

        [[nodiscard]] bool end() const noexcept
        {
            return at_ == ts_.size() && !second_angle_;
        }

        Lexeme const& take()
        {
            tick();
            if (at_ == ts_.size() || second_angle_)
            {
                throw Reject{};
            }
            return ts_[at_++];
        }

        bool eat(T t)
        {
            if (peek() != t)
            {
                return false;
            }
            (void)take();
            return true;
        }

        Lexeme const& need(T t)
        {
            if (peek() != t)
            {
                throw Reject{};
            }
            return take();
        }

        [[nodiscard]] bool word(
            std::string_view s,
            std::size_t      offset = 0
        ) const
        {
            return !second_angle_ && IsWord(peek(offset))
                   && Spelling(src_, ts_[at_ + offset]) == s;
        }

        [[nodiscard]] ByteRange span(std::size_t a, std::size_t b) const
        {
            if (a >= b || b > ts_.size())
            {
                throw Reject{};
            }
            return {
                ts_[a].range.begin,
                ts_[b - 1].range.end() - ts_[a].range.begin
            };
        }

        [[nodiscard]] ByteRange combine(ByteRange a, ByteRange b) const
        {
            return {a.begin, b.end() - a.begin};
        }

        [[nodiscard]] Index node(
            NodeKind                 k,
            ByteRange                r,
            std::vector<Edge>        e     = {},
            std::optional<ByteRange> name  = {},
            std::optional<T>         token = {}
        )
        {
            tick();
            if (!ast::IsEnabled(k, profile_))
            {
                throw Reject{};
            }
            if (p_.nodes.size() >= lim_.max_draft_nodes
                || p_.nodes.size() >= none
                || e.size() > lim_.max_draft_edges - edges_)
            {
                throw LimitExceeded("parser draft budget");
            }
            std::size_t h = 1;
            for (auto c : e)
            {
                if (c.index >= p_.nodes.size())
                {
                    throw std::logic_error("parser draft topology");
                }
                h = std::max(h, p_.nodes[c.index].height + 1);
            }
            if (h > lim_.max_expression_depth)
            {
                throw LimitExceeded("parser draft height budget");
            }
            edges_ += e.size();
            auto i = static_cast<Index>(p_.nodes.size());
            p_.nodes.push_back({k, r, name, token, std::move(e), h});
            return i;
        }

        [[nodiscard]] Index tok(Lexeme const& t)
        {
            return node(NodeKind::Token, t.range, {}, std::nullopt, t.kind);
        }

        [[nodiscard]] Index leaf(NodeKind k, Lexeme const& t)
        {
            return node(k, t.range);
        }

        [[nodiscard]] Index name_node(
            Lexeme const& t,
            NodeKind      k = NodeKind::IdentifierName
        )
        {
            return node(k, t.range, {}, t.range);
        }

        [[nodiscard]] ByteRange range(Index i) const
        {
            return p_.nodes[i].range;
        }

        [[nodiscard]] static std::optional<NodeKind> literal(T t)
        {
            switch (t)
            {
                case T::IntegerLiteralDecimal:
                    return NodeKind::DecimalIntegerLiteral;
                case T::IntegerLiteralBinary:
                    return NodeKind::BinaryIntegerLiteral;
                case T::IntegerLiteralOctal:
                    return NodeKind::OctalIntegerLiteral;
                case T::IntegerLiteralHexadecimal:
                    return NodeKind::HexadecimalIntegerLiteral;
                case T::IntegerLiteralOctalExplicit:
                    return NodeKind::ExplicitOctalIntegerLiteral;
                case T::FloatingLiteralDecimal:
                    return NodeKind::DecimalFloatingLiteral;
                case T::FloatingLiteralHexadecimal:
                    return NodeKind::HexadecimalFloatingLiteral;
                case T::KwTrue:
                case T::KwFalse:
                    return NodeKind::BooleanLiteral;
                case T::KwNullptr:
                    return NodeKind::NullptrLiteral;
                case T::UserDefinedIntegerLiteral:
                    return NodeKind::UserDefinedIntegerLiteral;
                case T::UserDefinedFloatingLiteral:
                    return NodeKind::UserDefinedFloatingPointLiteral;
                case T::UserDefinedCharacterLiteral:
                    return NodeKind::UserDefinedCharacterLiteral;
                case T::UserDefinedStringLiteral:
                    return NodeKind::UserDefinedStringLiteral;
                default:
                    break;
            }
            auto n = static_cast<std::uint16_t>(t);
            if (n >= 0x0140 && n <= 0x0144)
            {
                return NodeKind::CharacterLiteral;
            }
            if (n >= 0x0160 && n <= 0x0164)
            {
                return NodeKind::StringLiteral;
            }
            if (n >= 0x0165 && n <= 0x0169)
            {
                return NodeKind::RawStringLiteral;
            }
            return std::nullopt;
        }

        [[nodiscard]] static bool string_lit(T t)
        {
            auto n = static_cast<std::uint16_t>(t);
            return (n >= 0x0160 && n <= 0x0169)
                   || t == T::UserDefinedStringLiteral;
        }

        struct Op
        {
            int      precedence;
            bool     right;
            NodeKind kind;
        };

        [[nodiscard]] static std::optional<Op> binary(T t)
        {
            using K = NodeKind;
            switch (t)
            {
                case T::Comma:
                    return Op{1, false, K::CommaExpression};
                case T::Assign:
                    return Op{2, true, K::SimpleAssignmentExpression};
                case T::PlusAssign:
                case T::MinusAssign:
                case T::StarAssign:
                case T::SlashAssign:
                case T::PercentAssign:
                case T::BitwiseAndAssign:
                case T::BitwiseOrAssign:
                case T::BitwiseXorAssign:
                case T::ShiftLeftAssign:
                case T::ShiftRightAssign:
                    return Op{2, true, K::CompoundAssignmentExpression};
                case T::ExperimentalFatArrow:
                    return Op{3, true, K::ImplicationExpression};
                case T::LogicalOr:
                    return Op{4, false, K::LogicalOrExpression};
                case T::LogicalAnd:
                    return Op{5, false, K::LogicalAndExpression};
                case T::BitwiseOr:
                    return Op{6, false, K::InclusiveOrExpression};
                case T::BitwiseXor:
                    return Op{7, false, K::ExclusiveOrExpression};
                case T::BitwiseAnd:
                    return Op{8, false, K::AndExpression};
                case T::Equal:
                case T::NotEqual:
                    return Op{9, false, K::EqualityExpression};
                case T::Less:
                case T::Greater:
                case T::LessEqual:
                case T::GreaterEqual:
                    return Op{10, false, K::RelationalExpression};
                case T::Spaceship:
                    return Op{11, false, K::ThreeWayComparisonExpression};
                case T::ShiftLeft:
                case T::ShiftRight:
                    return Op{12, false, K::ShiftExpression};
                case T::Plus:
                case T::Minus:
                    return Op{13, false, K::AdditiveExpression};
                case T::Star:
                case T::Slash:
                case T::Percent:
                    return Op{14, false, K::MultiplicativeExpression};
                case T::DotStar:
                case T::ArrowStar:
                    return Op{15, false, K::PointerToMemberExpression};
                default:
                    return std::nullopt;
            }
        }

        // A physical >> is split only inside a type/template angle context.
        // The synthetic greater never becomes a physical AST token.
        [[nodiscard]] ByteOffset angle_close()
        {
            if (second_angle_)
            {
                auto end = *second_angle_;
                second_angle_.reset();
                return end;
            }
            if (peek() == T::Greater)
            {
                return take().range.end();
            }
            if (peek() == T::ShiftRight)
            {
                auto r = take().range;
                if (r.length != 2)
                {
                    throw Reject{};
                }
                second_angle_ = r.end();
                return r.begin + 1;
            }
            throw Reject{};
        }

        [[nodiscard]] bool angle_end() const
        {
            return second_angle_ || peek() == T::Greater
                   || peek() == T::ShiftRight;
        }

        [[nodiscard]] Index named_type(bool& simple)
        {
            Depth depth(*this);
            auto  a = at_;
            simple  = !eat(T::ScopeResolution);
            if (!IsWord(peek()))
            {
                throw Reject{};
            }
            auto              first = take();
            auto              last  = name_node(first);
            auto              end   = first.range.end();
            std::vector<Edge> parts;
            for (;;)
            {
                if (peek() == T::Less)
                {
                    simple     = false;
                    auto begin = range(last).begin;
                    (void)take();
                    std::vector<Edge> e{{Role::Name, last}};
                    if (!angle_end())
                    {
                        while (true)
                        {
                            if (at_ >= ts_.size() || second_angle_)
                            {
                                throw Reject{};
                            }
                            auto              arg_begin = ts_[at_].range.begin;
                            std::vector<Edge> ae;
                            ByteOffset        arg_end = arg_begin;
                            if (auto lit = literal(peek()))
                            {
                                auto tok = take();
                                arg_end  = tok.range.end();
                                ae.push_back({Role::Value, leaf(*lit, tok)});
                            }
                            else if (
                                IsBuiltin(peek()) || peek() == T::KwConst
                                || peek() == T::KwVolatile
                            )
                            {
                                auto b      = at_;
                                bool actual = false;
                                while (IsBuiltin(peek()) || peek() == T::KwConst
                                       || peek() == T::KwVolatile)
                                {
                                    actual |= IsBuiltin(peek());
                                    arg_end = take().range.end();
                                }
                                if (!actual)
                                {
                                    throw Reject{};
                                }
                                ae.push_back(
                                    {Role::Type,
                                     node(
                                         NodeKind::TypeSpecifierSeq,
                                         span(b, at_)
                                     )}
                                );
                            }
                            else
                            {
                                bool unused;
                                auto name = named_type(unused);
                                arg_end   = range(name).end();
                                ae.push_back({Role::Name, name});
                            }
                            while (!second_angle_
                                   && (peek() == T::Star
                                       || peek() == T::BitwiseAnd
                                       || peek() == T::LogicalAnd
                                       || peek() == T::KwConst
                                       || peek() == T::KwVolatile
                                       || peek() == T::Ellipsis))
                            {
                                auto op = take();
                                arg_end = op.range.end();
                                ae.push_back({Role::Specifier, tok(op)});
                            }
                            e.push_back(
                                {Role::TemplateArgument,
                                 node(
                                     NodeKind::TemplateArgument,
                                     {arg_begin, arg_end - arg_begin},
                                     std::move(ae)
                                 )}
                            );
                            if (angle_end())
                            {
                                break;
                            }
                            need(T::Comma);
                            if (angle_end())
                            {
                                throw Reject{};
                            }
                        }
                    }
                    end  = angle_close();
                    last = node(
                        NodeKind::TemplateId,
                        {begin, end - begin},
                        std::move(e)
                    );
                }
                parts.push_back({Role::Name, last});
                if (second_angle_ || !eat(T::ScopeResolution))
                {
                    break;
                }
                simple = false;
                if (!IsWord(peek()))
                {
                    throw Reject{};
                }
                auto n = take();
                last   = name_node(n);
                end    = n.range.end();
            }
            if (parts.size() == 1 && ts_[a].kind != T::ScopeResolution)
            {
                return parts[0].index;
            }
            return node(
                NodeKind::QualifiedName,
                {ts_[a].range.begin, end - ts_[a].range.begin},
                std::move(parts)
            );
        }

        [[nodiscard]] Index qualified()
        {
            auto              a = at_;
            std::vector<Edge> e;
            bool              q = eat(T::ScopeResolution);
            if (!IsWord(peek()))
            {
                throw Reject{};
            }
            auto const& first = take();
            e.push_back({Role::Name, name_node(first)});
            while (eat(T::ScopeResolution))
            {
                q = true;
                if (!IsWord(peek()))
                {
                    throw Reject{};
                }
                e.push_back({Role::Name, name_node(take())});
            }
            return q ? node(
                           NodeKind::QualifiedIdExpression,
                           span(a, at_),
                           std::move(e)
                       )
                     : node(
                           NodeKind::IdentifierExpression,
                           first.range,
                           {},
                           first.range
                       );
        }

        [[nodiscard]] Index braced()
        {
            Depth depth(*this);
            auto  a = at_;
            need(T::LeftBrace);
            std::vector<Edge> e;
            if (!eat(T::RightBrace))
            {
                while (true)
                {
                    e.push_back(
                        {Role::Item,
                         peek() == T::LeftBrace ? braced() : expr(2)}
                    );
                    if (eat(T::RightBrace))
                    {
                        break;
                    }
                    need(T::Comma);
                    if (eat(T::RightBrace))
                    {
                        break;
                    }
                }
            }
            return node(NodeKind::BracedInitList, span(a, at_), std::move(e));
        }

        [[nodiscard]] Index primary()
        {
            Depth depth(*this);
            auto  a = at_;
            auto  k = peek();
            if (auto l = literal(k))
            {
                auto i = leaf(*l, take());
                if (string_lit(k) && string_lit(peek()))
                {
                    std::vector<Edge> e{{Role::Item, i}};
                    while (string_lit(peek()))
                    {
                        auto kind = *literal(peek());
                        e.push_back({Role::Item, leaf(kind, take())});
                    }
                    return node(
                        NodeKind::StringConcatenation,
                        span(a, at_),
                        std::move(e)
                    );
                }
                return i;
            }
            if (k == T::KwRequires)
            {
                (void)take();
                std::vector<Edge> e;
                if (eat(T::LeftParen))
                {
                    if (!eat(T::RightParen))
                    {
                        do
                        {
                            auto              pa   = at_;
                            auto              spec = type_spec();
                            auto              d    = declarator(true, false);
                            std::vector<Edge> pe{{Role::Type, spec.index}};
                            if (d.index != none)
                            {
                                pe.push_back({Role::Declarator, d.index});
                            }
                            e.push_back(
                                {Role::Parameter,
                                 node(
                                     NodeKind::ParameterDeclaration,
                                     span(pa, at_),
                                     std::move(pe),
                                     d.name ? std::optional{d.name->range}
                                            : std::nullopt
                                 )}
                            );
                        }
                        while (eat(T::Comma));
                        need(T::RightParen);
                    }
                }
                need(T::LeftBrace);
                if (peek() == T::RightBrace)
                {
                    throw Reject{};
                }
                while (!eat(T::RightBrace))
                {
                    auto              ra = at_;
                    std::vector<Edge> re;
                    auto              rk = NodeKind::SimpleRequirement;
                    if (eat(T::KwTypename))
                    {
                        bool simple;
                        auto n = named_type(simple);
                        rk     = NodeKind::TypeRequirement;
                        re.push_back({Role::Type, n});
                    }
                    else if (eat(T::KwRequires))
                    {
                        rk = NodeKind::NestedRequirement;
                        re.push_back({Role::Constraint, expr(1)});
                    }
                    else if (eat(T::LeftBrace))
                    {
                        rk = NodeKind::CompoundRequirement;
                        re.push_back({Role::Value, expr(1)});
                        need(T::RightBrace);
                        if (peek() == T::KwNoexcept)
                        {
                            re.push_back({Role::Specifier, tok(take())});
                        }
                        if (eat(T::Arrow))
                        {
                            bool simple;
                            re.push_back(
                                {Role::Constraint, named_type(simple)}
                            );
                        }
                    }
                    else
                    {
                        re.push_back({Role::Value, expr(1)});
                    }
                    need(T::Semicolon);
                    e.push_back(
                        {Role::Requirement,
                         node(rk, span(ra, at_), std::move(re))}
                    );
                }
                return node(
                    NodeKind::RequiresExpression,
                    span(a, at_),
                    std::move(e)
                );
            }
            if (k == T::KwStaticCast || k == T::KwDynamicCast
                || k == T::KwConstCast || k == T::KwReinterpretCast)
            {
                (void)take();
                need(T::Less);
                auto spec = type_spec();
                auto d    = declarator(true, false);
                (void)angle_close();
                if (second_angle_)
                {
                    throw Reject{};
                }
                need(T::LeftParen);
                auto operand = expr(1);
                need(T::RightParen);
                std::vector<Edge> e{
                    {Role::Type, spec.index},
                    {Role::Operand, operand}
                };
                if (d.index != none)
                {
                    e.push_back({Role::Declarator, d.index});
                }
                return node(
                    k == T::KwStaticCast    ? NodeKind::StaticCastExpression
                    : k == T::KwDynamicCast ? NodeKind::DynamicCastExpression
                    : k == T::KwConstCast ? NodeKind::ConstCastExpression
                                          : NodeKind::ReinterpretCastExpression,
                    span(a, at_),
                    std::move(e)
                );
            }
            if (IsWord(k) || k == T::ScopeResolution)
            {
                return qualified();
            }
            if (k == T::KwThis)
            {
                return leaf(NodeKind::ThisExpression, take());
            }
            if (k == T::ExperimentalTemplateStringBegin)
            {
                throw Reject{};  // dedicated field grammar not implemented
            }
            if (eat(T::LeftParen))
            {
                auto e = expr(1);
                need(T::RightParen);
                return node(
                    NodeKind::ParenthesizedExpression,
                    span(a, at_),
                    {{Role::Operand, e}}
                );
            }
            if (eat(T::SpliceBegin))
            {
                auto e = expr(1);
                need(T::SpliceEnd);
                return node(
                    NodeKind::SpliceExpression,
                    span(a, at_),
                    {{Role::Operand, e}}
                );
            }
            if (IsBuiltin(k) && k != T::KwAuto)
            {
                auto t = leaf(NodeKind::BuiltinTypeSpecifier, take());
                if (eat(T::LeftParen))
                {
                    std::vector<Edge> e{{Role::Type, t}};
                    if (!eat(T::RightParen))
                    {
                        do
                        {
                            e.push_back({Role::Argument, expr(2)});
                        }
                        while (eat(T::Comma));
                        need(T::RightParen);
                    }
                    return node(
                        NodeKind::FunctionalCastExpression,
                        span(a, at_),
                        std::move(e)
                    );
                }
                if (peek() == T::LeftBrace)
                {
                    auto b = braced();
                    return node(
                        NodeKind::BracedFunctionalCastExpression,
                        span(a, at_),
                        {{Role::Type, t}, {Role::Initializer, b}}
                    );
                }
                throw Reject{};
            }
            throw Reject{};
        }

        [[nodiscard]] Index prefix()
        {
            Depth    depth(*this);
            auto     a    = at_;
            auto     k    = peek();
            NodeKind kind = NodeKind::Invalid;
            switch (k)
            {
                case T::Plus:
                    kind = NodeKind::UnaryPlusExpression;
                    break;
                case T::Minus:
                    kind = NodeKind::UnaryMinusExpression;
                    break;
                case T::Star:
                    kind = NodeKind::DereferenceExpression;
                    break;
                case T::BitwiseAnd:
                    kind = NodeKind::AddressOfExpression;
                    break;
                case T::LogicalNot:
                    kind = NodeKind::LogicalNotExpression;
                    break;
                case T::BitwiseNot:
                    kind = NodeKind::BitwiseNotExpression;
                    break;
                case T::Increment:
                    kind = NodeKind::PrefixIncrementExpression;
                    break;
                case T::Decrement:
                    kind = NodeKind::PrefixDecrementExpression;
                    break;
                case T::KwCoAwait:
                    kind = NodeKind::CoAwaitExpression;
                    break;
                case T::KwCoYield:
                    kind = NodeKind::CoYieldExpression;
                    break;
                case T::KwThrow:
                    kind = NodeKind::ThrowExpression;
                    break;
                case T::Reflect:
                    kind = NodeKind::ReflectExpression;
                    break;
                case T::KwNoexcept:
                    kind = NodeKind::NoexceptExpression;
                    break;
                default:
                    break;
            }
            if (kind != NodeKind::Invalid)
            {
                auto op = tok(take());
                if (k == T::KwThrow
                    && (end() || peek() == T::RightParen
                        || peek() == T::Semicolon))
                {
                    return node(
                        NodeKind::RethrowExpression,
                        span(a, at_),
                        {{Role::Operator, op}}
                    );
                }
                Index operand;
                if (k == T::KwNoexcept)
                {
                    need(T::LeftParen);
                    operand = expr(1);
                    need(T::RightParen);
                }
                else if (k == T::Reflect && IsBuiltin(peek()))
                {
                    operand = leaf(NodeKind::BuiltinTypeSpecifier, take());
                }
                else if (k == T::KwThrow || k == T::KwCoYield)
                {
                    operand = expr(2);
                }
                else
                {
                    operand = prefix();
                }
                return node(
                    kind,
                    span(a, at_),
                    {{Role::Operator, op}, {Role::Operand, operand}}
                );
            }
            auto left = primary();
            for (;;)
            {
                tick();
                if (eat(T::LeftParen))
                {
                    std::vector<Edge> e{{Role::Callee, left}};
                    if (!eat(T::RightParen))
                    {
                        do
                        {
                            e.push_back(
                                {Role::Argument,
                                 peek() == T::LeftBrace ? braced() : expr(2)}
                            );
                        }
                        while (eat(T::Comma));
                        need(T::RightParen);
                    }
                    left = node(
                        NodeKind::CallExpression,
                        span(a, at_),
                        std::move(e)
                    );
                }
                else if (eat(T::LeftBracket))
                {
                    std::vector<Edge> e{{Role::Base, left}};
                    if (!eat(T::RightBracket))
                    {
                        do
                        {
                            e.push_back({Role::Index, expr(2)});
                        }
                        while (eat(T::Comma));
                        need(T::RightBracket);
                    }
                    left = node(
                        NodeKind::SubscriptExpression,
                        span(a, at_),
                        std::move(e)
                    );
                }
                else if (peek() == T::Dot || peek() == T::Arrow)
                {
                    auto op = take().kind;
                    if (!IsWord(peek()))
                    {
                        throw Reject{};
                    }
                    auto member = name_node(take());
                    left        = node(
                        op == T::Dot ? NodeKind::MemberAccessExpression
                                     : NodeKind::ArrowMemberAccessExpression,
                        span(a, at_),
                        {{Role::Base, left}, {Role::Member, member}}
                    );
                }
                else if (peek() == T::Increment || peek() == T::Decrement)
                {
                    auto op = take().kind;
                    left    = node(
                        op == T::Increment
                            ? NodeKind::PostfixIncrementExpression
                            : NodeKind::PostfixDecrementExpression,
                        span(a, at_),
                        {{Role::Operand, left}}
                    );
                }
                else if (eat(T::Ellipsis))
                {
                    if (eat(T::LeftBracket))
                    {
                        auto index = expr(1);
                        need(T::RightBracket);
                        left = node(
                            NodeKind::PackIndexExpression,
                            span(a, at_),
                            {{Role::Base, left}, {Role::Index, index}}
                        );
                    }
                    else
                    {
                        left = node(
                            NodeKind::PackExpansionExpression,
                            span(a, at_),
                            {{Role::Operand, left}}
                        );
                    }
                }
                else
                {
                    break;
                }
            }
            return left;
        }

        [[nodiscard]] Index expr(int min)
        {
            Depth depth(*this);
            auto  left = prefix();
            while (!end())
            {
                tick();
                if (peek() == T::Question && min <= 3)
                {
                    (void)take();
                    auto then = expr(1);
                    need(T::Colon);
                    auto otherwise = expr(2);
                    left           = node(
                        NodeKind::TernaryExpression,
                        combine(range(left), range(otherwise)),
                        {{Role::Condition, left},
                         {Role::Then, then},
                         {Role::Else, otherwise}}
                    );
                    continue;
                }
                auto op = binary(peek());
                if (!op || op->precedence < min)
                {
                    break;
                }
                if (op->kind == NodeKind::ImplicationExpression
                    && !profile_.enabled(ast::Feature::Implication))
                {
                    break;
                }
                auto oi    = tok(take());
                auto right = expr(op->precedence + (op->right ? 0 : 1));
                left       = node(
                    op->kind,
                    combine(range(left), range(right)),
                    {{Role::Left, left},
                     {Role::Operator, oi},
                     {Role::Right, right}}
                );
            }
            return left;
        }

        // Only supported declarator forms are accepted. No greedy scan-to-name.
        struct Spec
        {
            Index                      index;
            bool                       is_typedef;
            std::optional<std::string> probe;
        };

        [[nodiscard]] Spec type_spec()
        {
            auto a  = at_;
            bool td = false, builtin = false, actual = false;
            std::optional<std::string> probe;
            std::vector<Edge>          e;
            while (IsSpecifier(peek()))
            {
                td |= peek() == T::KwTypedef;
                e.push_back({Role::Specifier, tok(take())});
            }
            while (IsBuiltin(peek()) || peek() == T::KwConst
                   || peek() == T::KwVolatile)
            {
                builtin |= IsBuiltin(peek());
                e.push_back({Role::Specifier, tok(take())});
            }
            actual = builtin;
            if (!actual && peek() == T::KwDecltype)
            {
                auto b = at_;
                (void)take();
                need(T::LeftParen);
                if (eat(T::KwAuto))
                {
                }
                else
                {
                    auto ex = expr(1);
                    e.push_back({Role::Operand, ex});
                }
                need(T::RightParen);
                e.push_back(
                    {Role::Type,
                     node(NodeKind::DecltypeSpecifier, span(b, at_))}
                );
                actual = true;
            }
            if (!actual
                && (IsWord(peek()) || peek() == T::ScopeResolution
                    || peek() == T::KwTypename))
            {
                auto b = at_;
                if (peek() == T::KwTypename)
                {
                    e.push_back({Role::Specifier, tok(take())});
                }
                auto first  = at_;
                bool simple = false;
                auto name   = named_type(simple);
                auto r      = ByteRange{
                    ts_[b].range.begin,
                    range(name).end() - ts_[b].range.begin
                };
                if (simple && b == first)
                {
                    probe = Spelling(src_, ts_[first]);
                }
                e.push_back(
                    {Role::Type,
                     node(
                         NodeKind::NamedTypeSpecifier,
                         r,
                         {{Role::Name, name}},
                         range(name)
                     )}
                );
                actual = true;
            }
            while (peek() == T::KwConst || peek() == T::KwVolatile)
            {
                e.push_back({Role::Specifier, tok(take())});
            }
            if (!actual)
            {
                throw Reject{};
            }
            auto r = span(a, at_);
            if (second_angle_)
            {
                --r.length;
            }
            return {
                node(NodeKind::TypeSpecifierSeq, r, std::move(e)),
                td,
                std::move(probe)
            };
        }

        struct Declarator
        {
            Index                 index;
            std::optional<Lexeme> name;
            bool                  function = false;
            std::vector<Symbol>   params;
            std::vector<Lexeme>   probes;
        };

        [[nodiscard]] Declarator declarator(
            bool abstract_ok,
            bool allow_function = true
        )
        {
            Depth             depth(*this);
            auto              a = at_;
            std::vector<Edge> prefixes;
            while (peek() == T::Star || peek() == T::BitwiseAnd
                   || peek() == T::LogicalAnd || peek() == T::Ellipsis)
            {
                prefixes.push_back({Role::Operator, tok(take())});
                while (peek() == T::KwConst || peek() == T::KwVolatile)
                {
                    prefixes.push_back({Role::Specifier, tok(take())});
                }
            }
            Declarator d{none};
            if (IsWord(peek()))
            {
                d.name  = take();
                d.index = name_node(*d.name, NodeKind::NameDeclarator);
            }
            else if (eat(T::LeftParen))
            {
                auto inner = declarator(false, allow_function);
                need(T::RightParen);
                d       = std::move(inner);
                d.index = node(
                    NodeKind::ParenthesizedDeclarator,
                    span(a, at_),
                    {{Role::Declarator, d.index}}
                );
            }
            else if (!abstract_ok)
            {
                throw Reject{};
            }
            if (!prefixes.empty())
            {
                if (d.index != none)
                {
                    prefixes.push_back({Role::Declarator, d.index});
                }
                d.index = node(
                    NodeKind::PtrDeclarator,
                    span(a, at_),
                    std::move(prefixes)
                );
            }
            while (peek() == T::LeftBracket)
            {
                auto b = at_;
                (void)take();
                std::vector<Edge> e;
                if (d.index != none)
                {
                    e.push_back({Role::Declarator, d.index});
                }
                if (!eat(T::RightBracket))
                {
                    e.push_back({Role::Bound, expr(1)});
                    need(T::RightBracket);
                }
                d.index = node(
                    NodeKind::ArrayDeclarator,
                    span(a == at_ ? b : a, at_),
                    std::move(e)
                );
            }
            if (allow_function && peek() == T::LeftParen && d.index != none)
            {
                // Try the parameter clause on a private checkpoint. Failed
                // parameter syntax can instead be direct initialization.
                auto save_at = at_, save_nodes = p_.nodes.size(),
                     save_edges = edges_;
                auto save_angle = second_angle_;
                try
                {
                    auto b = at_;
                    (void)take();
                    std::vector<Edge>   e{{Role::Declarator, d.index}};
                    std::vector<Symbol> params;
                    std::vector<Lexeme> probes;
                    if (!eat(T::RightParen))
                    {
                        while (true)
                        {
                            if (eat(T::Ellipsis))
                            {
                                e.push_back(
                                    {Role::Parameter,
                                     node(
                                         NodeKind::VariadicParameter,
                                         span(at_ - 1, at_)
                                     )}
                                );
                                need(T::RightParen);
                                break;
                            }
                            auto pa   = at_;
                            auto spec = type_spec();
                            auto decl = declarator(true, false);
                            if (spec.probe && decl.index == none
                                && at_ == pa + 1 && IsWord(ts_[pa].kind))
                            {
                                probes.push_back(ts_[pa]);
                            }
                            std::vector<Edge> pe{{Role::Type, spec.index}};
                            if (decl.index != none)
                            {
                                pe.push_back({Role::Declarator, decl.index});
                            }
                            if (eat(T::Assign))
                            {
                                pe.push_back({Role::Initializer, expr(2)});
                            }
                            auto pi = node(
                                NodeKind::ParameterDeclaration,
                                span(pa, at_),
                                std::move(pe),
                                decl.name ? std::optional{decl.name->range}
                                          : std::nullopt
                            );
                            e.push_back({Role::Parameter, pi});
                            if (decl.name)
                            {
                                params.push_back(
                                    {decl.name->range,
                                     Spelling(src_, *decl.name),
                                     NameClass::Value,
                                     pi}
                                );
                            }
                            if (eat(T::RightParen))
                            {
                                break;
                            }
                            need(T::Comma);
                        }
                    }
                    while (peek() == T::KwConst || peek() == T::KwVolatile
                           || peek() == T::BitwiseAnd || peek() == T::LogicalAnd
                           || word("override") || word("final"))
                    {
                        e.push_back({Role::Specifier, tok(take())});
                    }
                    if (eat(T::KwNoexcept))
                    {
                        if (eat(T::LeftParen))
                        {
                            auto x = expr(1);
                            need(T::RightParen);
                            e.push_back(
                                {Role::Specifier,
                                 node(
                                     NodeKind::ConditionalNoexceptSpecifier,
                                     span(b, at_),
                                     {{Role::Condition, x}}
                                 )}
                            );
                        }
                    }
                    if (eat(T::Arrow))
                    {
                        auto type = type_spec();
                        auto abs  = declarator(true, false);
                        e.push_back({Role::ReturnType, type.index});
                        if (abs.index != none)
                        {
                            e.push_back({Role::Declarator, abs.index});
                        }
                    }
                    while (word("pre") || word("post"))
                    {
                        bool pre   = word("pre");
                        auto start = at_;
                        (void)take();
                        need(T::LeftParen);
                        auto x = expr(1);
                        need(T::RightParen);
                        e.push_back(
                            {Role::Contract,
                             node(
                                 pre ? NodeKind::Precondition
                                     : NodeKind::Postcondition,
                                 span(start, at_),
                                 {{Role::Condition, x}}
                             )}
                        );
                    }
                    d.index = node(
                        NodeKind::FunctionDeclarator,
                        span(a, at_),
                        std::move(e)
                    );
                    d.function = true;
                    d.params   = std::move(params);
                    d.probes   = std::move(probes);
                }
                catch (Reject const&)
                {
                    at_ = save_at;
                    p_.nodes.resize(save_nodes);
                    edges_        = save_edges;
                    second_angle_ = save_angle;
                }
            }
            return d;
        }

        [[nodiscard]] Index template_head()
        {
            auto a = at_;
            need(T::KwTemplate);
            need(T::Less);
            std::vector<Edge> e;
            if (!angle_end())
            {
                while (true)
                {
                    auto b = at_;
                    if (peek() != T::KwClass && peek() != T::KwTypename)
                    {
                        throw Reject{};
                    }
                    auto                  key  = tok(take());
                    bool                  pack = eat(T::Ellipsis);
                    std::optional<Lexeme> n;
                    if (IsWord(peek()))
                    {
                        n = take();
                    }
                    std::vector<Edge> pe{{Role::Specifier, key}};
                    if (eat(T::Assign))
                    {
                        auto type = type_spec();
                        pe.push_back({Role::Type, type.index});
                    }
                    auto id = node(
                        pack ? NodeKind::TemplateParameterPack
                             : NodeKind::TypeTemplateParameter,
                        span(b, at_),
                        std::move(pe),
                        n ? std::optional{n->range} : std::nullopt
                    );
                    e.push_back({Role::TemplateParameter, id});
                    if (n)
                    {
                        p_.template_symbols.push_back(
                            {n->range, Spelling(src_, *n), NameClass::Type, id}
                        );
                    }
                    if (angle_end())
                    {
                        break;
                    }
                    need(T::Comma);
                }
            }
            auto end = angle_close();
            if (second_angle_)
            {
                throw Reject{};
            }
            return node(
                NodeKind::TemplateHead,
                {ts_[a].range.begin, end - ts_[a].range.begin},
                std::move(e)
            );
        }

        [[nodiscard]] Index add_prefix(Index root, Index prefix, Role role)
        {
            if (prefix == none)
            {
                return root;
            }
            auto& d = p_.nodes.at(root);
            if (prefix >= root || edges_ >= lim_.max_draft_edges)
            {
                throw LimitExceeded("parser prefix budget");
            }
            d.edges.push_back({role, prefix});
            ++edges_;
            d.range  = combine(range(prefix), d.range);
            d.height = std::max(d.height, p_.nodes[prefix].height + 1);
            if (d.height > lim_.max_expression_depth)
            {
                throw LimitExceeded("parser prefix height");
            }
            return root;
        }

        [[nodiscard]] Index declaration(bool header = false)
        {
            auto  a   = at_;
            Index exp = none;
            if (peek() == T::KwExport)
            {
                exp = tok(take());
            }
            Index head = none;
            if (peek() == T::KwTemplate && peek(1) == T::Less)
            {
                head = template_head();
            }
            auto finish_decl = [&](Index id)
            {
                id = add_prefix(id, head, Role::TemplateHead);
                return add_prefix(id, exp, Role::Export);
            };
            if (eat(T::KwConcept))
            {
                if (header || head == none || !IsWord(peek()))
                {
                    throw Reject{};
                }
                auto n = take();
                need(T::Assign);
                auto ex = expr(2);
                auto id = node(
                    NodeKind::ConceptDefinition,
                    span(a, at_),
                    {{Role::Constraint, ex}},
                    n.range
                );
                return finish_decl(id);
            }
            if (eat(T::KwUsing))
            {
                if (!IsWord(peek()))
                {
                    throw Reject{};
                }
                auto n = take();
                need(T::Assign);
                auto              spec = type_spec();
                auto              decl = declarator(true, false);
                std::vector<Edge> e{{Role::Type, spec.index}};
                if (decl.index != none)
                {
                    e.push_back({Role::Declarator, decl.index});
                }
                auto root = node(
                    NodeKind::TypeAliasDeclaration,
                    span(a, at_),
                    std::move(e),
                    n.range
                );
                p_.symbols.push_back(
                    {n.range, Spelling(src_, n), NameClass::Type, root}
                );
                return finish_decl(root);
            }
            if (peek() == T::KwClass || peek() == T::KwStruct
                || peek() == T::KwUnion || peek() == T::KwEnum)
            {
                auto k = take().kind;
                if (k == T::KwEnum
                    && (peek() == T::KwClass || peek() == T::KwStruct))
                {
                    (void)take();
                }
                if (!IsWord(peek()))
                {
                    throw Reject{};
                }
                auto n = take();
                if (!end())
                {
                    throw Reject{};
                }
                auto root = node(
                    k == T::KwEnum ? NodeKind::EnumForwardDeclaration
                                   : NodeKind::ClassForwardDeclaration,
                    span(a, at_),
                    {},
                    n.range
                );
                p_.symbols.push_back(
                    {n.range, Spelling(src_, n), NameClass::Type, root}
                );
                return finish_decl(root);
            }
            auto spec             = type_spec();
            p_.type_probe         = spec.probe;
            auto structured_start = at_;
            if (peek() == T::BitwiseAnd || peek() == T::LogicalAnd)
            {
                if (peek(1) == T::LeftBracket)
                {
                    (void)take();
                }
            }
            if (peek() == T::LeftBracket)
            {
                if (header
                    || !std::ranges::any_of(
                        ts_.subspan(a, structured_start - a),
                        [](Lexeme const& x)
                        {
                            return x.kind == T::KwAuto;
                        }
                    ))
                {
                    throw Reject{};
                }
                (void)take();
                std::vector<Edge> e{{Role::Type, spec.index}};
                bool              pack_seen = false;
                do
                {
                    auto b    = at_;
                    bool pack = eat(T::Ellipsis);
                    if (pack && std::exchange(pack_seen, true))
                    {
                        throw Reject{};
                    }
                    if (!IsWord(peek()))
                    {
                        throw Reject{};
                    }
                    auto n  = take();
                    auto id = node(
                        pack ? NodeKind::StructuredBindingPack
                             : NodeKind::StructuredBindingIdentifier,
                        span(b, at_),
                        {},
                        n.range
                    );
                    e.push_back({Role::Name, id});
                    p_.symbols.push_back(
                        {n.range, Spelling(src_, n), NameClass::Value, id}
                    );
                }
                while (eat(T::Comma));
                need(T::RightBracket);
                if (eat(T::Assign))
                {
                    e.push_back({Role::Initializer, expr(2)});
                }
                else if (peek() == T::LeftBrace)
                {
                    e.push_back({Role::Initializer, braced()});
                }
                else if (eat(T::LeftParen))
                {
                    auto ex = expr(2);
                    need(T::RightParen);
                    e.push_back({Role::Initializer, ex});
                }
                else
                {
                    throw Reject{};
                }
                return finish_decl(node(
                    NodeKind::StructuredBindingDeclaration,
                    span(a, at_),
                    std::move(e)
                ));
            }
            std::vector<Edge> list;
            Index             first = none;
            do
            {
                auto b = at_;
                auto d = declarator(false, header || !direct_);
                if (!d.name)
                {
                    throw Reject{};
                }
                std::vector<Edge> e{
                    {Role::Type, spec.index},
                    {Role::Declarator, d.index}
                };
                if (header && !d.function)
                {
                    throw Reject{};
                }
                if (!header)
                {
                    if (eat(T::Assign))
                    {
                        if (d.function
                            && (peek() == T::KwDefault
                                || peek() == T::KwDelete))
                        {
                            e.push_back(
                                {Role::Body,
                                 leaf(
                                     peek() == T::KwDefault
                                         ? NodeKind::DefaultedFunctionBody
                                         : NodeKind::DeletedFunctionBody,
                                     take()
                                 )}
                            );
                        }
                        else
                        {
                            e.push_back(
                                {Role::Initializer,
                                 peek() == T::LeftBrace ? braced() : expr(2)}
                            );
                        }
                    }
                    else if (peek() == T::LeftBrace && !d.function)
                    {
                        e.push_back({Role::Initializer, braced()});
                    }
                    else if (peek() == T::LeftParen && !d.function)
                    {
                        auto start = at_;
                        (void)take();
                        std::vector<Edge> args;
                        if (!eat(T::RightParen))
                        {
                            do
                            {
                                args.push_back({Role::Argument, expr(2)});
                            }
                            while (eat(T::Comma));
                            need(T::RightParen);
                        }
                        e.push_back(
                            {Role::Initializer,
                             node(
                                 NodeKind::Initializer,
                                 span(start, at_),
                                 std::move(args)
                             )}
                        );
                    }
                }
                auto k  = header            ? NodeKind::FunctionDefinition
                          : spec.is_typedef ? NodeKind::TypedefDeclaration
                          : d.function      ? NodeKind::FunctionDeclaration
                                            : NodeKind::VariableDeclaration;
                auto id = node(k, span(a, at_), std::move(e), d.name->range);
                p_.symbols.push_back(
                    {d.name->range,
                     Spelling(src_, *d.name),
                     spec.is_typedef ? NameClass::Type : NameClass::Value,
                     id}
                );
                for (auto& probe : d.probes)
                {
                    p_.function_probes.push_back(std::move(probe));
                }
                if (header)
                {
                    for (auto& param : d.params)
                    {
                        p_.symbols.push_back(std::move(param));
                    }
                    return finish_decl(id);
                }
                if (first == none)
                {
                    first = id;
                }
                list.push_back({Role::Item, id});
                (void)b;
            }
            while (eat(T::Comma));
            auto root = list.size() == 1 ? first
                                         : node(
                                               NodeKind::SimpleDeclaration,
                                               span(a, at_),
                                               std::move(list)
                                           );
            return finish_decl(root);
        }

        [[nodiscard]] Index module_decl()
        {
            auto a         = at_;
            bool exported  = eat(T::KwExport);
            bool importing = word("import");
            if (!importing && !word("module"))
            {
                throw Reject{};
            }
            (void)take();
            auto b = at_;
            if (eat(T::Colon))
            {
                if (peek() == T::KwPrivate && !importing && !exported)
                {
                    (void)take();
                    return node(NodeKind::PrivateModuleFragment, span(a, at_));
                }
                if (!importing)
                {
                    throw Reject{};
                }
            }
            if (!IsWord(peek()))
            {
                throw Reject{};
            }
            (void)take();
            while (peek() == T::Dot || peek() == T::Colon)
            {
                (void)take();
                if (!IsWord(peek()))
                {
                    throw Reject{};
                }
                (void)take();
            }
            return node(
                importing
                    ? (exported ? NodeKind::ExportImportDeclaration
                                : NodeKind::ModuleImportDeclaration)
                    : (exported ? NodeKind::ModuleInterfaceDeclaration
                                : NodeKind::ModuleImplementationDeclaration),
                span(a, at_),
                {},
                span(b, at_)
            );
        }

        [[nodiscard]] Index jump()
        {
            auto              a = at_;
            auto              k = take().kind;
            NodeKind          n = NodeKind::Invalid;
            std::vector<Edge> e;
            switch (k)
            {
                case T::KwReturn:
                    n = NodeKind::ReturnStatement;
                    break;
                case T::KwCoReturn:
                    n = NodeKind::CoReturnStatement;
                    break;
                case T::KwBreak:
                    n = NodeKind::BreakStatement;
                    break;
                case T::KwContinue:
                    n = NodeKind::ContinueStatement;
                    break;
                case T::KwGoto:
                    n = NodeKind::GotoStatement;
                    break;
                default:
                    throw Reject{};
            }
            if (k == T::KwGoto
                || ((k == T::KwBreak || k == T::KwContinue) && !end()))
            {
                if (!IsWord(peek()))
                {
                    throw Reject{};
                }
                if (k != T::KwGoto)
                {
                    if (profile_.version != LanguageVersion::Cpp29Draft)
                    {
                        throw Reject{};
                    }
                    n = k == T::KwBreak ? NodeKind::LabeledBreakStatement
                                        : NodeKind::LabeledContinueStatement;
                }
                e.push_back({Role::Label, name_node(take())});
            }
            else if ((k == T::KwReturn || k == T::KwCoReturn) && !end())
            {
                e.push_back(
                    {Role::Value, peek() == T::LeftBrace ? braced() : expr(1)}
                );
            }
            return node(n, span(a, at_), std::move(e));
        }

        [[nodiscard]] Index assertion()
        {
            auto a = at_;
            auto k = take().kind;
            need(T::LeftParen);
            auto              condition = expr(2);
            std::vector<Edge> e{{Role::Condition, condition}};
            if (k == T::KwStaticAssert && eat(T::Comma))
            {
                e.push_back({Role::Message, expr(2)});
            }
            need(T::RightParen);
            return node(
                k == T::KwStaticAssert ? NodeKind::StaticAssertDeclaration
                                       : NodeKind::ContractAssertStatement,
                span(a, at_),
                std::move(e)
            );
        }

        [[nodiscard]] Plan finish(Index i)
        {
            if (!end())
            {
                throw Reject{};
            }
            p_.root = i;
            return std::move(p_);
        }

      public:

        Reader(
            std::span<Lexeme const> ts,
            ast::SourceText const&  source,
            Limits const&           l,
            LanguageProfile         p,
            bool                    direct = false
        )
            : ts_(ts)
            , src_(source)
            , lim_(l)
            , profile_(p)
            , direct_(direct)
        {}

        [[nodiscard]] Plan expression_statement()
        {
            auto e = expr(1);
            return finish(node(
                NodeKind::ExpressionStatement,
                span(0, at_),
                {{Role::Value, e}}
            ));
        }

        [[nodiscard]] Plan declaration_statement()
        {
            return finish(declaration());
        }

        [[nodiscard]] Plan enumerator()
        {
            auto a = at_;
            if (!IsWord(peek()))
            {
                throw Reject{};
            }
            auto              n = take();
            std::vector<Edge> e;
            if (eat(T::Assign))
            {
                e.push_back({Role::Initializer, expr(2)});
            }
            auto id = node(
                NodeKind::EnumeratorDefinition,
                span(a, at_),
                std::move(e),
                n.range
            );
            p_.symbols.push_back(
                {n.range, Spelling(src_, n), NameClass::Value, id}
            );
            return finish(id);
        }

        [[nodiscard]] Plan special(Context context)
        {
            auto k = peek();
            if ((context == Context::Unit || context == Context::Namespace)
                && (word("module") || word("import")
                    || (k == T::KwExport
                        && (word("module", 1) || word("import", 1)))))
            {
                return finish(module_decl());
            }
            if (context == Context::Block
                && (k == T::KwReturn || k == T::KwCoReturn || k == T::KwBreak
                    || k == T::KwContinue || k == T::KwGoto))
            {
                return finish(jump());
            }
            if (k == T::KwStaticAssert
                || (context == Context::Block && k == T::KwContractAssert))
            {
                return finish(assertion());
            }
            throw Reject{};
        }

        [[nodiscard]] Header header(Context context)
        {
            auto  a    = at_;
            Index head = none, exp = none;
            if (context != Context::Block && peek() == T::KwExport
                && peek(1) != T::EndOfFile)
            {
                exp = tok(take());
            }
            if (context != Context::Block && peek() == T::KwTemplate
                && peek(1) == T::Less)
            {
                head = template_head();
            }
            auto k    = peek();
            auto pref = [&](Index id)
            {
                return add_prefix(
                    add_prefix(id, head, Role::TemplateHead),
                    exp,
                    Role::Export
                );
            };
            if ((context == Context::Unit || context == Context::Namespace)
                && eat(T::KwNamespace))
            {
                std::optional<ByteRange> n;
                if (IsWord(peek()))
                {
                    auto b = at_;
                    (void)take();
                    while (eat(T::ScopeResolution))
                    {
                        if (!IsWord(peek()))
                        {
                            throw Reject{};
                        }
                        (void)take();
                    }
                    n = span(b, at_);
                }
                auto i = node(
                    n ? NodeKind::NamedNamespaceDefinition
                      : NodeKind::UnnamedNamespaceDefinition,
                    span(a, at_),
                    {},
                    n
                );
                return {HeaderForm::Namespace, finish(pref(i))};
            }
            if (k == T::KwClass || k == T::KwStruct || k == T::KwUnion
                || k == T::KwEnum)
            {
                (void)take();
                if (k == T::KwEnum
                    && (peek() == T::KwClass || peek() == T::KwStruct))
                {
                    (void)take();
                }
                if (!IsWord(peek()))
                {
                    throw Reject{};
                }
                auto n = take();
                if (word("final"))
                {
                    (void)take();
                }
                auto kind = k == T::KwClass    ? NodeKind::ClassDeclaration
                            : k == T::KwStruct ? NodeKind::StructDeclaration
                            : k == T::KwUnion  ? NodeKind::UnionDeclaration
                                               : NodeKind::EnumSpecifier;
                std::vector<Edge> bases;
                if (eat(T::Colon))
                {
                    if (k == T::KwEnum)
                    {
                        auto spec = type_spec();
                        bases.push_back({Role::Type, spec.index});
                    }
                    else
                    {
                        do
                        {
                            auto              b = at_;
                            std::vector<Edge> be;
                            while (peek() == T::KwPublic
                                   || peek() == T::KwPrivate
                                   || peek() == T::KwProtected
                                   || peek() == T::KwVirtual)
                            {
                                be.push_back({Role::Specifier, tok(take())});
                            }
                            bool simple;
                            be.push_back({Role::Type, named_type(simple)});
                            bases.push_back(
                                {Role::Base,
                                 node(
                                     NodeKind::BaseSpecifier,
                                     span(b, at_),
                                     std::move(be)
                                 )}
                            );
                        }
                        while (eat(T::Comma));
                    }
                }
                auto i = node(kind, span(a, at_), std::move(bases), n.range);
                p_.symbols.push_back(
                    {n.range, Spelling(src_, n), NameClass::Type, i}
                );
                return {
                    k == T::KwEnum ? HeaderForm::Enum : HeaderForm::Class,
                    finish(pref(i)),
                    Role::Body,
                    true
                };
            }
            if (context != Context::Block && k == T::KwExport
                && ts_.size() == 1)
            {
                (void)take();
                return {
                    HeaderForm::Export,
                    finish(node(NodeKind::ExportBlock, span(a, at_)))
                };
            }
            if (context != Context::Block && k == T::KwConsteval
                && ts_.size() == 1)
            {
                (void)take();
                return {
                    HeaderForm::Consteval,
                    finish(
                        node(NodeKind::ConstevalBlockDeclaration, span(a, at_))
                    )
                };
            }
            if (context == Context::Block
                && (k == T::KwIf || k == T::KwWhile || k == T::KwSwitch
                    || k == T::KwFor
                    || (k == T::KwTemplate && peek(1) == T::KwFor)))
            {
                (void)take();
                auto              kind = NodeKind::SelectionStatement;
                Role              role = Role::Then;
                std::vector<Edge> e;
                if (k == T::KwIf)
                {
                    if (peek() == T::KwConstexpr)
                    {
                        e.push_back({Role::Specifier, tok(take())});
                    }
                    kind = NodeKind::SelectionStatement;
                }
                if (k == T::KwWhile || k == T::KwSwitch)
                {
                    kind = k == T::KwWhile ? NodeKind::WhileStatement
                                           : NodeKind::SwitchStatement;
                    role = Role::Body;
                }
                if (k == T::KwFor || k == T::KwTemplate)
                {
                    if (k == T::KwTemplate)
                    {
                        need(T::KwFor);
                    }
                    kind = k == T::KwTemplate ? NodeKind::ExpansionStatement
                                              : NodeKind::ForStatement;
                    role = Role::Body;
                    need(T::LeftParen);
                    // Try a range declaration without publishing it. Roll back
                    // all scratch state on rejection.
                    bool ranged  = false;
                    auto save_at = at_, save_nodes = p_.nodes.size(),
                         save_edges = edges_, save_symbols = p_.symbols.size();
                    auto save_angle = second_angle_;
                    try
                    {
                        auto b    = at_;
                        auto spec = type_spec();
                        auto d    = declarator(false, false);
                        if (!d.name)
                        {
                            throw Reject{};
                        }
                        need(T::Colon);
                        auto range_id = node(
                            NodeKind::ForRangeDeclaration,
                            span(b, at_ - 1),
                            {{Role::Type, spec.index},
                             {Role::Declarator, d.index}},
                            d.name->range
                        );
                        auto init = peek() == T::LeftBrace ? braced() : expr(1);
                        need(T::RightParen);
                        e.push_back({Role::Declarator, range_id});
                        e.push_back({Role::Initializer, init});
                        p_.symbols.push_back(
                            {d.name->range,
                             Spelling(src_, *d.name),
                             NameClass::Value,
                             range_id}
                        );
                        ranged = true;
                    }
                    catch (Reject const&)
                    {
                        at_ = save_at;
                        p_.nodes.resize(save_nodes);
                        edges_ = save_edges;
                        p_.symbols.resize(save_symbols);
                        second_angle_ = save_angle;
                    }
                    if (ranged)
                    {
                        kind = k == T::KwTemplate ? NodeKind::ExpansionStatement
                                                  : NodeKind::RangeForStatement;
                    }
                    else
                    {
                        if (k == T::KwTemplate)
                        {
                            throw Reject{};
                        }
                        if (!eat(T::Semicolon))
                        {
                            auto init = IsBuiltin(peek()) || IsSpecifier(peek())
                                            ? declaration()
                                            : expr(1);
                            e.push_back({Role::Init, init});
                            need(T::Semicolon);
                        }
                        if (!eat(T::Semicolon))
                        {
                            e.push_back({Role::Condition, expr(1)});
                            need(T::Semicolon);
                        }
                        if (!eat(T::RightParen))
                        {
                            e.push_back({Role::Increment, expr(1)});
                            need(T::RightParen);
                        }
                    }
                }
                else if (
                    k == T::KwIf
                    && (peek() == T::KwConsteval || peek() == T::LogicalNot)
                )
                {
                    if (peek() == T::LogicalNot)
                    {
                        e.push_back({Role::Specifier, tok(take())});
                    }
                    e.push_back({Role::Specifier, tok(need(T::KwConsteval))});
                }
                else
                {
                    need(T::LeftParen);
                    e.push_back({Role::Condition, expr(1)});
                    need(T::RightParen);
                }
                auto i = node(kind, span(a, at_), std::move(e));
                return {HeaderForm::Control, finish(i), role};
            }
            if (context == Context::Block)
            {
                throw Reject{};
            }
            auto i = declaration(true);
            if (p_.nodes[i].kind != NodeKind::FunctionDefinition)
            {
                throw Reject{};
            }
            return {HeaderForm::Function, finish(pref(i)), Role::Body};
        }
    };

    template <class F>
    [[nodiscard]] inline auto Try(F&& f)
        -> std::optional<std::invoke_result_t<F>>
    {
        try
        {
            return std::invoke(std::forward<F>(f));
        }
        catch (Reject const&)
        {
            return std::nullopt;
        }
    }
}  // namespace light::parser::grammar
