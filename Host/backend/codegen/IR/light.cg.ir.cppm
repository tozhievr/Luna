export module light.cg.ir;

import std;
export import light.cg.base;

export namespace light::codegen
{
    enum class Type : std::uint8_t
    {
        Void,
        I1,
        I8,
        I16,
        I32,
        I64,
        F32,
        F64,
        Ptr,
        V128,
        V256,
        Count
    };

    [[nodiscard]] constexpr std::uint32_t type_size(Type type) noexcept
    {
        switch (type)
        {
            case Type::Void:
                return 0;
            case Type::I1:
            case Type::I8:
                return 1;
            case Type::I16:
                return 2;
            case Type::I32:
            case Type::F32:
                return 4;
            case Type::I64:
            case Type::F64:
            case Type::Ptr:
                return 8;
            case Type::V128:
                return 16;
            case Type::V256:
                return 32;
            case Type::Count:
                return 0;
        }
        return 0;
    }

    [[nodiscard]] constexpr std::string_view type_name(Type type) noexcept
    {
        switch (type)
        {
            case Type::Void:
                return "void";
            case Type::I1:
                return "i1";
            case Type::I8:
                return "i8";
            case Type::I16:
                return "i16";
            case Type::I32:
                return "i32";
            case Type::I64:
                return "i64";
            case Type::F32:
                return "f32";
            case Type::F64:
                return "f64";
            case Type::Ptr:
                return "ptr";
            case Type::V128:
                return "v128";
            case Type::V256:
                return "v256";
            case Type::Count:
                return "?";
        }
        return "?";
    }

    [[nodiscard]] constexpr bool is_float(Type type) noexcept
    {
        return type == Type::F32 || type == Type::F64;
    }

    [[nodiscard]] constexpr bool is_vector(Type type) noexcept
    {
        return type == Type::V128 || type == Type::V256;
    }

    [[nodiscard]] constexpr bool is_int(Type type) noexcept
    {
        return static_cast<std::uint8_t>(type)
                   >= static_cast<std::uint8_t>(Type::I1)
               && static_cast<std::uint8_t>(type)
                      <= static_cast<std::uint8_t>(Type::I64);
    }

    enum class Op : std::uint8_t
    {
        IConst,
        FConst,
        Param,
        SymAddr,
        Alloca,
        Add,
        Sub,
        Mul,
        SDiv,
        UDiv,
        SRem,
        URem,
        And,
        Or,
        Xor,
        Shl,
        LShr,
        AShr,
        FAdd,
        FSub,
        FMul,
        FDiv,
        FNeg,
        ICmp,
        FCmp,
        Select,
        ZExt,
        SExt,
        Trunc,
        SIToFP,
        UIToFP,
        FPToSI,
        FPToUI,
        FPExt,
        FPTrunc,
        Bitcast,
        Load,
        Store,
        MemCpy,
        MemSet,
        Xchg,
        XAdd,
        Cas,
        Fence,
        StackSave,
        StackRestore,
        DynAlloca,
        VAArea,
        Call,
        Phi,
        Br,
        CondBr,
        Ret,
        Unreachable,
        VLoad,
        VStore,
        VAdd,
        VSub,
        VMul,
        VFAdd,
        VFSub,
        VFMul,
        VFDiv,
        UMulHi,
        PopCnt,
        VXor,
        VAnd,
        VOr,
        VShl,
        VLShr,
        VSplat,
        VReduceAdd,
        VCmpULe,
        VPsadbw,
        VStepI32,
        VLoadZExt32,
        VStoreTrunc32,
        ReadGs64,
        Pause,
        Trap,
        Count
    };

    inline constexpr std::uint8_t opf_def  = 1u;
    inline constexpr std::uint8_t opf_term = 2u;
    inline constexpr std::uint8_t opf_side = 4u;
    inline constexpr std::uint8_t opf_pure = 8u;

    struct OpMeta
    {
        std::string_view name;
        std::uint8_t     flags;
    };

    inline constexpr std::array<OpMeta, static_cast<std::size_t>(Op::Count)>
        op_table{{
            {"iconst", opf_def | opf_pure},
            {"fconst", opf_def | opf_pure},
            {"param", opf_def | opf_pure},
            {"symaddr", opf_def | opf_pure},
            {"alloca", opf_def | opf_pure},
            {"add", opf_def | opf_pure},
            {"sub", opf_def | opf_pure},
            {"mul", opf_def | opf_pure},
            {"sdiv", opf_def | opf_side},
            {"udiv", opf_def | opf_side},
            {"srem", opf_def | opf_side},
            {"urem", opf_def | opf_side},
            {"and", opf_def | opf_pure},
            {"or", opf_def | opf_pure},
            {"xor", opf_def | opf_pure},
            {"shl", opf_def | opf_pure},
            {"lshr", opf_def | opf_pure},
            {"ashr", opf_def | opf_pure},
            {"fadd", opf_def | opf_pure},
            {"fsub", opf_def | opf_pure},
            {"fmul", opf_def | opf_pure},
            {"fdiv", opf_def | opf_pure},
            {"fneg", opf_def | opf_pure},
            {"icmp", opf_def | opf_pure},
            {"fcmp", opf_def | opf_pure},
            {"select", opf_def | opf_pure},
            {"zext", opf_def | opf_pure},
            {"sext", opf_def | opf_pure},
            {"trunc", opf_def | opf_pure},
            {"sitofp", opf_def | opf_pure},
            {"uitofp", opf_def | opf_pure},
            {"fptosi", opf_def | opf_pure},
            {"fptoui", opf_def | opf_pure},
            {"fpext", opf_def | opf_pure},
            {"fptrunc", opf_def | opf_pure},
            {"bitcast", opf_def | opf_pure},
            {"load", opf_def | opf_side},
            {"store", opf_side},
            {"memcpy", opf_side},
            {"memset", opf_side},
            {"xchg", opf_def | opf_side},
            {"xadd", opf_def | opf_side},
            {"cas", opf_def | opf_side},
            {"fence", opf_side},
            {"stacksave", opf_def | opf_side},
            {"stackrestore", opf_side},
            {"dynalloca", opf_def | opf_side},
            {"vaarea", opf_def | opf_side},
            {"call", opf_def | opf_side},
            {"phi", opf_def | opf_pure},
            {"br", opf_term},
            {"condbr", opf_term},
            {"ret", opf_term},
            {"unreachable", opf_term},
            {"vload", opf_def | opf_side},
            {"vstore", opf_side},
            {"vadd", opf_def | opf_pure},
            {"vsub", opf_def | opf_pure},
            {"vmul", opf_def | opf_pure},
            {"vfadd", opf_def | opf_pure},
            {"vfsub", opf_def | opf_pure},
            {"vfmul", opf_def | opf_pure},
            {"vfdiv", opf_def | opf_pure},
            {"umulhi", opf_def | opf_pure},
            {"popcnt", opf_def | opf_pure},
            {"vxor", opf_def | opf_pure},
            {"vand", opf_def | opf_pure},
            {"vor", opf_def | opf_pure},
            {"vshl", opf_def | opf_pure},
            {"vlshr", opf_def | opf_pure},
            {"vsplat", opf_def | opf_pure},
            {"vreduce_add", opf_def | opf_pure},
            {"vcmp_ule", opf_def | opf_pure},
            {"vpsadbw", opf_def | opf_pure},
            {"vstep_i32", opf_def | opf_pure},
            {"vload_zext32", opf_def | opf_side},
            {"vstore_trunc32", opf_side},
            {"readgs64", opf_def | opf_side},
            {"pause", opf_side},
            {"trap", opf_side},
        }};

    [[nodiscard]] constexpr std::uint32_t op_flags(Op op) noexcept
    {
        auto const idx = static_cast<std::size_t>(op);
        return idx < op_table.size() ? op_table[idx].flags : 0u;
    }

    [[nodiscard]] constexpr std::string_view op_name(Op op) noexcept
    {
        auto const idx = static_cast<std::size_t>(op);
        return idx < op_table.size() ? op_table[idx].name : "?";
    }

    enum class ICmp : std::uint8_t
    {
        Eq,
        Ne,
        SLt,
        SLe,
        SGt,
        SGe,
        ULt,
        ULe,
        UGt,
        UGe,
        Count
    };

    enum class FCmp : std::uint8_t
    {
        OEq,
        ONe,
        UNe,
        OLt,
        OLe,
        OGt,
        OGe,
        Ord,
        Uno,
        Count
    };

    inline constexpr std::uint8_t call_variadic = 1u;
    inline constexpr std::uint8_t call_msabi = 2u;
    inline constexpr std::uint8_t mem_volatile  = 1u;

    struct Inst
    {
        Op            op    = Op::IConst;
        Type          type  = Type::Void;
        std::uint8_t  cc    = 0;
        std::uint8_t  flags = 0;
        ValueId       dst   = invalid_id;
        std::uint32_t a     = 0;
        std::uint32_t b     = 0;
        std::uint32_t c     = 0;
        std::int64_t  imm   = 0;
    };

    static_assert(sizeof(Inst) == 32);

    struct ValueInfo
    {
        Type   type = Type::Void;
        InstId def  = invalid_id;
    };

    struct IRBlock
    {
        std::vector<InstId> insts;
    };

    struct Func
    {
        SymbolId                   symbol      = invalid_id;
        Type                       ret_type    = Type::Void;
        bool                       variadic    = false;
        bool                       msabi       = false;
        std::uint32_t              param_count = 0;
        std::vector<ValueInfo>     values;
        std::vector<Inst>          insts;
        std::vector<IRBlock>       blocks;
        std::vector<std::uint32_t> operands;

        [[nodiscard]] ValueId param(std::uint32_t index) const noexcept
        {
            return index < param_count ? index : invalid_id;
        }

        [[nodiscard]] Type value_type(ValueId value) const noexcept
        {
            return value < values.size() ? values[value].type : Type::Void;
        }

        bool phi_add_incoming(ValueId phi, ValueId value, BlockId block)
        {
            if (phi >= values.size())
            {
                return false;
            }
            Inst& inst = insts[values[phi].def];
            if (inst.op != Op::Phi)
            {
                return false;
            }
            if (inst.b + inst.c * 2u != operands.size())
            {
                auto const start = static_cast<std::uint32_t>(operands.size());
                operands.reserve(operands.size() + inst.c * 2u + 2u);
                for (std::uint32_t i = 0; i < inst.c * 2u; ++i)
                {
                    operands.push_back(operands[inst.b + i]);
                }
                inst.b = start;
            }
            operands.push_back(value);
            operands.push_back(block);
            ++inst.c;
            return true;
        }
    };

    enum class Binding : std::uint8_t
    {
        Local,
        Global,
        Weak,
    };

    enum class SymKind : std::uint8_t
    {
        Unknown,
        Func,
        Data,
    };

    enum class DataSec : std::uint8_t
    {
        RW,
        RO,
        BSS,
    };

    struct SymbolInfo
    {
        std::uint32_t name        = invalid_id;
        SymKind       kind        = SymKind::Unknown;
        Binding       binding     = Binding::Global;
        DataSec       section     = DataSec::RW;
        bool          defined     = false;
        std::uint32_t size        = 0;
        std::uint32_t align       = 1;
        std::uint32_t data_offset = 0;
        std::uint32_t func_index  = invalid_id;
    };

    struct DataReloc
    {
        SymbolId      owner  = invalid_id;
        std::uint32_t offset = 0;
        SymbolId      target = invalid_id;
        std::int64_t  addend = 0;
        // false: 64-bit absolute (S + A). true: 32-bit place-relative (S + A -
        // P, P = address of the field).
        bool pc32 = false;
    };

    struct Module
    {
        StringInterner                     names;
        std::vector<SymbolInfo>            symbols;
        std::vector<std::unique_ptr<Func>> funcs;
        ByteBuffer                         data;
        std::vector<DataReloc>             relocs;

        [[nodiscard]] std::string_view symbol_name(
            SymbolId symbol
        ) const noexcept
        {
            return names.get(symbols[symbol].name);
        }

        [[nodiscard]] char const* symbol_c_str(SymbolId symbol) const noexcept
        {
            return names.c_str(symbols[symbol].name);
        }

        [[nodiscard]] SymbolId symbol(std::string_view name)
        {
            std::uint32_t const id = names.intern(name);
            while (symbols.size() <= id)
            {
                SymbolInfo info{};
                info.name       = static_cast<std::uint32_t>(symbols.size());
                info.kind       = SymKind::Unknown;
                info.binding    = Binding::Global;
                info.func_index = invalid_id;
                symbols.push_back(info);
            }
            return id;
        }

        [[nodiscard]] SymbolId declare_function(std::string_view name)
        {
            SymbolId const sym = symbol(name);
            if (sym != invalid_id && symbols[sym].kind == SymKind::Unknown)
            {
                symbols[sym].kind = SymKind::Func;
            }
            return sym;
        }

        [[nodiscard]] Func* add_function(
            std::string_view      name,
            Type                  ret_type,
            std::span<Type const> param_types,
            bool                  variadic = false,
            Binding               binding  = Binding::Global
        )
        {
            SymbolId const sym = symbol(name);
            if (sym == invalid_id)
            {
                return nullptr;
            }
            SymbolInfo& info = symbols[sym];
            if (info.defined
                || (info.kind != SymKind::Unknown
                    && info.kind != SymKind::Func))
            {
                return nullptr;
            }
            auto fn         = std::make_unique<Func>();
            fn->symbol      = sym;
            fn->ret_type    = ret_type;
            fn->variadic    = variadic;
            fn->param_count = static_cast<std::uint32_t>(param_types.size());
            info.kind       = SymKind::Func;
            info.defined    = true;
            info.binding    = binding;
            info.func_index = static_cast<std::uint32_t>(funcs.size());
            fn->blocks.emplace_back();
            fn->values.reserve(param_types.size());
            fn->insts.reserve(param_types.size());
            fn->blocks[0].insts.reserve(param_types.size());
            for (std::uint32_t i = 0; i < param_types.size(); ++i)
            {
                auto const val_id = static_cast<ValueId>(fn->values.size());
                auto const ins_id = static_cast<InstId>(fn->insts.size());
                Inst       inst{};
                inst.op   = Op::Param;
                inst.type = param_types[i];
                inst.dst  = val_id;
                inst.imm  = i;
                fn->values.push_back(ValueInfo{param_types[i], ins_id});
                fn->insts.push_back(inst);
                fn->blocks[0].insts.push_back(ins_id);
            }
            Func* raw = fn.get();
            funcs.push_back(std::move(fn));
            return raw;
        }

        [[nodiscard]] Func* function_of(SymbolId sym) const noexcept
        {
            if (sym >= symbols.size() || symbols[sym].func_index == invalid_id)
            {
                return nullptr;
            }
            return funcs[symbols[sym].func_index].get();
        }

        [[nodiscard]] SymbolId add_data(
            std::string_view name,
            std::uint32_t    size,
            std::uint32_t    align,
            void const*      init,
            DataSec          section,
            Binding          binding = Binding::Global
        )
        {
            SymbolId const sym = symbol(name);
            if (sym == invalid_id)
            {
                return invalid_id;
            }
            SymbolInfo& info = symbols[sym];
            if (info.defined
                || (info.kind != SymKind::Unknown
                    && info.kind != SymKind::Data))
            {
                return invalid_id;
            }
            info.kind    = SymKind::Data;
            info.defined = true;
            info.binding = binding;
            info.section = section;
            info.size    = size;
            info.align   = align == 0 ? 1u : align;
            if (section != DataSec::BSS)
            {
                data.align(info.align < 16u ? info.align : 16u);
                info.data_offset = static_cast<std::uint32_t>(data.size());
                if (init != nullptr)
                {
                    data.push_bytes(init, size);
                }
                else
                {
                    data.push_zeros(size);
                }
            }
            return sym;
        }

        void add_data_reloc(
            SymbolId      owner,
            std::uint32_t offset,
            SymbolId      target,
            std::int64_t  addend = 0,
            bool          pc32   = false
        )
        {
            relocs.push_back(DataReloc{owner, offset, target, addend, pc32});
        }
    };

    class Builder
    {
      public:

        Module* module = nullptr;
        Func*   func   = nullptr;
        BlockId block  = 0;

        Builder() = default;

        Builder(Module& m, Func& f) noexcept
            : module(&m)
            , func(&f)
            , block(0)
        {}

        [[nodiscard]] BlockId new_block()
        {
            auto const id = static_cast<BlockId>(func->blocks.size());
            func->blocks.emplace_back();
            return id;
        }

        void set_block(BlockId b) noexcept
        {
            block = b;
        }

        [[nodiscard]] ValueId iconst(Type type, std::int64_t value)
        {
            Inst inst{};
            inst.op   = Op::IConst;
            inst.type = type;
            inst.imm  = value;
            return append(inst);
        }

        [[nodiscard]] ValueId fconst(Type type, double value)
        {
            Inst inst{};
            inst.op   = Op::FConst;
            inst.type = type;
            if (type == Type::F32)
            {
                auto const narrow = static_cast<float>(value);
                inst.imm          = static_cast<std::int64_t>(
                    std::bit_cast<std::uint32_t>(narrow)
                );
            }
            else
            {
                inst.imm = std::bit_cast<std::int64_t>(value);
            }
            return append(inst);
        }

        [[nodiscard]] ValueId atomic_xchg(ValueId pointer, ValueId value)
        {
            return build_atomic(Op::Xchg, pointer, value, 0);
        }

        [[nodiscard]] ValueId atomic_xadd(ValueId pointer, ValueId value)
        {
            return build_atomic(Op::XAdd, pointer, value, 0);
        }

        [[nodiscard]] ValueId atomic_cas(
            ValueId pointer,
            ValueId expected,
            ValueId desired
        )
        {
            return build_atomic(Op::Cas, pointer, expected, desired);
        }

        void fence()
        {
            Inst inst{};
            inst.op = Op::Fence;
            (void)append(inst);
        }

        [[nodiscard]] ValueId read_gs64(std::int32_t offset)
        {
            Inst inst{};
            inst.op   = Op::ReadGs64;
            inst.type = Type::I64;
            inst.imm  = offset;
            return append(inst);
        }

        void pause()
        {
            Inst inst{};
            inst.op = Op::Pause;
            (void)append(inst);
        }

        void trap()
        {
            Inst inst{};
            inst.op = Op::Trap;
            (void)append(inst);
        }

        [[nodiscard]] ValueId stacksave()
        {
            Inst inst{};
            inst.op   = Op::StackSave;
            inst.type = Type::Ptr;
            return append(inst);
        }

        void stackrestore(ValueId saved)
        {
            Inst inst{};
            inst.op = Op::StackRestore;
            inst.a  = saved;
            (void)append(inst);
        }

        [[nodiscard]] ValueId dynalloca(ValueId size)
        {
            Inst inst{};
            inst.op   = Op::DynAlloca;
            inst.type = Type::Ptr;
            inst.a    = size;
            return append(inst);
        }

        [[nodiscard]] ValueId symaddr(SymbolId symbol)
        {
            Inst inst{};
            inst.op   = Op::SymAddr;
            inst.type = Type::Ptr;
            inst.imm  = symbol;
            return append(inst);
        }

        [[nodiscard]] ValueId vaarea()
        {
            Inst inst{};
            inst.op   = Op::VAArea;
            inst.type = Type::Ptr;
            return append(inst);
        }

        [[nodiscard]] ValueId alloca_stack(
            std::uint32_t size,
            std::uint32_t align
        )
        {
            std::uint32_t log2 = 0;
            while ((1u << log2) < align && log2 < 31u)
            {
                ++log2;
            }
            Inst inst{};
            inst.op   = Op::Alloca;
            inst.type = Type::Ptr;
            inst.a    = log2;
            inst.imm  = size;
            return append(inst);
        }

        [[nodiscard]] ValueId alloca_in_entry(
            std::uint32_t size,
            std::uint32_t align
        )
        {
            if (func->blocks.empty())
            {
                return invalid_id;
            }
            BlockId const saved      = block;
            auto&         entry      = func->blocks[0];
            std::size_t   count      = entry.insts.size();
            bool          terminated = false;
            if (count > 0)
            {
                terminated = (op_flags(func->insts[entry.insts[count - 1]].op)
                              & opf_term)
                             != 0;
            }
            block               = 0;
            ValueId const value = alloca_stack(size, align);
            block               = saved;
            if (terminated && value != invalid_id
                && func->blocks[0].insts.size() == count + 1)
            {
                std::swap(
                    func->blocks[0].insts[count],
                    func->blocks[0].insts[count - 1]
                );
            }
            return value;
        }

        [[nodiscard]] ValueId binary(Op op, ValueId a, ValueId b)
        {
            Inst inst{};
            inst.op   = op;
            inst.type = func->value_type(a);
            inst.a    = a;
            inst.b    = b;
            return append(inst);
        }

        [[nodiscard]] ValueId fneg(ValueId a)
        {
            Inst inst{};
            inst.op   = Op::FNeg;
            inst.type = func->value_type(a);
            inst.a    = a;
            return append(inst);
        }

        [[nodiscard]] ValueId icmp(ICmp cc, ValueId a, ValueId b)
        {
            Inst inst{};
            inst.op   = Op::ICmp;
            inst.type = Type::I1;
            inst.cc   = static_cast<std::uint8_t>(cc);
            inst.a    = a;
            inst.b    = b;
            return append(inst);
        }

        [[nodiscard]] ValueId fcmp(FCmp cc, ValueId a, ValueId b)
        {
            Inst inst{};
            inst.op   = Op::FCmp;
            inst.type = Type::I1;
            inst.cc   = static_cast<std::uint8_t>(cc);
            inst.a    = a;
            inst.b    = b;
            return append(inst);
        }

        [[nodiscard]] ValueId select(
            ValueId cond,
            ValueId if_true,
            ValueId if_false
        )
        {
            Inst inst{};
            inst.op   = Op::Select;
            inst.type = func->value_type(if_true);
            inst.a    = cond;
            inst.b    = if_true;
            inst.c    = if_false;
            return append(inst);
        }

        [[nodiscard]] ValueId cast(Op op, Type type, ValueId a)
        {
            Inst inst{};
            inst.op   = op;
            inst.type = type;
            inst.a    = a;
            return append(inst);
        }

        [[nodiscard]] ValueId load(
            Type         type,
            ValueId      pointer,
            std::int64_t offset = 0,
            std::uint8_t flags  = 0
        )
        {
            Inst inst{};
            inst.op    = Op::Load;
            inst.type  = type;
            inst.flags = flags;
            inst.a     = pointer;
            inst.imm   = offset;
            return append(inst);
        }

        void store(
            ValueId      pointer,
            ValueId      value,
            std::int64_t offset = 0,
            std::uint8_t flags  = 0
        )
        {
            Inst inst{};
            inst.op    = Op::Store;
            inst.type  = func->value_type(value);
            inst.flags = flags;
            inst.a     = pointer;
            inst.b     = value;
            inst.imm   = offset;
            (void)append(inst);
        }

        void memcpy(ValueId dst, ValueId src, std::uint32_t length)
        {
            Inst inst{};
            inst.op  = Op::MemCpy;
            inst.a   = dst;
            inst.b   = src;
            inst.imm = length;
            (void)append(inst);
        }

        void memset(ValueId dst, ValueId byte_val, std::uint32_t length)
        {
            Inst inst{};
            inst.op  = Op::MemSet;
            inst.a   = dst;
            inst.b   = byte_val;
            inst.imm = length;
            (void)append(inst);
        }

        [[nodiscard]] ValueId call(
            SymbolId                 callee,
            Type                     ret_type,
            std::span<ValueId const> args     = {},
            bool                     variadic = false,
            bool                     msabi = false
        )
        {
            Inst inst{};
            inst.op    = Op::Call;
            inst.type  = ret_type;
            inst.flags = (variadic ? call_variadic : 0u) | (msabi ? call_msabi : 0u);
            inst.a     = invalid_id;
            inst.imm   = callee;
            if (callee < module->symbols.size()
                && module->symbols[callee].kind == SymKind::Unknown)
            {
                module->symbols[callee].kind = SymKind::Func;
            }
            return build_call_common(inst, args);
        }

        [[nodiscard]] ValueId call_indirect(
            ValueId                  callee,
            Type                     ret_type,
            std::span<ValueId const> args     = {},
            bool                     variadic = false,
            bool                     msabi = false
        )
        {
            Inst inst{};
            inst.op    = Op::Call;
            inst.type  = ret_type;
            inst.flags = (variadic ? call_variadic : 0u) | (msabi ? call_msabi : 0u);
            inst.a     = callee;
            inst.imm   = -1;
            return build_call_common(inst, args);
        }

        [[nodiscard]] ValueId phi(Type type)
        {
            Inst inst{};
            inst.op   = Op::Phi;
            inst.type = type;
            inst.b    = static_cast<std::uint32_t>(func->operands.size());
            return append(inst);
        }

        void br(BlockId target)
        {
            Inst inst{};
            inst.op = Op::Br;
            inst.a  = target;
            (void)append(inst);
        }

        void condbr(ValueId cond, BlockId if_true, BlockId if_false)
        {
            Inst inst{};
            inst.op = Op::CondBr;
            inst.a  = cond;
            inst.b  = if_true;
            inst.c  = if_false;
            (void)append(inst);
        }

        void ret(ValueId value = invalid_id)
        {
            Inst inst{};
            inst.op = Op::Ret;
            inst.a  = value;
            (void)append(inst);
        }

        void unreachable()
        {
            Inst inst{};
            inst.op = Op::Unreachable;
            (void)append(inst);
        }

      private:

        ValueId append(Inst inst)
        {
            if (block >= func->blocks.size())
            {
                return invalid_id;
            }
            auto const id = static_cast<InstId>(func->insts.size());
            inst.dst      = invalid_id;
            if ((op_flags(inst.op) & opf_def) != 0 && inst.type != Type::Void)
            {
                inst.dst = static_cast<ValueId>(func->values.size());
                func->values.push_back(ValueInfo{inst.type, id});
            }
            func->insts.push_back(inst);
            func->blocks[block].insts.push_back(id);
            return inst.dst;
        }

        ValueId build_atomic(
            Op      op,
            ValueId pointer,
            ValueId first,
            ValueId second
        )
        {
            Inst inst{};
            inst.op   = op;
            inst.type = func->value_type(first);
            inst.a    = pointer;
            inst.b    = first;
            inst.c    = second;
            return append(inst);
        }

        ValueId build_call_common(Inst inst, std::span<ValueId const> args)
        {
            inst.b = static_cast<std::uint32_t>(func->operands.size());
            inst.c = static_cast<std::uint32_t>(args.size());
            func->operands
                .insert(func->operands.end(), args.begin(), args.end());
            return append(inst);
        }
    };

    // ---- Control Flow Graph -------------------------------------------------

    [[nodiscard]] inline std::uint32_t block_successors(
        Func const& func,
        BlockId     block,
        BlockId     out[2]
    ) noexcept
    {
        if (block >= func.blocks.size())
        {
            return 0;
        }
        auto const& b = func.blocks[block];
        if (b.insts.empty())
        {
            return 0;
        }
        Inst const& term = func.insts[b.insts.back()];
        if (term.op == Op::Br)
        {
            out[0] = term.a;
            return 1;
        }
        if (term.op == Op::CondBr)
        {
            out[0] = term.b;
            out[1] = term.c;
            return 2;
        }
        return 0;
    }

    struct CFG
    {
        std::uint32_t              block_count = 0;
        std::vector<BlockId>       rpo;
        std::vector<std::uint32_t> rpo_index;
        std::vector<BlockId>       idom;
        std::vector<std::uint32_t> pred_start;
        std::vector<BlockId>       pred_list;
        std::vector<std::uint32_t> loop_depth;

        [[nodiscard]] std::span<BlockId const> preds(
            BlockId block
        ) const noexcept
        {
            return {
                pred_list.data() + pred_start[block],
                pred_start[block + 1] - pred_start[block]
            };
        }

        [[nodiscard]] bool dominates(BlockId a, BlockId b) const noexcept
        {
            if (rpo_index[a] == invalid_id || rpo_index[b] == invalid_id)
            {
                return false;
            }
            while (true)
            {
                if (a == b)
                {
                    return true;
                }
                if (b == 0)
                {
                    return false;
                }
                b = idom[b];
            }
        }

        bool build(Func const& func)
        {
            auto const count = static_cast<std::uint32_t>(func.blocks.size());
            block_count      = count;
            rpo.clear();
            if (count == 0)
            {
                return false;
            }
            rpo_index.assign(count, invalid_id);
            idom.assign(count, invalid_id);
            pred_start.assign(count + 1u, 0u);
            loop_depth.assign(count, 0u);

            std::vector<std::uint32_t> stack(count, 0u);
            std::vector<std::uint32_t> edge(count, 0u);
            std::vector<std::uint8_t>  state(count, 0u);
            std::vector<BlockId>       post;
            post.reserve(count);

            std::uint32_t sp = 0;
            stack[sp++]      = 0;
            state[0]         = 1;
            while (sp != 0)
            {
                BlockId const top = stack[sp - 1];
                BlockId       succs[2];
                std::uint32_t n = block_successors(func, top, succs);
                if (edge[top] < n)
                {
                    BlockId const next = succs[edge[top]++];
                    if (next < count && state[next] == 0)
                    {
                        state[next] = 1;
                        stack[sp++] = next;
                    }
                }
                else
                {
                    post.push_back(top);
                    --sp;
                }
            }

            rpo.resize(post.size());
            for (std::uint32_t i = 0; i < post.size(); ++i)
            {
                BlockId const b = post[post.size() - 1u - i];
                rpo[i]          = b;
                rpo_index[b]    = i;
            }

            // Predecessors (reachable only), CSR layout.
            for (BlockId b : rpo)
            {
                BlockId       succs[2];
                std::uint32_t n = block_successors(func, b, succs);
                for (std::uint32_t s = 0; s < n; ++s)
                {
                    if (succs[s] < count)
                    {
                        ++pred_start[succs[s] + 1u];
                    }
                }
            }
            for (std::uint32_t i = 0; i < count; ++i)
            {
                pred_start[i + 1u] += pred_start[i];
            }
            pred_list.resize(pred_start[count]);
            std::fill(edge.begin(), edge.end(), 0u);
            for (BlockId b : rpo)
            {
                BlockId       succs[2];
                std::uint32_t n = block_successors(func, b, succs);
                for (std::uint32_t s = 0; s < n; ++s)
                {
                    BlockId const target = succs[s];
                    if (target < count)
                    {
                        pred_list[pred_start[target] + edge[target]++] = b;
                    }
                }
            }

            // Dominators (Cooper, Harvey, Kennedy).
            auto intersect = [&](BlockId a, BlockId b) noexcept -> BlockId
            {
                while (a != b)
                {
                    while (rpo_index[a] > rpo_index[b])
                    {
                        a = idom[a];
                    }
                    while (rpo_index[b] > rpo_index[a])
                    {
                        b = idom[b];
                    }
                }
                return a;
            };

            idom[0] = 0;
            for (bool changed = true; changed;)
            {
                changed = false;
                for (std::size_t i = 1; i < rpo.size(); ++i)
                {
                    BlockId const block    = rpo[i];
                    BlockId       new_idom = invalid_id;
                    for (BlockId pred : preds(block))
                    {
                        if (idom[pred] == invalid_id)
                        {
                            continue;
                        }
                        new_idom = (new_idom == invalid_id)
                                       ? pred
                                       : intersect(pred, new_idom);
                    }
                    if (new_idom != idom[block])
                    {
                        idom[block] = new_idom;
                        changed     = true;
                    }
                }
            }

            // Natural loop nesting depth.
            std::vector<std::uint8_t> in_loop(count, 0u);
            for (BlockId header : rpo)
            {
                bool has_backedge = false;
                for (BlockId tail : preds(header))
                {
                    if (!dominates(header, tail))
                    {
                        continue;
                    }
                    if (!has_backedge)
                    {
                        std::fill(in_loop.begin(), in_loop.end(), 0u);
                        has_backedge = true;
                    }
                    sp = 0;
                    if (!in_loop[tail])
                    {
                        in_loop[tail] = 1;
                        stack[sp++]   = tail;
                    }
                    in_loop[header] = 1;
                    while (sp != 0)
                    {
                        BlockId const node = stack[--sp];
                        for (BlockId pred : preds(node))
                        {
                            if (!in_loop[pred])
                            {
                                in_loop[pred] = 1;
                                stack[sp++]   = pred;
                            }
                        }
                    }
                }
                if (has_backedge)
                {
                    for (std::uint32_t node = 0; node < count; ++node)
                    {
                        loop_depth[node] += in_loop[node];
                    }
                }
            }
            return true;
        }
    };

}  // namespace light::codegen
