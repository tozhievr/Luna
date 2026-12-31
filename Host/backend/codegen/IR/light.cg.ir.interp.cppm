export module light.cg.ir.interp;

import std;
export import light.cg.ir;

export namespace light::codegen
{
    struct InterpHost
    {
        void* user = nullptr;
        bool (*call)(
            void*                          user,
            std::string_view               name,
            std::span<std::uint64_t const> args,
            Type                           ret_type,
            std::uint64_t&                 result
        ) = nullptr;
    };

    namespace detail
    {
        inline constexpr std::uint64_t fn_handle_tag = 0xFFFF'0000'0000'0000ull;
        inline constexpr std::uint32_t interp_max_depth = 200u;
        inline constexpr std::uint64_t interp_max_steps = 200'000'000ull;

        [[nodiscard]] constexpr std::uint64_t mask_val(
            Type          type,
            std::uint64_t value
        ) noexcept
        {
            switch (type)
            {
                case Type::I1:
                    return value & 1ull;
                case Type::I8:
                    return value & 0xFFull;
                case Type::I16:
                    return value & 0xFFFFull;
                case Type::I32:
                case Type::F32:
                    return value & 0xFFFFFFFFull;
                default:
                    return value;
            }
        }

        [[nodiscard]] constexpr std::int64_t sext_val(
            Type          type,
            std::uint64_t value
        ) noexcept
        {
            switch (type)
            {
                case Type::I1:
                    return (value & 1ull) ? -1 : 0;
                case Type::I8:
                    return static_cast<std::int8_t>(value);
                case Type::I16:
                    return static_cast<std::int16_t>(value);
                case Type::I32:
                    return static_cast<std::int32_t>(value);
                default:
                    return static_cast<std::int64_t>(value);
            }
        }

        [[nodiscard]] inline double to_double(
            Type          type,
            std::uint64_t bits
        ) noexcept
        {
            if (type == Type::F32)
            {
                return static_cast<double>(
                    std::bit_cast<float>(static_cast<std::uint32_t>(bits))
                );
            }
            return std::bit_cast<double>(bits);
        }

        [[nodiscard]] inline std::uint64_t from_double(
            Type   type,
            double value
        ) noexcept
        {
            if (type == Type::F32)
            {
                return static_cast<std::uint64_t>(
                    std::bit_cast<std::uint32_t>(static_cast<float>(value))
                );
            }
            return std::bit_cast<std::uint64_t>(value);
        }

        [[nodiscard]] inline std::uint64_t load_mem(
            Type                type,
            std::uint8_t const* addr
        ) noexcept
        {
            std::uint64_t value = 0;
            std::memcpy(&value, addr, type == Type::I1 ? 1u : type_size(type));
            return mask_val(type, value);
        }

        inline void store_mem(
            Type          type,
            std::uint8_t* addr,
            std::uint64_t value
        ) noexcept
        {
            std::memcpy(addr, &value, type == Type::I1 ? 1u : type_size(type));
        }

        struct Interpreter
        {
            Module const&                          module;
            InterpHost const*                      host = nullptr;
            Diag*                                  diag = nullptr;
            std::vector<std::vector<std::uint8_t>> data_memory;
            std::uint64_t                          steps  = 0;
            std::uint32_t                          depth  = 0;
            bool                                   failed = false;

            void fail(std::string_view msg)
            {
                if (!failed)
                {
                    diag_error_code(
                        diag,
                        DiagCode::BackendInvalidIr,
                        "interpreter: {}",
                        msg
                    );
                }
                failed = true;
            }

            bool call_symbol(
                SymbolId                       sym,
                std::span<std::uint64_t const> args,
                Type                           ret_type,
                std::uint64_t&                 result
            )
            {
                if (Func const* callee = module.function_of(sym))
                {
                    return run_function(*callee, args, result);
                }
                if (host != nullptr && host->call != nullptr
                    && host->call(
                        host->user,
                        module.symbol_name(sym),
                        args,
                        ret_type,
                        result
                    ))
                {
                    return true;
                }
                fail("call to an unresolved function");
                return false;
            }

            bool run_function(
                Func const&                    func,
                std::span<std::uint64_t const> args,
                std::uint64_t&                 result
            )
            {
                if (depth >= interp_max_depth)
                {
                    fail("call depth exceeded");
                    return false;
                }
                if (args.size() < func.param_count)
                {
                    fail("too few arguments");
                    return false;
                }
                std::vector<std::uint64_t> values(
                    func.values.size() + 1u,
                    0ull
                );
                std::vector<std::uint64_t> phi_temp(
                    func.values.size() + 1u,
                    0ull
                );
                std::vector<std::vector<std::uint8_t>> frame_allocs;
                BlockId                                block    = 0;
                BlockId                                previous = invalid_id;
                bool                                   ok       = false;

                ++depth;
                result = 0;

                while (!failed)
                {
                    auto const&   blk   = func.blocks[block];
                    std::uint32_t index = 0;

                    for (; index < blk.insts.size(); ++index)
                    {
                        Inst const& inst = func.insts[blk.insts[index]];
                        if (inst.op != Op::Phi)
                        {
                            break;
                        }
                        for (std::uint32_t pair = 0; pair < inst.c; ++pair)
                        {
                            if (func.operands[inst.b + pair * 2u + 1u]
                                == previous)
                            {
                                phi_temp[inst.dst] =
                                    values[func.operands[inst.b + pair * 2u]];
                            }
                        }
                    }
                    for (std::uint32_t p = 0; p < index; ++p)
                    {
                        Inst const& inst = func.insts[blk.insts[p]];
                        values[inst.dst] = phi_temp[inst.dst];
                    }

                    bool branched = false;
                    bool returned = false;
                    for (; index < blk.insts.size() && !failed; ++index)
                    {
                        Inst const& inst         = func.insts[blk.insts[index]];
                        Type const  type         = inst.type;
                        Type const  operand_type = inst.a < func.values.size()
                                                       ? func.value_type(inst.a)
                                                       : Type::Void;
                        std::uint64_t const a =
                            inst.a < func.values.size() ? values[inst.a] : 0ull;
                        std::uint64_t const b =
                            inst.b < func.values.size() ? values[inst.b] : 0ull;
                        std::uint64_t out     = 0;
                        bool const    defines = (inst.dst != invalid_id);

                        if (++steps > interp_max_steps)
                        {
                            fail("step limit exceeded");
                            break;
                        }

                        switch (inst.op)
                        {
                            case Op::IConst:
                                out = mask_val(
                                    type,
                                    static_cast<std::uint64_t>(inst.imm)
                                );
                                break;
                            case Op::FConst:
                                out = static_cast<std::uint64_t>(inst.imm);
                                break;
                            case Op::Param:
                                out = mask_val(type, args[inst.imm]);
                                break;
                            case Op::SymAddr:
                            {
                                auto const sym =
                                    static_cast<SymbolId>(inst.imm);
                                if (module.symbols[sym].kind == SymKind::Func)
                                {
                                    out = fn_handle_tag | sym;
                                }
                                else if (!data_memory[sym].empty())
                                {
                                    out = reinterpret_cast<std::uintptr_t>(
                                        data_memory[sym].data()
                                    );
                                }
                                else
                                {
                                    fail("address of an unresolved symbol");
                                }
                                break;
                            }
                            case Op::Alloca:
                            {
                                std::uint64_t const align =
                                    1ull << (inst.a < 4u ? 4u : inst.a);
                                frame_allocs.emplace_back(
                                    static_cast<std::size_t>(inst.imm) + 64u
                                        + static_cast<std::size_t>(align),
                                    0u
                                );
                                auto const ptr =
                                    reinterpret_cast<std::uintptr_t>(
                                        frame_allocs.back().data()
                                    );
                                out = align_up_u64(ptr, align);
                                break;
                            }
                            case Op::Add:
                                out = mask_val(type, a + b);
                                break;
                            case Op::Sub:
                                out = mask_val(type, a - b);
                                break;
                            case Op::Mul:
                                out = mask_val(type, a * b);
                                break;
                            case Op::SDiv:
                            case Op::SRem:
                            {
                                std::int64_t const x = sext_val(type, a);
                                std::int64_t const y = sext_val(type, b);
                                if (y == 0
                                    || (y == -1
                                        && x
                                               == std::numeric_limits<
                                                   std::int64_t>::min()))
                                {
                                    fail("division trap");
                                    break;
                                }
                                out = mask_val(
                                    type,
                                    static_cast<std::uint64_t>(
                                        inst.op == Op::SDiv ? x / y : x % y
                                    )
                                );
                                break;
                            }
                            case Op::UDiv:
                            case Op::URem:
                                if (b == 0)
                                {
                                    fail("division trap");
                                    break;
                                }
                                out = (inst.op == Op::UDiv) ? (a / b) : (a % b);
                                break;
                            case Op::And:
                                out = a & b;
                                break;
                            case Op::Or:
                                out = a | b;
                                break;
                            case Op::Xor:
                                out = a ^ b;
                                break;
                            case Op::Shl:
                                out = mask_val(
                                    type,
                                    a << (b & (type_size(type) * 8u - 1u))
                                );
                                break;
                            case Op::LShr:
                                out = a >> (b & (type_size(type) * 8u - 1u));
                                break;
                            case Op::AShr:
                                out = mask_val(
                                    type,
                                    static_cast<std::uint64_t>(
                                        sext_val(type, a)
                                        >> (b & (type_size(type) * 8u - 1u))
                                    )
                                );
                                break;
                            case Op::FAdd:
                            case Op::FSub:
                            case Op::FMul:
                            case Op::FDiv:
                            {
                                double const x = to_double(type, a);
                                double const y = to_double(type, b);
                                double       r = 0.0;
                                if (type == Type::F32)
                                {
                                    auto const  fx = static_cast<float>(x);
                                    auto const  fy = static_cast<float>(y);
                                    float const fr =
                                        inst.op == Op::FAdd   ? fx + fy
                                        : inst.op == Op::FSub ? fx - fy
                                        : inst.op == Op::FMul ? fx * fy
                                                              : fx / fy;
                                    r = static_cast<double>(fr);
                                }
                                else
                                {
                                    r = inst.op == Op::FAdd   ? x + y
                                        : inst.op == Op::FSub ? x - y
                                        : inst.op == Op::FMul ? x * y
                                                              : x / y;
                                }
                                out = from_double(type, r);
                                break;
                            }
                            case Op::FNeg:
                                out = (type == Type::F32)
                                          ? (a ^ 0x80000000ull)
                                          : (a ^ 0x8000'0000'0000'0000ull);
                                break;
                            case Op::ICmp:
                            {
                                std::int64_t const sx =
                                    sext_val(operand_type, a);
                                std::int64_t const sy =
                                    sext_val(operand_type, b);
                                switch (static_cast<ICmp>(inst.cc))
                                {
                                    case ICmp::Eq:
                                        out = (a == b);
                                        break;
                                    case ICmp::Ne:
                                        out = (a != b);
                                        break;
                                    case ICmp::SLt:
                                        out = (sx < sy);
                                        break;
                                    case ICmp::SLe:
                                        out = (sx <= sy);
                                        break;
                                    case ICmp::SGt:
                                        out = (sx > sy);
                                        break;
                                    case ICmp::SGe:
                                        out = (sx >= sy);
                                        break;
                                    case ICmp::ULt:
                                        out = (a < b);
                                        break;
                                    case ICmp::ULe:
                                        out = (a <= b);
                                        break;
                                    case ICmp::UGt:
                                        out = (a > b);
                                        break;
                                    default:
                                        out = (a >= b);
                                        break;
                                }
                                break;
                            }
                            case Op::FCmp:
                            {
                                double const x = to_double(operand_type, a);
                                double const y = to_double(operand_type, b);
                                bool const   unordered = (x != x || y != y);
                                switch (static_cast<FCmp>(inst.cc))
                                {
                                    case FCmp::OEq:
                                        out = (!unordered && x == y);
                                        break;
                                    case FCmp::ONe:
                                        out = (!unordered && x != y);
                                        break;
                                    case FCmp::UNe:
                                        out = (unordered || x != y);
                                        break;
                                    case FCmp::OLt:
                                        out = (!unordered && x < y);
                                        break;
                                    case FCmp::OLe:
                                        out = (!unordered && x <= y);
                                        break;
                                    case FCmp::OGt:
                                        out = (!unordered && x > y);
                                        break;
                                    case FCmp::OGe:
                                        out = (!unordered && x >= y);
                                        break;
                                    case FCmp::Ord:
                                        out = !unordered;
                                        break;
                                    default:
                                        out = unordered;
                                        break;
                                }
                                break;
                            }
                            case Op::Select:
                                out = (a & 1ull) ? b : values[inst.c];
                                break;
                            case Op::ZExt:
                                out = a;
                                break;
                            case Op::SExt:
                                out = mask_val(
                                    type,
                                    static_cast<std::uint64_t>(
                                        sext_val(operand_type, a)
                                    )
                                );
                                break;
                            case Op::Trunc:
                                out = mask_val(type, a);
                                break;
                            case Op::SIToFP:
                                out = from_double(
                                    type,
                                    type == Type::F32
                                        ? static_cast<double>(
                                              static_cast<float>(
                                                  sext_val(operand_type, a)
                                              )
                                          )
                                        : static_cast<double>(
                                              sext_val(operand_type, a)
                                          )
                                );
                                break;
                            case Op::UIToFP:
                                out = from_double(
                                    type,
                                    type == Type::F32
                                        ? static_cast<double>(
                                              static_cast<float>(a)
                                          )
                                        : static_cast<double>(a)
                                );
                                break;
                            case Op::FPToSI:
                            case Op::FPToUI:
                                out = mask_val(
                                    type,
                                    static_cast<std::uint64_t>(
                                        static_cast<std::int64_t>(
                                            to_double(operand_type, a)
                                        )
                                    )
                                );
                                break;
                            case Op::FPExt:
                                out = from_double(
                                    Type::F64,
                                    to_double(Type::F32, a)
                                );
                                break;
                            case Op::FPTrunc:
                                out = from_double(
                                    Type::F32,
                                    to_double(Type::F64, a)
                                );
                                break;
                            case Op::Bitcast:
                                out = mask_val(type, a);
                                break;
                            case Op::Load:
                                out = load_mem(
                                    type,
                                    reinterpret_cast<std::uint8_t const*>(
                                        static_cast<std::uintptr_t>(
                                            a
                                            + static_cast<std::uint64_t>(
                                                inst.imm
                                            )
                                        )
                                    )
                                );
                                break;
                            case Op::Store:
                                store_mem(
                                    type,
                                    reinterpret_cast<std::uint8_t*>(
                                        static_cast<std::uintptr_t>(
                                            a
                                            + static_cast<std::uint64_t>(
                                                inst.imm
                                            )
                                        )
                                    ),
                                    b
                                );
                                break;
                            case Op::MemCpy:
                                std::memmove(
                                    reinterpret_cast<void*>(
                                        static_cast<std::uintptr_t>(a)
                                    ),
                                    reinterpret_cast<void const*>(
                                        static_cast<std::uintptr_t>(b)
                                    ),
                                    static_cast<std::size_t>(inst.imm)
                                );
                                break;
                            case Op::MemSet:
                                std::memset(
                                    reinterpret_cast<void*>(
                                        static_cast<std::uintptr_t>(a)
                                    ),
                                    static_cast<int>(b & 0xFFu),
                                    static_cast<std::size_t>(inst.imm)
                                );
                                break;
                            case Op::Call:
                            {
                                std::array<std::uint64_t, 64> call_args{};
                                if (inst.c > 64u)
                                {
                                    fail("too many call arguments");
                                    break;
                                }
                                for (std::uint32_t i = 0; i < inst.c; ++i)
                                {
                                    call_args[i] =
                                        values[func.operands[inst.b + i]];
                                }
                                SymbolId sym = invalid_id;
                                if (inst.imm >= 0)
                                {
                                    sym = static_cast<SymbolId>(inst.imm);
                                }
                                else
                                {
                                    if ((a & 0xFFFF'0000'0000'0000ull)
                                        != fn_handle_tag)
                                    {
                                        fail("indirect call to a non-function");
                                        break;
                                    }
                                    sym = static_cast<SymbolId>(
                                        a & 0xFFFFFFFFull
                                    );
                                }
                                if (!call_symbol(
                                        sym,
                                        std::span<std::uint64_t const>(
                                            call_args.data(),
                                            inst.c
                                        ),
                                        type,
                                        out
                                    ))
                                {
                                    break;
                                }
                                out = mask_val(type, out);
                                break;
                            }
                            case Op::Br:
                                previous = block;
                                block    = inst.a;
                                branched = true;
                                break;
                            case Op::CondBr:
                                previous = block;
                                block    = (a & 1ull) ? inst.b : inst.c;
                                branched = true;
                                break;
                            case Op::Ret:
                                result   = (inst.a == invalid_id) ? 0ull : a;
                                ok       = true;
                                returned = true;
                                break;
                            case Op::Unreachable:
                                fail("reached unreachable");
                                break;
                            case Op::VAArea:
                                fail("variadic functions are not interpreted");
                                break;
                            case Op::Xchg:
                            case Op::XAdd:
                            case Op::Cas:
                            {
                                auto* addr = reinterpret_cast<std::uint8_t*>(
                                    static_cast<std::uintptr_t>(a)
                                );
                                std::uint64_t const old = load_mem(type, addr);
                                std::uint64_t const desired =
                                    inst.op == Op::Xchg ? b
                                    : inst.op == Op::XAdd
                                        ? mask_val(type, old + b)
                                        : values[inst.c];
                                if (inst.op != Op::Cas || old == b)
                                {
                                    store_mem(type, addr, desired);
                                }
                                out = old;
                                break;
                            }
                            case Op::Fence:
                            case Op::Pause:
                                break;
                            case Op::ReadGs64:
                                out = 0;
                                break;
                            case Op::Trap:
                                fail("reached trap");
                                break;
                            case Op::StackSave:
                                out = static_cast<std::uint64_t>(
                                    frame_allocs.size()
                                );
                                break;
                            case Op::StackRestore:
                                if (a < frame_allocs.size())
                                {
                                    frame_allocs.resize(
                                        static_cast<std::size_t>(a)
                                    );
                                }
                                break;
                            case Op::DynAlloca:
                            {
                                frame_allocs.emplace_back(
                                    static_cast<std::size_t>(a) + 64u,
                                    0u
                                );
                                auto const ptr =
                                    reinterpret_cast<std::uintptr_t>(
                                        frame_allocs.back().data()
                                    );
                                out = align_up_u64(ptr, 16u);
                                break;
                            }
                            default:
                                break;
                        }

                        if (returned || branched || failed)
                        {
                            break;
                        }
                        if (defines)
                        {
                            values[inst.dst] = out;
                        }
                    }

                    if (returned || failed)
                    {
                        break;
                    }
                    if (!branched)
                    {
                        fail("fell off the end of a block");
                        break;
                    }
                }

                --depth;
                return ok && !failed;
            }
        };
    }  // namespace detail

    [[nodiscard]] inline bool interp_run(
        Module const&                  module,
        SymbolId                       function,
        std::span<std::uint64_t const> args   = {},
        std::uint64_t*                 result = nullptr,
        InterpHost const*              host   = nullptr,
        Diag*                          diag   = nullptr
    )
    {
        Func const* func = module.function_of(function);
        if (func == nullptr)
        {
            diag_error_msg(diag, "interpreter: function has no body");
            return false;
        }
        detail::Interpreter interp{module, host, diag};
        interp.data_memory.resize(module.symbols.size());
        for (SymbolId sym = 0; sym < module.symbols.size(); ++sym)
        {
            auto const& info = module.symbols[sym];
            if (info.kind == SymKind::Data && info.defined)
            {
                interp.data_memory[sym].assign(
                    static_cast<std::size_t>(info.size) + 16u,
                    0u
                );
                if (info.section != DataSec::BSS && info.size != 0)
                {
                    std::memcpy(
                        interp.data_memory[sym].data(),
                        module.data.data() + info.data_offset,
                        info.size
                    );
                }
            }
        }
        for (auto const& reloc : module.relocs)
        {
            if (reloc.pc32 || interp.data_memory[reloc.owner].empty())
            {
                continue;
            }
            std::uint64_t address = 0;
            if (module.symbols[reloc.target].kind == SymKind::Func)
            {
                address = detail::fn_handle_tag | reloc.target;
            }
            else
            {
                address = reinterpret_cast<std::uintptr_t>(
                    interp.data_memory[reloc.target].data()
                );
            }
            address += static_cast<std::uint64_t>(reloc.addend);
            std::memcpy(
                interp.data_memory[reloc.owner].data() + reloc.offset,
                &address,
                8
            );
        }
        std::uint64_t scratch = 0;
        return interp
            .run_function(*func, args, result != nullptr ? *result : scratch);
    }

}  // namespace light::codegen
