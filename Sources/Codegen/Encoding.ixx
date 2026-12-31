/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Lower;
export import Codegen.Branches;

export namespace luna::skarn
{
    auto GprNumber(Register r) noexcept -> unsigned
    {
        if (r == Register::Rdi) return 7;
        if (r == Register::Rsi) return 6;
        if (r == Register::Rdx) return 2;
        if (r == Register::Rcx) return 1;
        if (r == Register::R8) return 8;
        if (r == Register::R9) return 9;
        return none;
    }

    struct Encoder
    {
        Writer out;
        slice<const Instruction> ops;
        slice<const Index> locations;
        BranchFixups branches;
        Index calls[call_limit];
        unsigned spillBytes = 0;
        bool instrument = false;
        Index counters[2 * block_limit];

        auto Increment(Index index) noexcept -> void
        {
            if (!instrument) return;
            // lock inc qword ptr [rip + disp32]. Only inserted at block
            // entries and after consuming a branch's condition flags.
            Little(0x05ff48f0, 4);
            counters[index] = out.size;
            Little(0, 4);
        }

        auto Byte(unsigned x) noexcept -> void
        {
            out.Put(static_cast<char>(x & 255));
        }

        auto Little(Word x, unsigned width) noexcept -> void
        {
            for (unsigned i = 0; i < width; ++i)
            {
                Byte(static_cast<unsigned>(x));
                x >>= 8;
            }
        }

        auto Patch(Index pos, unsigned x) noexcept -> void
        {
            branches.Patch(out, pos, x);
        }

        auto Move(unsigned opcode, unsigned reg, unsigned rm) noexcept -> void
        {
            Byte(0x48 | ((reg >> 3) << 2) | (rm >> 3));
            Byte(opcode);
            Byte(0xc0 | ((reg & 7) << 3) | (rm & 7));
        }

        auto GetFrame(unsigned opcode, unsigned reg, unsigned offset) noexcept -> void
        {
            Byte(0x48 | ((reg >> 3) << 2));
            Byte(opcode);
            if (offset < 128 || offset >= 0xffffff80u)
            {
                Byte(0x45 | ((reg & 7) << 3));
                Byte(offset);
            }
            else
            {
                Byte(0x85 | ((reg & 7) << 3));
                Little(offset, 4);
            }
        }

        auto RegOf(Index id) const noexcept -> unsigned
        {
            auto loc = locations[id];
            return loc < 4 ? loc + 8 : loc + 2;
        }

        auto Access(unsigned opcode, unsigned reg, Index id) noexcept -> void
        {
            auto loc = locations[id];
            if (loc == none || reg == none)
            {
                out.full = true;
                return;
            }
            if (Rematerialized(loc))
            {
                if (opcode != 0x8b && opcode != 0x3b) out.full = true;
                Byte(0x48 | (reg >> 3));
                Byte(opcode == 0x8b ? 0xc7 : 0x81);
                Byte((opcode == 0x8b ? 0xc0 : 0xf8) | (reg & 7));
                Little(ops[id].immediate, 4);
                return;
            }
            if (loc < registers && opcode == 0x8b) Move(0x89, RegOf(id), reg);
            else if (loc < registers && opcode == 0x3b) Move(0x39, RegOf(id), reg);
            else if (loc < registers) Move(opcode, reg, RegOf(id));
            else GetFrame(opcode, reg, 0u - (loc - registers + 1) * 8);
        }

        auto Load(Index id, unsigned reg = 0) noexcept -> void
        {
            Access(0x8b, reg, id);
        }

        auto Save(Index id) noexcept -> void
        {
            Access(0x89, 0, id);
        }

        auto Condition(Code c) noexcept -> unsigned
        {
            if (c == Code::SetE) return 4;
            if (c == Code::SetNE) return 5;
            if (c == Code::SetL) return 12;
            if (c == Code::SetG) return 15;
            if (c == Code::SetB) return 2;
            return 7;
        }

        auto Address(Word scale) noexcept -> void
        {
            if (scale == 1 || scale == 2 || scale == 4 || scale == 8)
            {
                Byte(0x48); Byte(0x8d); Byte(0x04);
                Byte(scale == 1 ? 8 : scale == 2 ? 72 : scale == 4 ? 136 : 200);
            }
            else
            {
                Byte(0x48); Byte(0xba); Little(scale, 8);
                Little(0xcaaf0f48, 4);
                Move(0x01, 1, 0);
            }
        }

        // The allocator uses neither rsp/r12 nor rbp/r13 for values.
        // Thus all bases support mod=00 and every index fits a SIB.
        auto Indexed(unsigned opcode, unsigned dst, Index a, Index b, Word scale) noexcept -> void
        {
            unsigned base = RegOf(a);
            unsigned index = b == none ? 0u : RegOf(b);
            Byte(0x48 | ((dst >> 3) << 2) | ((index >> 3) << 1) | (base >> 3));
            Byte(opcode);
            Byte(((dst & 7) << 3) | (b == none ? (base & 7) : 4u));
            if (b != none)
            {
                unsigned shift = scale == 1 ? 0 : scale == 2 ? 1 : scale == 4 ? 2 : 3;
                Byte((shift << 6) | ((index & 7) << 3) | (base & 7));
            }
        }

        auto Combine(const Selected& m, Index read, Index add) noexcept -> bool
        {
            const auto& addr = m.ops[read];
            const auto& op = m.ops[add];
            Index input = op.a == read ? op.b : op.a;
            auto dst = locations[add];
            if (dst >= registers || locations[addr.a] >= registers || locations[addr.a] == dst
                || (addr.b != none && (locations[addr.b] >= registers || locations[addr.b] == dst))) return false;
            if (locations[input] != dst) Load(input, RegOf(add));
            Indexed(3, RegOf(add), addr.a, addr.b, addr.immediate);
            return true;
        }

        auto GetInstruction(Index id, const Instruction& op) noexcept -> bool
        {
            auto c = op.code;
            if (c == Code::Skip || Rematerialized(locations[id])) return true;
            if (c == Code::Frame)
            {
                GetFrame(0x8d, 0, 0u - spillBytes - static_cast<unsigned>(op.immediate));
                Save(id);
                return true;
            }
            if (c == Code::Mov)
            {
                unsigned dst = locations[id] < registers ? RegOf(id) : 0u;
                Byte(0x48 | (dst >> 3));
                if (op.immediate <= 2147483647ull)
                {
                    Byte(0xc7); Byte(0xc0 | (dst & 7)); Little(op.immediate, 4);
                }
                else
                {
                    Byte(0xb8 | (dst & 7)); Little(op.immediate, 8);
                }
                if (locations[id] >= registers) Save(id);
                return true;
            }
            if (c == Code::Add && locations[id] < registers && locations[op.a] < registers
                && (op.b == none || locations[op.b] < registers))
            {
                unsigned dst = RegOf(id);
                if (op.b != none) Indexed(0x8d, dst, op.a, op.b, 1);
                else
                {
                    unsigned base = RegOf(op.a);
                    Byte(0x48 | ((dst >> 3) << 2) | (base >> 3));
                    Byte(0x8d);
                    unsigned mod = op.immediate == 0 ? 0 : op.immediate < 128 ? 1 : 2;
                    Byte((mod << 6) | ((dst & 7) << 3) | (base & 7));
                    if (mod) Little(op.immediate, mod == 1 ? 1 : 4);
                }
                return true;
            }
            Load(op.a);
            if (op.b != none) Load(op.b, 1);
            if (c == Code::Element)
            {
                // Unsigned comparison also rejects negative signed indices.
                if (op.immediate)
                {
                    Little(0xf98148, 3); Little(op.immediate, 4);
                    Little(0x0b0f0272, 4); // jb +2 / ud2
                }
                Address(4);
            }
            else if (c == Code::Read)
            {
                if (op.b != none) Address(op.immediate);
                else if (op.immediate == 1 || op.immediate == 2)
                {
                    // movsx rax, byte/word ptr [rax]
                    Little(op.immediate == 1 ? 0x00be0f48 : 0x00bf0f48, 4);
                }
                if (op.b != none || (op.immediate != 1 && op.immediate != 2))
                    Little(op.immediate == 4 && op.b == none ? 0x006348 : 0x008b48, 3);
            }
            else if (c == Code::Write)
            {
                if (op.immediate == 1) Little(0x0888, 2);
                else if (op.immediate == 2) Little(0x088966, 3);
                else if (op.immediate == 4) Little(0x0889, 2);
                else Little(0x088948, 3);
                return true;
            }
            else if (c == Code::Address) Address(op.immediate);
            else if (c == Code::Add || c == Code::Sub)
            {
                if (op.b == none)
                {
                    Byte(0x48); Byte(c == Code::Add ? 5 : 0x2d);
                    Little(op.immediate, 4);
                }
                else Move(c == Code::Add ? 1 : 0x29, 1, 0);
            }
            else if (c == Code::UAddSat || c == Code::USubSat)
            {
                Move(c == Code::UAddSat ? 1 : 0x29, 1, 0);
                Move(0x19, 2, 2);
                if (c == Code::USubSat) Little(0xd2f748, 3);
                Move(c == Code::UAddSat ? 9 : 0x21, 2, 0);
            }
            else if (c == Code::SAddSat || c == Code::SSubSat)
            {
                // The sign bit of the first operand selects the endpoint.
                Little(0xba48, 2);
                Little(0x7fffffffffffffffull, 8);
                Little(0x3fe0ba0f48ull, 5);
                Little(0x00d28348, 4);
                Move(c == Code::SAddSat ? 1 : 0x29, 1, 0);
                Little(0xc2400f48, 4);
            }
            else if (c == Code::And) Move(0x21, 1, 0);
            else if (c == Code::Or) Move(9, 1, 0);
            else if (c == Code::Xor) Move(0x31, 1, 0);
            else if (c == Code::IMul) Little(0xc1af0f48, 4);
            else if (c == Code::Div)
            {
                Little(0xd231, 2);
                Little(0xf1f748, 3);
            }
            else if (c >= Code::Shl && c <= Code::Sar)
            {
                Byte(0x48); Byte(0xd3);
                Byte(c == Code::Shl ? 0xe0 : c == Code::Shr ? 0xe8 : 0xf8);
            }
            else if (c >= Code::SetE && c <= Code::SetA)
            {
                Move(0x39, 1, 0);
                Byte(15); Byte(0x90 | Condition(c)); Byte(0xc0);
                Little(0xc0b60f, 3);
            }
            else return false;
            Save(id);
            return true;
        }

        auto Jump(Index target, unsigned cc = none) noexcept -> void
        {
            branches.Emit(out, target, cc);
        }

        auto Transfer(const Function& f, const Version& v, const Edge& e, Index next = none) noexcept -> void
        {
            Index base = f.cfg[e.target].first;
            if (Direct(v, e, base, locations))
            {
                for (Index i = 0; i < e.count; ++i)
                {
                    Index src = v.rep[e.args[i]];
                    Index dst = base + i;
                    if (locations[dst] == none || locations[src] == locations[dst]) continue;
                    if (locations[dst] < registers) Load(src, RegOf(dst));
                    else if (locations[src] < registers) Access(0x89, RegOf(src), dst);
                    else
                    {
                        Load(src);
                        Save(dst);
                    }
                }
                if (e.target != next) Jump(e.target);
                return;
            }
            for (Index i = 0; i < e.count; ++i)
            {
                if (locations[base + i] == none || base + i == v.rep[e.args[i]]) continue;
                Load(v.rep[e.args[i]]);
                Byte(0x50);
            }
            for (Index j = e.count; j; --j)
            {
                Index i = j - 1;
                if (locations[base + i] == none || base + i == v.rep[e.args[i]]) continue;
                Byte(0x58);
                Save(base + i);
            }
            if (e.target != next) Jump(e.target);
        }

        auto Preserve(Index mask, Index slot, bool restore) noexcept -> void
        {
            for (Index r = 0; r < registers; ++r)
            {
                if (!(mask & (1u << r))) continue;
                ++slot;
                GetFrame(restore ? 0x8b : 0x89, r < 4 ? r + 8 : r + 2, 0u - slot * 8);
            }
        }

        auto Call(const CallSite& site, const LowerDriver& d, Index index, Index id, Type result) noexcept -> void
        {
            Index mask = d.allocated.frames.masks[index];
            Index slot = d.allocated.slots - d.allocated.frames.width;
            Preserve(mask, slot, false);
            for (Index i = 0; i < site.count; ++i)
            {
                auto arg = d.abi.arguments[i];
                auto src = d.version.rep[site.args[i]];
                if (arg.reg == Register::Stack)
                {
                    Load(src);
                    Little(0x24448948, 4); Byte(arg.offset);
                }
                else Load(src, GprNumber(arg.reg));
            }
            Byte(0xe8);
            calls[index] = out.size;
            Little(0, 4);
            if (result == Type::I1) Little(0x01e083, 3);
            Save(id);
            Preserve(mask, slot, true);
        }

        auto EmitBody(const Function& f, const LowerDriver& d) noexcept -> Error
        {
            const auto& m = d.selected;
            const auto& v = d.version;
            ops.bind(m.ops);
            locations.bind(d.allocated.locations);
            branches.count = 0;
            for (Index i = 0; i < 2 * f.blocks; ++i) counters[i] = none;
            for (Index i = 0; i < f.calls; ++i) calls[i] = none;
            Little(0xfa1e0ff3, 4);
            Byte(0x55);
            Move(0x89, 4, 5);
            spillBytes = d.allocated.slots * 8;
            unsigned space = d.abi.GetFrame(d.allocated.slots + (f.localBytes + 7) / 8);
            if (space && space < 128)
            {
                Little(0xec8348, 3); Byte(space);
            }
            else if (space)
            {
                Little(0xec8148, 3); Little(space, 4);
            }
            for (Index i = 0; i < f.inputs; ++i)
            {
                const auto& arg = d.abi.inputs[i];
                if (arg.reg == Register::None || locations[i] == none) continue;
                if (locations[i] < registers && f.nodes[i].type != Type::I1) continue;
                if (arg.reg == Register::Stack) GetFrame(0x8b, 0, arg.offset + d.abi.saved);
                else Move(0x89, GprNumber(arg.reg), 0);
                if (f.nodes[i].type == Type::I1) Little(0x01e083, 3);
                Save(i);
            }
            for (Index i = 0; i < f.blocks; ++i)
            {
                branches.labels[i] = out.size;
                Increment(i * 2);
                const auto& b = f.cfg[i];
                Index test = m.order.test[i];
                for (Index pos = b.first + b.params; pos < b.end; ++pos)
                {
                    Index id = m.order.ids[pos];
                    if (id == test) continue;
                    if (m.ops[id].code == Code::Call)
                    {
                        auto index = f.nodes[id].b;
                        Call(f.sites[index], d, index, id, f.nodes[id].type);
                    }
                    else if (m.order.add_memory[id] && Combine(m, id, m.order.ids[pos + 1])) ++pos;
                    else if (!GetInstruction(id, m.ops[id])) return Error::Unsupported;
                }
                if (b.term == Term::Unreachable) Little(0x0b0f, 2);
                else if (b.term == Term::Return)
                {
                    Load(v.rep[b.value]);
                    if (i + 1 != f.blocks) Jump(f.blocks);
                }
                else if (b.term == Term::Branch)
                {
                    unsigned cc = 5;
                    if (test == none)
                    {
                        Load(v.rep[b.value]);
                        Move(0x85, 0, 0);
                    }
                    else
                    {
                        const auto& op = m.ops[test];
                        if (locations[op.a] < registers) Access(0x3b, RegOf(op.a), op.b);
                        else
                        {
                            Load(op.a);
                            Access(0x3b, 0, op.b);
                        }
                        cc = Condition(m.ops[test].code);
                    }
                    Index back = m.flow.enabled && !instrument ? LoopEdge(f, v, i, locations) : none;
                    if (back != none)
                    {
                        Jump(back ? b.no.target : b.yes.target, back ? (cc ^ 1) : cc);
                        Transfer(f, v, back ? b.yes : b.no, i + 1);
                        continue;
                    }
                    bool invert = d.layout.invert[i];
                    Index other = block_limit + 1 + i;
                    Jump(other, invert ? cc : (cc ^ 1));
                    if (!invert) Increment(i * 2 + 1);
                    Transfer(f, v, invert ? b.no : b.yes);
                    branches.labels[other] = out.size;
                    if (invert) Increment(i * 2 + 1);
                    Transfer(f, v, invert ? b.yes : b.no, i + 1);
                }
                else
                {
                    Increment(i * 2 + 1);
                    Transfer(f, v, b.yes, i + 1);
                }
            }
            branches.labels[f.blocks] = out.size;
            Byte(0xc9); Byte(0xc3);
            return out.full ? Error::Limit : Error::Ok;
        }

        auto Encode(const Function& f, const LowerDriver& d) noexcept -> Error
        {
            Index begin = out.size;
            branches.Reset();
            // Shrinking a branch cannot increase any other branch distance.
            // Cap relaxation passes and leave outstanding branches near.
            for (unsigned pass = 0; pass < 4; ++pass)
            {
                out.size = begin;
                auto status = EmitBody(f, d);
                if (status != Error::Ok) return status;
                status = branches.Resolve(out, pass);
                if (status != Error::Ok || !branches.retry) return status;
            }
            return Error::InvalidMachine;
        }
    };
}
