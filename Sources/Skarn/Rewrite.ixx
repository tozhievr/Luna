/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Symbolic;
export import Skarn.Defined;

export namespace luna::skarn
{
    enum class Tier : unsigned { T0, T1, T2, T3 };
    enum class Rule : unsigned { Original, Constant, Neutral, Common, Dead, Symbolic, Freeze };
    class Proven
    {
        friend struct Version;
        Index value;
        constexpr explicit Proven(Index id) noexcept : value(id) {}
    };

    // A version never edits the input arena. Entries point to an earlier
    // definition, an immediate, or the original instruction.
    struct Version
    {
        Index rep[value_limit];
        Rule rules[value_limit];
        Word bits[value_limit];
        bool known[value_limit];
        bool live[value_limit];
        Index next[value_limit];
        Index buckets[value_limit];
        unsigned changes;
        SymEngine symbolic;
        Definedness defined;
        Index representatives[value_limit];

    private:
        auto Replace(Index id, Proven proof, Rule rule) noexcept -> void
        {
            rep[id] = proof.value;
            rules[id] = rule;
            known[id] = known[proof.value];
            bits[id] = bits[proof.value];
        }

        auto GetAffine(const Function& f, Index i) noexcept -> void
        {
            const auto& form = symbolic.forms[i];
            if (!form.valid) return;
            if (form.constant && !known[i])
            {
                known[i] = true;
                bits[i] = form.terms[f.inputs];
                rules[i] = Rule::Symbolic;
                return;
            }
            Index key = symbolic.Key(i);
            Index j = representatives[key];
            if (j != none && (j < f.inputs || f.info[i].block == f.info[j].block)
                && symbolic.Refines(i, j) == Verdict::Sat)
            {
                if (rep[i] == i && !known[i]) Replace(i, Proven{j}, Rule::Symbolic);
            }
            else if (rep[i] == i) representatives[key] = i;
        }

        auto Simplify(const Function& f, Index i, Tier tier) noexcept -> void
        {
            const auto& n = f.nodes[i];
            auto s = GetSpec(n.op);
            if (tier == Tier::T0 || s.anchored || n.op == Op::Poison) return;
            Index a = s.arity ? rep[n.a] : none;
            Index b = s.arity > 1 ? rep[n.b] : none;
            if (s.commutative && b < a)
            {
                Index tmp = a;
                a = b;
                b = tmp;
            }
            if (s.arity == 2 && n.type != Type::Ptr)
            {
                if (known[a] && known[b])
                {
                    Value x{bits[a], false, false};
                    Value y{bits[b], false, false};
                    auto folded = Evaluate(n, 0, x, y);
                    if (!folded.poison)
                    {
                        known[i] = true;
                        bits[i] = folded.bits;
                        rules[i] = Rule::Constant;
                        return;
                    }
                }
                if (s.commutative && known[a] && !known[b])
                {
                    auto tmp = b;
                    b = a;
                    a = tmp;
                }
                if (known[b])
                {
                    bool zero = !bits[b] && (n.op == Op::Add || n.op == Op::Sub || n.op == Op::Or
                        || n.op == Op::Xor || n.op == Op::Shl || n.op == Op::AShr || n.op == Op::LShr);
                    if (zero || (bits[b] == 1 && n.op == Op::Mul) || (~bits[b] == 0 && n.op == Op::And))
                    {
                        Replace(i, Proven{a}, Rule::Neutral);
                        return;
                    }
                }
            }
            if (tier < Tier::T2) return;
            unsigned key = (static_cast<unsigned>(n.op) * 31u + a * 17u + b
                + static_cast<unsigned>(bits[i])) % value_limit;
            for (Index j = buckets[key]; j != none; j = next[j])
            {
                const auto& p = f.nodes[j];
                if (f.info[i].block != f.info[j].block || n.op != p.op || n.flags != p.flags
                    || bits[i] != bits[j]) continue;
                if (!s.arity || (a == rep[p.a] && b == rep[p.b])
                    || (s.commutative && a == rep[p.b] && b == rep[p.a]))
                {
                    Replace(i, Proven{j}, Rule::Common);
                    return;
                }
            }
            next[i] = buckets[key];
            buckets[key] = i;
        }

    public:
        auto Prepare(const Function& f, const Analysis& facts, Tier tier) noexcept -> void
        {
            changes = 0;
            bool freezing = defined.Build(f, facts);
            if (tier == Tier::T3)
            {
                symbolic.Build(f, facts, 65536);
                for (Index i = 0; i < value_limit; ++i) representatives[i] = none;
            }
            for (Index i = 0; i < value_limit; ++i) buckets[i] = none;
            for (Index i = 0; i < f.count; ++i)
            {
                rep[i] = i;
                rules[i] = Rule::Original;
                bits[i] = f.info[i].immediate;
                known[i] = f.nodes[i].op == Op::Const;
                // Even at T0 a frozen poison must not be materialized.
                // Effectful operations remain roots of the liveness walk.
                live[i] = (tier == Tier::T0 && !freezing) || GetSpec(f.nodes[i].op).anchored;
                if (f.nodes[i].op == Op::Freeze)
                {
                    if (defined.kind[i] == Defined::Constant)
                    {
                        known[i] = true;
                        bits[i] = defined.bits[i];
                        rules[i] = Rule::Freeze;
                    }
                    else if (defined.kind[i] == Defined::Total)
                    {
                        Replace(i, Proven{rep[f.nodes[i].a]}, Rule::Freeze);
                        live[i] = false;
                    }
                }
                if (tier == Tier::T3) GetAffine(f, i);
                if (!facts.secret[i] && rules[i] == Rule::Original) Simplify(f, i, tier);
                if (tier == Tier::T3 && rep[i] != i && symbolic.forms[i].valid)
                {
                    Index key = symbolic.Key(i);
                    if (representatives[key] == i) representatives[key] = rep[i];
                }
            }
            for (Index i = 0; i < f.blocks; ++i)
            {
                const auto& b = f.cfg[i];
                if (b.term == Term::Return || b.term == Term::Branch) live[rep[b.value]] = true;
                for (unsigned j = 0; j < Successors(b.term); ++j)
                {
                    const auto& e = j ? b.no : b.yes;
                    for (unsigned k = 0; k < e.count; ++k) live[rep[e.args[k]]] = true;
                }
            }
            for (Index end = f.count; end; --end)
            {
                Index i = end - 1;
                if (!live[i] && rep[i] == i) rules[i] = Rule::Dead;
                if (rules[i] != Rule::Original) ++changes;
                if (live[i] && !known[i])
                    for (unsigned k = 0; k < Arity(f, i); ++k)
                        live[rep[Operand(f, i, k)]] = true;
            }
        }
    };
}
