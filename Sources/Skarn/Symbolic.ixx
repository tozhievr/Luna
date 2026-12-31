/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Profile;

export namespace luna::skarn
{
    enum class Verdict : unsigned { Unknown, Sat, Unsat };

    struct InputSet
    {
        Word args[signature_limit];
        Verdict verdict;
    };

    // A total i64 expression in the ring of integers modulo 2^64.
    // Only entry arguments are independent variables. Block arguments,
    // poison-producing instructions and memory effects have no form.
    struct Affine
    {
        Word terms[signature_limit + 1];
        bool valid;
        bool constant;
    };

    struct SymEngine
    {
        Affine forms[value_limit];
        Index count;
        Index inputs;
        Index remaining;

        auto Build(const Function& f, const Analysis& facts, Index budget) noexcept -> void
        {
            count = f.count;
            inputs = f.inputs;
            remaining = budget;
            for (Index i = 0; i < count; ++i)
            {
                auto& out = forms[i];
                out.valid = false;
                const auto& n = f.nodes[i];
                if (facts.secret[i] || n.type != Type::I64 || n.flags || remaining <= inputs) continue;
                remaining -= inputs + 1;
                if (i < inputs || n.op == Op::Const)
                {
                    for (Index j = 0; j < inputs; ++j) out.terms[j] = i == j ? 1ull : 0ull;
                    out.terms[inputs] = i < inputs ? 0ull : f.info[i].immediate;
                    out.valid = true;
                    out.constant = i >= inputs;
                    continue;
                }
                if (n.op != Op::Add && n.op != Op::Sub && n.op != Op::Mul) continue;
                if (n.a >= i || n.b >= i) continue;
                const auto& a = forms[n.a];
                const auto& b = forms[n.b];
                if (!a.valid || !b.valid || (n.op == Op::Mul && !a.constant && !b.constant)) continue;
                out.constant = true;
                for (Index j = 0; j <= inputs; ++j)
                {
                    Word x = a.terms[j];
                    Word y = b.terms[j];
                    Word term = n.op == Op::Add ? x + y : x - y;
                    if (n.op == Op::Mul) term = a.constant ? a.terms[inputs] * y : x * b.terms[inputs];
                    out.terms[j] = term;
                    if (j < inputs && term) out.constant = false;
                }
                out.valid = true;
            }
        }

        auto Refines(Index before, Index after) noexcept -> Verdict
        {
            if (before >= count || after >= count || !forms[before].valid || !forms[after].valid
                || remaining <= inputs) return Verdict::Unknown;
            remaining -= inputs + 1;
            for (Index i = 0; i <= inputs; ++i)
                if (forms[before].terms[i] != forms[after].terms[i]) return Verdict::Unsat;
            return Verdict::Sat;
        }

        auto Key(Index id) const noexcept -> Index
        {
            Word hash = 0;
            for (Index j = 0; j <= inputs; ++j) hash = hash * 31 + forms[id].terms[j];
            return static_cast<Index>((hash ^ (hash >> 32)) % value_limit);
        }

        // Lift the selected argument one bit at a time, modulo 2^64.
        auto Lift(Word coefficient, Word step, Word target, Index variable, InputSet& result) noexcept -> bool
        {
            if (!target) return true;
            if (!step || variable >= inputs) return false;
            Word value = 0;
            Word bit = 1;
            while (step)
            {
                if (!remaining) return false;
                --remaining;
                if ((coefficient * value ^ target) & step) value |= bit;
                step <<= 1;
                bit <<= 1;
            }
            if (coefficient * value != target) return false;
            result.args[variable] = value;
            return true;
        }

        // The image is a residue class modulo the smallest nonzero
        // low bit of the coefficients. Flipping bit 63 converts signed
        // order to unsigned order and preserves the stride.
        auto Extreme(const Affine& form, Word sign, bool high, InputSet& result, Word& bound) noexcept -> bool
        {
            Index variable = none;
            Word step = 0;
            Word coefficient = 0;
            for (Index i = 0; i < inputs; ++i)
            {
                Word c = form.terms[i];
                Word low = c & (Word(0) - c);
                if (low && (!step || low < step))
                {
                    variable = i;
                    step = low;
                    coefficient = c;
                }
            }
            Word base = form.terms[inputs] ^ sign;
            Word mask = step - 1;
            bound = high ? base | ~mask : base & mask;
            return Lift(coefficient, step, bound - base, variable, result);
        }

        auto Ordered(const Node& test, bool taken, InputSet& result) noexcept -> Verdict
        {
            bool reverse = test.op == Op::Sgt || test.op == Op::Ugt;
            Word sign = test.op == Op::Sgt || test.op == Op::Slt ? 1ull << 63 : 0ull;
            const auto& left = forms[reverse ? test.b : test.a];
            const auto& right = forms[reverse ? test.a : test.b];
            Word x = left.terms[inputs];
            Word y = right.terms[inputs];
            if (((x ^ sign) < (y ^ sign)) == taken) return Verdict::Sat;
            Word lo = 0;
            Word hi = 0;
            if (!Extreme(left, sign, !taken, result, lo) || !Extreme(right, sign, taken, result, hi))
                return Verdict::Unknown;
            if ((lo < hi) != taken) return Verdict::Unsat;

            // With shared variables the two extrema need not be jointly
            // attainable. Only accept an explicitly checked assignment.
            for (Index i = 0; i < inputs; ++i)
            {
                x += left.terms[i] * result.args[i];
                y += right.terms[i] * result.args[i];
            }
            return ((x ^ sign) < (y ^ sign)) == taken ? Verdict::Sat : Verdict::Unknown;
        }

        // Solve one equality or disequality. Pick the coefficient with
        // the fewest trailing zero bits and lift one result bit at a time.
        auto InputsFor(const Node& test, bool taken, InputSet& result) noexcept -> Verdict
        {
            result.verdict = Verdict::Unknown;
            for (Index i = 0; i < signature_limit; ++i) result.args[i] = 0;
            if (test.a >= count || test.b >= count
                || !forms[test.a].valid || !forms[test.b].valid || remaining <= inputs) return result.verdict;
            remaining -= inputs + 1;
            if (test.op == Op::Slt || test.op == Op::Sgt || test.op == Op::Ult || test.op == Op::Ugt)
            {
                result.verdict = Ordered(test, taken, result);
                return result.verdict;
            }
            if (test.op != Op::Eq && test.op != Op::Ne) return Verdict::Unknown;
            const auto& a = forms[test.a];
            const auto& b = forms[test.b];
            Word target = b.terms[inputs] - a.terms[inputs];
            bool equality = (test.op == Op::Eq) == taken;
            Index variable = none;
            Word step = 0;
            Word coefficient = 0;
            for (Index i = 0; i < inputs; ++i)
            {
                Word c = a.terms[i] - b.terms[i];
                Word low = c & (Word(0) - c);
                if (low && (!step || low < step))
                {
                    step = low;
                    coefficient = c;
                    variable = i;
                }
            }
            if (equality == (target == 0)) result.verdict = Verdict::Sat;
            else if (!step) result.verdict = Verdict::Unsat;
            else if (!equality)
            {
                result.args[variable] = 1;
                result.verdict = Verdict::Sat;
            }
            else if (target & (step - 1)) result.verdict = Verdict::Unsat;
            else if (Lift(coefficient, step, target, variable, result)) result.verdict = Verdict::Sat;
            return result.verdict;
        }
    };
}
