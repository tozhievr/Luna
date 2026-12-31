/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Verify;

export namespace luna::skarn
{
    struct Value
    {
        Word bits;
        bool poison;
        bool erroneous;
    };

    auto Magnitude(Word x) noexcept -> Word { return (x >> 63) ? 0ull - x : x; }

    auto Evaluate(Node n, Word imm, Value a, Value b) noexcept -> Value
    {
        Word x = a.bits;
        Word y = b.bits;
        Value v{0, a.poison || b.poison, a.erroneous || b.erroneous};
        constexpr Word sign = 1ull << 63;
        switch (n.op)
        {
            case Op::Const: v.bits = imm; break;
            case Op::Erroneous: v.erroneous = true; break;
            case Op::Poison: v.poison = true; break;
            case Op::Freeze:
                v.bits = a.poison ? 0ull : x;
                v.poison = false;
                break;
            case Op::Add:
                v.bits = x + y;
                if ((n.flags & no_unsigned_wrap) && v.bits < x) v.poison = true;
                if ((n.flags & no_signed_wrap) && ((x ^ v.bits) & (y ^ v.bits) & sign)) v.poison = true;
                break;
            case Op::Sub:
                v.bits = x - y;
                if ((n.flags & no_unsigned_wrap) && x < y) v.poison = true;
                if ((n.flags & no_signed_wrap) && ((x ^ y) & (x ^ v.bits) & sign)) v.poison = true;
                break;
            case Op::Mul:
                v.bits = x * y;
                if ((n.flags & no_unsigned_wrap) && y && x > ~0ull / y) v.poison = true;
                if ((n.flags & no_signed_wrap) && y && Magnitude(x) > (sign - 1 + ((x ^ y) >> 63)) / Magnitude(y))
                    v.poison = true;
                break;
            case Op::UAddSat: v.bits = x + y < x ? ~0ull : x + y; break;
            case Op::USubSat: v.bits = x < y ? 0ull : x - y; break;
            case Op::SAddSat:
                v.bits = x + y;
                if ((x ^ v.bits) & (y ^ v.bits) & sign) v.bits = sign - 1 + (x >> 63);
                break;
            case Op::SSubSat:
                v.bits = x - y;
                if ((x ^ y) & (x ^ v.bits) & sign) v.bits = sign - 1 + (x >> 63);
                break;
            case Op::UDiv:
                if (!y) v.poison = true;
                else
                {
                    v.bits = x / y;
                    if ((n.flags & exact_result) && x % y) v.poison = true;
                }
                break;
            case Op::And: v.bits = x & y; break;
            case Op::Or: v.bits = x | y; break;
            case Op::Xor: v.bits = x ^ y; break;
            case Op::AShr:
            case Op::LShr:
            case Op::Shl:
                if (y >= 64) v.poison = true;
                else if (n.op == Op::Shl)
                {
                    v.bits = x << y;
                    if ((n.flags & no_unsigned_wrap) && (v.bits >> y) != x) v.poison = true;
                    if ((n.flags & no_signed_wrap) && Magnitude(x) > ((sign - 1 + (x >> 63)) >> y))
                        v.poison = true;
                }
                else if (n.op == Op::AShr && (x & sign)) v.bits = ~((~x) >> y);
                else v.bits = x >> y;
                if (y < 64 && (n.flags & exact_result) && (x & ((1ull << y) - 1))) v.poison = true;
                break;
            case Op::Eq: v.bits = x == y; break;
            case Op::Ne: v.bits = x != y; break;
            case Op::Slt: v.bits = (x ^ sign) < (y ^ sign); break;
            case Op::Sgt: v.bits = (x ^ sign) > (y ^ sign); break;
            case Op::Ult: v.bits = x < y; break;
            case Op::Ugt: v.bits = x > y; break;
            case Op::Gep:
                v.bits = x + y * imm;
                if (imm && Magnitude(y) > ((y >> 63) ? x : ~x) / imm) v.poison = true;
                break;
            default: v.poison = true; break;
        }
        return v;
    }

    struct Unbound
    {
        auto operator()(Text, slice<Word>, slice<Word>, Word&) const noexcept -> Error
        {
            return Error::Unsupported;
        }
    };

    struct Machine
    {
        Value values[value_limit];
        Word visits[block_limit];
        Word taken[block_limit];
        Value result;
        Analysis analysis;

        auto Run(const Function& f, slice<Word> args, slice<Word> memory, Word fuel = 1000000) noexcept -> Error
        {
            Unbound missing{};
            return Execute(f, args, memory, missing, fuel);
        }

        template <class Host>
        auto Execute(const Function& f, slice<Word> args, slice<Word> memory, Host& host,
                     Word fuel = 1000000) noexcept -> Error
        {
            auto verified = analysis.Verify(f);
            if (verified != Error::Ok) return verified;
            // Native stack objects must never alias the caller's interpreter heap.
            if (f.localBytes) return Error::Unsupported;
            for (Index i = 0; i < f.count; ++i)
            {
                auto op = f.nodes[i].op;
                if ((op == Op::Load || op == Op::Store) && f.info[i].immediate)
                    return Error::Unsupported;
            }
            for (Index i = 0; i < f.blocks; ++i)
            {
                visits[i] = 0;
                taken[i] = 0;
            }
            unsigned arg = 0;
            for (Index i = 0; i < f.inputs; ++i)
            {
                Value input{};
                if (f.nodes[i].type != Type::Memory)
                {
                    if (arg >= args.size()) return Error::Limit;
                    input.bits = args[arg++];
                    if (f.nodes[i].type == Type::I1 && input.bits > 1) return Error::TypeMismatch;
                }
                values[i] = input;
            }
            if (arg != args.size()) return Error::TypeMismatch;
            Index pc = 0;
            Value copies[arity_limit];
            while (fuel)
            {
                --fuel;
                ++visits[pc];
                const auto& b = f.cfg[pc];
                for (Index i = b.first + b.params; i < b.end; ++i)
                {
                    if (!fuel) return Error::Budget;
                    --fuel;
                    const auto& n = f.nodes[i];
                    auto s = GetSpec(n.op);
                    Value left{};
                    Value right{};
                    if (s.arity) left = values[n.a];
                    if (s.arity >= 2) right = values[n.b];
                    if (n.op == Op::Call)
                    {
                        const auto& site = f.sites[n.b];
                        Word inputs[signature_limit];
                        for (Index k = 0; k < site.count; ++k)
                        {
                            if (values[site.args[k]].poison) return Error::Poison;
                            inputs[k] = values[site.args[k]].bits;
                        }
                        slice<Word> parameters;
                        parameters.bind(inputs);
                        Word bits = 0;
                        auto status = host(site.symbol, parameters.sub(0, site.count), memory, bits);
                        if (status != Error::Ok) return status;
                        if (n.type == Type::I1 && bits > 1) return Error::TypeMismatch;
                        values[i] = Value{bits, false, false};
                    }
                    else if (n.op == Op::CallMemory) values[i] = Value{};
                    else if (n.op == Op::Load || n.op == Op::Store)
                    {
                        if (right.poison) return Error::Poison;
                        auto address = right.bits / 8;
                        if ((right.bits & 7) || address >= memory.size()) return Error::Trap;
                        if (n.op == Op::Load) values[i] = Value{memory[address], false, right.erroneous};
                        else
                        {
                            auto value = values[f.info[i].extra];
                            if (value.poison) return Error::Poison;
                            memory[address] = value.bits;
                            values[i] = left;
                        }
                    }
                    else
                    {
                        if (n.op == Op::UDiv && !right.bits && !right.poison) return Error::Trap;
                        values[i] = Evaluate(n, f.info[i].immediate, left, right);
                    }
                }
                if (b.term == Term::Unreachable) return Error::Unreachable;
                if (b.term != Term::Jump && values[b.value].poison) return Error::Poison;
                if (b.term == Term::Return)
                {
                    result = values[b.value];
                    return Error::Ok;
                }
                bool yes = b.term == Term::Jump || values[b.value].bits;
                if (yes) ++taken[pc];
                const auto& e = yes ? b.yes : b.no;
                for (unsigned j = 0; j < e.count; ++j) copies[j] = values[e.args[j]];
                pc = e.target;
                for (unsigned j = 0; j < e.count; ++j) values[f.cfg[pc].first + j] = copies[j];
            }
            return Error::Budget;
        }
    };
}
