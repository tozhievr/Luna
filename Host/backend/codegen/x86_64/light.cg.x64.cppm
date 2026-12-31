export module light.cg.x64;

import std;
export import light.cg.ir;
export import light.cg.mc;
export import light.cg.x64.archdb;

export namespace light::codegen::x64
{
    inline constexpr std::uint32_t RAX        = 0;
    inline constexpr std::uint32_t RCX        = 1;
    inline constexpr std::uint32_t RDX        = 2;
    inline constexpr std::uint32_t RBX        = 3;
    inline constexpr std::uint32_t RSP        = 4;
    inline constexpr std::uint32_t RBP        = 5;
    inline constexpr std::uint32_t RSI        = 6;
    inline constexpr std::uint32_t RDI        = 7;
    inline constexpr std::uint32_t R8         = 8;
    inline constexpr std::uint32_t R9         = 9;
    inline constexpr std::uint32_t R10        = 10;
    inline constexpr std::uint32_t R11        = 11;
    inline constexpr std::uint32_t R12        = 12;
    inline constexpr std::uint32_t R13        = 13;
    inline constexpr std::uint32_t R14        = 14;
    inline constexpr std::uint32_t R15        = 15;
    inline constexpr std::uint32_t XMM0       = 16;
    inline constexpr std::uint32_t XMM14      = 30;
    inline constexpr std::uint32_t XMM15      = 31;
    inline constexpr std::uint32_t phys_count = 32;
    inline constexpr std::uint32_t vreg_base  = 64;
    inline constexpr std::uint32_t noreg      = invalid_id;

    inline constexpr std::uint32_t scratch0  = R10;
    inline constexpr std::uint32_t scratch1  = R11;
    inline constexpr std::uint32_t xscratch0 = XMM14;
    inline constexpr std::uint32_t xscratch1 = XMM15;

    [[nodiscard]] constexpr bool is_virtual(std::uint32_t reg) noexcept
    {
        return reg != noreg && reg >= vreg_base;
    }

    [[nodiscard]] constexpr bool is_xmm(std::uint32_t reg) noexcept
    {
        return reg >= XMM0 && reg < phys_count;
    }

    [[nodiscard]] constexpr std::uint32_t reg_mask(std::uint32_t reg) noexcept
    {
        return 1u << reg;
    }

    enum class CC : std::uint8_t
    {
        O,
        NO,
        B,
        AE,
        E,
        NE,
        BE,
        A,
        S,
        NS,
        P,
        NP,
        L,
        GE,
        LE,
        G,
    };

    [[nodiscard]] constexpr CC invert_cc(CC cc) noexcept
    {
        return static_cast<CC>(static_cast<std::uint8_t>(cc) ^ 1u);
    }

    enum class MOp : std::uint8_t
    {
        MOV,
        MOVZX,
        MOVSX,
        LEA,
        ADD,
        SUB,
        AND,
        OR,
        XOR,
        CMP,
        TEST,
        IMUL2,
        IMUL3,
        NEG,
        NOT,
        SHL,
        SHR,
        SAR,
        IDIV,
        DIV,
        CDQ,
        SETCC,
        CMOVCC,
        JMP,
        JCC,
        CALL,
        RET,
        UD2,
        XCHG,
        XADD,
        CMPXCHG,
        MFENCE,
        PUSH,
        POP,
        REP_MOVSB,
        REP_STOSB,
        MOVS,
        MOVAPS,
        MOVUPS,
        ADDS,
        SUBS,
        MULS,
        DIVS,
        UCOMIS,
        CVTSI2S,
        CVTTS2SI,
        CVTS2S,
        XORPS,
        ANDPS,
        ANDNPS,
        ORPS,
        MOVQ_XG,
        MOVQ_GX,
        MOVDQU,
        PADDD,
        PSUBD,
        PMULLD,
        PADDQ,
        ADDPS,
        SUBPS,
        MULPS,
        DIVPS,
        ADDPD,
        SUBPD,
        MULPD,
        DIVPD,
        MUL_U,
        POPCNT,
        PXOR,
        PAND,
        POR,
        PADDB,
        PSUBB,
        PMINUB,
        PCMPEQB,
        PSADBW,
        PSLLD_I,
        PSRLD_I,
        PSLLQ_I,
        PSRLQ_I,
        PSRLDQ,
        PSHUFD,
        PUNPCKLBW,
        PUNPCKLWD,
        PUNPCKLDQ,
        PUNPCKLQDQ,
        MOVQ_XM,
        MOVQ_MX,
        VPMOVZXDQ,
        VPBROADCASTD,
        VPBROADCASTB,
        VEXTRACTI128,
        VZEROUPPER,
        GS_LOAD64,
        PAUSE,
        Count,
    };

    enum class Role : std::uint8_t
    {
        N,
        U,
        D,
        M,
    };

    struct MOpInfo
    {
        std::string_view    name;
        std::array<Role, 3> roles;
    };

    inline constexpr std::array<MOpInfo, static_cast<std::size_t>(MOp::Count)>
        mop_infos{{
            {"mov", {Role::D, Role::U, Role::N}},
            {"movzx", {Role::D, Role::U, Role::N}},
            {"movsx", {Role::D, Role::U, Role::N}},
            {"lea", {Role::D, Role::U, Role::N}},
            {"add", {Role::M, Role::U, Role::N}},
            {"sub", {Role::M, Role::U, Role::N}},
            {"and", {Role::M, Role::U, Role::N}},
            {"or", {Role::M, Role::U, Role::N}},
            {"xor", {Role::M, Role::U, Role::N}},
            {"cmp", {Role::U, Role::U, Role::N}},
            {"test", {Role::U, Role::U, Role::N}},
            {"imul", {Role::M, Role::U, Role::N}},
            {"imul", {Role::D, Role::U, Role::U}},
            {"neg", {Role::M, Role::N, Role::N}},
            {"not", {Role::M, Role::N, Role::N}},
            {"shl", {Role::M, Role::U, Role::N}},
            {"shr", {Role::M, Role::U, Role::N}},
            {"sar", {Role::M, Role::U, Role::N}},
            {"idiv", {Role::U, Role::N, Role::N}},
            {"div", {Role::U, Role::N, Role::N}},
            {"cdq", {Role::N, Role::N, Role::N}},
            {"set", {Role::D, Role::N, Role::N}},
            {"cmov", {Role::M, Role::U, Role::N}},
            {"jmp", {Role::U, Role::N, Role::N}},
            {"j", {Role::U, Role::N, Role::N}},
            {"call", {Role::U, Role::N, Role::N}},
            {"ret", {Role::N, Role::N, Role::N}},
            {"ud2", {Role::N, Role::N, Role::N}},
            {"xchg", {Role::U, Role::M, Role::N}},
            {"lock xadd", {Role::U, Role::M, Role::N}},
            {"lock cmpxchg", {Role::U, Role::U, Role::N}},
            {"mfence", {Role::N, Role::N, Role::N}},
            {"push", {Role::U, Role::N, Role::N}},
            {"pop", {Role::D, Role::N, Role::N}},
            {"rep movsb", {Role::N, Role::N, Role::N}},
            {"rep stosb", {Role::N, Role::N, Role::N}},
            {"movs", {Role::D, Role::U, Role::N}},
            {"movaps", {Role::D, Role::U, Role::N}},
            {"movups", {Role::D, Role::U, Role::N}},
            {"adds", {Role::M, Role::U, Role::N}},
            {"subs", {Role::M, Role::U, Role::N}},
            {"muls", {Role::M, Role::U, Role::N}},
            {"divs", {Role::M, Role::U, Role::N}},
            {"ucomis", {Role::U, Role::U, Role::N}},
            {"cvtsi2s", {Role::D, Role::U, Role::N}},
            {"cvtts2si", {Role::D, Role::U, Role::N}},
            {"cvts2s", {Role::D, Role::U, Role::N}},
            {"xorps", {Role::M, Role::U, Role::N}},
            {"andps", {Role::M, Role::U, Role::N}},
            {"andnps", {Role::M, Role::U, Role::N}},
            {"orps", {Role::M, Role::U, Role::N}},
            {"movq", {Role::D, Role::U, Role::N}},
            {"movq", {Role::D, Role::U, Role::N}},
            {"movdqu", {Role::D, Role::U, Role::N}},
            {"paddd", {Role::M, Role::U, Role::N}},
            {"psubd", {Role::M, Role::U, Role::N}},
            {"pmulld", {Role::M, Role::U, Role::N}},
            {"paddq", {Role::M, Role::U, Role::N}},
            {"addps", {Role::M, Role::U, Role::N}},
            {"subps", {Role::M, Role::U, Role::N}},
            {"mulps", {Role::M, Role::U, Role::N}},
            {"divps", {Role::M, Role::U, Role::N}},
            {"addpd", {Role::M, Role::U, Role::N}},
            {"subpd", {Role::M, Role::U, Role::N}},
            {"mulpd", {Role::M, Role::U, Role::N}},
            {"divpd", {Role::M, Role::U, Role::N}},
            {"mul", {Role::U, Role::N, Role::N}},
            {"popcnt", {Role::D, Role::U, Role::N}},
            {"pxor", {Role::M, Role::U, Role::N}},
            {"pand", {Role::M, Role::U, Role::N}},
            {"por", {Role::M, Role::U, Role::N}},
            {"paddb", {Role::M, Role::U, Role::N}},
            {"psubb", {Role::M, Role::U, Role::N}},
            {"pminub", {Role::M, Role::U, Role::N}},
            {"pcmpeqb", {Role::M, Role::U, Role::N}},
            {"psadbw", {Role::M, Role::U, Role::N}},
            {"pslld", {Role::M, Role::U, Role::N}},
            {"psrld", {Role::M, Role::U, Role::N}},
            {"psllq", {Role::M, Role::U, Role::N}},
            {"psrlq", {Role::M, Role::U, Role::N}},
            {"psrldq", {Role::M, Role::U, Role::N}},
            {"pshufd", {Role::D, Role::U, Role::U}},
            {"punpcklbw", {Role::M, Role::U, Role::N}},
            {"punpcklwd", {Role::M, Role::U, Role::N}},
            {"punpckldq", {Role::M, Role::U, Role::N}},
            {"punpcklqdq", {Role::M, Role::U, Role::N}},
            {"movq", {Role::D, Role::U, Role::N}},
            {"movq", {Role::U, Role::U, Role::N}},
            {"vpmovzxdq", {Role::D, Role::U, Role::N}},
            {"vpbroadcastd", {Role::D, Role::U, Role::N}},
            {"vpbroadcastb", {Role::D, Role::U, Role::N}},
            {"vextracti128", {Role::D, Role::U, Role::U}},
            {"vzeroupper", {Role::N, Role::N, Role::N}},
            {"gs_load", {Role::D, Role::U, Role::N}},
            {"pause", {Role::N, Role::N, Role::N}},
        }};

    [[nodiscard]] constexpr MOpInfo const& mop_info(MOp op) noexcept
    {
        return mop_infos[static_cast<std::size_t>(op)];
    }

    enum class OKind : std::uint8_t
    {
        None,
        Reg,
        Imm,
        Mem,
        Block,
        Sym,
    };

    enum class MBase : std::uint8_t
    {
        None,
        Reg,
        Frame,
        InArg,
        OutArg,
        Rip,
    };

    struct MOperand
    {
        OKind         kind      = OKind::None;
        MBase         base_kind = MBase::None;
        std::uint8_t  scale     = 1;
        std::uint32_t reg       = 0;
        std::uint32_t index     = noreg;
        std::int64_t  imm       = 0;
        std::uint32_t aux       = 0;
    };

    struct MInst
    {
        MOp                     op       = MOp::MOV;
        std::uint8_t            width    = 0;
        std::uint8_t            width2   = 0;
        CC                      cc       = CC::O;
        std::uint32_t           imp_uses = 0;
        std::uint32_t           imp_defs = 0;
        std::array<MOperand, 3> ops{};
    };

    [[nodiscard]] constexpr MOperand op_none() noexcept
    {
        return MOperand{};
    }

    [[nodiscard]] constexpr MOperand op_reg(std::uint32_t reg) noexcept
    {
        MOperand o{};
        o.kind = OKind::Reg;
        o.reg  = reg;
        return o;
    }

    [[nodiscard]] constexpr MOperand op_imm(std::int64_t value) noexcept
    {
        MOperand o{};
        o.kind = OKind::Imm;
        o.imm  = value;
        return o;
    }

    [[nodiscard]] constexpr MOperand op_mem_reg(
        std::uint32_t base,
        std::int64_t  disp = 0
    ) noexcept
    {
        MOperand o{};
        o.kind      = OKind::Mem;
        o.base_kind = MBase::Reg;
        o.reg       = base;
        o.scale     = 1;
        o.imm       = disp;
        return o;
    }

    [[nodiscard]] constexpr MOperand op_block(std::uint32_t block) noexcept
    {
        MOperand o{};
        o.kind = OKind::Block;
        o.aux  = block;
        return o;
    }

    [[nodiscard]] constexpr MOperand op_sym(std::uint32_t symbol) noexcept
    {
        MOperand o{};
        o.kind = OKind::Sym;
        o.aux  = symbol;
        return o;
    }

    struct ABI
    {
        std::string_view            name;
        std::array<std::uint8_t, 6> int_args{};
        std::uint8_t                int_arg_count = 0;
        std::array<std::uint8_t, 8> float_args{};
        std::uint8_t                float_arg_count        = 0;
        bool                        shared_positions       = false;
        bool                        variadic_floats_in_int = false;
        bool                        variadic_sets_al       = false;
        std::uint32_t               shadow_space           = 0;
        std::uint32_t               callee_saved           = 0;
        std::uint32_t               allocatable_gpr        = 0;
        std::uint32_t               allocatable_xmm        = 0;
    };

    inline constexpr ABI abi_win64{
        .name             = "win64",
        .int_args         = {RCX, RDX, R8, R9, 0, 0},
        .int_arg_count    = 4,
        .float_args       = {XMM0, XMM0 + 1, XMM0 + 2, XMM0 + 3, 0, 0, 0, 0},
        .float_arg_count  = 4,
        .shared_positions = true,
        .variadic_floats_in_int = true,
        .variadic_sets_al       = false,
        .shadow_space           = 32,
        .callee_saved =
            reg_mask(RBX) | reg_mask(RSI) | reg_mask(RDI) | reg_mask(R12)
            | reg_mask(R13) | reg_mask(R14) | reg_mask(R15) | reg_mask(XMM0 + 6)
            | reg_mask(XMM0 + 7) | reg_mask(XMM0 + 8) | reg_mask(XMM0 + 9)
            | reg_mask(XMM0 + 10) | reg_mask(XMM0 + 11) | reg_mask(XMM0 + 12)
            | reg_mask(XMM0 + 13) | reg_mask(XMM0 + 14) | reg_mask(XMM0 + 15),
        .allocatable_gpr = reg_mask(RAX) | reg_mask(RCX) | reg_mask(RDX)
                           | reg_mask(RBX) | reg_mask(RSI) | reg_mask(RDI)
                           | reg_mask(R8) | reg_mask(R9) | reg_mask(R12)
                           | reg_mask(R13) | reg_mask(R14) | reg_mask(R15),
        .allocatable_xmm = 0x3FFFu,
    };

    inline constexpr ABI abi_sysv{
        .name          = "sysv_amd64",
        .int_args      = {RDI, RSI, RDX, RCX, R8, R9},
        .int_arg_count = 6,
        .float_args =
            {XMM0,
             XMM0 + 1,
             XMM0 + 2,
             XMM0 + 3,
             XMM0 + 4,
             XMM0 + 5,
             XMM0 + 6,
             XMM0 + 7},
        .float_arg_count        = 8,
        .shared_positions       = false,
        .variadic_floats_in_int = false,
        .variadic_sets_al       = true,
        .shadow_space           = 0,
        .callee_saved           = reg_mask(RBX) | reg_mask(R12) | reg_mask(R13)
                                  | reg_mask(R14) | reg_mask(R15),
        .allocatable_gpr = reg_mask(RAX) | reg_mask(RCX) | reg_mask(RDX)
                           | reg_mask(RBX) | reg_mask(RSI) | reg_mask(RDI)
                           | reg_mask(R8) | reg_mask(R9) | reg_mask(R12)
                           | reg_mask(R13) | reg_mask(R14) | reg_mask(R15),
        .allocatable_xmm = 0x3FFFu,
    };

    struct ArgLoc
    {
        std::int32_t  reg          = -1;
        std::int32_t  mirror_reg   = -1;
        std::uint32_t stack_offset = 0;
    };

    [[nodiscard]] inline std::uint32_t abi_assign(
        ABI const&            abi,
        std::span<Type const> types,
        bool                  variadic_call,
        std::span<ArgLoc>     locations
    ) noexcept
    {
        std::uint32_t int_used   = 0;
        std::uint32_t float_used = 0;
        std::uint32_t stack      = 0;
        for (std::uint32_t i = 0; i < types.size(); ++i)
        {
            bool const          flt = is_float(types[i]);
            ArgLoc&             loc = locations[i];
            std::uint32_t const slot =
                abi.shared_positions ? i : (flt ? float_used : int_used);
            std::uint32_t const limit =
                flt ? abi.float_arg_count : abi.int_arg_count;
            loc.reg          = -1;
            loc.mirror_reg   = -1;
            loc.stack_offset = 0;
            if (slot < limit)
            {
                loc.reg = flt ? abi.float_args[slot] : abi.int_args[slot];
                if (flt && variadic_call && abi.variadic_floats_in_int
                    && slot < abi.int_arg_count)
                {
                    loc.mirror_reg = abi.int_args[slot];
                }
                if (flt)
                {
                    ++float_used;
                }
                else
                {
                    ++int_used;
                }
            }
            else
            {
                loc.stack_offset = stack;
                stack += 8u;
            }
        }
        return stack;
    }

    struct MBlock
    {
        std::vector<MInst>           insts;
        std::array<std::uint32_t, 2> succs{};
        std::uint32_t                succ_count = 0;
        std::uint32_t                loop_depth = 0;
    };

    struct Slot
    {
        std::uint32_t size   = 0;
        std::uint32_t align  = 1;
        std::int32_t  offset = 0;
    };

    struct VReg
    {
        bool          is_xmm     = false;
        bool          is_ymm     = false;
        std::int32_t  assigned   = -1;
        std::int32_t  spill_slot = -1;
        std::uint32_t start      = 0;
        std::uint32_t end        = 0;
        std::uint32_t hint       = noreg;
    };

    struct MFunc
    {
        SymbolId                   symbol = invalid_id;
        ABI const*                 abi    = &abi_win64;
        std::vector<MBlock>        blocks;
        std::vector<std::uint32_t> layout;
        std::vector<VReg>          vregs;
        std::vector<Slot>          slots;
        std::uint32_t              max_outgoing       = 0;
        std::uint32_t              used_callee_saved  = 0;
        std::uint32_t              frame_size         = 0;
        std::uint32_t              pushed_bytes       = 0;
        std::uint32_t              frame_align        = 0;
        bool                       has_dynamic_alloca = false;
        bool                       has_calls          = false;
        bool                       uses_ymm           = false;

        MFunc() = default;

        MFunc(SymbolId sym, ABI const* a) noexcept
            : symbol(sym)
            , abi(a)
        {}

        [[nodiscard]] std::uint32_t new_block()
        {
            auto const id = static_cast<std::uint32_t>(blocks.size());
            blocks.emplace_back();
            return id;
        }

        [[nodiscard]] std::uint32_t new_vreg(bool xmm, bool ymm = false)
        {
            auto const id = static_cast<std::uint32_t>(vregs.size());
            VReg       v{};
            v.is_xmm = xmm || ymm;
            v.is_ymm = ymm;
            if (ymm)
            {
                uses_ymm = true;
            }
            vregs.push_back(v);
            return vreg_base + id;
        }

        [[nodiscard]] std::uint32_t new_slot(
            std::uint32_t size,
            std::uint32_t align
        )
        {
            auto const id = static_cast<std::uint32_t>(slots.size());
            slots.push_back(Slot{size, align, 0});
            return id;
        }
    };

    struct X64Options
    {
        ABI const*    abi         = &abi_win64;
        std::uint32_t opt_level   = 1;
        CpuTarget     cpu         = CpuTarget::Generic;
        bool          no_red_zone = false;
    };

    struct X64Context
    {
        Module*    module = nullptr;
        MCModule*  mc     = nullptr;
        X64Options options{};
        Diag*      diag = nullptr;
    };

    struct RelocNote
    {
        RelocKind     kind   = RelocKind::Abs64;
        std::uint32_t offset = 0;
        std::uint32_t symbol = invalid_id;
        std::int64_t  addend = 0;
    };

    struct EncodedInst
    {
        std::array<std::uint8_t, 16> bytes{};
        std::uint8_t                 length    = 0;
        bool                         has_reloc = false;
        RelocNote                    reloc{};
    };

}  // namespace light::codegen::x64
