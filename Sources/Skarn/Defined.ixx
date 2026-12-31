/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Interpreter;

export namespace luna::skarn
{
    enum class Defined : unsigned { Unknown, Total, Constant, Poison, Erroneous };

    struct Definedness
    {
        Defined kind[value_limit];
        Word bits[value_limit];

        auto Classify(const Function& f, Index i) noexcept -> Defined
        {
            const auto& n = f.nodes[i];
            if (i < f.inputs) return Defined::Total;
            if (n.op == Op::Const)
            {
                bits[i] = f.info[i].immediate;
                return Defined::Constant;
            }
            if (n.op == Op::Poison) return Defined::Poison;
            if (n.op == Op::Erroneous) return Defined::Erroneous;
            if (n.op == Op::Freeze)
            {
                auto input = kind[n.a];
                if (input == Defined::Poison || input == Defined::Constant)
                {
                    bits[i] = input == Defined::Poison ? 0ull : bits[n.a];
                    return Defined::Constant;
                }
                return input;
            }
            // Division stays anchored. A known nonzero divisor lets freeze
            // observe a constant exactness violation without hiding a trap.
            if (n.op == Op::UDiv && (kind[n.b] != Defined::Constant || !bits[n.b])) return Defined::Unknown;
            if (n.type != Type::I64 || GetSpec(n.op).arity != 2 || (GetSpec(n.op).anchored && n.op != Op::UDiv))
                return Defined::Unknown;
            auto left = kind[n.a];
            auto right = kind[n.b];
            if (left == Defined::Erroneous || right == Defined::Erroneous) return Defined::Erroneous;
            if (left == Defined::Unknown || right == Defined::Unknown) return Defined::Unknown;
            if (left == Defined::Poison || right == Defined::Poison) return Defined::Poison;
            if (left == Defined::Constant && right == Defined::Constant)
            {
                Value x{bits[n.a], false, false};
                Value y{bits[n.b], false, false};
                auto result = Evaluate(n, 0, x, y);
                if (result.poison) return Defined::Poison;
                bits[i] = result.bits;
                return Defined::Constant;
            }
            if (n.flags) return Defined::Unknown;
            if (n.op == Op::Shl || n.op == Op::LShr || n.op == Op::AShr)
            {
                if (right != Defined::Constant) return Defined::Unknown;
                if (bits[n.b] >= 64) return Defined::Poison;
            }
            return Defined::Total;
        }

        auto Build(const Function& f, const Analysis& facts) noexcept -> bool
        {
            bool needed = false;
            for (Index i = 0; i < f.count; ++i)
                if (f.nodes[i].op == Op::Freeze) needed = true;
            if (!needed) return false;
            for (Index i = 0; i < f.count; ++i)
                kind[i] = facts.secret[i] ? Defined::Unknown : Classify(f, i);
            return true;
        }
    };
}
