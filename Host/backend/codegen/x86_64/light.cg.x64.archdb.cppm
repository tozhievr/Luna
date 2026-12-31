// Auto-generated from D:\Projects\archdb\archdb.db (uops.info + x86-64 ISA).
// Do not edit by hand; regenerate via tools/generate_archdb_tables.py.
export module light.cg.x64.archdb;

import std;

export namespace light::codegen::x64
{
    enum class CpuTarget : std::uint8_t
    {
        Skylake,
        IceLake,
        AlderLake,
        Zen3,
        Zen4,
        Zen5,
        Count,
        Generic = Skylake,
    };

    struct CpuProfile
    {
        std::string_view name;
        std::uint16_t    max_vec_bits;
        std::uint8_t     gpr_count;
        std::uint8_t     xmm_count;
        bool             has_sse2;
        bool             has_avx2;
        bool             has_avx512;
        bool             has_bmi2;
        bool             has_fma;
        std::uint8_t     issue_width;
        std::uint16_t    unroll_uop_budget;
        std::uint16_t    inline_cost_threshold;
    };

    struct InstCost
    {
        std::uint16_t latency_x100;  // cycles * 100
        std::uint16_t tp_x100;       // reciprocal throughput * 100
        std::uint8_t  uops;
        std::uint8_t  code_size;
        bool          macro_fusible;
        bool          zero_idiom;
    };

    inline constexpr std::size_t archdb_cpu_count = 6;
    inline constexpr std::size_t archdb_op_count  = 66;

    inline constexpr std::array<CpuProfile, archdb_cpu_count> cpu_profiles{{
        {"SKL", 256u, 16u, 16u, true, true, false, true, true, 4u, 48u, 35u},
        {"ICL", 512u, 16u, 32u, true, true, true, true, true, 5u, 64u, 45u},
        {"ADL-P", 256u, 16u, 16u, true, true, false, true, true, 6u, 72u, 50u},
        {"ZEN3", 256u, 16u, 16u, true, true, false, true, true, 6u, 64u, 45u},
        {"ZEN4", 512u, 16u, 32u, true, true, true, true, true, 6u, 80u, 55u},
        {"ZEN5", 512u, 16u, 32u, true, true, true, true, true, 8u, 96u, 60u},
    }};

    inline constexpr std::
        array<std::array<InstCost, archdb_op_count>, archdb_cpu_count>
            archdb_costs{{
                // Skylake (SKL)
                {{
                    {100u, 25u, 1u, 3u, false, false},     // MOV
                    {100u, 25u, 1u, 3u, false, false},     // MOVZX
                    {100u, 25u, 1u, 3u, false, false},     // MOVSX
                    {100u, 50u, 1u, 4u, false, false},     // LEA
                    {100u, 25u, 1u, 3u, false, false},     // ADD
                    {100u, 25u, 1u, 3u, false, true},      // SUB
                    {100u, 25u, 1u, 3u, false, false},     // AND
                    {100u, 25u, 1u, 3u, false, false},     // OR
                    {100u, 25u, 1u, 3u, false, true},      // XOR
                    {100u, 25u, 1u, 3u, false, false},     // CMP
                    {100u, 25u, 1u, 3u, false, false},     // TEST
                    {100u, 100u, 1u, 4u, false, false},    // IMUL2
                    {100u, 100u, 1u, 4u, false, false},    // IMUL3
                    {100u, 25u, 1u, 3u, false, false},     // NEG
                    {100u, 25u, 1u, 3u, false, false},     // NOT
                    {100u, 50u, 1u, 3u, false, false},     // SHL
                    {100u, 50u, 1u, 3u, false, false},     // SHR
                    {100u, 50u, 1u, 3u, false, false},     // SAR
                    {2100u, 600u, 10u, 3u, false, false},  // IDIV
                    {2100u, 600u, 10u, 3u, false, false},  // DIV
                    {100u, 100u, 1u, 2u, false, false},    // CDQ
                    {100u, 50u, 1u, 3u, false, false},     // SETCC
                    {100u, 50u, 1u, 4u, false, false},     // CMOVCC
                    {100u, 194u, 1u, 2u, false, false},    // JMP
                    {100u, 100u, 1u, 2u, false, false},    // JCC
                    {300u, 318u, 3u, 5u, false, false},    // CALL
                    {300u, 1045u, 8u, 1u, false, false},   // RET
                    {1000u, 1000u, 4u, 2u, false, false},  // UD2
                    {100u, 100u, 3u, 3u, false, false},    // XCHG
                    {100u, 100u, 3u, 4u, false, false},    // XADD
                    {100u, 500u, 5u, 4u, false, false},    // CMPXCHG
                    {3000u, 3300u, 2u, 3u, false, false},  // MFENCE
                    {200u, 100u, 2u, 1u, false, false},    // PUSH
                    {100u, 50u, 1u, 1u, false, false},     // POP
                    {1000u, 400u, 5u, 2u, false, false},   // REP_MOVSB
                    {1000u, 100u, 3u, 2u, false, false},   // REP_STOSB
                    {100u, 400u, 5u, 4u, false, false},    // MOVS
                    {100u, 33u, 1u, 3u, false, false},     // MOVAPS
                    {100u, 50u, 1u, 3u, false, false},     // MOVUPS
                    {400u, 50u, 1u, 4u, false, false},     // ADDS
                    {400u, 50u, 1u, 4u, false, false},     // SUBS
                    {400u, 50u, 1u, 4u, false, false},     // MULS
                    {1300u, 403u, 1u, 4u, false, false},   // DIVS
                    {300u, 100u, 1u, 4u, false, false},    // UCOMIS
                    {400u, 100u, 2u, 4u, false, false},    // CVTSI2S
                    {700u, 100u, 2u, 4u, false, false},    // CVTTS2SI
                    {400u, 100u, 2u, 4u, false, false},    // CVTS2S
                    {100u, 33u, 1u, 3u, false, true},      // XORPS
                    {100u, 33u, 1u, 3u, false, false},     // ANDPS
                    {100u, 33u, 1u, 3u, false, false},     // ANDNPS
                    {100u, 33u, 1u, 3u, false, false},     // ORPS
                    {300u, 100u, 1u, 4u, false, false},    // MOVQ_XG
                    {300u, 100u, 1u, 4u, false, false},    // MOVQ_GX
                    {100u, 50u, 1u, 4u, false, false},     // MOVDQU
                    {100u, 33u, 1u, 4u, false, false},     // PADDD
                    {100u, 33u, 1u, 4u, false, true},      // PSUBD
                    {1000u, 122u, 2u, 5u, false, false},   // PMULLD
                    {100u, 33u, 1u, 4u, false, false},     // PADDQ
                    {400u, 50u, 1u, 3u, false, false},     // ADDPS
                    {400u, 50u, 1u, 3u, false, false},     // SUBPS
                    {400u, 50u, 1u, 3u, false, false},     // MULPS
                    {1100u, 303u, 1u, 3u, false, false},   // DIVPS
                    {400u, 50u, 1u, 4u, false, false},     // ADDPD
                    {400u, 50u, 1u, 4u, false, false},     // SUBPD
                    {400u, 50u, 1u, 4u, false, false},     // MULPD
                    {1300u, 403u, 1u, 4u, false, false},   // DIVPD
                }},
                // IceLake (ICL)
                {{
                    {100u, 31u, 1u, 3u, false, false},     // MOV
                    {100u, 25u, 1u, 3u, false, false},     // MOVZX
                    {100u, 25u, 1u, 3u, false, false},     // MOVSX
                    {100u, 25u, 1u, 4u, false, false},     // LEA
                    {100u, 25u, 1u, 3u, false, false},     // ADD
                    {100u, 25u, 1u, 3u, false, true},      // SUB
                    {100u, 25u, 1u, 3u, false, false},     // AND
                    {100u, 25u, 1u, 3u, false, false},     // OR
                    {100u, 25u, 1u, 3u, false, true},      // XOR
                    {100u, 25u, 1u, 3u, false, false},     // CMP
                    {100u, 25u, 1u, 3u, false, false},     // TEST
                    {100u, 100u, 1u, 4u, false, false},    // IMUL2
                    {100u, 100u, 1u, 4u, false, false},    // IMUL3
                    {100u, 25u, 1u, 3u, false, false},     // NEG
                    {100u, 25u, 1u, 3u, false, false},     // NOT
                    {100u, 50u, 1u, 3u, false, false},     // SHL
                    {100u, 50u, 1u, 3u, false, false},     // SHR
                    {100u, 50u, 1u, 3u, false, false},     // SAR
                    {1000u, 600u, 4u, 3u, false, false},   // IDIV
                    {1000u, 603u, 4u, 3u, false, false},   // DIV
                    {100u, 100u, 1u, 2u, false, false},    // CDQ
                    {100u, 50u, 1u, 3u, false, false},     // SETCC
                    {100u, 50u, 1u, 4u, false, false},     // CMOVCC
                    {100u, 195u, 1u, 2u, false, false},    // JMP
                    {100u, 100u, 1u, 2u, false, false},    // JCC
                    {300u, 223u, 3u, 5u, false, false},    // CALL
                    {300u, 3806u, 6u, 1u, false, false},   // RET
                    {1000u, 1000u, 4u, 2u, false, false},  // UD2
                    {100u, 100u, 3u, 3u, false, false},    // XCHG
                    {100u, 100u, 3u, 4u, false, false},    // XADD
                    {100u, 500u, 5u, 4u, false, false},    // CMPXCHG
                    {3000u, 3620u, 2u, 3u, false, false},  // MFENCE
                    {500u, 50u, 2u, 1u, false, false},     // PUSH
                    {100u, 50u, 1u, 1u, false, false},     // POP
                    {1000u, 400u, 5u, 2u, false, false},   // REP_MOVSB
                    {100u, 100u, 3u, 2u, false, false},    // REP_STOSB
                    {100u, 400u, 5u, 4u, false, false},    // MOVS
                    {100u, 33u, 1u, 3u, false, false},     // MOVAPS
                    {100u, 50u, 1u, 3u, false, false},     // MOVUPS
                    {400u, 50u, 1u, 4u, false, false},     // ADDS
                    {400u, 52u, 1u, 4u, false, false},     // SUBS
                    {400u, 50u, 1u, 4u, false, false},     // MULS
                    {1300u, 400u, 1u, 4u, false, false},   // DIVS
                    {300u, 100u, 1u, 4u, false, false},    // UCOMIS
                    {400u, 100u, 2u, 4u, false, false},    // CVTSI2S
                    {700u, 100u, 2u, 4u, false, false},    // CVTTS2SI
                    {400u, 100u, 2u, 4u, false, false},    // CVTS2S
                    {100u, 33u, 1u, 3u, false, true},      // XORPS
                    {100u, 33u, 1u, 3u, false, false},     // ANDPS
                    {100u, 33u, 1u, 3u, false, false},     // ANDNPS
                    {100u, 33u, 1u, 3u, false, false},     // ORPS
                    {300u, 100u, 1u, 4u, false, false},    // MOVQ_XG
                    {300u, 100u, 1u, 4u, false, false},    // MOVQ_GX
                    {100u, 50u, 1u, 4u, false, false},     // MOVDQU
                    {100u, 33u, 1u, 4u, false, false},     // PADDD
                    {100u, 33u, 1u, 4u, false, true},      // PSUBD
                    {1000u, 115u, 2u, 5u, false, false},   // PMULLD
                    {100u, 33u, 1u, 4u, false, false},     // PADDQ
                    {400u, 50u, 1u, 3u, false, false},     // ADDPS
                    {400u, 50u, 1u, 3u, false, false},     // SUBPS
                    {400u, 52u, 1u, 3u, false, false},     // MULPS
                    {1100u, 300u, 1u, 3u, false, false},   // DIVPS
                    {400u, 50u, 1u, 4u, false, false},     // ADDPD
                    {400u, 50u, 1u, 4u, false, false},     // SUBPD
                    {400u, 50u, 1u, 4u, false, false},     // MULPD
                    {1300u, 400u, 1u, 4u, false, false},   // DIVPD
                }},
                // AlderLake (ADL-P)
                {{
                    {100u, 20u, 1u, 3u, false, false},     // MOV
                    {100u, 20u, 1u, 3u, false, false},     // MOVZX
                    {100u, 33u, 1u, 3u, false, false},     // MOVSX
                    {100u, 17u, 1u, 4u, false, false},     // LEA
                    {100u, 20u, 1u, 3u, false, false},     // ADD
                    {100u, 20u, 1u, 3u, false, true},      // SUB
                    {100u, 20u, 1u, 3u, false, false},     // AND
                    {100u, 20u, 1u, 3u, false, false},     // OR
                    {100u, 20u, 1u, 3u, false, true},      // XOR
                    {100u, 20u, 1u, 3u, false, false},     // CMP
                    {100u, 20u, 1u, 3u, false, false},     // TEST
                    {100u, 100u, 1u, 4u, false, false},    // IMUL2
                    {100u, 100u, 1u, 4u, false, false},    // IMUL3
                    {100u, 20u, 1u, 3u, false, false},     // NEG
                    {100u, 20u, 1u, 3u, false, false},     // NOT
                    {100u, 50u, 1u, 3u, false, false},     // SHL
                    {100u, 50u, 1u, 3u, false, false},     // SHR
                    {100u, 50u, 1u, 3u, false, false},     // SAR
                    {1000u, 600u, 2u, 3u, false, false},   // IDIV
                    {1000u, 600u, 2u, 3u, false, false},   // DIV
                    {100u, 100u, 1u, 2u, false, false},    // CDQ
                    {100u, 50u, 1u, 3u, false, false},     // SETCC
                    {100u, 50u, 1u, 4u, false, false},     // CMOVCC
                    {100u, 175u, 1u, 2u, false, false},    // JMP
                    {100u, 100u, 1u, 2u, false, false},    // JCC
                    {300u, 211u, 3u, 5u, false, false},    // CALL
                    {300u, 225u, 2u, 1u, false, false},    // RET
                    {1000u, 1000u, 4u, 2u, false, false},  // UD2
                    {100u, 96u, 3u, 3u, false, false},     // XCHG
                    {100u, 96u, 3u, 4u, false, false},     // XADD
                    {100u, 480u, 5u, 4u, false, false},    // CMPXCHG
                    {3000u, 3800u, 2u, 3u, false, false},  // MFENCE
                    {500u, 50u, 2u, 1u, false, false},     // PUSH
                    {100u, 33u, 1u, 1u, false, false},     // POP
                    {1000u, 390u, 7u, 2u, false, false},   // REP_MOVSB
                    {100u, 200u, 4u, 2u, false, false},    // REP_STOSB
                    {100u, 390u, 7u, 4u, false, false},    // MOVS
                    {100u, 33u, 1u, 3u, false, false},     // MOVAPS
                    {100u, 50u, 1u, 3u, false, false},     // MOVUPS
                    {200u, 50u, 1u, 4u, false, false},     // ADDS
                    {200u, 50u, 1u, 4u, false, false},     // SUBS
                    {400u, 50u, 1u, 4u, false, false},     // MULS
                    {1300u, 400u, 1u, 4u, false, false},   // DIVS
                    {300u, 100u, 1u, 4u, false, false},    // UCOMIS
                    {400u, 100u, 2u, 4u, false, false},    // CVTSI2S
                    {700u, 100u, 2u, 4u, false, false},    // CVTTS2SI
                    {400u, 100u, 2u, 4u, false, false},    // CVTS2S
                    {100u, 33u, 1u, 3u, false, true},      // XORPS
                    {100u, 33u, 1u, 3u, false, false},     // ANDPS
                    {100u, 33u, 1u, 3u, false, false},     // ANDNPS
                    {100u, 33u, 1u, 3u, false, false},     // ORPS
                    {300u, 100u, 1u, 4u, false, false},    // MOVQ_XG
                    {300u, 100u, 1u, 4u, false, false},    // MOVQ_GX
                    {100u, 50u, 1u, 4u, false, false},     // MOVDQU
                    {100u, 33u, 1u, 4u, false, false},     // PADDD
                    {100u, 33u, 1u, 4u, false, true},      // PSUBD
                    {1000u, 107u, 2u, 5u, false, false},   // PMULLD
                    {100u, 33u, 1u, 4u, false, false},     // PADDQ
                    {200u, 50u, 1u, 3u, false, false},     // ADDPS
                    {200u, 50u, 1u, 3u, false, false},     // SUBPS
                    {400u, 50u, 1u, 3u, false, false},     // MULPS
                    {1100u, 300u, 1u, 3u, false, false},   // DIVPS
                    {200u, 50u, 1u, 4u, false, false},     // ADDPD
                    {200u, 50u, 1u, 4u, false, false},     // SUBPD
                    {400u, 50u, 1u, 4u, false, false},     // MULPD
                    {1300u, 400u, 1u, 4u, false, false},   // DIVPD
                }},
                // Zen3 (ZEN3)
                {{
                    {100u, 25u, 1u, 3u, false, false},     // MOV
                    {100u, 25u, 1u, 3u, false, false},     // MOVZX
                    {100u, 25u, 1u, 3u, false, false},     // MOVSX
                    {100u, 25u, 1u, 4u, false, false},     // LEA
                    {100u, 25u, 1u, 3u, false, false},     // ADD
                    {100u, 25u, 1u, 3u, false, true},      // SUB
                    {100u, 25u, 1u, 3u, false, false},     // AND
                    {100u, 25u, 1u, 3u, false, false},     // OR
                    {100u, 25u, 1u, 3u, false, true},      // XOR
                    {100u, 25u, 1u, 3u, false, false},     // CMP
                    {100u, 25u, 1u, 3u, false, false},     // TEST
                    {200u, 100u, 1u, 4u, false, false},    // IMUL2
                    {200u, 100u, 1u, 4u, false, false},    // IMUL3
                    {100u, 25u, 1u, 3u, false, false},     // NEG
                    {100u, 25u, 1u, 3u, false, false},     // NOT
                    {100u, 50u, 1u, 3u, false, false},     // SHL
                    {100u, 50u, 1u, 3u, false, false},     // SHR
                    {100u, 50u, 1u, 3u, false, false},     // SAR
                    {1000u, 400u, 2u, 3u, false, false},   // IDIV
                    {1000u, 400u, 2u, 3u, false, false},   // DIV
                    {100u, 50u, 1u, 2u, false, false},     // CDQ
                    {100u, 50u, 1u, 3u, false, false},     // SETCC
                    {100u, 50u, 1u, 4u, false, false},     // CMOVCC
                    {100u, 267u, 1u, 2u, false, false},    // JMP
                    {100u, 100u, 1u, 2u, false, false},    // JCC
                    {300u, 972u, 2u, 5u, false, false},    // CALL
                    {300u, 1952u, 3u, 1u, false, false},   // RET
                    {1000u, 1000u, 4u, 2u, false, false},  // UD2
                    {100u, 33u, 2u, 3u, false, false},     // XCHG
                    {100u, 33u, 2u, 4u, false, false},     // XADD
                    {200u, 200u, 3u, 4u, false, false},    // CMPXCHG
                    {3000u, 6094u, 6u, 3u, false, false},  // MFENCE
                    {600u, 50u, 1u, 1u, false, false},     // PUSH
                    {100u, 33u, 1u, 1u, false, false},     // POP
                    {1000u, 300u, 5u, 2u, false, false},   // REP_MOVSB
                    {100u, 300u, 3u, 2u, false, false},    // REP_STOSB
                    {100u, 300u, 5u, 4u, false, false},    // MOVS
                    {100u, 33u, 1u, 3u, false, false},     // MOVAPS
                    {100u, 50u, 1u, 3u, false, false},     // MOVUPS
                    {300u, 50u, 1u, 4u, false, false},     // ADDS
                    {300u, 50u, 1u, 4u, false, false},     // SUBS
                    {300u, 50u, 1u, 4u, false, false},     // MULS
                    {1300u, 450u, 1u, 4u, false, false},   // DIVS
                    {700u, 100u, 2u, 4u, false, false},    // UCOMIS
                    {300u, 100u, 2u, 4u, false, false},    // CVTSI2S
                    {900u, 100u, 2u, 4u, false, false},    // CVTTS2SI
                    {300u, 50u, 1u, 4u, false, false},     // CVTS2S
                    {100u, 25u, 1u, 3u, false, true},      // XORPS
                    {100u, 25u, 1u, 3u, false, false},     // ANDPS
                    {100u, 25u, 1u, 3u, false, true},      // ANDNPS
                    {100u, 25u, 1u, 3u, false, false},     // ORPS
                    {500u, 100u, 1u, 4u, false, false},    // MOVQ_XG
                    {500u, 100u, 1u, 4u, false, false},    // MOVQ_GX
                    {100u, 50u, 1u, 4u, false, false},     // MOVDQU
                    {100u, 25u, 1u, 4u, false, false},     // PADDD
                    {100u, 25u, 1u, 4u, false, true},      // PSUBD
                    {300u, 50u, 1u, 5u, false, false},     // PMULLD
                    {100u, 25u, 1u, 4u, false, false},     // PADDQ
                    {300u, 50u, 1u, 3u, false, false},     // ADDPS
                    {300u, 50u, 1u, 3u, false, false},     // SUBPS
                    {300u, 50u, 1u, 3u, false, false},     // MULPS
                    {1000u, 350u, 1u, 3u, false, false},   // DIVPS
                    {300u, 50u, 1u, 4u, false, false},     // ADDPD
                    {300u, 50u, 1u, 4u, false, false},     // SUBPD
                    {300u, 50u, 1u, 4u, false, false},     // MULPD
                    {1300u, 450u, 1u, 4u, false, false},   // DIVPD
                }},
                // Zen4 (ZEN4)
                {{
                    {100u, 25u, 1u, 3u, false, false},     // MOV
                    {100u, 25u, 1u, 3u, false, false},     // MOVZX
                    {100u, 25u, 1u, 3u, false, false},     // MOVSX
                    {100u, 25u, 1u, 4u, false, false},     // LEA
                    {100u, 25u, 1u, 3u, false, false},     // ADD
                    {100u, 25u, 1u, 3u, false, true},      // SUB
                    {100u, 25u, 1u, 3u, false, false},     // AND
                    {100u, 25u, 1u, 3u, false, false},     // OR
                    {100u, 25u, 1u, 3u, false, true},      // XOR
                    {100u, 25u, 1u, 3u, false, false},     // CMP
                    {100u, 25u, 1u, 3u, false, false},     // TEST
                    {200u, 100u, 1u, 4u, false, false},    // IMUL2
                    {200u, 100u, 1u, 4u, false, false},    // IMUL3
                    {100u, 25u, 1u, 3u, false, false},     // NEG
                    {100u, 25u, 1u, 3u, false, false},     // NOT
                    {100u, 50u, 1u, 3u, false, false},     // SHL
                    {100u, 50u, 1u, 3u, false, false},     // SHR
                    {100u, 50u, 1u, 3u, false, false},     // SAR
                    {1000u, 400u, 2u, 3u, false, false},   // IDIV
                    {1000u, 400u, 2u, 3u, false, false},   // DIV
                    {100u, 50u, 1u, 2u, false, false},     // CDQ
                    {100u, 50u, 1u, 3u, false, false},     // SETCC
                    {100u, 50u, 1u, 4u, false, false},     // CMOVCC
                    {100u, 105u, 1u, 2u, false, false},    // JMP
                    {100u, 100u, 1u, 2u, false, false},    // JCC
                    {300u, 1722u, 2u, 5u, false, false},   // CALL
                    {300u, 1638u, 3u, 1u, false, false},   // RET
                    {1000u, 1000u, 4u, 2u, false, false},  // UD2
                    {100u, 33u, 2u, 3u, false, false},     // XCHG
                    {100u, 33u, 2u, 4u, false, false},     // XADD
                    {200u, 200u, 3u, 4u, false, false},    // CMPXCHG
                    {3000u, 5870u, 6u, 3u, false, false},  // MFENCE
                    {600u, 50u, 1u, 1u, false, false},     // PUSH
                    {100u, 33u, 1u, 1u, false, false},     // POP
                    {1000u, 300u, 5u, 2u, false, false},   // REP_MOVSB
                    {1000u, 300u, 3u, 2u, false, false},   // REP_STOSB
                    {100u, 300u, 5u, 4u, false, false},    // MOVS
                    {100u, 33u, 1u, 3u, false, false},     // MOVAPS
                    {100u, 50u, 1u, 3u, false, false},     // MOVUPS
                    {300u, 50u, 1u, 4u, false, false},     // ADDS
                    {300u, 50u, 1u, 4u, false, false},     // SUBS
                    {300u, 50u, 1u, 4u, false, false},     // MULS
                    {1300u, 500u, 1u, 4u, false, false},   // DIVS
                    {700u, 100u, 2u, 4u, false, false},    // UCOMIS
                    {300u, 142u, 2u, 4u, false, false},    // CVTSI2S
                    {900u, 100u, 2u, 4u, false, false},    // CVTTS2SI
                    {300u, 50u, 1u, 4u, false, false},     // CVTS2S
                    {100u, 25u, 1u, 3u, false, true},      // XORPS
                    {100u, 25u, 1u, 3u, false, false},     // ANDPS
                    {100u, 25u, 1u, 3u, false, true},      // ANDNPS
                    {100u, 25u, 1u, 3u, false, false},     // ORPS
                    {600u, 100u, 1u, 4u, false, false},    // MOVQ_XG
                    {600u, 100u, 1u, 4u, false, false},    // MOVQ_GX
                    {100u, 50u, 1u, 4u, false, false},     // MOVDQU
                    {100u, 25u, 1u, 4u, false, false},     // PADDD
                    {100u, 25u, 1u, 4u, false, true},      // PSUBD
                    {300u, 50u, 1u, 5u, false, false},     // PMULLD
                    {100u, 25u, 1u, 4u, false, false},     // PADDQ
                    {300u, 50u, 1u, 3u, false, false},     // ADDPS
                    {300u, 50u, 1u, 3u, false, false},     // SUBPS
                    {300u, 50u, 1u, 3u, false, false},     // MULPS
                    {1100u, 300u, 1u, 3u, false, false},   // DIVPS
                    {300u, 50u, 1u, 4u, false, false},     // ADDPD
                    {300u, 50u, 1u, 4u, false, false},     // SUBPD
                    {300u, 50u, 1u, 4u, false, false},     // MULPD
                    {1300u, 500u, 1u, 4u, false, false},   // DIVPD
                }},
                // Zen5 (ZEN5)
                {{
                    {100u, 25u, 1u, 3u, false, false},     // MOV
                    {100u, 25u, 1u, 3u, false, false},     // MOVZX
                    {100u, 25u, 1u, 3u, false, false},     // MOVSX
                    {100u, 25u, 1u, 4u, false, false},     // LEA
                    {100u, 25u, 1u, 3u, false, false},     // ADD
                    {100u, 25u, 1u, 3u, false, true},      // SUB
                    {100u, 23u, 1u, 3u, false, false},     // AND
                    {100u, 25u, 1u, 3u, false, false},     // OR
                    {100u, 25u, 1u, 3u, false, true},      // XOR
                    {100u, 25u, 1u, 3u, false, false},     // CMP
                    {100u, 25u, 1u, 3u, false, false},     // TEST
                    {200u, 33u, 1u, 4u, false, false},     // IMUL2
                    {200u, 33u, 1u, 4u, false, false},     // IMUL3
                    {100u, 25u, 1u, 3u, false, false},     // NEG
                    {100u, 25u, 1u, 3u, false, false},     // NOT
                    {100u, 33u, 1u, 3u, false, false},     // SHL
                    {100u, 33u, 1u, 3u, false, false},     // SHR
                    {100u, 33u, 1u, 3u, false, false},     // SAR
                    {1000u, 400u, 1u, 3u, false, false},   // IDIV
                    {1000u, 400u, 1u, 3u, false, false},   // DIV
                    {100u, 33u, 1u, 2u, false, false},     // CDQ
                    {100u, 50u, 1u, 3u, false, false},     // SETCC
                    {100u, 50u, 1u, 4u, false, false},     // CMOVCC
                    {100u, 162u, 1u, 2u, false, false},    // JMP
                    {100u, 100u, 1u, 2u, false, false},    // JCC
                    {300u, 1800u, 2u, 5u, false, false},   // CALL
                    {300u, 2367u, 1u, 1u, false, false},   // RET
                    {1000u, 1000u, 4u, 2u, false, false},  // UD2
                    {100u, 25u, 2u, 3u, false, false},     // XCHG
                    {100u, 25u, 2u, 4u, false, false},     // XADD
                    {100u, 200u, 3u, 4u, false, false},    // CMPXCHG
                    {3000u, 8222u, 6u, 3u, false, false},  // MFENCE
                    {700u, 50u, 1u, 1u, false, false},     // PUSH
                    {100u, 25u, 1u, 1u, false, false},     // POP
                    {1000u, 300u, 5u, 2u, false, false},   // REP_MOVSB
                    {1000u, 300u, 3u, 2u, false, false},   // REP_STOSB
                    {100u, 300u, 5u, 4u, false, false},    // MOVS
                    {100u, 33u, 1u, 3u, false, false},     // MOVAPS
                    {100u, 50u, 1u, 3u, false, false},     // MOVUPS
                    {200u, 50u, 1u, 4u, false, false},     // ADDS
                    {200u, 50u, 1u, 4u, false, false},     // SUBS
                    {300u, 50u, 1u, 4u, false, false},     // MULS
                    {1200u, 400u, 1u, 4u, false, false},   // DIVS
                    {900u, 50u, 2u, 4u, false, false},     // UCOMIS
                    {300u, 100u, 2u, 4u, false, false},    // CVTSI2S
                    {1000u, 50u, 2u, 4u, false, false},    // CVTTS2SI
                    {200u, 50u, 1u, 4u, false, false},     // CVTS2S
                    {100u, 25u, 1u, 3u, false, true},      // XORPS
                    {100u, 25u, 1u, 3u, false, false},     // ANDPS
                    {100u, 25u, 1u, 3u, false, true},      // ANDNPS
                    {100u, 25u, 1u, 3u, false, false},     // ORPS
                    {700u, 50u, 1u, 4u, false, false},     // MOVQ_XG
                    {700u, 50u, 1u, 4u, false, false},     // MOVQ_GX
                    {100u, 50u, 1u, 4u, false, false},     // MOVDQU
                    {100u, 27u, 1u, 4u, false, false},     // PADDD
                    {100u, 25u, 1u, 4u, false, true},      // PSUBD
                    {300u, 50u, 1u, 5u, false, false},     // PMULLD
                    {100u, 25u, 1u, 4u, false, false},     // PADDQ
                    {200u, 50u, 1u, 3u, false, false},     // ADDPS
                    {200u, 50u, 1u, 3u, false, false},     // SUBPS
                    {200u, 50u, 1u, 3u, false, false},     // MULPS
                    {1000u, 250u, 1u, 3u, false, false},   // DIVPS
                    {200u, 50u, 1u, 4u, false, false},     // ADDPD
                    {200u, 50u, 1u, 4u, false, false},     // SUBPD
                    {200u, 50u, 1u, 4u, false, false},     // MULPD
                    {1300u, 400u, 1u, 4u, false, false},   // DIVPD
                }},
            }};

    [[nodiscard]] constexpr CpuProfile const& cpu_profile(
        CpuTarget cpu = CpuTarget::Generic
    ) noexcept
    {
        auto const idx = static_cast<std::size_t>(cpu);
        return cpu_profiles[idx < archdb_cpu_count ? idx : 0u];
    }

    [[nodiscard]] constexpr InstCost inst_cost(
        std::size_t op_index,
        CpuTarget   cpu = CpuTarget::Generic
    ) noexcept
    {
        auto const ci = static_cast<std::size_t>(cpu);
        auto const c  = ci < archdb_cpu_count ? ci : 0u;
        return op_index < archdb_op_count
                   ? archdb_costs[c][op_index]
                   : InstCost{100u, 50u, 1u, 3u, false, false};
    }

}  // namespace light::codegen::x64
