// Session-local immutable bitcode and versioned memoization. No host addresses
// or raw object representations in the wire format. Exact content equality.
export module light.sema.store;
import std;
import light.ast.types;
export import light.sema.vm;
export import light.sema.coloring;

export namespace light::sema::compute
{
    using Bytes = std::vector<std::uint8_t>;

    struct CodecLimits
    {
        std::size_t bytes = 64 * 1024 * 1024;
        vm::Limits  vm{};
    };

    inline Bytes encode(
        vm::Program const& p,
        std::size_t        cap = 64 * 1024 * 1024
    )
    {
        constexpr std::size_t stride = 28, header = 8,
                              fn_header = 13;  // opcode, four u32, u64, format
        if (cap < header || p.size() > (cap - header) / fn_header
            || p.instruction_count()
                   > (cap - header - p.size() * fn_header) / stride)
        {
            fail(Error::Budget, "bitcode size budget");
        }
        Bytes b;
        b.reserve(
            header + p.size() * fn_header + p.instruction_count() * stride
        );
        auto put = [&](std::uint64_t x, unsigned n)
        {
            for (unsigned j = 0; j < n; ++j)
            {
                b.push_back(std::uint8_t(x >> (8 * j)));
            }
        };
        b.insert(b.end(), {'L', 'S', 'B', 1});
        put(p.size(), 4);
        for (std::uint32_t j = 0; j < p.size(); ++j)
        {
            auto& f = p.function(j);
            put(f.registers, 4);
            put(f.parameters, 4);
            put(f.constant, 1);
            put(f.code.size(), 4);
            for (auto i : f.code)
            {
                put(unsigned(i.op), 1);
                put(i.dst, 4);
                put(i.a, 4);
                put(i.b, 4);
                put(i.aux, 4);
                put(i.immediate, 8);
                put(i.format.width, 1);
                put(i.format.sign, 1);
                put(i.format.boolean, 1);
            }
        }
        return b;
    }

    inline vm::Program decode(
        std::span<std::uint8_t const> b,
        CodecLimits                   l = {}
    )
    {
        l.vm.validate();
        if (b.size() > l.bytes)
        {
            fail(Error::Budget, "bitcode input budget");
        }
        std::size_t pos = 0;
        auto        get = [&](unsigned n)
        {
            if (n > b.size() - pos)
            {
                fail(Error::InvalidBytecode, "truncated bitcode");
            }
            std::uint64_t x = 0;
            for (unsigned j = 0; j < n; ++j)
            {
                x |= std::uint64_t(b[pos++]) << (8 * j);
            }
            return x;
        };
        auto flag = [&]
        {
            auto x = get(1);
            if (x > 1)
            {
                fail(Error::InvalidBytecode, "noncanonical flag");
            }
            return bool(x);
        };
        if (get(1) != 'L' || get(1) != 'S' || get(1) != 'B' || get(1) != 1)
        {
            fail(Error::InvalidBytecode, "bitcode version");
        }
        auto n = get(4);
        if (!n || n > l.vm.functions || n > (b.size() - pos) / 13)
        {
            fail(Error::InvalidBytecode, "function count");
        }
        std::vector<vm::Function> fs;
        fs.reserve(std::size_t(n));
        std::size_t total = 0;
        for (std::size_t j = 0; j < n; ++j)
        {
            vm::Function f;
            f.registers  = std::uint32_t(get(4));
            f.parameters = std::uint32_t(get(4));
            f.constant   = flag();
            auto count   = get(4);
            if (!count || count > l.vm.instructions - total
                || count > (b.size() - pos) / 28)
            {
                fail(Error::InvalidBytecode, "instruction count");
            }
            total += std::size_t(count);
            f.code.reserve(std::size_t(count));
            for (std::size_t k = 0; k < count; ++k)
            {
                vm::Instruction i;
                i.op             = vm::Op(get(1));
                i.dst            = std::uint32_t(get(4));
                i.a              = std::uint32_t(get(4));
                i.b              = std::uint32_t(get(4));
                i.aux            = std::uint32_t(get(4));
                i.immediate      = get(8);
                i.format.width   = std::uint8_t(get(1));
                i.format.sign    = flag();
                i.format.boolean = flag();
                f.code.push_back(i);
            }
            fs.push_back(std::move(f));
        }
        if (pos != b.size())
        {
            fail(Error::InvalidBytecode, "trailing bitcode");
        }
        return vm::Program(std::move(fs), l.vm);
    }

    struct ColoringStats
    {
        std::uint64_t logical = 0, physical = 0, optimized_functions = 0,
                      folded_ops = 0, propagated_copies = 0,
                      eliminated_instructions = 0;
    };

    // Semantic bytecode optimization: basic-block constant folding, copy
    // propagation, register coloring, and post-coloring self-move / dead
    // non-trapping op compaction.
    inline vm::Program optimize(
        vm::Program const& p,
        vm::Limits         policy = {},
        coloring::Limits   budget = {},
        ColoringStats*     stats  = nullptr
    )
    {
        using O = vm::Op;
        std::vector<vm::Function> fs;
        fs.reserve(p.size());
        for (std::uint32_t id = 0; id < p.size(); ++id)
        {
            auto        f       = p.function(id);
            auto        logical = f.registers;
            auto        pinned  = f.parameters;
            bool        safe    = true;
            std::size_t windows = 0;
            for (auto i : f.code)
            {
                if (i.op == O::BeginTry || i.op == O::EndTry
                    || i.op == O::Throw)
                {
                    safe = false;
                }
                if (i.op == O::Call || i.op == O::CallIndirect
                    || i.op == O::ArmCleanup || i.op == O::StaticString)
                {
                    auto n =
                        (i.op == O::StaticString || i.op == O::CallIndirect)
                            ? i.aux
                            : p.function(i.aux).parameters;
                    if (n)
                    {
                        pinned = std::max(pinned, i.a + n);
                        if (n > budget.work - windows)
                        {
                            safe = false;
                        }
                        else
                        {
                            windows += n;
                        }
                    }
                }
            }
            if (f.code.size() > budget.work)
            {
                safe = false;
            }
            if (safe)
            {
                auto visit =
                    [&](auto& i, auto& x, auto use, auto def, auto window)
                {
                    switch (i.op)
                    {
                        case O::MetaConst:
                        case O::FloatConst:
                        case O::Const:
                        case O::IsConsteval:
                        case O::Null:
                        case O::Reset:
                        case O::LocalRecord:
                        case O::LocalUnion:
                        case O::FuncAddr:
                        case O::GlobalAddr:
                        case O::VAStart:
                            def(i.dst);
                            break;
                        case O::MetaQuery:
                        case O::WithinLifetime:
                        case O::Move:
                        case O::BitCast:
                        case O::FloatCast:
                        case O::Cast:
                        case O::PtrCast:
                        case O::Neg:
                        case O::BitNot:
                        case O::Not:
                        case O::Load:
                        case O::Allocate:
                        case O::NewIntegral:
                        case O::ReplaceIntegral:
                        case O::Local:
                        case O::LocalPointer:
                        case O::LocalFloat:
                        case O::Project:
                        case O::ActivateUnionMember:
                        case O::Launder:
                        case O::BumpGeneration:
                        case O::RecordRoot:
                        case O::RecordTag:
                        case O::RecordCast:
                            use(i.a);
                            def(i.dst);
                            break;
                        case O::Add:
                        case O::Sub:
                        case O::Mul:
                        case O::Div:
                        case O::Rem:
                        case O::And:
                        case O::Or:
                        case O::Xor:
                        case O::Shl:
                        case O::Shr:
                        case O::Eq:
                        case O::Ne:
                        case O::Lt:
                        case O::Le:
                        case O::Gt:
                        case O::Ge:
                        case O::Offset:
                        case O::OffsetBack:
                        case O::PointerDiff:
                        case O::AtomicXchg:
                        case O::AtomicXAdd:
                            use(i.a);
                            use(i.b);
                            def(i.dst);
                            break;
                        case O::AtomicCas:
                            use(i.a);
                            use(i.b);
                            use(i.aux);
                            def(i.dst);
                            break;
                        case O::Fence:
                            break;
                        case O::FinishReplaceIntegral:
                            use(i.a);
                            if (i.aux)
                            {
                                use(i.b);
                            }
                            break;
                        case O::Store:
                        case O::Attach:
                        case O::OwnVirtualBase:
                        case O::LinkVirtualBase:
                            use(i.a);
                            use(i.b);
                            break;
                        case O::StaticString:
                            window(i.a, i.aux);
                            def(i.dst);
                            break;
                        case O::Call:
                            window(i.a, p.function(i.aux).parameters);
                            def(i.dst);
                            break;
                        case O::CallIndirect:
                            use(i.b);
                            window(i.a, i.aux);
                            def(i.dst);
                            break;
                        case O::ArmCleanup:
                            window(i.a, p.function(i.aux).parameters);
                            break;
                        case O::DisarmCleanup:
                        case O::MarkLifetime:
                            use(i.a);
                            break;
                        case O::Branch:
                            use(i.a);
                            x.first  = i.b;
                            x.second = i.aux;
                            break;
                        case O::Jump:
                            x.first = i.aux;
                            break;
                        case O::Return:
                            use(i.a);
                            x.first = coloring::none;
                            break;
                        case O::Destroy:
                        case O::DeleteIntegral:
                        case O::EndLifetime:
                        case O::Assert:
                        case O::CheckRecord:
                            use(i.a);
                            break;
                        case O::ReturnVoid:
                        case O::NonConstant:
                        case O::Unsupported:
                            x.first = coloring::none;
                            break;
                        default:
                            break;
                    }
                };
                // Pass 1: Basic-block constant folding & copy propagation.
                std::vector<std::uint8_t> is_leader(f.code.size(), 0);
                if (!f.code.empty())
                {
                    is_leader[0] = 1;
                }
                for (std::size_t pc = 0; pc < f.code.size(); ++pc)
                {
                    auto& ins = f.code[pc];
                    if (ins.op == O::Jump)
                    {
                        if (ins.aux < f.code.size())
                        {
                            is_leader[ins.aux] = 1;
                        }
                        if (pc + 1 < f.code.size())
                        {
                            is_leader[pc + 1] = 1;
                        }
                    }
                    else if (ins.op == O::Branch)
                    {
                        if (ins.b < f.code.size())
                        {
                            is_leader[ins.b] = 1;
                        }
                        if (ins.aux < f.code.size())
                        {
                            is_leader[ins.aux] = 1;
                        }
                        if (pc + 1 < f.code.size())
                        {
                            is_leader[pc + 1] = 1;
                        }
                    }
                }
                std::unordered_map<std::uint32_t, vm::Value>     consts;
                std::unordered_map<std::uint32_t, std::uint32_t> copies;
                auto kill_reg = [&](std::uint32_t r)
                {
                    consts.erase(r);
                    copies.erase(r);
                    for (auto it = copies.begin(); it != copies.end();)
                    {
                        if (it->second == r)
                        {
                            it = copies.erase(it);
                        }
                        else
                        {
                            ++it;
                        }
                    }
                };
                for (std::size_t pc = 0; pc < f.code.size(); ++pc)
                {
                    if (is_leader[pc])
                    {
                        consts.clear();
                        copies.clear();
                    }
                    auto& ins = f.code[pc];
                    // Copy propagation on non-window uses.
                    auto prop = [&](std::uint32_t& r)
                    {
                        if (auto it = copies.find(r); it != copies.end())
                        {
                            r = it->second;
                            if (stats)
                            {
                                ++stats->propagated_copies;
                            }
                        }
                    };
                    if (ins.op != O::Call && ins.op != O::CallIndirect
                        && ins.op != O::ArmCleanup && ins.op != O::StaticString
                        && ins.op != O::Fence && ins.op != O::AtomicXchg
                        && ins.op != O::AtomicXAdd && ins.op != O::AtomicCas)
                    {
                        coloring::Flow dummy;
                        visit(
                            ins,
                            dummy,
                            prop,
                            [&](auto&)
                            {
                            },
                            [&](auto, auto)
                            {
                            }
                        );
                    }
                    // Constant folding on pure arithmetic/comparison/branch
                    // ops.
                    bool folded = false;
                    if (ins.op == O::Const)
                    {
                        kill_reg(ins.dst);
                        consts[ins.dst] =
                            Integer::make(ins.format, ins.immediate);
                        continue;
                    }
                    if (ins.op == O::IsConsteval)
                    {
                        kill_reg(ins.dst);
                        consts[ins.dst] = Integer::truth(true);
                        continue;
                    }
                    if (ins.op == O::FloatConst)
                    {
                        kill_reg(ins.dst);
                        consts[ins.dst] =
                            Floating{std::uint8_t(ins.aux), ins.immediate};
                        continue;
                    }
                    if (ins.op == O::Move)
                    {
                        auto                     src = ins.a;
                        std::optional<vm::Value> source_const;
                        if (auto it = consts.find(src); it != consts.end())
                        {
                            source_const = it->second;
                        }
                        kill_reg(ins.dst);
                        if (source_const)
                        {
                            consts[ins.dst] = *source_const;
                            if (auto iv = std::get_if<Integer>(&*source_const))
                            {
                                ins = vm::Instruction{
                                    .op        = O::Const,
                                    .dst       = ins.dst,
                                    .immediate = iv->bits,
                                    .format    = iv->format
                                };
                                folded = true;
                            }
                            else if (
                                auto fv = std::get_if<Floating>(&*source_const)
                            )
                            {
                                ins = vm::Instruction{
                                    .op        = O::FloatConst,
                                    .dst       = ins.dst,
                                    .aux       = fv->width,
                                    .immediate = fv->bits
                                };
                                folded = true;
                            }
                        }
                        else if (ins.dst != src)
                        {
                            copies[ins.dst] = src;
                        }
                        if (folded && stats)
                        {
                            ++stats->folded_ops;
                        }
                        continue;
                    }
                    if (ins.op == O::Neg || ins.op == O::BitNot
                        || ins.op == O::Not || ins.op == O::Cast
                        || ins.op == O::FloatCast)
                    {
                        if (auto it = consts.find(ins.a); it != consts.end())
                        {
                            try
                            {
                                vm::Value res;
                                if (ins.op == O::Neg)
                                {
                                    if (auto fv =
                                            std::get_if<Floating>(&it->second))
                                    {
                                        auto x = *fv;
                                        x.bits ^= std::uint64_t{1}
                                                  << (x.width - 1);
                                        res = x;
                                    }
                                    else if (
                                        auto iv =
                                            std::get_if<Integer>(&it->second)
                                    )
                                    {
                                        if (!iv->format.boolean
                                            && !(
                                                iv->format.sign
                                                && iv->bits
                                                       == (std::uint64_t{1}
                                                           << (iv->format.width
                                                               - 1))
                                            ))
                                        {
                                            res = Integer::make(
                                                iv->format,
                                                0 - iv->bits
                                            );
                                        }
                                    }
                                }
                                else if (ins.op == O::BitNot)
                                {
                                    if (auto iv =
                                            std::get_if<Integer>(&it->second);
                                        iv && !iv->format.boolean)
                                    {
                                        res = Integer::make(
                                            iv->format,
                                            ~iv->bits
                                        );
                                    }
                                }
                                else if (ins.op == O::Not)
                                {
                                    if (auto iv =
                                            std::get_if<Integer>(&it->second))
                                    {
                                        res = Integer::truth(!iv->truth());
                                    }
                                    else if (
                                        auto fv =
                                            std::get_if<Floating>(&it->second)
                                    )
                                    {
                                        res = Integer::truth(!fv->truth());
                                    }
                                }
                                else if (ins.op == O::Cast)
                                {
                                    if (auto iv =
                                            std::get_if<Integer>(&it->second))
                                    {
                                        res = iv->cast(ins.format);
                                    }
                                    else if (
                                        auto fv =
                                            std::get_if<Floating>(&it->second)
                                    )
                                    {
                                        res = fp::to_integer(*fv, ins.format);
                                    }
                                }
                                else if (ins.op == O::FloatCast)
                                {
                                    if (auto fv =
                                            std::get_if<Floating>(&it->second))
                                    {
                                        res = fp::cast(*fv, ins.aux);
                                    }
                                    else if (
                                        auto iv =
                                            std::get_if<Integer>(&it->second)
                                    )
                                    {
                                        res = fp::from_integer(*iv, ins.aux);
                                    }
                                }
                                if (auto iv = std::get_if<Integer>(&res))
                                {
                                    ins = vm::Instruction{
                                        .op        = O::Const,
                                        .dst       = ins.dst,
                                        .immediate = iv->bits,
                                        .format    = iv->format
                                    };
                                    kill_reg(ins.dst);
                                    consts[ins.dst] = *iv;
                                    folded          = true;
                                }
                                else if (auto fv = std::get_if<Floating>(&res))
                                {
                                    ins = vm::Instruction{
                                        .op        = O::FloatConst,
                                        .dst       = ins.dst,
                                        .aux       = fv->width,
                                        .immediate = fv->bits
                                    };
                                    kill_reg(ins.dst);
                                    consts[ins.dst] = *fv;
                                    folded          = true;
                                }
                            }
                            catch (...)
                            {}
                        }
                    }
                    else if ((ins.op >= O::Add && ins.op <= O::Ge))
                    {
                        auto ia = consts.find(ins.a), ib = consts.find(ins.b);
                        if (ia != consts.end() && ib != consts.end())
                        {
                            try
                            {
                                vm::Value res;
                                if (auto fa =
                                        std::get_if<Floating>(&ia->second))
                                {
                                    if (auto fb =
                                            std::get_if<Floating>(&ib->second))
                                    {
                                        res = vm::floating_binary(
                                            ins.op,
                                            *fa,
                                            *fb
                                        );
                                    }
                                }
                                else if (
                                    auto x = std::get_if<Integer>(&ia->second)
                                )
                                {
                                    if (auto y =
                                            std::get_if<Integer>(&ib->second))
                                    {
                                        res =
                                            vm::checked_binary(ins.op, *x, *y);
                                    }
                                }
                                if (auto iv = std::get_if<Integer>(&res))
                                {
                                    ins = vm::Instruction{
                                        .op        = O::Const,
                                        .dst       = ins.dst,
                                        .immediate = iv->bits,
                                        .format    = iv->format
                                    };
                                    kill_reg(ins.dst);
                                    consts[ins.dst] = *iv;
                                    folded          = true;
                                }
                                else if (auto fv = std::get_if<Floating>(&res))
                                {
                                    ins = vm::Instruction{
                                        .op        = O::FloatConst,
                                        .dst       = ins.dst,
                                        .aux       = fv->width,
                                        .immediate = fv->bits
                                    };
                                    kill_reg(ins.dst);
                                    consts[ins.dst] = *fv;
                                    folded          = true;
                                }
                            }
                            catch (...)
                            {}
                        }
                    }
                    else if (ins.op == O::Branch)
                    {
                        if (auto it = consts.find(ins.a); it != consts.end())
                        {
                            bool take  = false;
                            bool known = false;
                            if (auto iv = std::get_if<Integer>(&it->second))
                            {
                                take  = iv->truth();
                                known = true;
                            }
                            else if (
                                auto fv = std::get_if<Floating>(&it->second)
                            )
                            {
                                take  = fv->truth();
                                known = true;
                            }
                            if (known)
                            {
                                ins = vm::Instruction{
                                    .op  = O::Jump,
                                    .aux = take ? ins.b : ins.aux
                                };
                                folded = true;
                            }
                        }
                    }
                    if (folded)
                    {
                        if (stats)
                        {
                            ++stats->folded_ops;
                        }
                        continue;
                    }
                    coloring::Flow dummy;
                    visit(
                        ins,
                        dummy,
                        [&](auto&)
                        {
                        },
                        [&](auto& d)
                        {
                            kill_reg(d);
                        },
                        [&](auto, auto)
                        {
                        }
                    );
                }
                // Pass 2: Register coloring.
                std::vector<coloring::Flow> flows(f.code.size());
                for (std::uint32_t pc = 0; pc < f.code.size(); ++pc)
                {
                    auto& x = flows[pc];
                    x.first = pc + 1 < f.code.size() ? pc + 1 : coloring::none;
                    auto& i = f.code[pc];
                    visit(
                        i,
                        x,
                        [&](auto& r)
                        {
                            x.uses.push_back(r);
                        },
                        [&](auto& r)
                        {
                            x.def = r;
                        },
                        [&](auto a, auto n)
                        {
                            for (std::uint32_t j = 0; j < n; ++j)
                            {
                                x.uses.push_back(a + j);
                            }
                        }
                    );
                }
                auto plan = coloring::color(logical, pinned, flows, budget);
                if (plan.physical < logical)
                {
                    for (std::uint32_t pc = 0; pc < f.code.size(); ++pc)
                    {
                        auto&          i = f.code[pc];
                        coloring::Flow dummy;
                        auto           remap = [&](auto& r)
                        {
                            r = plan.colors[r];
                        };
                        visit(
                            i,
                            dummy,
                            remap,
                            remap,
                            [&](auto, auto n)
                            {
                                if (!n)
                                {
                                    i.a = 0;
                                }
                            }
                        );
                    }
                    f.registers = plan.physical;
                    if (stats)
                    {
                        ++stats->optimized_functions;
                    }
                }
                // Pass 3: Post-coloring self-move and dead pure constant
                // elimination with target remapping.
                std::vector<std::uint32_t> read_count(f.registers, 0);
                for (std::size_t pc = 0; pc < f.code.size(); ++pc)
                {
                    coloring::Flow dummy;
                    visit(
                        f.code[pc],
                        dummy,
                        [&](auto& r)
                        {
                            if (r < read_count.size())
                            {
                                ++read_count[r];
                            }
                        },
                        [&](auto&)
                        {
                        },
                        [&](auto a, auto n)
                        {
                            for (std::uint32_t j = 0; j < n; ++j)
                            {
                                if (a + j < read_count.size())
                                {
                                    ++read_count[a + j];
                                }
                            }
                        }
                    );
                }
                std::vector<std::uint8_t> keep(f.code.size(), 1);
                std::size_t               removed = 0;
                for (std::size_t pc = 0; pc < f.code.size(); ++pc)
                {
                    auto& ins       = f.code[pc];
                    // Even a move to the same register checks initialization.
                    bool  dead_const =
                        ((ins.op == O::Const || ins.op == O::FloatConst
                          || ins.op == O::MetaConst || ins.op == O::Null)
                         && ins.dst < read_count.size()
                         && read_count[ins.dst] == 0);
                    if (dead_const
                        && f.code.size() - removed > 1)
                    {
                        keep[pc] = 0;
                        ++removed;
                    }
                }
                if (removed)
                {
                    std::vector<std::uint32_t> new_pc(f.code.size() + 1, 0);
                    std::uint32_t              cur = 0;
                    for (std::size_t pc = 0; pc < f.code.size(); ++pc)
                    {
                        new_pc[pc] = cur;
                        if (keep[pc])
                        {
                            ++cur;
                        }
                    }
                    new_pc[f.code.size()] = cur ? cur - 1 : 0;
                    std::vector<vm::Instruction> compacted;
                    compacted.reserve(cur);
                    for (std::size_t pc = 0; pc < f.code.size(); ++pc)
                    {
                        if (!keep[pc])
                        {
                            continue;
                        }
                        auto ins = f.code[pc];
                        if (ins.op == O::Jump)
                        {
                            ins.aux = new_pc[ins.aux];
                        }
                        else if (ins.op == O::Branch)
                        {
                            ins.b   = new_pc[ins.b];
                            ins.aux = new_pc[ins.aux];
                        }
                        compacted.push_back(ins);
                    }
                    f.code = std::move(compacted);
                    if (stats)
                    {
                        stats->eliminated_instructions += removed;
                    }
                }
            }
            if (stats)
            {
                stats->logical += logical;
                stats->physical += f.registers;
            }
            fs.push_back(std::move(f));
        }
        return vm::Program(std::move(fs), policy);
    }

    struct ProgramId
    {
        std::uint64_t owner = 0, slot = 0;
        friend auto   operator<=>(ProgramId, ProgramId) = default;
    };

    struct PlanId
    {
        std::uint64_t owner = 0, slot = 0;
        friend auto   operator<=>(PlanId, PlanId) = default;
    };

    struct Dependency
    {
        std::uint64_t fact = 0, version = 0;
        friend auto   operator<=>(Dependency, Dependency) = default;
    };

    struct Context
    {
        std::uint64_t           profile = 1, environment = 1;
        std::vector<Dependency> dependencies;
        friend auto operator<=>(Context const&, Context const&) = default;
    };

    struct Limits
    {
        std::size_t      programs = 4096, bitcode_bytes = 64 * 1024 * 1024,
                         results = 32'768, arguments = 4096, dependencies = 4096,
                         facts = 100'000, key_cells = 2'000'000;
        CodecLimits      codec{};
        coloring::Limits coloring{};
        bool             optimize_registers = true;
        std::size_t      plans              = 10'000;
        // Zero keeps decoded programs resident for the entire store lifetime.
        std::size_t      resident_programs  = 0;
    };

    struct Stats
    {
        std::uint64_t intern_hits = 0, cache_hits = 0, global_cache_hits = 0,
                      executions = 0, stale = 0, uncached = 0;
        std::size_t   programs = 0, bytes = 0, results = 0, key_cells = 0,
                      plans = 0, plan_bytes = 0;
        std::uint64_t plan_hits = 0;
        ColoringStats coloring;
    };

    struct GlobalComputeKey
    {
        Bytes                  bitcode;
        std::uint32_t          entry = 0;
        vm::Limits             policy{};
        std::uint64_t          profile = 1, environment = 1;
        std::vector<vm::Value> args;
        friend auto            operator<=>(
            GlobalComputeKey const&,
            GlobalComputeKey const&
        ) = default;
    };

    struct GlobalComputeStats
    {
        std::uint64_t hits = 0, misses = 0, stores = 0;
        std::size_t   entries = 0;
    };

    class GlobalComputeCache final
    {
        mutable std::shared_mutex             mutex_;
        std::map<GlobalComputeKey, vm::Value> entries_;
        std::size_t                           max_entries_;
        mutable std::uint64_t                 hits_ = 0, misses_ = 0;
        std::uint64_t                         stores_ = 0;

      public:

        explicit GlobalComputeCache(std::size_t max_entries = 65'536)
            : max_entries_(max_entries)
        {}

        [[nodiscard]] std::optional<vm::Value> lookup(
            GlobalComputeKey const& k
        ) const
        {
            std::shared_lock lock(mutex_);
            if (auto it = entries_.find(k); it != entries_.end())
            {
                ++hits_;
                return it->second;
            }
            ++misses_;
            return std::nullopt;
        }

        void store(GlobalComputeKey k, vm::Value v)
        {
            std::unique_lock lock(mutex_);
            if (entries_.size() >= max_entries_)
            {
                return;
            }
            if (entries_.emplace(std::move(k), std::move(v)).second)
            {
                ++stores_;
            }
        }

        void clear()
        {
            std::unique_lock lock(mutex_);
            entries_.clear();
        }

        [[nodiscard]] GlobalComputeStats stats() const
        {
            std::shared_lock lock(mutex_);
            return {hits_, misses_, stores_, entries_.size()};
        }
    };

    class Store final
    {
        struct Entry
        {
            std::shared_ptr<Bytes const>       bytes;
            mutable std::shared_ptr<vm::Program const> program;
        };

        struct ByteLess
        {
            bool operator()(
                std::shared_ptr<Bytes const> const& a,
                std::shared_ptr<Bytes const> const& b
            ) const
            {
                return *a < *b;
            }
        };

        struct Key
        {
            ProgramId              program;
            std::uint32_t          entry;
            vm::Limits             policy;
            Context                context;
            std::vector<vm::Value> args;
            friend auto operator<=>(Key const&, Key const&) = default;
        };

        Target             target_;
        Limits             limits_;
        std::uint64_t      owner_ = ast::identity_detail::allocate_store();
        mutable std::mutex mutex_;
        std::vector<Entry> entries_;
        mutable std::vector<std::size_t> resident_;
        std::map<std::shared_ptr<Bytes const>, ProgramId, ByteLess> ids_;
        std::vector<std::shared_ptr<Bytes const>>                   plans_;
        std::map<std::shared_ptr<Bytes const>, PlanId, ByteLess>    plan_ids_;
        std::map<Key, vm::Value>                                    results_;
        std::map<std::uint64_t, std::uint64_t>                      versions_;
        Stats                                                       stats_;
        std::shared_ptr<GlobalComputeCache> global_cache_;
        std::shared_ptr<vm::ResourceQuota>  quota_;

        Entry const& get(ProgramId p) const
        {
            if (p.owner != owner_ || !p.slot || p.slot > entries_.size())
            {
                fail(Error::Missing, "foreign computation program");
            }
            return entries_[std::size_t(p.slot - 1)];
        }

        // Caller holds mutex_. A slot collision drops only our strong
        // reference. Active evaluations keep their own immutable handles.
        void remember(ProgramId id, std::shared_ptr<vm::Program const> code) const
        {
            if (!resident_.empty())
            {
                auto& previous = resident_[(id.slot - 1) % resident_.size()];
                if (previous && previous != id.slot)
                    entries_[previous - 1].program.reset();
                previous = id.slot;
            }
            get(id).program = std::move(code);
        }

        std::shared_ptr<vm::Program const> prepare(
            Bytes const& bytes, ColoringStats& stats
        ) const
        {
            auto verified = decode(bytes, limits_.codec);
            return std::make_shared<vm::Program const>(
                limits_.optimize_registers
                    ? optimize(verified, limits_.codec.vm, limits_.coloring, &stats)
                    : std::move(verified)
            );
        }

        bool current(Context const& c) const
        {
            for (auto d : c.dependencies)
            {
                auto it = versions_.find(d.fact);
                if (it == versions_.end() || it->second != d.version)
                {
                    return false;
                }
            }
            return true;
        }

        static vm::Evaluation stale()
        {
            return {
                .status  = Status::Pending,
                .error   = Error::Conflict,
                .message = "stale or unavailable computation dependencies"
            };
        }

        static vm::Evaluation cancelled()
        {
            return {
                .status  = Status::Limit,
                .error   = Error::Cancelled,
                .message = "constant evaluation cancelled"
            };
        }

      public:

        explicit Store(
            Target                              target       = {},
            Limits                              limits       = {},
            std::shared_ptr<GlobalComputeCache> global_cache = {},
            std::shared_ptr<vm::ResourceQuota>  quota        = {}
        )
            : target_(target)
            , limits_(limits)
            , global_cache_(std::move(global_cache))
            , quota_(std::move(quota))
        {
            if (!target.valid() || !limits.programs || !limits.plans
                || !limits.bitcode_bytes || !limits.arguments
                || !limits.dependencies || !limits.facts || !limits.key_cells
                || !limits.codec.bytes)
            {
                throw std::invalid_argument("invalid computation store limits");
            }
            limits.codec.vm.validate();
            if (limits.resident_programs && limits.resident_programs < limits.programs)
                resident_.resize(limits.resident_programs);
        }

        void set_global_cache(std::shared_ptr<GlobalComputeCache> c)
        {
            std::scoped_lock lock(mutex_);
            global_cache_ = std::move(c);
        }

        [[nodiscard]] std::shared_ptr<GlobalComputeCache> global_cache() const
        {
            std::scoped_lock lock(mutex_);
            return global_cache_;
        }

        void set_quota(std::shared_ptr<vm::ResourceQuota> q)
        {
            std::scoped_lock lock(mutex_);
            quota_ = std::move(q);
        }

        [[nodiscard]] std::shared_ptr<vm::ResourceQuota> quota() const
        {
            std::scoped_lock lock(mutex_);
            return quota_;
        }

        [[nodiscard]] Target target() const noexcept
        {
            return target_;
        }

        [[nodiscard]] bool current(
            std::span<Dependency const> dependencies
        ) const
        {
            std::scoped_lock lock(mutex_);
            for (auto d : dependencies)
            {
                auto it = versions_.find(d.fact);
                if (!d.fact || !d.version || it == versions_.end()
                    || it->second != d.version)
                {
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] Stats stats() const
        {
            std::scoped_lock lock(mutex_);
            return stats_;
        }

        [[nodiscard]] ProgramId intern(vm::Program const& p)
        {
            auto bytes = std::make_shared<Bytes const>(
                encode(p, std::min(limits_.bitcode_bytes, limits_.codec.bytes))
            );
            {
                std::scoped_lock lock(mutex_);
                if (auto i = ids_.find(bytes); i != ids_.end())
                {
                    ++stats_.intern_hits;
                    return i->second;
                }
            }
            ColoringStats c;
            auto code = prepare(*bytes, c);
            std::scoped_lock lock(mutex_);
            if (auto i = ids_.find(bytes); i != ids_.end())
            {
                ++stats_.intern_hits;
                return i->second;
            }
            if (entries_.size() >= limits_.programs
                || bytes->size() > limits_.bitcode_bytes - stats_.bytes
                                       - stats_.plan_bytes)
            {
                fail(Error::Budget, "computation store budget");
            }
            ProgramId id{owner_, entries_.size() + 1};
            entries_.push_back({bytes, {}});
            try
            {
                ids_.emplace(bytes, id);
            }
            catch (...)
            {
                entries_.pop_back();
                throw;
            }
            remember(id, std::move(code));
            stats_.programs = entries_.size();
            stats_.bytes += bytes->size();
            stats_.coloring.logical += c.logical;
            stats_.coloring.physical += c.physical;
            stats_.coloring.optimized_functions += c.optimized_functions;
            stats_.coloring.folded_ops += c.folded_ops;
            stats_.coloring.propagated_copies += c.propagated_copies;
            stats_.coloring.eliminated_instructions +=
                c.eliminated_instructions;
            return id;
        }

        [[nodiscard]] ProgramId intern(std::span<std::uint8_t const> b)
        {
            return intern(decode(b, limits_.codec));
        }

        // A plan artifact is an immutable, epoch-local byte sequence. Only the
        // template engine can execute plans; this API never loads executable
        // FSMs.
        [[nodiscard]] PlanId intern_plan(Bytes bytes)
        {
            if (bytes.size() < 4 || bytes[0] != 'L' || bytes[1] != 'S'
                || bytes[2] != 'P' || (bytes[3] != 1 && bytes[3] != 2))
            {
                fail(Error::InvalidBytecode, "plan artifact version");
            }
            if (bytes.size() > limits_.bitcode_bytes)
            {
                fail(Error::Budget, "plan byte budget");
            }
            auto b = std::make_shared<Bytes const>(std::move(bytes));
            std::scoped_lock lock(mutex_);
            if (auto i = plan_ids_.find(b); i != plan_ids_.end())
            {
                ++stats_.plan_hits;
                return i->second;
            }
            if (plans_.size() >= limits_.plans
                || b->size() > limits_.bitcode_bytes - stats_.bytes
                                   - stats_.plan_bytes)
            {
                fail(Error::Budget, "plan store budget");
            }
            PlanId id{owner_, plans_.size() + 1};
            plans_.push_back(b);
            try
            {
                plan_ids_.emplace(b, id);
            }
            catch (...)
            {
                plans_.pop_back();
                throw;
            }
            stats_.plans = plans_.size();
            stats_.plan_bytes += b->size();
            return id;
        }

        [[nodiscard]] std::shared_ptr<Bytes const> bitcode(PlanId p) const
        {
            std::scoped_lock lock(mutex_);
            if (p.owner != owner_ || !p.slot || p.slot > plans_.size())
            {
                fail(Error::Missing, "foreign computation plan");
            }
            return plans_[std::size_t(p.slot - 1)];
        }

        [[nodiscard]] std::shared_ptr<Bytes const> bitcode(ProgramId p) const
        {
            std::scoped_lock lock(mutex_);
            return get(p).bytes;
        }

        [[nodiscard]] std::shared_ptr<vm::Program const> executable(
            ProgramId p
        ) const
        {
            std::shared_ptr<Bytes const> bytes;
            {
                std::scoped_lock lock(mutex_);
                auto const& stored = get(p);
                if (stored.program) return stored.program;
                bytes = stored.bytes;
            }
            // Decode outside the lock. Another worker may win the race, or
            // appending a program may move entries_ while this one is built.
            ColoringStats ignored;
            auto code = prepare(*bytes, ignored);
            std::scoped_lock lock(mutex_);
            if (auto existing = get(p).program) return existing;
            remember(p, code);
            return code;
        }

        // Fact revisions are monotone within an epoch; changing a fact removes
        // only entries that used an obsolete version. In-flight work rechecks.
        void publish_version(std::uint64_t fact, std::uint64_t version)
        {
            if (!fact || !version)
            {
                fail(Error::Type, "invalid fact version");
            }
            std::scoped_lock lock(mutex_);
            auto             i = versions_.find(fact);
            if (i != versions_.end())
            {
                if (version < i->second)
                {
                    fail(Error::Conflict, "fact version rollback");
                }
                if (version == i->second)
                {
                    return;
                }
                i->second = version;
            }
            else
            {
                if (versions_.size() >= limits_.facts)
                {
                    fail(Error::Budget, "fact version budget");
                }
                versions_.emplace(fact, version);
            }
            for (auto r = results_.begin(); r != results_.end();)
            {
                auto& deps = r->first.context.dependencies;
                auto  d = std::ranges::lower_bound(deps, Dependency{fact, 0});
                if (d != deps.end() && d->fact == fact && d->version != version)
                {
                    stats_.key_cells -= r->first.args.size() + deps.size() + 1;
                    r = results_.erase(r);
                }
                else
                {
                    ++r;
                }
            }
            stats_.results = results_.size();
        }

        [[nodiscard]] vm::Evaluation evaluate(
            ProgramId                  id,
            std::uint32_t              entry          = 0,
            std::span<vm::Value const> args           = {},
            Context                    context        = {},
            vm::Limits                 policy         = {},
            std::stop_token            stop           = {},
            vm::MetaQueries*           queries        = nullptr,
            vm::ResourceQuota*         override_quota = nullptr
        )
        {
            policy.validate();
            if (stop.stop_requested())
            {
                return cancelled();
            }
            if (!context.profile || !context.environment
                || args.size() > limits_.arguments
                || context.dependencies.size() > limits_.dependencies)
            {
                fail(Error::Budget, "computation key budget");
            }
            std::ranges::sort(context.dependencies);
            for (std::size_t i = 0; i < context.dependencies.size(); ++i)
            {
                auto d = context.dependencies[i];
                if (!d.fact || !d.version
                    || (i && context.dependencies[i - 1].fact == d.fact))
                {
                    fail(Error::Type, "invalid or duplicate dependency");
                }
            }
            Key key{
                id,
                entry,
                policy,
                std::move(context),
                {args.begin(), args.end()}
            };
            std::shared_ptr<vm::Program const>  program;
            std::shared_ptr<Bytes const>        raw_bytes;
            std::shared_ptr<GlobalComputeCache> gcache;
            std::shared_ptr<vm::ResourceQuota>  quota_ptr;
            {
                std::scoped_lock lock(mutex_);
                auto&            e = get(id);
                program            = e.program;
                raw_bytes          = e.bytes;
                gcache             = global_cache_;
                quota_ptr          = quota_;
                if (!current(key.context))
                {
                    ++stats_.stale;
                    return stale();
                }
                // Only pure results enter results_. A hit is sufficient
                // even if the decoded program has already been evicted.
                if (auto i = results_.find(key); i != results_.end())
                {
                    if (stop.stop_requested())
                    {
                        return cancelled();
                    }
                    ++stats_.cache_hits;
                    return {.status = Status::Valid, .value = i->second};
                }
            }
            if (!program) program = executable(id);
            bool can_global = gcache && !program->requires_meta_queries(entry)
                              && key.context.dependencies.empty();
            if (can_global)
            {
                GlobalComputeKey gk{
                    *raw_bytes,
                    entry,
                    policy,
                    key.context.profile,
                    key.context.environment,
                    key.args
                };
                if (auto hit = gcache->lookup(gk))
                {
                    std::scoped_lock lock(mutex_);
                    ++stats_.global_cache_hits;
                    return {.status = Status::Valid, .value = *hit};
                }
            }
            {
                std::scoped_lock lock(mutex_);
                ++stats_.executions;
            }
            auto* active_quota =
                override_quota ? override_quota : quota_ptr.get();
            auto result = vm::Machine(policy).evaluate(
                *program,
                entry,
                key.args,
                stop,
                queries,
                active_quota
            );
            if (can_global && result.status == Status::Valid)
            {
                GlobalComputeKey gk{
                    *raw_bytes,
                    entry,
                    policy,
                    key.context.profile,
                    key.context.environment,
                    key.args
                };
                gcache->store(std::move(gk), result.value);
            }
            std::scoped_lock lock(mutex_);
            if (!current(key.context))
            {
                ++stats_.stale;
                return stale();
            }
            if (stop.stop_requested())
            {
                return cancelled();
            }
            if (program->requires_meta_queries(entry))
            {
                ++stats_.uncached;
                return result;
            }
            if (result.status == Status::Valid)
            {
                auto cells =
                    key.args.size() + key.context.dependencies.size() + 1;
                if (results_.size() < limits_.results
                    && cells <= limits_.key_cells - stats_.key_cells)
                {
                    try
                    {
                        auto [_, inserted] =
                            results_.emplace(std::move(key), result.value);
                        if (inserted)
                        {
                            stats_.key_cells += cells;
                        }
                        stats_.results = results_.size();
                    }
                    catch (std::bad_alloc const&)
                    {
                        ++stats_.uncached;
                    }
                }
                else
                {
                    ++stats_.uncached;
                }
            }
            return result;
        }
    };
}  // namespace light::sema::compute
