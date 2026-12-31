/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Indirection;
import Lexer.Number;
import Semantics.Literals;

export namespace luna::sema
{
    // Keep the signed evaluator bounded. Perform unsigned operations at
    // target width so wraparound happens before a comparison or division.
    struct Bound
    {
        long long value = 0;
        bool known = false;
        bool unsigned32 = false;
    };

    auto FoldBound(Store& store, const ast::Tree& tree, Cursor c) noexcept -> Bound
    {
        while (store.Step())
        {
            const auto& n = tree.nodes[c.id];
            if (n.kind == Kind::SimpleTemplateId || n.kind == Kind::RequiresExpression
                || n.kind == Kind::NoexceptExpression || n.kind == Kind::IdExpression)
            {
                for (Id i = store.reference_count; i && store.Step(); --i)
                {
                    const auto& ref = store.references[i - 1];
                    if (ref.begin != c.begin || ref.end != c.begin + n.width) continue;
                    const auto& item = store.symbols[ref.symbol];
                    if (item.kind == NameKind::TemplateValue) return Bound{item.constant_value, true, item.type == Type::UInt};
                    break;
                }
            }
            if (n.kind == Kind::PointerLiteral) return Bound{0, true};
            if (n.kind == Kind::BooleanLiteral)
                return Bound{Equal(tree.Spelling(c), text("true")) ? 1 : 0, true};
            if (n.kind == Kind::IntegerLiteral)
            {
                lex::Token token{};
                lex::Options options{};
                lex::Number(tree.Spelling(c), options, token);
                if (!token.has_integer) return Bound{};
                if (IntegerType(tree.Spelling(c), false) == Type::UInt)
                    return Bound{static_cast<long long>(token.integer), true, true};
                if (token.integer > 2147483647) return Bound{};
                return Bound{static_cast<long long>(token.integer), true};
            }
            if (n.kind == Kind::IdExpression)
            {
                auto& s = store;
                // The type check already resolved the last component of N::x.
                // Use that occurrence, including the active specialization.
                Id id = none;
                if (n.count == 1 && tree.nodes[tree.Child(c, 0).id].kind == Kind::QualifiedId)
                {
                    for (Id i = s.reference_count; i && s.Step(); --i)
                    {
                        const auto& ref = s.references[i - 1];
                        if (ref.end == c.begin + n.width && ref.begin >= c.begin)
                        {
                            id = ref.symbol;
                            break;
                        }
                    }
                }
                else id = s.Lookup(tree.Spelling(c), s.current, c.begin);
                if (id == none || !s.symbols[id].has_constant) return Bound{};
                return Bound{s.symbols[id].constant_value, true, s.symbols[id].type == Type::UInt};
            }
            if (n.count == 1)
            {
                c = tree.Child(c, 0);
                continue;
            }
            if (n.count == 2 && n.kind == Kind::UnaryExpression)
            {
                auto operand = FoldBound(store, tree, tree.Child(c, 1));
                auto op = tree.Child(c, 0);
                if (!operand.known) return Bound{};
                if (Equal(tree.Spelling(op), text("!"))) return Bound{!operand.value, true};
                if (operand.unsigned32 && Equal(tree.Spelling(op), text("-")))
                    return Bound{0u - static_cast<unsigned>(operand.value), true, true};
                else if (Equal(tree.Spelling(op), text("-"))) operand.value = -operand.value;
                else if (!Equal(tree.Spelling(op), text("+"))) return Bound{};
                return operand;
            }
            if (n.kind == Kind::ConditionalExpression && n.count == 5)
            {
                auto test = FoldBound(store, tree, tree.Child(c, 0));
                if (!test.known) break;
                c = tree.Child(c, test.value ? 2 : 4);
                continue;
            }
            if (n.count != 3) break;
            if (Equal(tree.Spelling(tree.Child(c, 0)), text("(")))
            {
                c = tree.Child(c, 1);
                continue;
            }
            if (n.kind != Kind::AdditiveExpression && n.kind != Kind::MultiplicativeExpression
                && n.kind != Kind::ShiftExpression && n.kind != Kind::AndExpression
                && n.kind != Kind::ExclusiveOrExpression && n.kind != Kind::InclusiveOrExpression
                && n.kind != Kind::RelationalExpression && n.kind != Kind::EqualityExpression
                && n.kind != Kind::LogicalAndExpression && n.kind != Kind::LogicalOrExpression) break;
            auto a = FoldBound(store, tree, tree.Child(c, 0));
            if (!a.known) break;
            if (n.kind == Kind::LogicalAndExpression && !a.value) return Bound{0, true};
            if (n.kind == Kind::LogicalOrExpression && a.value) return Bound{1, true};
            auto b = FoldBound(store, tree, tree.Child(c, 2));
            if (!b.known) break;
            if (n.kind == Kind::LogicalAndExpression || n.kind == Kind::LogicalOrExpression)
                return Bound{b.value ? 1 : 0, true};
            auto op = tree.Child(c, 1);
            // Shifts use the promoted left operand, independent of the
            // type of the shift count. Other operators convert both operands.
            if (n.kind == Kind::ShiftExpression && a.unsigned32)
            {
                if (b.value < 0 || b.value >= 32) break;
                auto x = static_cast<unsigned>(a.value);
                if (Equal(tree.Spelling(op), text("<<"))) return Bound{x << b.value, true, true};
                return Bound{x >> b.value, true, true};
            }
            if (n.kind != Kind::ShiftExpression && (a.unsigned32 || b.unsigned32))
            {
                auto x = static_cast<unsigned>(a.value);
                auto y = static_cast<unsigned>(b.value);
                auto name = tree.Spelling(op);
                if (Equal(name, text("+"))) return Bound{x + y, true, true};
                if (Equal(name, text("-"))) return Bound{x - y, true, true};
                if (Equal(name, text("*"))) return Bound{x * y, true, true};
                if (y && Equal(name, text("/"))) return Bound{x / y, true, true};
                if (y && Equal(name, text("%"))) return Bound{x % y, true, true};
                if (Equal(name, text("&"))) return Bound{x & y, true, true};
                if (Equal(name, text("|"))) return Bound{x | y, true, true};
                if (Equal(name, text("^"))) return Bound{x ^ y, true, true};
                if (n.kind != Kind::RelationalExpression && n.kind != Kind::EqualityExpression) break;
                a.value = x;
                b.value = y;
            }
            long long result = 0;
            if (Equal(tree.Spelling(op), text("=="))) result = a.value == b.value;
            else if (Equal(tree.Spelling(op), text("!="))) result = a.value != b.value;
            else if (Equal(tree.Spelling(op), text("<"))) result = a.value < b.value;
            else if (Equal(tree.Spelling(op), text(">"))) result = a.value > b.value;
            else if (Equal(tree.Spelling(op), text("<="))) result = a.value <= b.value;
            else if (Equal(tree.Spelling(op), text(">="))) result = a.value >= b.value;
            else if (Equal(tree.Spelling(op), text("&"))) result = a.value & b.value;
            else if (Equal(tree.Spelling(op), text("|"))) result = a.value | b.value;
            else if (Equal(tree.Spelling(op), text("^"))) result = a.value ^ b.value;
            else if (n.kind == Kind::ShiftExpression)
            {
                if (b.value < 0 || b.value >= 32) break;
                if (Equal(tree.Spelling(op), text("<<")))
                    result = static_cast<int>(static_cast<unsigned>(a.value) << b.value);
                else result = static_cast<int>(a.value) >> b.value;
            }
            else if (Equal(tree.Spelling(op), text("+"))) result = a.value + b.value;
            else if (Equal(tree.Spelling(op), text("-"))) result = a.value - b.value;
            else if (Equal(tree.Spelling(op), text("*"))) result = a.value * b.value;
            else if (b.value && Equal(tree.Spelling(op), text("/"))) result = a.value / b.value;
            else if (b.value && Equal(tree.Spelling(op), text("%"))) result = a.value % b.value;
            else break;
            if (result < -2147483647 || result > 2147483647) break;
            return Bound{result, true};
        }
        return Bound{};
    }
}
