module light.cg.wasm;
import std;
import light.cg.ir;
import light.cg.ir.verify;

namespace light::codegen
{
    namespace wasm
    {
        using U = std::uint32_t;

        struct Bytes : ByteBuffer
        {
            void byte(unsigned x)
            {
                push_u8(static_cast<std::uint8_t>(x));
            }

            void u(U n)
            {
                while (n >= 128)
                {
                    byte(n | 128);
                    n >>= 7;
                }
                byte(n);
            }

            void s(std::int64_t n)
            {
                for (;;)
                {
                    unsigned b = n & 127;
                    n >>= 7;
                    if (n == ((b & 64) ? -1 : 0))
                    {
                        byte(b);
                        break;
                    }
                    byte(b | 128);
                }
            }

            void op(unsigned code, U arg)
            {
                byte(code);
                u(arg);
            }

            void constant(std::int64_t n, bool wide = false)
            {
                byte(wide ? 0x42 : 0x41);
                s(wide ? n : static_cast<std::int32_t>(n));
            }

            void blob(Bytes const& content)
            {
                u(content.size());
                push_bytes(content.view());
            }

            void section(unsigned id, Bytes const& content)
            {
                byte(id);
                blob(content);
            }
        };

        bool wide(Type t)
        {
            return t == Type::I64 || t == Type::Ptr;
        }

        unsigned kind(Type t)
        {
            if (wide(t))
            {
                return 0x7e;
            }
            if (is_int(t))
            {
                return 0x7f;
            }
            if (t == Type::F32)
            {
                return 0x7d;
            }
            if (t == Type::F64)
            {
                return 0x7c;
            }
            throw std::runtime_error(
                std::format("unsupported type {}", type_name(t))
            );
        }

        struct Body : Bytes
        {
            Module const&         m;
            Func const&           f;
            std::vector<U> const& addresses;
            U                     pc, saved, stack_floor;
            std::vector<U>        locals;

            Body(
                Module const&         m,
                Func const&           f,
                std::vector<U> const& addresses,
                U                     stack_floor
            )
                : m(m)
                , f(f)
                , addresses(addresses)
                , pc(f.values.size())
                , saved(pc + 1)
                , stack_floor(stack_floor)
                , locals(pc + 2, invalid_id)
            {}

            void get(U id)
            {
                op(0x20, locals.at(id));
            }

            void set(U id)
            {
                op(0x21, locals.at(id));
            }

            void narrow(Type t)
            {
                if (t == Type::I1 || t == Type::I8 || t == Type::I16)
                {
                    constant(t == Type::I1 ? 1 : t == Type::I8 ? 255 : 65'535);
                    byte(0x71);
                }
            }

            void operand(U id, bool sign = false)
            {
                get(id);
                Type t = f.value_type(id);
                if (!sign)
                {
                    return;
                }
                if (t == Type::I8)
                {
                    byte(0xc0);
                }
                if (t == Type::I16)
                {
                    byte(0xc1);
                }
                if (t == Type::I1)
                {
                    constant(-1);
                    byte(0x6c);
                }
            }

            // Push all incoming values before writing any destination. Loop
            // edges can exchange two phi values, so sequential assignments are
            // incorrect.
            void edge(U from, U to)
            {
                std::vector<U> destinations;
                for (auto id : f.blocks.at(to).insts)
                {
                    auto const& phi = f.insts[id];
                    if (phi.op != Op::Phi)
                    {
                        continue;
                    }
                    U j = 0;
                    for (; j < phi.c; ++j)
                    {
                        if (f.operands.at(phi.b + 2 * j + 1) == from)
                        {
                            break;
                        }
                    }
                    if (j == phi.c)
                    {
                        throw std::runtime_error("missing phi input");
                    }
                    get(f.operands.at(phi.b + 2 * j));
                    destinations.push_back(phi.dst);
                }
                for (auto dst : destinations | std::views::reverse)
                {
                    set(dst);
                }
                constant(to);
                set(pc);
            }

            void emit(Inst const& i, U block)
            {
                auto a = i.a, b = i.b, c = i.c;
                Type t = i.type, src = f.value_type(a);
                bool w = wide(t);
                if (i.op >= Op::Add && i.op <= Op::AShr)
                {
                    // IR orders logical shift before arithmetic shift.
                    constexpr unsigned codes[] = {
                        0x6a,
                        0x6b,
                        0x6c,
                        0x6d,
                        0x6e,
                        0x6f,
                        0x70,
                        0x71,
                        0x72,
                        0x73,
                        0x74,
                        0x76,
                        0x75
                    };
                    bool sign = i.op == Op::SDiv || i.op == Op::SRem;
                    operand(a, sign || i.op == Op::AShr);
                    operand(b, sign);
                    byte(
                        codes[unsigned(i.op) - unsigned(Op::Add)]
                        + (w ? 0x12 : 0)
                    );
                }
                else
                {
                    switch (i.op)
                    {
                        case Op::Param:
                        case Op::Phi:
                            return;
                        case Op::IConst:
                            constant(i.imm, w);
                            break;
                        case Op::FConst:
                            if (t == Type::F32)
                            {
                                byte(0x43);
                                push_u32(i.imm);
                            }
                            else
                            {
                                byte(0x44);
                                push_u64(i.imm);
                            }
                            break;
                        case Op::FAdd:
                        case Op::FSub:
                        case Op::FMul:
                        case Op::FDiv:
                            get(a);
                            get(b);
                            byte(
                                (t == Type::F32 ? 0x92 : 0xa0) + unsigned(i.op)
                                - unsigned(Op::FAdd)
                            );
                            break;
                        case Op::FNeg:
                            get(a);
                            byte(t == Type::F32 ? 0x8c : 0x9a);
                            break;
                        case Op::ICmp:
                        {
                            constexpr unsigned codes[] = {
                                0x46,
                                0x47,
                                0x48,
                                0x4c,
                                0x4a,
                                0x4e,
                                0x49,
                                0x4d,
                                0x4b,
                                0x4f
                            };
                            bool sign = i.cc >= 2 && i.cc <= 5;
                            operand(a, sign);
                            operand(b, sign);
                            byte(codes[i.cc] + (wide(src) ? 11 : 0));
                            break;
                        }
                        case Op::FCmp:
                        {
                            unsigned base = src == Type::F32 ? 0x5b : 0x61;
                            auto     cc   = FCmp(i.cc);
                            if (cc == FCmp::Ord || cc == FCmp::Uno
                                || cc == FCmp::ONe)
                            {
                                get(a);
                                get(a);
                                byte(base);
                                get(b);
                                get(b);
                                byte(base);
                                byte(0x71);
                                if (cc == FCmp::Uno)
                                {
                                    byte(0x45);
                                }
                                if (cc == FCmp::ONe)
                                {
                                    get(a);
                                    get(b);
                                    byte(base + 1);
                                    byte(0x71);
                                }
                            }
                            else
                            {
                                constexpr unsigned offset[] =
                                    {0, 1, 1, 2, 4, 3, 5};
                                get(a);
                                get(b);
                                byte(base + offset[i.cc]);
                            }
                            break;
                        }
                        case Op::Select:
                            get(b);
                            get(c);
                            get(a);
                            byte(0x1b);
                            break;
                        case Op::ZExt:
                        case Op::SExt:
                        case Op::Trunc:
                        case Op::Bitcast:
                            operand(a, i.op == Op::SExt);
                            if (i.op == Op::Bitcast
                                && is_float(src) != is_float(t))
                            {
                                byte(
                                    is_float(src) ? (w ? 0xbd : 0xbc)
                                                  : (wide(src) ? 0xbf : 0xbe)
                                );
                            }
                            else
                            {
                                if (w != wide(src))
                                {
                                    byte(
                                        !w                 ? 0xa7
                                        : i.op == Op::SExt ? 0xac
                                                           : 0xad
                                    );
                                }
                            }
                            break;
                        case Op::FPTrunc:
                        case Op::FPExt:
                            get(a);
                            byte(t == Type::F32 ? 0xb6 : 0xbb);
                            break;
                        case Op::SIToFP:
                        case Op::UIToFP:
                            operand(a, i.op == Op::SIToFP);
                            byte(
                                (t == Type::F32 ? 0xb2 : 0xb7)
                                + (wide(src) ? 2 : 0) + (i.op == Op::UIToFP)
                            );
                            break;
                        case Op::FPToSI:
                        case Op::FPToUI:
                            get(a);
                            byte(
                                (w ? 0xae : 0xa8) + (src == Type::F64 ? 2 : 0)
                                + (i.op == Op::FPToUI)
                            );
                            break;
                        case Op::PopCnt:
                            get(a);
                            byte(wide(src) ? 0x7b : 0x69);
                            break;
                        case Op::SymAddr:
                            if (!addresses.at(i.imm))
                            {
                                throw std::runtime_error(
                                    "unresolved data address"
                                );
                            }
                            constant(addresses[i.imm], true);
                            break;
                        case Op::Alloca:
                            if (i.imm < 0 || i.imm > 1'048'576 || a > 20)
                            {
                                throw std::runtime_error(
                                    "unsupported stack allocation"
                                );
                            }
                            // Trap before subtraction can wrap a wasm32 address.
                            op(0x23, 0);
                            constant(i.imm);
                            byte(0x49);  // i32.lt_u
                            byte(4);
                            byte(0x40);
                            byte(0);
                            byte(0x0b);
                            op(0x23, 0);
                            constant(i.imm);
                            byte(0x6b);
                            constant(-(1 << a));
                            byte(0x71);
                            op(0x24, 0);
                            op(0x23, 0);
                            constant(stack_floor);
                            byte(0x49);  // i32.lt_u
                            byte(4);
                            byte(0x40);
                            byte(0);
                            byte(0x0b);
                            op(0x23, 0);
                            byte(0xad);
                            break;
                        case Op::Load:
                        case Op::Store:
                        {
                            get(a);
                            byte(0xa7);
                            if (i.imm)
                            {
                                constant(i.imm);
                                byte(0x6a);
                            }
                            bool store = i.op == Op::Store;
                            if (store)
                            {
                                get(b);
                            }
                            unsigned code =
                                t == Type::I8 || t == Type::I1
                                    ? (store ? 0x3a : 0x2d)
                                : t == Type::I16
                                    ? (store ? 0x3b : 0x2f)
                                    : (store ? 0x36 : 0x28) + 0x7f - kind(t);
                            byte(code);
                            u(0);
                            u(0);
                            if (store)
                            {
                                return;
                            }
                            break;
                        }
                        case Op::Call:
                        {
                            if (i.imm < 0 || i.flags)
                            {
                                throw std::runtime_error(
                                    "indirect or variadic call"
                                );
                            }
                            auto const& sym = m.symbols.at(i.imm);
                            if (!sym.defined || sym.kind != SymKind::Func)
                            {
                                throw std::runtime_error(
                                    std::format(
                                        "unresolved call {}",
                                        m.symbol_name(i.imm)
                                    )
                                );
                            }
                            auto const& callee = *m.funcs.at(sym.func_index);
                            if (callee.param_count != c || t != callee.ret_type)
                            {
                                throw std::runtime_error(
                                    "call signature mismatch"
                                );
                            }
                            for (U j = 0; j < c; ++j)
                            {
                                U arg = f.operands.at(b + j);
                                if (kind(f.value_type(arg))
                                    != kind(callee.value_type(j)))
                                {
                                    throw std::runtime_error(
                                        "argument type mismatch"
                                    );
                                }
                                get(arg);
                            }
                            op(0x10, sym.func_index);
                            if (t == Type::Void)
                            {
                                return;
                            }
                            break;
                        }
                        case Op::Br:
                            edge(block, a);
                            op(0x0c, 1);
                            return;
                        case Op::CondBr:
                            get(a);
                            byte(4);
                            byte(0x40);
                            edge(block, b);
                            byte(5);
                            edge(block, c);
                            byte(0x0b);
                            op(0x0c, 1);
                            return;
                        case Op::Ret:
                            get(saved);
                            op(0x24, 0);
                            if (a != invalid_id)
                            {
                                get(a);
                            }
                            byte(0x0f);
                            return;
                        case Op::Unreachable:
                        case Op::Trap:
                            byte(0);
                            return;
                        default:
                            throw std::runtime_error(
                                std::format(
                                    "unsupported instruction {}",
                                    op_name(i.op)
                                )
                            );
                    }
                }
                narrow(t);
                set(i.dst);
            }

            void generate()
            {
                if (f.variadic)
                {
                    throw std::runtime_error("variadic function");
                }
                // Optimization leaves holes in the SSA value table. Declare
                // locals only for definitions still present in live blocks.
                for (U v = 0; v < f.param_count; ++v)
                {
                    locals[v] = v;
                }
                std::vector<unsigned> types;
                CFG                   cfg;
                if (!cfg.build(f))
                {
                    throw std::runtime_error("invalid control flow");
                }
                for (auto block : cfg.rpo)
                {
                    for (auto id : f.blocks[block].insts)
                    {
                        auto v = f.insts[id].dst;
                        if (v == invalid_id || v < f.param_count)
                        {
                            continue;
                        }
                        locals[v] = f.param_count + types.size();
                        types.push_back(kind(f.value_type(v)));
                    }
                }
                locals[pc]    = f.param_count + types.size();
                locals[saved] = locals[pc] + 1;
                u(types.size() + 1);
                for (auto type : types)
                {
                    u(1);
                    byte(type);
                }
                u(2);
                byte(0x7f);
                op(0x23, 0);
                set(saved);
                for (U v = 0; v < f.param_count; ++v)
                {
                    get(v);
                    narrow(f.value_type(v));
                    set(v);
                }
                // A loop and block selector encode arbitrary, including
                // irreducible, CFGs.
                byte(3);
                byte(0x40);
                for (auto block : cfg.rpo)
                {
                    get(pc);
                    constant(block);
                    byte(0x46);
                    byte(4);
                    byte(0x40);
                    for (auto id : f.blocks[block].insts)
                    {
                        emit(f.insts[id], block);
                    }
                    byte(0x0b);
                }
                byte(0);
                byte(0x0b);
                byte(0);
                byte(0x0b);
            }
        };

        Bytes encode(Module const& m)
        {
            Bytes result, types, functions, memory, globals, exports, code,
                data;
            result.push_u32(0x6d736100);
            result.push_u32(1);
            if (!m.relocs.empty())
            {
                throw std::runtime_error("static data relocations");
            }
            std::vector<U> addresses(m.symbols.size());
            U              end = 1024, segments = 0, visible = 0;
            for (U id = 0; id < m.symbols.size(); ++id)
            {
                auto const& sym = m.symbols[id];
                if (!sym.defined)
                {
                    continue;
                }
                if (sym.kind == SymKind::Func)
                {
                    visible += sym.binding != Binding::Local;
                    continue;
                }
                if (sym.align > 65'536 || !std::has_single_bit(sym.align)
                    || std::uint64_t(end) + sym.align + sym.size > 0x70000000)
                {
                    throw std::runtime_error("invalid data layout");
                }
                end           = (end + sym.align - 1) & -sym.align;
                addresses[id] = end;
                end += sym.size;
                segments += sym.section != DataSec::BSS;
            }
            data.u(segments);
            for (U id = 0; id < addresses.size(); ++id)
            {
                if (!addresses[id])
                {
                    continue;
                }
                auto const& sym = m.symbols[id];
                if (sym.section == DataSec::BSS)
                {
                    continue;
                }
                data.u(0);
                data.constant(addresses[id]);
                data.byte(0x0b);
                data.u(sym.size);
                data.push_bytes(
                    m.data.view().subspan(sym.data_offset, sym.size)
                );
            }
            U pages = ((end + 65'535) >> 16) + 16;
            memory.u(1);
            memory.byte(0);
            memory.u(pages);
            globals.u(1);
            globals.byte(0x7f);
            globals.byte(1);
            globals.constant(pages << 16);
            globals.byte(0x0b);
            U count = m.funcs.size();
            types.u(count);
            functions.u(count);
            exports.u(visible);
            code.u(count);
            for (U idx = 0; idx < count; ++idx)
            {
                auto const& f = *m.funcs[idx];
                types.byte(0x60);
                types.u(f.param_count);
                for (U v = 0; v < f.param_count; ++v)
                {
                    types.byte(kind(f.value_type(v)));
                }
                types.u(f.ret_type != Type::Void);
                if (f.ret_type != Type::Void)
                {
                    types.byte(kind(f.ret_type));
                }
                functions.u(idx);
                if (m.symbols[f.symbol].binding != Binding::Local)
                {
                    auto name = m.symbol_name(f.symbol);
                    exports.u(name.size());
                    exports.push_text(name);
                    exports.byte(0);
                    exports.u(idx);
                }
                Body body(m, f, addresses, end);
                body.generate();
                code.blob(body);
            }
            result.section(1, types);
            result.section(3, functions);
            result.section(5, memory);
            result.section(6, globals);
            result.section(7, exports);
            result.section(10, code);
            if (segments)
            {
                result.section(11, data);
            }
            return result;
        }
    }  // namespace wasm

    bool compile_to_wasm(Module const& module, ByteBuffer& out, Diag* diag)
    {
        if (!verify_module(module, diag))
        {
            return false;
        }
        try
        {
            out = wasm::encode(module);
            return true;
        }
        catch (std::exception const& e)
        {
            diag_error_msg(diag, std::format("wasm: {}", e.what()));
            return false;
        }
    }
}  // namespace light::codegen
