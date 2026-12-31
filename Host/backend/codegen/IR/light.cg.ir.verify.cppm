export module light.cg.ir.verify;

import std;
export import light.cg.ir;

export namespace light::codegen
{
    namespace detail
    {
        struct Verifier
        {
            Module const&              module;
            Func const&                func;
            Diag*                      diag = nullptr;
            CFG                        cfg;
            std::vector<std::uint32_t> def_block;
            std::vector<std::uint32_t> def_index;
            bool                       ok = true;

            void fail(
                BlockId          block,
                std::uint32_t    position,
                std::string_view message,
                DiagCode         code = DiagCode::BackendInvalidIr
            )
            {
                ok = false;
                diag_error_code(
                    diag,
                    code,
                    "{}: block {} inst {}: {}",
                    module.symbol_name(func.symbol),
                    block,
                    position,
                    message
                );
            }

            bool check_value(
                BlockId          block,
                std::uint32_t    position,
                ValueId          value,
                std::string_view role
            )
            {
                if (value >= func.values.size())
                {
                    fail(block, position, role);
                    return false;
                }
                return true;
            }

            [[nodiscard]] bool dominates_use(
                ValueId       value,
                BlockId       use_block,
                std::uint32_t use_position
            ) const noexcept
            {
                BlockId const db = def_block[value];
                if (db == invalid_id)
                {
                    return false;
                }
                if (db == use_block)
                {
                    return def_index[value] < use_position;
                }
                return cfg.dominates(db, use_block);
            }

            void verify_inst(
                BlockId       block,
                std::uint32_t position,
                Inst const&   inst
            )
            {
                Type type_a = Type::Void;
                Type type_b = Type::Void;
                bool uses_a = false;
                bool uses_b = false;
                bool uses_c = false;
                switch (inst.op)
                {
                    case Op::Add:
                    case Op::Sub:
                    case Op::Mul:
                    case Op::SDiv:
                    case Op::UDiv:
                    case Op::SRem:
                    case Op::URem:
                    case Op::And:
                    case Op::Or:
                    case Op::Xor:
                    case Op::Shl:
                    case Op::LShr:
                    case Op::AShr:
                    case Op::FAdd:
                    case Op::FSub:
                    case Op::FMul:
                    case Op::FDiv:
                    case Op::ICmp:
                    case Op::FCmp:
                    case Op::VAdd:
                    case Op::VSub:
                    case Op::VMul:
                    case Op::VFAdd:
                    case Op::VFSub:
                    case Op::VFMul:
                    case Op::VFDiv:
                    case Op::UMulHi:
                    case Op::VXor:
                    case Op::VAnd:
                    case Op::VOr:
                    case Op::VCmpULe:
                    case Op::VPsadbw:
                        uses_a = uses_b = true;
                        break;
                    case Op::FNeg:
                    case Op::ZExt:
                    case Op::SExt:
                    case Op::Trunc:
                    case Op::SIToFP:
                    case Op::UIToFP:
                    case Op::FPToSI:
                    case Op::FPToUI:
                    case Op::FPExt:
                    case Op::FPTrunc:
                    case Op::Bitcast:
                    case Op::Load:
                    case Op::VLoad:
                    case Op::VLoadZExt32:
                    case Op::PopCnt:
                    case Op::VShl:
                    case Op::VLShr:
                    case Op::VSplat:
                    case Op::VReduceAdd:
                    case Op::VStepI32:
                    case Op::CondBr:
                    case Op::StackRestore:
                    case Op::DynAlloca:
                        uses_a = true;
                        break;
                    case Op::Store:
                    case Op::VStore:
                    case Op::VStoreTrunc32:
                    case Op::MemCpy:
                    case Op::MemSet:
                    case Op::Xchg:
                    case Op::XAdd:
                        uses_a = uses_b = true;
                        break;
                    case Op::Cas:
                    case Op::Select:
                        uses_a = uses_b = uses_c = true;
                        break;
                    case Op::Ret:
                        uses_a = (inst.a != invalid_id);
                        break;
                    default:
                        break;
                }

                if (uses_a
                    && !check_value(
                        block,
                        position,
                        inst.a,
                        "operand a is not a value"
                    ))
                {
                    return;
                }
                if (uses_b
                    && !check_value(
                        block,
                        position,
                        inst.b,
                        "operand b is not a value"
                    ))
                {
                    return;
                }
                if (uses_c
                    && !check_value(
                        block,
                        position,
                        inst.c,
                        "operand c is not a value"
                    ))
                {
                    return;
                }
                if (uses_a)
                {
                    type_a = func.value_type(inst.a);
                    if (!dominates_use(inst.a, block, position))
                    {
                        fail(
                            block,
                            position,
                            "operand a does not dominate its use",
                            DiagCode::BackendDominanceViolation
                        );
                    }
                }
                if (uses_b)
                {
                    type_b = func.value_type(inst.b);
                    if (!dominates_use(inst.b, block, position))
                    {
                        fail(
                            block,
                            position,
                            "operand b does not dominate its use",
                            DiagCode::BackendDominanceViolation
                        );
                    }
                }
                if (uses_c && !dominates_use(inst.c, block, position))
                {
                    fail(
                        block,
                        position,
                        "operand c does not dominate its use",
                        DiagCode::BackendDominanceViolation
                    );
                }

                switch (inst.op)
                {
                    case Op::IConst:
                        if (!is_int(inst.type) && inst.type != Type::Ptr)
                        {
                            fail(block, position, "iconst needs integer type");
                        }
                        break;
                    case Op::FConst:
                        if (!is_float(inst.type))
                        {
                            fail(block, position, "fconst needs float type");
                        }
                        break;
                    case Op::Param:
                        if (block != 0)
                        {
                            fail(block, position, "param outside entry");
                        }
                        break;
                    case Op::SymAddr:
                        if (inst.imm < 0
                            || static_cast<std::uint64_t>(inst.imm)
                                   >= module.symbols.size())
                        {
                            fail(block, position, "bad symbol");
                        }
                        break;
                    case Op::VAArea:
                        if (!func.variadic)
                        {
                            fail(
                                block,
                                position,
                                "vaarea in a function that is not variadic"
                            );
                        }
                        break;
                    case Op::Alloca:
                        if (block != 0)
                        {
                            fail(block, position, "alloca outside entry");
                        }
                        if (inst.a > 12 || inst.imm < 0
                            || inst.imm
                                   > std::numeric_limits<std::int32_t>::max()
                                         / 4)
                        {
                            fail(
                                block,
                                position,
                                "alloca alignment or size unsupported"
                            );
                        }
                        break;
                    case Op::Add:
                    case Op::Sub:
                    case Op::Mul:
                    case Op::SDiv:
                    case Op::UDiv:
                    case Op::SRem:
                    case Op::URem:
                    case Op::And:
                    case Op::Or:
                    case Op::Xor:
                        if (!(is_int(type_a) || type_a == Type::Ptr)
                            || type_a != type_b || inst.type != type_a)
                        {
                            fail(
                                block,
                                position,
                                "integer binary op needs matching integer "
                                "operands"
                            );
                        }
                        break;
                    case Op::Shl:
                    case Op::LShr:
                    case Op::AShr:
                        if (!is_int(type_a) || type_a != type_b
                            || inst.type != type_a)
                        {
                            fail(
                                block,
                                position,
                                "shift needs matching integer operands"
                            );
                        }
                        break;
                    case Op::FAdd:
                    case Op::FSub:
                    case Op::FMul:
                    case Op::FDiv:
                    case Op::FCmp:
                        if (!is_float(type_a) || type_a != type_b
                            || (inst.op != Op::FCmp && inst.type != type_a)
                            || (inst.op == Op::FCmp
                                && (inst.type != Type::I1
                                    || inst.cc >= static_cast<std::uint8_t>(
                                           FCmp::Count
                                       ))))
                        {
                            fail(
                                block,
                                position,
                                "float op needs matching float operands"
                            );
                        }
                        break;
                    case Op::FNeg:
                        if (!is_float(type_a) || inst.type != type_a)
                        {
                            fail(block, position, "fneg needs a float");
                        }
                        break;
                    case Op::ICmp:
                        if (!(is_int(type_a) || type_a == Type::Ptr)
                            || type_a != type_b || inst.type != Type::I1
                            || inst.cc
                                   >= static_cast<std::uint8_t>(ICmp::Count))
                        {
                            fail(
                                block,
                                position,
                                "icmp needs matching integer operands"
                            );
                        }
                        break;
                    case Op::Select:
                        if (type_a != Type::I1
                            || type_b != func.value_type(inst.c)
                            || inst.type != type_b || type_b == Type::Void)
                        {
                            fail(
                                block,
                                position,
                                "select needs an i1 condition and matching arms"
                            );
                        }
                        break;
                    case Op::ZExt:
                    case Op::SExt:
                        if (!is_int(type_a) || !is_int(inst.type)
                            || type_size(inst.type) <= type_size(type_a))
                        {
                            if (!(type_a == Type::I1 && inst.type == Type::I8))
                            {
                                fail(
                                    block,
                                    position,
                                    "extension needs a wider integer result"
                                );
                            }
                        }
                        break;
                    case Op::Trunc:
                        if (!is_int(type_a) || !is_int(inst.type)
                            || type_size(inst.type) > type_size(type_a)
                            || inst.type == type_a)
                        {
                            fail(
                                block,
                                position,
                                "trunc needs a narrower integer result"
                            );
                        }
                        break;
                    case Op::SIToFP:
                    case Op::UIToFP:
                        if (!is_int(type_a) || !is_float(inst.type)
                            || (inst.op == Op::UIToFP && type_a == Type::I64))
                        {
                            fail(
                                block,
                                position,
                                "int to float conversion unsupported for "
                                "operand"
                            );
                        }
                        break;
                    case Op::FPToSI:
                    case Op::FPToUI:
                        if (!is_float(type_a) || !is_int(inst.type)
                            || (inst.op == Op::FPToUI
                                && inst.type == Type::I64))
                        {
                            fail(
                                block,
                                position,
                                "float to int conversion unsupported for result"
                            );
                        }
                        break;
                    case Op::FPExt:
                        if (type_a != Type::F32 || inst.type != Type::F64)
                        {
                            fail(block, position, "fpext is f32 to f64");
                        }
                        break;
                    case Op::FPTrunc:
                        if (type_a != Type::F64 || inst.type != Type::F32)
                        {
                            fail(block, position, "fptrunc is f64 to f32");
                        }
                        break;
                    case Op::Bitcast:
                        if (type_a == Type::Void || inst.type == Type::Void
                            || type_size(type_a) != type_size(inst.type)
                            || type_a == Type::I1 || inst.type == Type::I1)
                        {
                            fail(
                                block,
                                position,
                                "bitcast needs equally sized non-i1 types"
                            );
                        }
                        break;
                    case Op::Load:
                        if (type_a != Type::Ptr || inst.type == Type::Void)
                        {
                            fail(block, position, "load needs a pointer");
                        }
                        break;
                    case Op::Store:
                        if (type_a != Type::Ptr || type_b == Type::Void
                            || inst.type != type_b)
                        {
                            fail(
                                block,
                                position,
                                "store needs a pointer and a value"
                            );
                        }
                        break;
                    case Op::MemCpy:
                        if (type_a != Type::Ptr || type_b != Type::Ptr
                            || inst.imm < 0)
                        {
                            fail(block, position, "memcpy needs pointers");
                        }
                        break;
                    case Op::MemSet:
                        if (type_a != Type::Ptr || !is_int(type_b)
                            || inst.imm < 0)
                        {
                            fail(block, position, "memset needs ptr, int");
                        }
                        break;
                    case Op::Xchg:
                    case Op::XAdd:
                    case Op::Cas:
                        if (type_a != Type::Ptr
                            || !(is_int(type_b) || type_b == Type::Ptr)
                            || type_b == Type::I1 || inst.type != type_b
                            || (inst.op == Op::Cas
                                && func.value_type(inst.c) != type_b)
                            || (inst.op == Op::XAdd && type_b == Type::Ptr))
                        {
                            fail(
                                block,
                                position,
                                "atomic operation needs a pointer and matching "
                                "integers"
                            );
                        }
                        break;
                    case Op::Call:
                        if (inst.imm >= 0)
                        {
                            if (static_cast<std::uint64_t>(inst.imm)
                                >= module.symbols.size())
                            {
                                fail(block, position, "bad callee symbol");
                            }
                        }
                        else if (
                            !check_value(
                                block,
                                position,
                                inst.a,
                                "bad indirect callee"
                            )
                            || func.value_type(inst.a) != Type::Ptr
                        )
                        {
                            fail(block, position, "callee must be a ptr");
                        }
                        if (inst.b + inst.c > func.operands.size())
                        {
                            fail(block, position, "bad call operands");
                            break;
                        }
                        for (std::uint32_t i = 0; i < inst.c; ++i)
                        {
                            ValueId const arg = func.operands[inst.b + i];
                            if (arg >= func.values.size())
                            {
                                fail(block, position, "bad call argument");
                            }
                            else if (!dominates_use(arg, block, position))
                            {
                                fail(
                                    block,
                                    position,
                                    "call argument does not dominate its use"
                                );
                            }
                        }
                        break;
                    case Op::Phi:
                        if (inst.type == Type::Void)
                        {
                            fail(block, position, "phi needs a type");
                        }
                        break;
                    case Op::Br:
                        if (inst.a >= func.blocks.size() || inst.a == 0)
                        {
                            fail(block, position, "bad branch target");
                        }
                        break;
                    case Op::CondBr:
                        if (type_a != Type::I1 || inst.b >= func.blocks.size()
                            || inst.c >= func.blocks.size() || inst.b == 0
                            || inst.c == 0)
                        {
                            fail(
                                block,
                                position,
                                "condbr needs an i1 and valid targets"
                            );
                        }
                        break;
                    case Op::Ret:
                        if (func.ret_type == Type::Void)
                        {
                            if (inst.a != invalid_id)
                            {
                                fail(
                                    block,
                                    position,
                                    "void function returns a value"
                                );
                            }
                        }
                        else if (
                            inst.a == invalid_id || type_a != func.ret_type
                        )
                        {
                            fail(block, position, "return type mismatch");
                        }
                        break;
                    default:
                        break;
                }
            }

            void verify_phi(
                BlockId       block,
                std::uint32_t position,
                Inst const&   inst
            )
            {
                auto const preds = cfg.preds(block);
                if (inst.b + inst.c * 2u > func.operands.size())
                {
                    fail(block, position, "bad phi operands");
                    return;
                }
                if (block == 0)
                {
                    fail(block, position, "phi in the entry block");
                    return;
                }
                std::uint32_t reachable_incoming = 0;
                for (std::uint32_t i = 0; i < inst.c; ++i)
                {
                    ValueId const value = func.operands[inst.b + i * 2u];
                    BlockId const from  = func.operands[inst.b + i * 2u + 1u];
                    if (value >= func.values.size()
                        || from >= func.blocks.size())
                    {
                        fail(block, position, "bad phi incoming");
                        return;
                    }
                    if (func.value_type(value) != inst.type)
                    {
                        fail(block, position, "phi type mismatch");
                    }
                    if (cfg.rpo_index[from] == invalid_id)
                    {
                        continue;
                    }
                    ++reachable_incoming;
                    bool is_pred = false;
                    for (BlockId p : preds)
                    {
                        is_pred |= (p == from);
                    }
                    if (!is_pred)
                    {
                        fail(
                            block,
                            position,
                            "phi incoming block is not a predecessor"
                        );
                    }
                    if (def_block[value] == invalid_id
                        || (def_block[value] != from
                            && !cfg.dominates(def_block[value], from)))
                    {
                        fail(
                            block,
                            position,
                            "phi incoming value does not dominate its edge"
                        );
                    }
                }
                if (reachable_incoming != preds.size())
                {
                    fail(
                        block,
                        position,
                        "phi does not cover every predecessor exactly once"
                    );
                }
            }
        };
    }  // namespace detail

    [[nodiscard]] inline bool verify_function(
        Module const& module,
        Func const&   func,
        Diag*         diag = nullptr
    )
    {
        if (func.blocks.empty())
        {
            diag_error_code(
                diag,
                DiagCode::BackendInvalidIr,
                "{}: no blocks",
                module.symbol_name(func.symbol)
            );
            return false;
        }
        detail::Verifier v{module, func, diag};
        if (!v.cfg.build(func))
        {
            diag_error_code(
                diag,
                DiagCode::BackendInvalidControlFlowGraph,
                "failed to build CFG in verifier"
            );
            return false;
        }
        v.def_block.assign(func.values.size() + 1u, invalid_id);
        v.def_index.assign(func.values.size() + 1u, 0u);

        for (BlockId b = 0; b < func.blocks.size(); ++b)
        {
            auto const& blk = func.blocks[b];
            for (std::uint32_t i = 0; i < blk.insts.size(); ++i)
            {
                Inst const& inst = func.insts[blk.insts[i]];
                if (inst.dst != invalid_id)
                {
                    if (inst.dst >= func.values.size()
                        || v.def_block[inst.dst] != invalid_id)
                    {
                        v.fail(b, i, "value defined twice or out of range");
                        continue;
                    }
                    v.def_block[inst.dst] = b;
                    v.def_index[inst.dst] = i;
                }
            }
        }

        for (BlockId b = 0; b < func.blocks.size(); ++b)
        {
            auto const& blk       = func.blocks[b];
            bool const  reachable = (v.cfg.rpo_index[b] != invalid_id);
            bool        in_phis   = true;
            if (blk.insts.empty())
            {
                v.fail(b, 0, "empty block");
                continue;
            }
            for (std::uint32_t i = 0; i < blk.insts.size(); ++i)
            {
                Inst const& inst    = func.insts[blk.insts[i]];
                bool const  is_last = (i + 1u == blk.insts.size());
                bool const  is_term = (op_flags(inst.op) & opf_term) != 0;
                if (is_term != is_last)
                {
                    v.fail(
                        b,
                        i,
                        is_term ? "terminator in the middle of a block"
                                : "block does not end in a terminator"
                    );
                }
                if (inst.op == Op::Phi)
                {
                    if (!in_phis)
                    {
                        v.fail(b, i, "phi after a non-phi instruction");
                    }
                }
                else if (inst.op != Op::Param)
                {
                    in_phis = false;
                }
                if (inst.op == Op::Param && b == 0
                    && (inst.imm < 0
                        || static_cast<std::uint64_t>(inst.imm)
                               >= func.param_count))
                {
                    v.fail(b, i, "bad param index");
                }
                if (!reachable)
                {
                    continue;
                }
                v.verify_inst(b, i, inst);
                if (inst.op == Op::Phi)
                {
                    v.verify_phi(b, i, inst);
                }
            }
        }
        if (v.cfg.pred_start[1] != v.cfg.pred_start[0])
        {
            v.fail(0, 0, "the entry block has predecessors");
        }
        return v.ok;
    }

    [[nodiscard]] inline bool verify_module(
        Module const& module,
        Diag*         diag = nullptr
    )
    {
        bool ok = true;
        for (auto const& fn : module.funcs)
        {
            ok &= verify_function(module, *fn, diag);
        }
        return ok;
    }

}  // namespace light::codegen
