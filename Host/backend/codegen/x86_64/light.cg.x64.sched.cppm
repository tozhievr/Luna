export module light.cg.x64.sched;

import std;
import light.cg.x64;
import light.cg.x64.archdb;

export namespace light::codegen::x64
{
    namespace detail
    {
        [[nodiscard]] constexpr bool sched_reads_flags(MOp op) noexcept
        {
            return op == MOp::JCC || op == MOp::SETCC || op == MOp::CMOVCC;
        }

        [[nodiscard]] constexpr bool sched_writes_flags(MOp op) noexcept
        {
            switch (op)
            {
                case MOp::ADD:
                case MOp::SUB:
                case MOp::AND:
                case MOp::OR:
                case MOp::XOR:
                case MOp::CMP:
                case MOp::TEST:
                case MOp::IMUL2:
                case MOp::IMUL3:
                case MOp::NEG:
                case MOp::SHL:
                case MOp::SHR:
                case MOp::SAR:
                case MOp::IDIV:
                case MOp::DIV:
                case MOp::XADD:
                case MOp::CMPXCHG:
                case MOp::UCOMIS:
                    return true;
                default:
                    return false;
            }
        }

        [[nodiscard]] inline bool sched_is_barrier(MInst const& inst) noexcept
        {
            switch (inst.op)
            {
                case MOp::CALL:
                case MOp::RET:
                case MOp::JMP:
                case MOp::JCC:
                case MOp::UD2:
                case MOp::PUSH:
                case MOp::POP:
                case MOp::XCHG:
                case MOp::XADD:
                case MOp::CMPXCHG:
                case MOp::MFENCE:
                case MOp::GS_LOAD64:
                case MOp::PAUSE:
                case MOp::REP_MOVSB:
                case MOp::REP_STOSB:
                case MOp::IDIV:
                case MOp::DIV:
                case MOp::CDQ:
                case MOp::CMP:
                case MOp::TEST:
                case MOp::UCOMIS:
                case MOp::SETCC:
                case MOp::CMOVCC:
                    return true;
                default:
                    break;
            }
            // Never reorder instructions that modify RSP or RBP (frame
            // setup/teardown).
            auto const& info = mop_info(inst.op);
            for (std::size_t k = 0; k < 3; ++k)
            {
                if ((info.roles[k] == Role::D || info.roles[k] == Role::M)
                    && inst.ops[k].kind == OKind::Reg
                    && (inst.ops[k].reg == RSP || inst.ops[k].reg == RBP))
                {
                    return true;
                }
            }
            return false;
        }

        struct SchedNode
        {
            std::uint32_t use_mask   = 0;
            std::uint32_t def_mask   = 0;
            bool          reads_mem  = false;
            bool          writes_mem = false;
            std::uint32_t latency    = 100;
            std::uint32_t height     = 0;
            std::uint32_t in_degree  = 0;
            std::uint32_t ready_at   = 0;
            bool          scheduled  = false;
        };

        struct SchedEdge
        {
            std::uint16_t to  = 0;
            std::uint16_t lat = 0;
        };

        [[nodiscard]] inline SchedNode analyze_sched_node(
            MInst const& inst,
            CpuTarget    cpu
        ) noexcept
        {
            SchedNode   node{};
            auto const& info = mop_info(inst.op);
            node.use_mask    = inst.imp_uses;
            node.def_mask    = inst.imp_defs;

            bool const is_lea = (inst.op == MOp::LEA);
            for (std::size_t k = 0; k < 3; ++k)
            {
                auto const& op   = inst.ops[k];
                Role const  role = info.roles[k];
                if (op.kind == OKind::Reg)
                {
                    if (op.reg < phys_count)
                    {
                        std::uint32_t const bit = reg_mask(op.reg);
                        if (role == Role::U || role == Role::M)
                        {
                            node.use_mask |= bit;
                        }
                        if (role == Role::D || role == Role::M)
                        {
                            node.def_mask |= bit;
                        }
                    }
                }
                else if (op.kind == OKind::Mem)
                {
                    if (op.base_kind == MBase::Reg && op.reg < phys_count)
                    {
                        node.use_mask |= reg_mask(op.reg);
                    }
                    if (op.index != noreg && op.index < phys_count)
                    {
                        node.use_mask |= reg_mask(op.index);
                    }
                    if (!is_lea)
                    {
                        if (role == Role::U || role == Role::M)
                        {
                            node.reads_mem = true;
                        }
                        if (role == Role::D || role == Role::M)
                        {
                            node.writes_mem = true;
                        }
                    }
                }
            }

            InstCost const cost =
                inst_cost(static_cast<std::size_t>(inst.op), cpu);
            std::uint32_t lat = cost.latency_x100;
            if (node.reads_mem && !node.writes_mem)
            {
                // Account for L1D load-to-use latency (~3-4 cycles).
                lat += 300u;
            }
            if (inst.op == MOp::IMUL2 || inst.op == MOp::IMUL3)
            {
                // 64-bit integer multiply has 3-cycle latency on modern x86-64.
                lat = std::max(lat, 300u);
            }
            node.latency = lat;
            return node;
        }

        [[nodiscard]] inline std::size_t schedule_region(
            std::span<MInst> region,
            CpuTarget        cpu
        )
        {
            std::size_t const n = region.size();
            if (n < 3 || n > 64)
            {
                return 0;
            }

            std::array<SchedNode, 64> nodes{};
            for (std::size_t i = 0; i < n; ++i)
            {
                nodes[i] = analyze_sched_node(region[i], cpu);
            }

            std::vector<std::vector<SchedEdge>> succ(n);
            for (std::size_t i = 0; i < n; ++i)
            {
                for (std::size_t j = i + 1; j < n; ++j)
                {
                    bool          has_dep = false;
                    std::uint16_t dep_lat = 0;

                    // Register RAW (true data dependency).
                    if ((nodes[i].def_mask & nodes[j].use_mask) != 0u)
                    {
                        has_dep = true;
                        dep_lat = std::max<std::uint16_t>(
                            dep_lat,
                            static_cast<std::uint16_t>(std::min<std::uint32_t>(
                                nodes[i].latency,
                                60'000u
                            ))
                        );
                    }
                    // Register WAR (anti-dependency).
                    if ((nodes[i].use_mask & nodes[j].def_mask) != 0u)
                    {
                        has_dep = true;
                    }
                    // Register WAW (output dependency).
                    if ((nodes[i].def_mask & nodes[j].def_mask) != 0u)
                    {
                        has_dep = true;
                        dep_lat = std::max<std::uint16_t>(dep_lat, 100u);
                    }
                    // Conservative memory ordering.
                    if (nodes[i].writes_mem && nodes[j].reads_mem)
                    {
                        has_dep = true;
                        dep_lat = std::max<std::uint16_t>(dep_lat, 400u);
                    }
                    else if (nodes[i].reads_mem && nodes[j].writes_mem)
                    {
                        has_dep = true;
                    }
                    else if (nodes[i].writes_mem && nodes[j].writes_mem)
                    {
                        has_dep = true;
                        dep_lat = std::max<std::uint16_t>(dep_lat, 100u);
                    }

                    if (has_dep)
                    {
                        succ[i].push_back(
                            SchedEdge{static_cast<std::uint16_t>(j), dep_lat}
                        );
                        ++nodes[j].in_degree;
                    }
                }
            }

            // Compute critical-path heights bottom-up.
            for (std::size_t i = n; i-- > 0;)
            {
                std::uint32_t h = nodes[i].latency;
                for (auto const& e : succ[i])
                {
                    h = std::max(
                        h,
                        nodes[e.to].height + static_cast<std::uint32_t>(e.lat)
                    );
                }
                nodes[i].height = h;
            }

            std::uint32_t const issue_width =
                std::max<std::uint32_t>(1u, cpu_profile(cpu).issue_width);
            std::uint32_t cur_cycle         = 0;
            std::uint32_t issued_this_cycle = 0;

            std::array<MInst, 64> ordered{};
            std::size_t           moved = 0;

            for (std::size_t step = 0; step < n; ++step)
            {
                // Find ready instruction (in_degree == 0, not yet scheduled).
                std::size_t   best_ready  = n;
                std::size_t   best_early  = n;
                std::uint32_t min_ready_t = ~0u;

                for (std::size_t i = 0; i < n; ++i)
                {
                    if (nodes[i].scheduled || nodes[i].in_degree != 0u)
                    {
                        continue;
                    }
                    if (nodes[i].ready_at <= cur_cycle)
                    {
                        if (best_ready == n
                            || nodes[i].height > nodes[best_ready].height
                            || (nodes[i].height == nodes[best_ready].height
                                && nodes[i].latency
                                       > nodes[best_ready].latency))
                        {
                            best_ready = i;
                        }
                    }
                    if (nodes[i].ready_at < min_ready_t
                        || (nodes[i].ready_at == min_ready_t
                            && (best_early == n
                                || nodes[i].height > nodes[best_early].height)))
                    {
                        min_ready_t = nodes[i].ready_at;
                        best_early  = i;
                    }
                }

                std::size_t pick = best_ready;
                if (pick == n)
                {
                    // Stall until the earliest ready instruction becomes
                    // available.
                    cur_cycle         = min_ready_t;
                    issued_this_cycle = 0;
                    pick              = best_early;
                }

                nodes[pick].scheduled = true;
                ordered[step]         = region[pick];
                if (pick != step)
                {
                    ++moved;
                }

                for (auto const& e : succ[pick])
                {
                    SchedNode& s = nodes[e.to];
                    if (s.in_degree > 0u)
                    {
                        --s.in_degree;
                    }
                    std::uint32_t const avail =
                        cur_cycle + static_cast<std::uint32_t>(e.lat);
                    if (avail > s.ready_at)
                    {
                        s.ready_at = avail;
                    }
                }

                ++issued_this_cycle;
                if (issued_this_cycle >= issue_width)
                {
                    cur_cycle += 100u;
                    issued_this_cycle = 0;
                }
            }

            if (moved > 0)
            {
                for (std::size_t i = 0; i < n; ++i)
                {
                    region[i] = ordered[i];
                }
            }
            return moved;
        }
    }  // namespace detail

    // Archdb-guided local list scheduler for x86-64 machine functions.
    // Runs after frame lowering (physical registers) and before peephole.
    // Returns the number of instructions repositioned.
    inline std::size_t schedule_function(
        MFunc&        func,
        std::uint32_t opt_level,
        CpuTarget     cpu = CpuTarget::Generic
    )
    {
        if (opt_level < 2u)
        {
            return 0;
        }

        std::size_t total_moved = 0;
        for (auto& block : func.blocks)
        {
            auto&             insts = block.insts;
            std::size_t const count = insts.size();
            std::size_t       pos   = 0;
            while (pos < count)
            {
                while (pos < count && detail::sched_is_barrier(insts[pos]))
                {
                    ++pos;
                }
                std::size_t const begin = pos;
                while (pos < count && !detail::sched_is_barrier(insts[pos]))
                {
                    ++pos;
                }
                std::size_t end = pos;

                // Preserve live-out EFLAGS if the barrier immediately following
                // this region consumes flags (JCC / SETCC / CMOVCC).
                if (end < count && detail::sched_reads_flags(insts[end].op))
                {
                    while (end > begin
                           && !detail::sched_writes_flags(insts[end - 1].op))
                    {
                        --end;
                    }
                    if (end > begin)
                    {
                        --end;
                    }
                }

                if (end - begin >= 3u)
                {
                    total_moved += detail::schedule_region(
                        std::span<MInst>(insts.data() + begin, end - begin),
                        cpu
                    );
                }
            }
        }
        return total_moved;
    }

}  // namespace light::codegen::x64
