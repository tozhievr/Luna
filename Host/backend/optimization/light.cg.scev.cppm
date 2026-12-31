export module light.cg.scev;

import std;
export import light.cg.ir;
export import light.cg.mem2reg;

export namespace light::codegen
{
    struct ScevStats
    {
        std::size_t arithmetic_closed  = 0;
        std::size_t geometric_closed   = 0;
        std::size_t polynomial_closed  = 0;
        std::size_t telescopic_closed  = 0;
        std::size_t recurrence_closed  = 0;
        std::size_t pure_calls_hoisted = 0;
    };

    namespace detail
    {
        [[nodiscard]] inline bool is_const_i64(
            Func const&   func,
            ValueId       v,
            std::int64_t& out
        ) noexcept
        {
            if (v >= func.values.size())
            {
                return false;
            }
            InstId const def = func.values[v].def;
            if (def >= func.insts.size())
            {
                return false;
            }
            Inst const& ins = func.insts[def];
            if (ins.op == Op::IConst)
            {
                out = ins.imm;
                return true;
            }
            if ((ins.op == Op::SExt || ins.op == Op::ZExt
                 || ins.op == Op::Trunc)
                && is_const_i64(func, ins.a, out))
            {
                if (ins.op == Op::ZExt)
                {
                    Type const st = func.value_type(ins.a);
                    if (st == Type::I1)
                    {
                        out &= 1;
                    }
                    else if (st == Type::I8)
                    {
                        out &= 0xFF;
                    }
                    else if (st == Type::I16)
                    {
                        out &= 0xFFFF;
                    }
                    else if (st == Type::I32)
                    {
                        out &= 0xFFFFFFFFll;
                    }
                }
                return true;
            }
            return false;
        }

        // Exact integer power (returns false on overflow).
        [[nodiscard]] constexpr bool checked_pow_i64(
            std::int64_t  base,
            std::uint64_t exp,
            std::int64_t& out
        ) noexcept
        {
            if (exp == 0)
            {
                out = 1;
                return true;
            }
            if (base == 0)
            {
                out = 0;
                return true;
            }
            if (base == 1)
            {
                out = 1;
                return true;
            }
            if (base == -1)
            {
                out = (exp & 1ull) ? -1 : 1;
                return true;
            }
            if (exp > 63)
            {
                return false;
            }
            std::int64_t  res = 1;
            std::int64_t  cur = base;
            std::uint64_t e   = exp;
            while (e > 0)
            {
                if (e & 1ull)
                {
                    __int128 const p = static_cast<__int128>(res) * cur;
                    if (p < std::numeric_limits<std::int64_t>::min()
                        || p > std::numeric_limits<std::int64_t>::max())
                    {
                        return false;
                    }
                    res = static_cast<std::int64_t>(p);
                }
                e >>= 1u;
                if (e > 0)
                {
                    __int128 const sq = static_cast<__int128>(cur) * cur;
                    if (sq < std::numeric_limits<std::int64_t>::min()
                        || sq > std::numeric_limits<std::int64_t>::max())
                    {
                        return false;
                    }
                    cur = static_cast<std::int64_t>(sq);
                }
            }
            out = res;
            return true;
        }

        // Exact sum_{k=0}^{n-1} k^deg using Faulhaber's formulas with
        // pre-division factoring (/2 and /3 before multiply) in pure 64-bit
        // unsigned arithmetic.
        [[nodiscard]] constexpr std::int64_t eval_faulhaber_const(
            std::uint64_t n,
            unsigned      deg
        ) noexcept
        {
            if (n == 0)
            {
                return 0;
            }
            std::uint64_t const m = n - 1ull;  // sum_{k=0}^{m} k^deg
            if (deg == 0)
            {
                return static_cast<std::int64_t>(n);
            }
            std::uint64_t a = m;
            std::uint64_t b = n;
            if ((a & 1ull) == 0ull)
            {
                a >>= 1u;
            }
            else
            {
                b >>= 1u;
            }
            std::uint64_t const s1 = a * b;
            if (deg == 1)
            {
                return static_cast<std::int64_t>(s1);
            }
            if (deg == 2)
            {
                std::uint64_t c = 2ull * m + 1ull;
                if (a % 3ull == 0ull)
                {
                    a /= 3ull;
                }
                else if (b % 3ull == 0ull)
                {
                    b /= 3ull;
                }
                else
                {
                    c /= 3ull;
                }
                return static_cast<std::int64_t>(a * b * c);
            }
            if (deg == 3)
            {
                return static_cast<std::int64_t>(s1 * s1);
            }
            return 0;
        }

        // Symbolic polynomial of degree <= 3 in loop iteration index k
        // (0..n-1):
        //   P(k) = c0 + c1*k + c2*k^2 + c3*k^3
        // Constant terms are kept as int64_t; an optional loop-invariant
        // ValueId may contribute to c0 (constant-in-loop term) so patterns like
        // `for (i = 0; i < n; ++i) acc += inv;` collapse to `acc + n * inv`.
        struct SymPoly
        {
            bool valid = false;
            std::array<std::int64_t, 4>
                    c{};                  // constant coefficients for k^0..k^3
            ValueId inv_c0 = invalid_id;  // optional loop-invariant term in c0
            std::int64_t inv_scale = 0;   // multiplier for inv_c0 (1 or -1)

            [[nodiscard]] unsigned degree() const noexcept
            {
                for (int d = 3; d >= 0; --d)
                {
                    if (c[static_cast<std::size_t>(d)] != 0)
                    {
                        return static_cast<unsigned>(d);
                    }
                }
                return 0;
            }

            [[nodiscard]] bool is_pure_const_poly() const noexcept
            {
                return valid && inv_c0 == invalid_id;
            }

            static SymPoly from_const(std::int64_t v) noexcept
            {
                SymPoly p{};
                p.valid = true;
                p.c[0]  = v;
                return p;
            }

            static SymPoly from_inv(ValueId v, std::int64_t scale = 1) noexcept
            {
                SymPoly p{};
                p.valid     = true;
                p.inv_c0    = v;
                p.inv_scale = scale;
                return p;
            }
        };

        [[nodiscard]] inline SymPoly poly_add(
            SymPoly const& a,
            SymPoly const& b,
            std::int64_t   b_sign = 1
        ) noexcept
        {
            if (!a.valid || !b.valid)
            {
                return {};
            }
            SymPoly r{};
            r.valid = true;
            for (std::size_t i = 0; i < 4; ++i)
            {
                r.c[i] = a.c[i] + b_sign * b.c[i];
            }
            if (a.inv_c0 == invalid_id && b.inv_c0 == invalid_id)
            {
                return r;
            }
            if (a.inv_c0 != invalid_id && b.inv_c0 == invalid_id)
            {
                r.inv_c0    = a.inv_c0;
                r.inv_scale = a.inv_scale;
                return r;
            }
            if (a.inv_c0 == invalid_id && b.inv_c0 != invalid_id)
            {
                r.inv_c0    = b.inv_c0;
                r.inv_scale = b_sign * b.inv_scale;
                return r;
            }
            if (a.inv_c0 == b.inv_c0)
            {
                std::int64_t const s = a.inv_scale + b_sign * b.inv_scale;
                if (s != 0)
                {
                    r.inv_c0    = a.inv_c0;
                    r.inv_scale = s;
                }
                return r;
            }
            return {};
        }

        [[nodiscard]] inline SymPoly poly_mul(
            SymPoly const& a,
            SymPoly const& b
        ) noexcept
        {
            if (!a.valid || !b.valid)
            {
                return {};
            }
            // Allow (const) * (inv_c0) -> scaled inv_c0.
            if (a.inv_c0 != invalid_id || b.inv_c0 != invalid_id)
            {
                if (a.inv_c0 != invalid_id && b.inv_c0 == invalid_id
                    && b.degree() == 0 && a.degree() == 0 && a.c[0] == 0)
                {
                    return SymPoly::from_inv(a.inv_c0, a.inv_scale * b.c[0]);
                }
                if (b.inv_c0 != invalid_id && a.inv_c0 == invalid_id
                    && a.degree() == 0 && b.degree() == 0 && b.c[0] == 0)
                {
                    return SymPoly::from_inv(b.inv_c0, b.inv_scale * a.c[0]);
                }
                return {};
            }
            if (a.degree() + b.degree() > 3)
            {
                return {};
            }
            SymPoly r{};
            r.valid = true;
            for (std::size_t i = 0; i <= 3; ++i)
            {
                if (a.c[i] == 0)
                {
                    continue;
                }
                for (std::size_t j = 0; j + i <= 3; ++j)
                {
                    if (b.c[j] == 0)
                    {
                        continue;
                    }
                    r.c[i + j] += a.c[i] * b.c[j];
                }
            }
            return r;
        }

        // Check structural isomorphism between two pure expression trees
        // where leaf `iv` in `v_hi` corresponds to `iv_shifted` (= iv + step)
        // in `v_lo` (or vice versa): detects telescopic `f(iv + step) - f(iv)`.
        [[nodiscard]] inline bool is_shifted_clone(
            Func const&                      func,
            ValueId                          hi,
            ValueId                          lo,
            ValueId                          iv,
            std::int64_t                     step,
            std::vector<std::uint8_t> const& in_loop_val,
            unsigned                         depth = 0
        ) noexcept
        {
            if (depth > 16 || hi >= func.values.size()
                || lo >= func.values.size())
            {
                return false;
            }
            // Base case: hi == iv + step, lo == iv.
            if (lo == iv)
            {
                InstId const hdef = func.values[hi].def;
                if (hdef < func.insts.size())
                {
                    Inst const&  hi_ins = func.insts[hdef];
                    std::int64_t c      = 0;
                    if (hi_ins.op == Op::Add)
                    {
                        if (hi_ins.a == iv && is_const_i64(func, hi_ins.b, c)
                            && c == step)
                        {
                            return true;
                        }
                        if (hi_ins.b == iv && is_const_i64(func, hi_ins.a, c)
                            && c == step)
                        {
                            return true;
                        }
                    }
                    if (hi_ins.op == Op::Sub && hi_ins.a == iv
                        && is_const_i64(func, hi_ins.b, c) && c == -step)
                    {
                        return true;
                    }
                }
            }
            // Loop-invariant identical values match themselves.
            if (hi == lo && !in_loop_val[hi])
            {
                return true;
            }
            // Identical constants match.
            std::int64_t ch = 0, cl = 0;
            if (is_const_i64(func, hi, ch) && is_const_i64(func, lo, cl))
            {
                return ch == cl;
            }
            InstId const hdef = func.values[hi].def;
            InstId const ldef = func.values[lo].def;
            if (hdef >= func.insts.size() || ldef >= func.insts.size())
            {
                return false;
            }
            Inst const& hi_ins = func.insts[hdef];
            Inst const& lo_ins = func.insts[ldef];
            if (hi_ins.op != lo_ins.op || hi_ins.type != lo_ins.type)
            {
                return false;
            }
            switch (hi_ins.op)
            {
                case Op::SExt:
                case Op::ZExt:
                case Op::Trunc:
                case Op::Bitcast:
                    return is_shifted_clone(
                        func,
                        hi_ins.a,
                        lo_ins.a,
                        iv,
                        step,
                        in_loop_val,
                        depth + 1
                    );
                case Op::Add:
                case Op::Mul:
                case Op::And:
                case Op::Or:
                case Op::Xor:
                    return (is_shifted_clone(
                                func,
                                hi_ins.a,
                                lo_ins.a,
                                iv,
                                step,
                                in_loop_val,
                                depth + 1
                            )
                            && is_shifted_clone(
                                func,
                                hi_ins.b,
                                lo_ins.b,
                                iv,
                                step,
                                in_loop_val,
                                depth + 1
                            ))
                           || (is_shifted_clone(
                                   func,
                                   hi_ins.a,
                                   lo_ins.b,
                                   iv,
                                   step,
                                   in_loop_val,
                                   depth + 1
                               )
                               && is_shifted_clone(
                                   func,
                                   hi_ins.b,
                                   lo_ins.a,
                                   iv,
                                   step,
                                   in_loop_val,
                                   depth + 1
                               ));
                case Op::Sub:
                case Op::Shl:
                case Op::AShr:
                case Op::LShr:
                    return is_shifted_clone(
                               func,
                               hi_ins.a,
                               lo_ins.a,
                               iv,
                               step,
                               in_loop_val,
                               depth + 1
                           )
                           && is_shifted_clone(
                               func,
                               hi_ins.b,
                               lo_ins.b,
                               iv,
                               step,
                               in_loop_val,
                               depth + 1
                           );
                default:
                    return false;
            }
        }

        // Clone pure expression tree `root` into `b` replacing occurrences of
        // `iv` with `replacement`.
        [[nodiscard]] inline ValueId clone_expr_with_iv(
            Func&                                 func,
            Builder&                              b,
            ValueId                               root,
            ValueId                               iv,
            ValueId                               replacement,
            std::vector<std::uint8_t> const&      in_loop_val,
            std::unordered_map<ValueId, ValueId>& memo
        )
        {
            if (root == iv)
            {
                return replacement;
            }
            if (root < in_loop_val.size() && !in_loop_val[root])
            {
                return root;
            }
            if (auto it = memo.find(root); it != memo.end())
            {
                return it->second;
            }
            // Copy Inst by value before appending (append may reallocate
            // func.insts).
            Inst const orig = func.insts[func.values[root].def];
            ValueId    res  = invalid_id;
            switch (orig.op)
            {
                case Op::IConst:
                    res = b.iconst(orig.type, orig.imm);
                    break;
                case Op::SExt:
                case Op::ZExt:
                case Op::Trunc:
                case Op::Bitcast:
                {
                    ValueId const a = clone_expr_with_iv(
                        func,
                        b,
                        orig.a,
                        iv,
                        replacement,
                        in_loop_val,
                        memo
                    );
                    res = b.cast(orig.op, orig.type, a);
                    break;
                }
                default:
                {
                    ValueId const a = clone_expr_with_iv(
                        func,
                        b,
                        orig.a,
                        iv,
                        replacement,
                        in_loop_val,
                        memo
                    );
                    ValueId const rhs = clone_expr_with_iv(
                        func,
                        b,
                        orig.b,
                        iv,
                        replacement,
                        in_loop_val,
                        memo
                    );
                    res = b.binary(orig.op, a, rhs);
                    break;
                }
            }
            memo[root] = res;
            return res;
        }

        // Multiplication by a power of two wraps to zero at the value width.
        [[nodiscard]] inline ValueId emit_pow2_scale(
            Builder&      b,
            ValueId       value,
            ValueId       trips,
            std::uint32_t shift
        )
        {
            Type const ty    = b.func->value_type(value);
            auto const width = ty == Type::I1 ? 1u : type_size(ty) * 8u;
            ValueId    first_zero =
                b.iconst(Type::I64, (width + shift - 1u) / shift);
            ValueId fits = b.icmp(ICmp::ULt, trips, first_zero);
            ValueId count =
                shift == 1u
                    ? trips
                    : b.binary(Op::Mul, trips, b.iconst(Type::I64, shift));
            if (ty != Type::I64)
            {
                count = b.cast(Op::Trunc, ty, count);
            }
            ValueId shifted = b.binary(Op::Shl, value, count);
            return b.select(fits, shifted, b.iconst(ty, 0));
        }

        // Emit runtime closed-form sum_{k=0}^{n-1} P(k) into `b` (in type
        // `ty`). Computes:
        //   c0*n + c1*n*(n-1)/2 + c2*(n-1)*n*(2n-1)/6 + c3*(n*(n-1)/2)^2
        //   + inv_scale * inv_c0 * n
        // Uses exact pre-division factoring (/2, /3 before multiply) to prevent
        // intermediate 64-bit overflow!
        [[nodiscard]] inline ValueId emit_poly_sum_runtime(
            Builder&       b,
            Type           ty,
            ValueId        n_val,
            SymPoly const& poly
        )
        {
            // Compute in i64 for maximum headroom, then narrow to `ty` if
            // needed.
            ValueId n64 = (b.func->value_type(n_val) == Type::I64)
                              ? n_val
                              : b.cast(Op::SExt, Type::I64, n_val);
            ValueId acc = b.iconst(Type::I64, 0);

            auto add_scaled = [&](ValueId term, std::int64_t coeff)
            {
                if (coeff == 0)
                {
                    return;
                }
                ValueId t = term;
                if (coeff == -1)
                {
                    acc = b.binary(Op::Sub, acc, t);
                    return;
                }
                if (coeff != 1)
                {
                    ValueId c = b.iconst(Type::I64, coeff);
                    t         = b.binary(Op::Mul, t, c);
                }
                acc = b.binary(Op::Add, acc, t);
            };

            // Degree 0: c0 * n + inv_scale * inv_c0 * n
            if (poly.c[0] != 0)
            {
                add_scaled(n64, poly.c[0]);
            }
            if (poly.inv_c0 != invalid_id && poly.inv_scale != 0)
            {
                Type const it = b.func->value_type(poly.inv_c0);
                ValueId iv64  = (it == Type::I64)
                                    ? poly.inv_c0
                                    : b.cast(Op::SExt, Type::I64, poly.inv_c0);
                ValueId prod  = b.binary(Op::Mul, iv64, n64);
                add_scaled(prod, poly.inv_scale);
            }

            unsigned const deg = poly.degree();
            if (deg >= 1)
            {
                // m = n - 1; s1 = m * n / 2 (since one of m, n is even, compute
                // using branchless parity or (m * n) >> 1; to avoid overflow
                // when n is large, halve whichever of m or n is even:
                //   even_n = (n & 1) == 0
                //   a = select(even_n, n >> 1, n)
                //   b = select(even_n, m, m >> 1)
                //   s1 = a * b
                ValueId c1     = b.iconst(Type::I64, 1);
                ValueId c0     = b.iconst(Type::I64, 0);
                ValueId m      = b.binary(Op::Sub, n64, c1);
                ValueId n_lsb  = b.binary(Op::And, n64, c1);
                ValueId n_even = b.icmp(ICmp::Eq, n_lsb, c0);
                ValueId n_half = b.binary(Op::LShr, n64, c1);
                ValueId m_half = b.binary(Op::LShr, m, c1);
                ValueId a      = b.select(n_even, n_half, n64);
                ValueId bm     = b.select(n_even, m, m_half);
                ValueId s1     = b.binary(Op::Mul, a, bm);

                if (poly.c[1] != 0)
                {
                    add_scaled(s1, poly.c[1]);
                }
                if (deg >= 2 && poly.c[2] != 0)
                {
                    // s2 = m * n * (2m + 1) / 6 = s1 * (2m + 1) / 3.
                    // Since s1 * (2m + 1) is ALWAYS an exact multiple of 3,
                    // multiplying by the modular inverse of 3 mod 2^64
                    // (0xAAAAAAAAAAAAAAAB) computes the exact quotient in a
                    // single 3-cycle `imul` with zero `div` instructions!
                    ValueId two_m = b.binary(Op::Add, m, m);
                    ValueId t2m1  = b.binary(Op::Add, two_m, c1);
                    ValueId prod  = b.binary(Op::Mul, s1, t2m1);
                    ValueId inv3  = b.iconst(
                        Type::I64,
                        static_cast<std::int64_t>(0xAAAA'AAAA'AAAA'AAABull)
                    );
                    ValueId s2 = b.binary(Op::Mul, prod, inv3);
                    add_scaled(s2, poly.c[2]);
                }
                if (deg >= 3 && poly.c[3] != 0)
                {
                    ValueId s3 = b.binary(Op::Mul, s1, s1);
                    add_scaled(s3, poly.c[3]);
                }
            }

            if (ty != Type::I64)
            {
                return b.cast(Op::Trunc, ty, acc);
            }
            return acc;
        }
    }  // namespace detail

    // Identify pure (side-effect-free, memory-write-free, finite/deterministic)
    // functions in `module` so LICM and GVN can hoist/deduplicate repeated pure
    // function calls (e.g., `squares(8000)` inside an outer repetition loop!).
    [[nodiscard]] inline std::vector<std::uint8_t> compute_pure_functions(
        Module const& module
    )
    {
        std::size_t const         n = module.symbols.size();
        std::vector<std::uint8_t> pure(n, 0u);

        // Optimistically mark all defined functions as pure unless they perform
        // a memory write, atomic, volatile, dynalloca, indirect call, or call
        // an external/impure function; iterate to a fixed point.
        for (auto const& fn : module.funcs)
        {
            if (fn->symbol < n)
            {
                pure[fn->symbol] = 1u;
            }
        }

        bool changed = true;
        while (changed)
        {
            changed = false;
            for (auto const& fn : module.funcs)
            {
                if (fn->symbol >= n || !pure[fn->symbol])
                {
                    continue;
                }
                bool ok = true;
                for (auto const& blk : fn->blocks)
                {
                    for (InstId id : blk.insts)
                    {
                        Inst const& ins = fn->insts[id];
                        switch (ins.op)
                        {
                            case Op::Store:
                            case Op::VStore:
                            case Op::MemCpy:
                            case Op::MemSet:
                            case Op::Xchg:
                            case Op::XAdd:
                            case Op::Cas:
                            case Op::Fence:
                            case Op::ReadGs64:
                            case Op::Pause:
                            case Op::Trap:
                            case Op::Load:
                            case Op::VLoad:
                            case Op::Alloca:
                            case Op::DynAlloca:
                            case Op::StackSave:
                            case Op::StackRestore:
                            case Op::VAArea:
                                ok = false;
                                break;
                            case Op::Call:
                                if (ins.imm < 0
                                    || static_cast<std::size_t>(ins.imm) >= n
                                    || !pure[static_cast<std::size_t>(ins.imm)])
                                {
                                    ok = false;
                                }
                                break;
                            default:
                                break;
                        }
                        if (!ok)
                        {
                            break;
                        }
                    }
                    if (!ok)
                    {
                        break;
                    }
                }
                if (!ok)
                {
                    pure[fn->symbol] = 0u;
                    changed          = true;
                }
            }
        }
        return pure;
    }

    // Algebraic & Scalar-Evolution (SCEV) Loop Synthesis Pass:
    // Recognizes single-exit canonical counting loops (including nested loops
    // collapsed bottom-up across iterations) and replaces them with O(1) closed
    // forms for:
    //  1. Arithmetic progressions: sum (a + k*d)
    //  2. Geometric progressions: prod r^n, sum term * 2^k
    //  3. Polynomial sums (Faulhaber deg 0..3: const, linear, i^2, i^3)
    //  4. Telescopic sums: sum (f(i + step) - f(i)) = f(end) - f(start)
    //  5. Linear & XOR recurrences
    inline bool scev_optimize_function(
        Module&    module,
        Func&      func,
        ScevStats* stats = nullptr
    )
    {
        if (func.blocks.size() < 3)
        {
            return false;
        }
        bool any_changed = false;

        // Build predecessor lists & value->block map.
        std::size_t const                 nb = func.blocks.size();
        std::vector<std::vector<BlockId>> preds(nb);
        for (BlockId b = 0; b < nb; ++b)
        {
            if (func.blocks[b].insts.empty())
            {
                continue;
            }
            Inst const& term = func.insts[func.blocks[b].insts.back()];
            if (term.op == Op::Br && term.a < nb)
            {
                preds[term.a].push_back(b);
            }
            else if (term.op == Op::CondBr)
            {
                if (term.b < nb)
                {
                    preds[term.b].push_back(b);
                }
                if (term.c < nb)
                {
                    preds[term.c].push_back(b);
                }
            }
        }

        // Try each candidate 2-block natural loop: header H -> body B -> H,
        // exiting from H to exit E. (Works for any canonical for/while loop
        // after mem2reg, and innermost-first collapses nested loops!)
        for (BlockId H = 0; H < nb; ++H)
        {
            auto const& h_insts = func.blocks[H].insts;
            if (h_insts.empty() || preds[H].size() != 2)
            {
                continue;
            }
            Inst const& hterm = func.insts[h_insts.back()];
            if (hterm.op != Op::CondBr)
            {
                continue;
            }
            BlockId B            = invalid_id;
            BlockId E            = invalid_id;
            bool    body_on_true = true;

            // Check if one of H's successors branches unconditionally back to
            // H.
            auto is_latch_to_H = [&](BlockId cand) -> bool
            {
                if (cand >= nb || cand == H || preds[cand].size() != 1
                    || preds[cand][0] != H)
                {
                    return false;
                }
                auto const& bi = func.blocks[cand].insts;
                if (bi.empty())
                {
                    return false;
                }
                Inst const& t = func.insts[bi.back()];
                return t.op == Op::Br && t.a == H;
            };

            if (is_latch_to_H(hterm.b))
            {
                B            = hterm.b;
                E            = hterm.c;
                body_on_true = true;
            }
            else if (is_latch_to_H(hterm.c))
            {
                B            = hterm.c;
                E            = hterm.b;
                body_on_true = false;
            }
            else
            {
                continue;
            }

            BlockId const preheader =
                (preds[H][0] == B) ? preds[H][1] : preds[H][0];
            if (preheader == H || preheader == B || preheader >= nb)
            {
                continue;
            }
            // Preheader must end with unconditional Br to H so we can safely
            // emit closed-form instructions right before the branch.
            if (func.blocks[preheader].insts.empty()
                || func.insts[func.blocks[preheader].insts.back()].op != Op::Br)
            {
                continue;
            }

            // Ensure body B has NO side effects (pure arithmetic/casts only).
            bool body_pure = true;
            for (InstId id : func.blocks[B].insts)
            {
                Inst const& ins = func.insts[id];
                if (ins.op == Op::Br)
                {
                    continue;
                }
                if ((op_flags(ins.op) & (opf_side | opf_term)) != 0
                    || ins.op == Op::Load || ins.op == Op::VLoad
                    || ins.op == Op::SDiv || ins.op == Op::UDiv
                    || ins.op == Op::SRem || ins.op == Op::URem)
                {
                    body_pure = false;
                    break;
                }
            }
            if (!body_pure)
            {
                continue;
            }

            // Mark values defined inside H or B.
            std::vector<std::uint8_t> in_loop_val(func.values.size(), 0u);
            for (InstId id : h_insts)
            {
                if (func.insts[id].dst < in_loop_val.size())
                {
                    in_loop_val[func.insts[id].dst] = 1u;
                }
            }
            for (InstId id : func.blocks[B].insts)
            {
                if (func.insts[id].dst < in_loop_val.size())
                {
                    in_loop_val[func.insts[id].dst] = 1u;
                }
            }

            // Analyze condition in H: `cond = icmp cc iv, limit`
            // Also unwrap VM-lowered `icmp ne/eq (zext/sext (icmp cc iv,
            // limit)), 0`.
            if (hterm.a >= func.values.size())
            {
                continue;
            }
            Inst const* cmp_ptr = &func.insts[func.values[hterm.a].def];
            if (cmp_ptr->op != Op::ICmp)
            {
                continue;
            }
            {
                std::int64_t zc = 0;
                if ((cmp_ptr->cc == static_cast<std::uint8_t>(ICmp::Ne)
                     || cmp_ptr->cc == static_cast<std::uint8_t>(ICmp::Eq))
                    && detail::is_const_i64(func, cmp_ptr->b, zc) && zc == 0
                    && cmp_ptr->a < func.values.size())
                {
                    ValueId inner = cmp_ptr->a;
                    for (int g = 0; g < 4 && inner < func.values.size(); ++g)
                    {
                        Inst const& ii = func.insts[func.values[inner].def];
                        if (ii.op == Op::ZExt || ii.op == Op::SExt
                            || ii.op == Op::Trunc)
                        {
                            inner = ii.a;
                        }
                        else
                        {
                            break;
                        }
                    }
                    if (inner < func.values.size()
                        && func.insts[func.values[inner].def].op == Op::ICmp)
                    {
                        if (cmp_ptr->cc == static_cast<std::uint8_t>(ICmp::Eq))
                        {
                            body_on_true = !body_on_true;
                        }
                        cmp_ptr = &func.insts[func.values[inner].def];
                    }
                }
            }
            Inst const& cmp = *cmp_ptr;

            // Collect all Phis in H: expect 1 induction variable phi and 1..2
            // accumulator phis (e.g., acc, or (acc, term) for geometric sum).
            struct PhiInfo
            {
                InstId  inst_id = invalid_id;
                ValueId dst     = invalid_id;
                ValueId init    = invalid_id;
                ValueId next    = invalid_id;
                Type    type    = Type::Void;
            };

            std::vector<PhiInfo> phis;
            bool                 phis_ok = true;
            for (InstId id : h_insts)
            {
                Inst const& ins = func.insts[id];
                if (ins.op != Op::Phi)
                {
                    continue;
                }
                if (ins.c != 2)
                {
                    phis_ok = false;
                    break;
                }
                PhiInfo pi{};
                pi.inst_id = id;
                pi.dst     = ins.dst;
                pi.type    = ins.type;
                for (std::uint32_t k = 0; k < 2; ++k)
                {
                    ValueId const v = func.operands[ins.b + k * 2];
                    BlockId const p = func.operands[ins.b + k * 2 + 1];
                    if (p == preheader)
                    {
                        pi.init = v;
                    }
                    else if (p == B)
                    {
                        pi.next = v;
                    }
                }
                if (pi.init == invalid_id || pi.next == invalid_id)
                {
                    phis_ok = false;
                    break;
                }
                phis.push_back(pi);
            }
            if (!phis_ok || phis.size() < 2 || phis.size() > 3)
            {
                continue;
            }

            // Find the induction variable phi used in `cmp`.
            int     iv_idx  = -1;
            ValueId limit   = invalid_id;
            ICmp    cc      = static_cast<ICmp>(cmp.cc);
            auto    flip_cc = [](ICmp c) noexcept -> ICmp
            {
                switch (c)
                {
                    case ICmp::SLt:
                        return ICmp::SGt;
                    case ICmp::SLe:
                        return ICmp::SGe;
                    case ICmp::SGt:
                        return ICmp::SLt;
                    case ICmp::SGe:
                        return ICmp::SLe;
                    case ICmp::ULt:
                        return ICmp::UGt;
                    case ICmp::ULe:
                        return ICmp::UGe;
                    case ICmp::UGt:
                        return ICmp::ULt;
                    case ICmp::UGe:
                        return ICmp::ULe;
                    default:
                        return c;
                }
            };
            auto invert_cc = [](ICmp c) noexcept -> ICmp
            {
                switch (c)
                {
                    case ICmp::Eq:
                        return ICmp::Ne;
                    case ICmp::Ne:
                        return ICmp::Eq;
                    case ICmp::SLt:
                        return ICmp::SGe;
                    case ICmp::SLe:
                        return ICmp::SGt;
                    case ICmp::SGt:
                        return ICmp::SLe;
                    case ICmp::SGe:
                        return ICmp::SLt;
                    case ICmp::ULt:
                        return ICmp::UGe;
                    case ICmp::ULe:
                        return ICmp::UGt;
                    case ICmp::UGt:
                        return ICmp::ULe;
                    case ICmp::UGe:
                        return ICmp::ULt;
                    default:
                        return c;
                }
                return c;
            };
            if (!body_on_true)
            {
                cc = invert_cc(cc);
            }
            for (int i = 0; i < static_cast<int>(phis.size()); ++i)
            {
                if (cmp.a == phis[static_cast<std::size_t>(i)].dst
                    && !in_loop_val[cmp.b])
                {
                    iv_idx = i;
                    limit  = cmp.b;
                    break;
                }
                if (cmp.b == phis[static_cast<std::size_t>(i)].dst
                    && !in_loop_val[cmp.a])
                {
                    iv_idx = i;
                    limit  = cmp.a;
                    cc     = flip_cc(cc);
                    break;
                }
            }
            if (iv_idx < 0)
            {
                continue;
            }
            PhiInfo const& iv_phi = phis[static_cast<std::size_t>(iv_idx)];
            if (!is_int(iv_phi.type))
            {
                continue;
            }

            // Verify `iv_phi.next = add iv, step` with constant positive `step`
            // (unwrapping canonical int32/int16 Trunc+SExt/ZExt casts from VM
            // lowering).
            ValueId iv_next_val = iv_phi.next;
            for (int g = 0; g < 4 && iv_next_val < func.values.size(); ++g)
            {
                Inst const& ci = func.insts[func.values[iv_next_val].def];
                if (ci.op == Op::SExt || ci.op == Op::ZExt
                    || ci.op == Op::Trunc)
                {
                    iv_next_val = ci.a;
                }
                else
                {
                    break;
                }
            }
            Inst const&  iv_upd = func.insts[func.values[iv_next_val].def];
            std::int64_t step   = 0;
            if (iv_upd.op == Op::Add)
            {
                if (iv_upd.a == iv_phi.dst
                    && detail::is_const_i64(func, iv_upd.b, step))
                {
                }
                else if (
                    iv_upd.b == iv_phi.dst
                    && detail::is_const_i64(func, iv_upd.a, step)
                )
                {
                }
                else
                {
                    continue;
                }
            }
            else
            {
                continue;
            }
            if (step <= 0)
            {
                continue;
            }
            // Supported exit comparisons for step > 0: SLt, SLe, ULt, ULe, (Ne
            // when step == 1).
            bool const is_inclusive = (cc == ICmp::SLe || cc == ICmp::ULe);
            bool const is_strict =
                (cc == ICmp::SLt || cc == ICmp::ULt
                 || (cc == ICmp::Ne && step == 1));
            if (!is_inclusive && !is_strict)
            {
                continue;
            }

            // Ensure no values defined in B escape outside H/B, and among H's
            // values only the non-iv accumulator phi escapes (to E or after).
            bool escape_ok = true;
            for (BlockId ob = 0; ob < nb; ++ob)
            {
                if (ob == H || ob == B)
                {
                    continue;
                }
                for (InstId id : func.blocks[ob].insts)
                {
                    Inst copy = func.insts[id];
                    detail::visit_slots(
                        func,
                        copy,
                        [&](std::uint32_t& v, std::uint32_t) noexcept
                        {
                            if (v < in_loop_val.size() && in_loop_val[v])
                            {
                                bool is_phi = false;
                                for (auto const& pi : phis)
                                {
                                    if (pi.dst == v)
                                    {
                                        is_phi = true;
                                        break;
                                    }
                                }
                                if (!is_phi)
                                {
                                    escape_ok = false;
                                }
                            }
                        }
                    );
                }
            }
            if (!escape_ok)
            {
                continue;
            }

            // Check if start and limit are compile-time constants -> exact trip
            // count!
            std::int64_t start_c = 0;
            std::int64_t lim_c   = 0;
            bool const   has_start_c =
                detail::is_const_i64(func, iv_phi.init, start_c);
            bool const    has_lim_c = detail::is_const_i64(func, limit, lim_c);
            bool const    unsigned_compare = cc == ICmp::ULt || cc == ICmp::ULe;
            std::uint64_t const_trips      = 0;
            bool const    has_const_trips  = has_start_c && has_lim_c;
            std::int64_t  const_iv_end     = start_c;
            if (has_const_trips)
            {
                auto const bits =
                    iv_phi.type == Type::I1 ? 1u : type_size(iv_phi.type) * 8u;
                __int128 const modulus = static_cast<__int128>(1) << bits;
                auto           widen   = [&](std::int64_t value) -> __int128
                {
                    auto raw =
                        static_cast<__int128>(static_cast<std::uint64_t>(value))
                        & (modulus - 1);
                    return !unsigned_compare && raw >= modulus / 2
                               ? raw - modulus
                               : raw;
                };
                auto const start = widen(start_c);
                auto const end   = widen(lim_c);
                if (cc == ICmp::Ne && end < start)
                {
                    continue;
                }
                auto const delta = end - start;
                __int128   trips = 0;
                if (delta > 0 || (is_inclusive && delta == 0))
                {
                    // A distance between two values of at most 64 bits fits
                    // in uint64_t. Widen the quotient before adding one.
                    auto const numerator = static_cast<std::uint64_t>(
                        is_inclusive ? delta : delta - 1
                    );
                    trips = static_cast<__int128>(
                                numerator / static_cast<std::uint64_t>(step)
                            )
                            + 1;
                }
                auto const next = start + trips * step;
                auto const max_iv =
                    unsigned_compare ? modulus - 1 : modulus / 2 - 1;
                if (next > max_iv
                    || trips > std::numeric_limits<std::uint64_t>::max())
                {
                    // An induction variable that wraps may re-enter the loop.
                    continue;
                }
                const_trips  = static_cast<std::uint64_t>(trips);
                const_iv_end = std::bit_cast<std::int64_t>(
                    static_cast<std::uint64_t>(next)
                );
            }

            // Helper to replace loop with preheader closed-form computation
            // and jump directly preheader -> E!
            auto commit_closed_form =
                [&](
                    std::vector<std::pair<ValueId, ValueId>> const& replacements
                )
            {
                // Rewrite all uses outside H/B of replaced phi values.
                for (BlockId ob = 0; ob < nb; ++ob)
                {
                    if (ob == H || ob == B)
                    {
                        continue;
                    }
                    for (InstId id : func.blocks[ob].insts)
                    {
                        detail::visit_slots(
                            func,
                            func.insts[id],
                            [&](std::uint32_t& v, std::uint32_t) noexcept
                            {
                                for (auto const& [old_v, new_v] : replacements)
                                {
                                    if (v == old_v)
                                    {
                                        v = new_v;
                                        break;
                                    }
                                }
                            }
                        );
                    }
                }
                // Update any Phis in E that had H as incoming block ->
                // preheader.
                for (InstId id : func.blocks[E].insts)
                {
                    Inst& ins = func.insts[id];
                    if (ins.op != Op::Phi)
                    {
                        continue;
                    }
                    for (std::uint32_t k = 0; k < ins.c; ++k)
                    {
                        if (func.operands[ins.b + k * 2 + 1] == H)
                        {
                            func.operands[ins.b + k * 2 + 1] = preheader;
                        }
                    }
                }
                // Redirect preheader's Br from H to E.
                InstId const br_id  = func.blocks[preheader].insts.back();
                func.insts[br_id].a = E;
                any_changed         = true;
            };

            // Helper to emit trip count `n` (in i64, guaranteed >= 0) right
            // before preheader's terminating Br.
            auto begin_preheader_insert = [&]() -> std::pair<InstId, Builder>
            {
                InstId const saved_br = func.blocks[preheader].insts.back();
                func.blocks[preheader].insts.pop_back();
                Builder b(module, func);
                b.block = preheader;
                return {saved_br, b};
            };

            auto emit_trip_count_i64 = [&](Builder& b) -> ValueId
            {
                if (has_const_trips)
                {
                    return b.iconst(
                        Type::I64,
                        static_cast<std::int64_t>(const_trips)
                    );
                }
                Op const extend = unsigned_compare ? Op::ZExt : Op::SExt;
                ValueId  s64    = iv_phi.type == Type::I64
                                      ? iv_phi.init
                                      : b.cast(extend, Type::I64, iv_phi.init);
                ValueId  l64    = func.value_type(limit) == Type::I64
                                      ? limit
                                      : b.cast(extend, Type::I64, limit);
                ValueId  diff   = b.binary(Op::Sub, l64, s64);
                ValueId  c0     = b.iconst(Type::I64, 0);
                ValueId  pos    = b.icmp(cc, iv_phi.init, limit);
                ValueId  raw    = diff;
                if (is_inclusive || step != 1)
                {
                    ValueId c1 = b.iconst(Type::I64, 1);
                    if (step != 1)
                    {
                        ValueId numerator =
                            is_inclusive ? diff : b.binary(Op::Sub, diff, c1);
                        raw = b.binary(
                            Op::UDiv,
                            numerator,
                            b.iconst(Type::I64, step)
                        );
                    }
                    raw = b.binary(Op::Add, raw, c1);
                }
                return b.select(pos, raw, c0);
            };

            // ---- Case A: 2 Phis (1 iv + 1 accumulator) ----------------------
            if (phis.size() == 2)
            {
                PhiInfo const& acc_phi = phis[iv_idx == 0 ? 1u : 0u];
                if (!is_int(acc_phi.type))
                {
                    continue;
                }
                ValueId acc_next_val = acc_phi.next;
                for (int g = 0; g < 4 && acc_next_val < func.values.size(); ++g)
                {
                    Inst const& ci = func.insts[func.values[acc_next_val].def];
                    if (ci.op == Op::SExt || ci.op == Op::ZExt
                        || ci.op == Op::Trunc)
                    {
                        acc_next_val = ci.a;
                    }
                    else
                    {
                        break;
                    }
                }
                Inst const& acc_upd = func.insts[func.values[acc_next_val].def];

                // Extract `term` from `acc_next = op acc, term` (or `term +
                // acc`).
                ValueId term   = invalid_id;
                Op      acc_op = acc_upd.op;
                if (acc_op == Op::Add || acc_op == Op::Mul || acc_op == Op::Xor)
                {
                    if (acc_upd.a == acc_phi.dst)
                    {
                        term = acc_upd.b;
                    }
                    else if (acc_upd.b == acc_phi.dst)
                    {
                        term = acc_upd.a;
                    }
                }
                else if (acc_op == Op::Sub && acc_upd.a == acc_phi.dst)
                {
                    term = acc_upd.b;
                }
                if (term == invalid_id)
                {
                    continue;
                }

                // ---- A1: Geometric product (`acc *= r`) ---------------------
                if (acc_op == Op::Mul && !in_loop_val[term])
                {
                    std::int64_t r_const = 0;
                    if (detail::is_const_i64(func, term, r_const))
                    {
                        std::int64_t pow_c = 0;
                        bool const   pow2 =
                            (r_const > 0
                             && (static_cast<std::uint64_t>(r_const)
                                 & (static_cast<std::uint64_t>(r_const) - 1ull))
                                    == 0ull);
                        if (has_const_trips
                            && detail::checked_pow_i64(
                                r_const,
                                const_trips,
                                pow_c
                            ))
                        {
                            auto [saved_br, b] = begin_preheader_insert();
                            ValueId f          = b.iconst(acc_phi.type, pow_c);
                            ValueId res = b.binary(Op::Mul, acc_phi.init, f);
                            ValueId iv_end =
                                b.iconst(iv_phi.type, const_iv_end);
                            func.blocks[preheader].insts.push_back(saved_br);
                            commit_closed_form(
                                {{acc_phi.dst, res}, {iv_phi.dst, iv_end}}
                            );
                            if (stats)
                            {
                                ++stats->geometric_closed;
                            }
                            continue;
                        }
                        if (pow2 && r_const >= 2)
                        {
                            std::int64_t sh = 0;
                            while ((1ll << sh) < r_const)
                            {
                                ++sh;
                            }
                            auto [saved_br, b] = begin_preheader_insert();
                            ValueId n64        = emit_trip_count_i64(b);
                            ValueId res        = detail::emit_pow2_scale(
                                b,
                                acc_phi.init,
                                n64,
                                static_cast<std::uint32_t>(sh)
                            );
                            ValueId n_iv =
                                (iv_phi.type == Type::I64)
                                    ? n64
                                    : b.cast(Op::Trunc, iv_phi.type, n64);
                            ValueId iv_end = b.binary(
                                Op::Add,
                                iv_phi.init,
                                b.binary(
                                    Op::Mul,
                                    n_iv,
                                    b.iconst(iv_phi.type, step)
                                )
                            );
                            func.blocks[preheader].insts.push_back(saved_br);
                            commit_closed_form(
                                {{acc_phi.dst, res}, {iv_phi.dst, iv_end}}
                            );
                            if (stats)
                            {
                                ++stats->geometric_closed;
                            }
                            continue;
                        }
                    }
                    continue;
                }

                // ---- A2: XOR recurrence (`acc ^= inv`) ----------------------
                if (acc_op == Op::Xor && !in_loop_val[term])
                {
                    auto [saved_br, b] = begin_preheader_insert();
                    ValueId n64        = emit_trip_count_i64(b);
                    ValueId c1         = b.iconst(Type::I64, 1);
                    ValueId c0         = b.iconst(Type::I64, 0);
                    ValueId odd =
                        b.icmp(ICmp::Ne, b.binary(Op::And, n64, c1), c0);
                    ValueId z      = b.iconst(acc_phi.type, 0);
                    ValueId d      = b.select(odd, term, z);
                    ValueId res    = b.binary(Op::Xor, acc_phi.init, d);
                    ValueId n_iv   = (iv_phi.type == Type::I64)
                                         ? n64
                                         : b.cast(Op::Trunc, iv_phi.type, n64);
                    ValueId iv_end = b.binary(
                        Op::Add,
                        iv_phi.init,
                        b.binary(Op::Mul, n_iv, b.iconst(iv_phi.type, step))
                    );
                    func.blocks[preheader].insts.push_back(saved_br);
                    commit_closed_form(
                        {{acc_phi.dst, res}, {iv_phi.dst, iv_end}}
                    );
                    if (stats)
                    {
                        ++stats->recurrence_closed;
                    }
                    continue;
                }

                if (acc_op != Op::Add && acc_op != Op::Sub)
                {
                    continue;
                }

                // ---- A3: Telescopic sum (`acc += f(iv + step) - f(iv)`) -----
                if (term < func.values.size() && in_loop_val[term])
                {
                    Inst const& tins = func.insts[func.values[term].def];
                    if (tins.op == Op::Sub)
                    {
                        bool const fwd = detail::is_shifted_clone(
                            func,
                            tins.a,
                            tins.b,
                            iv_phi.dst,
                            step,
                            in_loop_val
                        );
                        bool const rev = !fwd
                                         && detail::is_shifted_clone(
                                             func,
                                             tins.b,
                                             tins.a,
                                             iv_phi.dst,
                                             step,
                                             in_loop_val
                                         );
                        if (fwd || rev)
                        {
                            ValueId const f_root = fwd ? tins.b : tins.a;
                            auto [saved_br, b]   = begin_preheader_insert();
                            ValueId n64          = emit_trip_count_i64(b);
                            ValueId n_iv =
                                (iv_phi.type == Type::I64)
                                    ? n64
                                    : b.cast(Op::Trunc, iv_phi.type, n64);
                            ValueId iv_end = b.binary(
                                Op::Add,
                                iv_phi.init,
                                (step == 1) ? n_iv
                                            : b.binary(
                                                  Op::Mul,
                                                  n_iv,
                                                  b.iconst(iv_phi.type, step)
                                              )
                            );
                            std::unordered_map<ValueId, ValueId> m_start, m_end;
                            ValueId f_start = detail::clone_expr_with_iv(
                                func,
                                b,
                                f_root,
                                iv_phi.dst,
                                iv_phi.init,
                                in_loop_val,
                                m_start
                            );
                            ValueId f_end = detail::clone_expr_with_iv(
                                func,
                                b,
                                f_root,
                                iv_phi.dst,
                                iv_end,
                                in_loop_val,
                                m_end
                            );
                            ValueId delta =
                                fwd ? b.binary(Op::Sub, f_end, f_start)
                                    : b.binary(Op::Sub, f_start, f_end);
                            ValueId res =
                                (acc_op == Op::Add)
                                    ? b.binary(Op::Add, acc_phi.init, delta)
                                    : b.binary(Op::Sub, acc_phi.init, delta);
                            func.blocks[preheader].insts.push_back(saved_br);
                            commit_closed_form(
                                {{acc_phi.dst, res}, {iv_phi.dst, iv_end}}
                            );
                            if (stats)
                            {
                                ++stats->telescopic_closed;
                            }
                            continue;
                        }
                    }
                }

                // ---- A4: Arithmetic & Polynomial sum (deg 0..3) -------------
                // Build symbolic polynomial P(k) where iv = start_c + step * k
                // (or if start is non-constant, handle inv-only / linear).
                std::function<detail::SymPoly(ValueId, unsigned)> analyze_poly =
                    [&](ValueId v, unsigned depth) -> detail::SymPoly
                {
                    if (depth > 16 || v >= func.values.size())
                    {
                        return {};
                    }
                    if (v == iv_phi.dst)
                    {
                        if (has_start_c)
                        {
                            detail::SymPoly p{};
                            p.valid = true;
                            p.c[0]  = start_c;
                            p.c[1]  = step;
                            return p;
                        }
                        // Non-constant start: iv = iv_init + step * k
                        detail::SymPoly p{};
                        p.valid     = true;
                        p.c[1]      = step;
                        p.inv_c0    = iv_phi.init;
                        p.inv_scale = 1;
                        return p;
                    }
                    std::int64_t cv = 0;
                    if (detail::is_const_i64(func, v, cv))
                    {
                        return detail::SymPoly::from_const(cv);
                    }
                    if (!in_loop_val[v])
                    {
                        return detail::SymPoly::from_inv(v, 1);
                    }
                    Inst const& ins = func.insts[func.values[v].def];
                    switch (ins.op)
                    {
                        case Op::SExt:
                        case Op::ZExt:
                        case Op::Trunc:
                            return analyze_poly(ins.a, depth + 1);
                        case Op::Add:
                            return detail::poly_add(
                                analyze_poly(ins.a, depth + 1),
                                analyze_poly(ins.b, depth + 1),
                                1
                            );
                        case Op::Sub:
                            return detail::poly_add(
                                analyze_poly(ins.a, depth + 1),
                                analyze_poly(ins.b, depth + 1),
                                -1
                            );
                        case Op::Mul:
                            return detail::poly_mul(
                                analyze_poly(ins.a, depth + 1),
                                analyze_poly(ins.b, depth + 1)
                            );
                        case Op::Shl:
                        {
                            std::int64_t sh = 0;
                            if (detail::is_const_i64(func, ins.b, sh) && sh >= 0
                                && sh < 62)
                            {
                                return detail::poly_mul(
                                    analyze_poly(ins.a, depth + 1),
                                    detail::SymPoly::from_const(1ll << sh)
                                );
                            }
                            return {};
                        }
                        default:
                            return {};
                    }
                };

                detail::SymPoly const poly = analyze_poly(term, 0);
                if (!poly.valid)
                {
                    continue;
                }

                auto [saved_br, b] = begin_preheader_insert();
                ValueId sum_val    = invalid_id;
                ValueId iv_end     = invalid_id;

                if (has_const_trips && const_trips <= 32'768
                    && poly.is_pure_const_poly())
                {
                    // Compile-time O(1) exact 128-bit evaluation!
                    __int128 total = 0;
                    for (unsigned d = 0; d <= 3; ++d)
                    {
                        if (poly.c[d] != 0)
                        {
                            total +=
                                static_cast<__int128>(poly.c[d])
                                * detail::eval_faulhaber_const(const_trips, d);
                        }
                    }
                    sum_val = b.iconst(
                        acc_phi.type,
                        static_cast<std::int64_t>(total)
                    );
                    iv_end = b.iconst(iv_phi.type, const_iv_end);
                }
                else
                {
                    ValueId n64 = emit_trip_count_i64(b);
                    sum_val     = detail::emit_poly_sum_runtime(
                        b,
                        acc_phi.type,
                        n64,
                        poly
                    );
                    ValueId n_iv = (iv_phi.type == Type::I64)
                                       ? n64
                                       : b.cast(Op::Trunc, iv_phi.type, n64);
                    iv_end       = b.binary(
                        Op::Add,
                        iv_phi.init,
                        (step == 1) ? n_iv
                                    : b.binary(
                                          Op::Mul,
                                          n_iv,
                                          b.iconst(iv_phi.type, step)
                                      )
                    );
                }

                ValueId res = (acc_op == Op::Add)
                                  ? b.binary(Op::Add, acc_phi.init, sum_val)
                                  : b.binary(Op::Sub, acc_phi.init, sum_val);
                func.blocks[preheader].insts.push_back(saved_br);
                commit_closed_form({{acc_phi.dst, res}, {iv_phi.dst, iv_end}});

                if (stats)
                {
                    if (poly.degree() <= 1)
                    {
                        ++stats->arithmetic_closed;
                    }
                    else
                    {
                        ++stats->polynomial_closed;
                    }
                }
                continue;
            }

            // ---- Case B: 3 Phis (Geometric sum: iv + acc + term) ------------
            // Pattern: acc_next = acc + term; term_next = term * r (const r >=
            // 2)
            if (phis.size() == 3)
            {
                std::array<std::size_t, 2> others{};
                std::size_t                oi = 0;
                for (std::size_t i = 0; i < 3; ++i)
                {
                    if (static_cast<int>(i) != iv_idx)
                    {
                        others[oi++] = i;
                    }
                }
                for (int perm = 0; perm < 2; ++perm)
                {
                    PhiInfo const& acc_phi  = phis[others[perm]];
                    PhiInfo const& term_phi = phis[others[1 - perm]];
                    if (!is_int(acc_phi.type) || acc_phi.type != term_phi.type)
                    {
                        continue;
                    }
                    Inst const& au = func.insts[func.values[acc_phi.next].def];
                    Inst const& tu = func.insts[func.values[term_phi.next].def];
                    bool const  acc_matches =
                        (au.op == Op::Add)
                        && ((au.a == acc_phi.dst && au.b == term_phi.dst)
                            || (au.b == acc_phi.dst && au.a == term_phi.dst));
                    if (!acc_matches)
                    {
                        continue;
                    }

                    std::int64_t r_const      = 0;
                    bool         term_matches = false;
                    if (tu.op == Op::Mul)
                    {
                        if (tu.a == term_phi.dst
                            && detail::is_const_i64(func, tu.b, r_const))
                        {
                            term_matches = true;
                        }
                        else if (
                            tu.b == term_phi.dst
                            && detail::is_const_i64(func, tu.a, r_const)
                        )
                        {
                            term_matches = true;
                        }
                    }
                    else if (
                        tu.op == Op::Shl && tu.a == term_phi.dst
                        && detail::is_const_i64(func, tu.b, r_const)
                        && r_const >= 1 && r_const < 62
                    )
                    {
                        r_const      = 1ll << r_const;
                        term_matches = true;
                    }
                    else if (
                        tu.op == Op::Add && tu.a == term_phi.dst
                        && tu.b == term_phi.dst
                    )
                    {
                        r_const      = 2;
                        term_matches = true;
                    }
                    if (!term_matches || r_const < 2)
                    {
                        continue;
                    }

                    std::int64_t rn = 0;
                    if (has_const_trips
                        && detail::checked_pow_i64(r_const, const_trips, rn))
                    {
                        // sum_{k=0}^{n-1} term0 * r^k = term0 * (r^n - 1) / (r
                        // - 1)
                        std::int64_t const geom_factor =
                            (rn - 1) / (r_const - 1);
                        auto [saved_br, b] = begin_preheader_insert();
                        ValueId gf   = b.iconst(acc_phi.type, geom_factor);
                        ValueId sum  = b.binary(Op::Mul, term_phi.init, gf);
                        ValueId res  = b.binary(Op::Add, acc_phi.init, sum);
                        ValueId tend = b.binary(
                            Op::Mul,
                            term_phi.init,
                            b.iconst(term_phi.type, rn)
                        );
                        ValueId iv_end = b.iconst(iv_phi.type, const_iv_end);
                        func.blocks[preheader].insts.push_back(saved_br);
                        commit_closed_form(
                            {{acc_phi.dst, res},
                             {term_phi.dst, tend},
                             {iv_phi.dst, iv_end}}
                        );
                        if (stats)
                        {
                            ++stats->geometric_closed;
                        }
                        break;
                    }
                    if (r_const == 2)
                    {
                        // Dynamic n, r = 2: sum = term0 * ((1 << n) - 1)
                        auto [saved_br, b] = begin_preheader_insert();
                        ValueId n64        = emit_trip_count_i64(b);
                        ValueId c1         = b.iconst(acc_phi.type, 1);
                        ValueId p2n  = detail::emit_pow2_scale(b, c1, n64, 1);
                        ValueId gf   = b.binary(Op::Sub, p2n, c1);
                        ValueId sum  = b.binary(Op::Mul, term_phi.init, gf);
                        ValueId res  = b.binary(Op::Add, acc_phi.init, sum);
                        ValueId tend = b.binary(Op::Mul, term_phi.init, p2n);
                        ValueId n_iv =
                            (iv_phi.type == Type::I64)
                                ? n64
                                : b.cast(Op::Trunc, iv_phi.type, n64);
                        ValueId iv_end = b.binary(
                            Op::Add,
                            iv_phi.init,
                            (step == 1) ? n_iv
                                        : b.binary(
                                              Op::Mul,
                                              n_iv,
                                              b.iconst(iv_phi.type, step)
                                          )
                        );
                        func.blocks[preheader].insts.push_back(saved_br);
                        commit_closed_form(
                            {{acc_phi.dst, res},
                             {term_phi.dst, tend},
                             {iv_phi.dst, iv_end}}
                        );
                        if (stats)
                        {
                            ++stats->geometric_closed;
                        }
                        break;
                    }
                }
            }
        }

        return any_changed;
    }

}  // namespace light::codegen
