export module light.cg.ir.text;

import std;
export import light.cg.ir;

export namespace light::codegen
{
    namespace detail
    {
        inline constexpr std::array<std::string_view, 10> icmp_names{
            "eq",
            "ne",
            "slt",
            "sle",
            "sgt",
            "sge",
            "ult",
            "ule",
            "ugt",
            "uge"
        };
        inline constexpr std::array<std::string_view, 9> fcmp_names{
            "oeq",
            "one",
            "une",
            "olt",
            "ole",
            "ogt",
            "oge",
            "ord",
            "uno"
        };
        inline constexpr std::array<std::string_view, 3> section_names{
            "rw",
            "ro",
            "bss"
        };
        inline constexpr std::array<std::string_view, 3> binding_names{
            "local",
            "global",
            "weak"
        };

        template <typename... Args>
        inline void emit_fmt(
            ByteBuffer&                 out,
            std::format_string<Args...> fmt,
            Args&&... args
        )
        {
            out.push_text(std::format(fmt, std::forward<Args>(args)...));
        }

        inline void print_inst(
            Module const& module,
            Func const&   func,
            Inst const&   inst,
            ByteBuffer&   out
        )
        {
            Type const type_a =
                (inst.a < func.values.size() && inst.op != Op::Alloca)
                    ? func.value_type(inst.a)
                    : Type::Void;
            out.push_text("  ");
            if (inst.dst != invalid_id)
            {
                emit_fmt(out, "%{} = ", inst.dst);
            }
            switch (inst.op)
            {
                case Op::IConst:
                    emit_fmt(
                        out,
                        "iconst {} {}",
                        type_name(inst.type),
                        inst.imm
                    );
                    break;
                case Op::FConst:
                    emit_fmt(
                        out,
                        "fconst {} 0x{:x}",
                        type_name(inst.type),
                        static_cast<std::uint64_t>(inst.imm)
                    );
                    break;
                case Op::SymAddr:
                    emit_fmt(
                        out,
                        "symaddr @{}",
                        module.symbol_name(static_cast<SymbolId>(inst.imm))
                    );
                    break;
                case Op::Alloca:
                    emit_fmt(out, "alloca {} align {}", inst.imm, 1u << inst.a);
                    break;
                case Op::ICmp:
                    emit_fmt(
                        out,
                        "icmp {} {} %{}, %{}",
                        icmp_names[inst.cc],
                        type_name(type_a),
                        inst.a,
                        inst.b
                    );
                    break;
                case Op::FCmp:
                    emit_fmt(
                        out,
                        "fcmp {} {} %{}, %{}",
                        fcmp_names[inst.cc],
                        type_name(type_a),
                        inst.a,
                        inst.b
                    );
                    break;
                case Op::Select:
                    emit_fmt(
                        out,
                        "select {} %{}, %{}, %{}",
                        type_name(inst.type),
                        inst.a,
                        inst.b,
                        inst.c
                    );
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
                    emit_fmt(
                        out,
                        "{} {} %{}",
                        op_name(inst.op),
                        type_name(inst.type),
                        inst.a
                    );
                    break;
                case Op::Load:
                    emit_fmt(
                        out,
                        "load {} %{}, {}",
                        type_name(inst.type),
                        inst.a,
                        inst.imm
                    );
                    break;
                case Op::Store:
                    emit_fmt(
                        out,
                        "store {} %{}, %{}, {}",
                        type_name(inst.type),
                        inst.b,
                        inst.a,
                        inst.imm
                    );
                    break;
                case Op::MemCpy:
                case Op::MemSet:
                    emit_fmt(
                        out,
                        "{} %{}, %{}, {}",
                        op_name(inst.op),
                        inst.a,
                        inst.b,
                        inst.imm
                    );
                    break;
                case Op::Call:
                    emit_fmt(
                        out,
                        "call{} {} ",
                        (inst.flags & call_variadic) ? " variadic" : "",
                        type_name(inst.type)
                    );
                    if (inst.imm >= 0)
                    {
                        emit_fmt(
                            out,
                            "@{}",
                            module.symbol_name(static_cast<SymbolId>(inst.imm))
                        );
                    }
                    else
                    {
                        emit_fmt(out, "%{}", inst.a);
                    }
                    out.push_char('(');
                    for (std::uint32_t i = 0; i < inst.c; ++i)
                    {
                        emit_fmt(
                            out,
                            "{}%{}",
                            i ? ", " : "",
                            func.operands[inst.b + i]
                        );
                    }
                    out.push_char(')');
                    break;
                case Op::Phi:
                    emit_fmt(out, "phi {} ", type_name(inst.type));
                    for (std::uint32_t i = 0; i < inst.c; ++i)
                    {
                        emit_fmt(
                            out,
                            "{}[%{}, b{}]",
                            i ? ", " : "",
                            func.operands[inst.b + i * 2u],
                            func.operands[inst.b + i * 2u + 1u]
                        );
                    }
                    break;
                case Op::Br:
                    emit_fmt(out, "br b{}", inst.a);
                    break;
                case Op::CondBr:
                    emit_fmt(
                        out,
                        "condbr %{}, b{}, b{}",
                        inst.a,
                        inst.b,
                        inst.c
                    );
                    break;
                case Op::Ret:
                    if (inst.a == invalid_id)
                    {
                        out.push_text("ret void");
                    }
                    else
                    {
                        emit_fmt(out, "ret {} %{}", type_name(type_a), inst.a);
                    }
                    break;
                case Op::Unreachable:
                    out.push_text("unreachable");
                    break;
                case Op::VAArea:
                    out.push_text("vaarea");
                    break;
                case Op::Xchg:
                case Op::XAdd:
                    emit_fmt(
                        out,
                        "{} {} %{}, %{}",
                        op_name(inst.op),
                        type_name(inst.type),
                        inst.a,
                        inst.b
                    );
                    break;
                case Op::Cas:
                    emit_fmt(
                        out,
                        "cas {} %{}, %{}, %{}",
                        type_name(inst.type),
                        inst.a,
                        inst.b,
                        inst.c
                    );
                    break;
                case Op::Fence:
                    out.push_text("fence");
                    break;
                case Op::Pause:
                    out.push_text("pause");
                    break;
                case Op::Trap:
                    out.push_text("trap");
                    break;
                case Op::ReadGs64:
                    emit_fmt(out, "readgs64 {}", inst.imm);
                    break;
                case Op::StackSave:
                    out.push_text("stacksave");
                    break;
                case Op::StackRestore:
                    emit_fmt(out, "stackrestore %{}", inst.a);
                    break;
                case Op::DynAlloca:
                    emit_fmt(out, "dynalloca %{}", inst.a);
                    break;
                default:
                    emit_fmt(
                        out,
                        "{} {} %{}, %{}",
                        op_name(inst.op),
                        type_name(inst.type),
                        inst.a,
                        inst.b
                    );
                    break;
            }
            out.push_char('\n');
        }

        struct IRParser
        {
            char const*   cursor = nullptr;
            char const*   end    = nullptr;
            Module*       module = nullptr;
            Diag*         diag   = nullptr;
            std::uint32_t line   = 1;
            bool          failed = false;

            void fail(std::string_view msg)
            {
                if (!failed)
                {
                    diag_error_code(
                        diag,
                        DiagCode::BackendInvalidIr,
                        "ir parse error at line {}: {}",
                        line,
                        msg
                    );
                }
                failed = true;
            }

            void skip_blanks() noexcept
            {
                while (
                    cursor < end
                    && (*cursor == ' ' || *cursor == '\t' || *cursor == '\r'))
                {
                    ++cursor;
                }
            }

            bool at_eol() noexcept
            {
                skip_blanks();
                return cursor >= end || *cursor == '\n';
            }

            bool accept(std::string_view text) noexcept
            {
                skip_blanks();
                if (static_cast<std::size_t>(end - cursor) >= text.size()
                    && std::string_view(cursor, text.size()) == text)
                {
                    cursor += text.size();
                    return true;
                }
                return false;
            }

            void expect(std::string_view text)
            {
                if (!accept(text))
                {
                    fail("unexpected token");
                }
            }

            static constexpr bool is_word(char c) noexcept
            {
                return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                       || (c >= '0' && c <= '9') || c == '_' || c == '.'
                       || c == '$' || c == '?';
            }

            std::string_view word() noexcept
            {
                skip_blanks();
                char const* start = cursor;
                while (cursor < end && is_word(*cursor))
                {
                    ++cursor;
                }
                return {start, static_cast<std::size_t>(cursor - start)};
            }

            std::int64_t number()
            {
                bool          negative = false;
                std::uint64_t value    = 0;
                bool          any      = false;
                skip_blanks();
                if (cursor < end && *cursor == '-')
                {
                    negative = true;
                    ++cursor;
                }
                if (end - cursor > 2 && cursor[0] == '0' && cursor[1] == 'x')
                {
                    cursor += 2;
                    while (cursor < end)
                    {
                        char const c = *cursor;
                        int const  d = (c >= '0' && c <= '9')   ? (c - '0')
                                       : (c >= 'a' && c <= 'f') ? (c - 'a' + 10)
                                       : (c >= 'A' && c <= 'F') ? (c - 'A' + 10)
                                                                : -1;
                        if (d < 0)
                        {
                            break;
                        }
                        value = value * 16u + static_cast<std::uint64_t>(d);
                        any   = true;
                        ++cursor;
                    }
                }
                else
                {
                    while (cursor < end && *cursor >= '0' && *cursor <= '9')
                    {
                        value = value * 10u
                                + static_cast<std::uint64_t>(*cursor - '0');
                        any   = true;
                        ++cursor;
                    }
                }
                if (!any)
                {
                    fail("number expected");
                }
                return negative ? static_cast<std::int64_t>(0ull - value)
                                : static_cast<std::int64_t>(value);
            }

            Type parse_type()
            {
                std::string_view const w = word();
                for (std::uint8_t t = 0;
                     t < static_cast<std::uint8_t>(Type::Count);
                     ++t)
                {
                    if (w == type_name(static_cast<Type>(t)))
                    {
                        return static_cast<Type>(t);
                    }
                }
                fail("type expected");
                return Type::Void;
            }

            SymbolId parse_symbol()
            {
                if (!accept("@"))
                {
                    fail("symbol expected");
                    return invalid_id;
                }
                std::string_view const w = word();
                if (w.empty())
                {
                    fail("symbol name expected");
                    return invalid_id;
                }
                return module->symbol(w);
            }

            std::uint32_t parse_prefixed(char prefix)
            {
                char buf[2]{prefix, '\0'};
                expect(std::string_view(buf, 1));
                return static_cast<std::uint32_t>(number());
            }

            void skip_line() noexcept
            {
                while (cursor < end && *cursor != '\n')
                {
                    ++cursor;
                }
                if (cursor < end)
                {
                    ++cursor;
                    ++line;
                }
            }

            static void define_value(
                Func&   func,
                ValueId value,
                Type    type,
                InstId  def
            )
            {
                if (func.values.size() <= value)
                {
                    func.values.resize(value + 1u, ValueInfo{});
                }
                func.values[value].type = type;
                func.values[value].def  = def;
            }

            static void ensure_block(Func& func, BlockId block)
            {
                if (func.blocks.size() <= block)
                {
                    func.blocks.resize(block + 1u);
                }
            }

            void parse_inst(Func& func, BlockId block)
            {
                Inst inst{};
                inst.dst     = invalid_id;
                inst.a       = invalid_id;
                Op      op   = Op::Count;
                ValueId dst  = invalid_id;
                Type    type = Type::Void;

                skip_blanks();
                if (cursor < end && *cursor == '%')
                {
                    dst = parse_prefixed('%');
                    expect("=");
                }
                std::string_view const w = word();
                if (w == "call")
                {
                    op = Op::Call;
                }
                else
                {
                    for (std::uint8_t idx = 0;
                         idx < static_cast<std::uint8_t>(Op::Count);
                         ++idx)
                    {
                        if (w == op_name(static_cast<Op>(idx)))
                        {
                            op = static_cast<Op>(idx);
                            break;
                        }
                    }
                }
                if (op == Op::Count || op == Op::Param)
                {
                    fail("unknown instruction");
                    return;
                }
                inst.op = op;
                switch (op)
                {
                    case Op::IConst:
                    case Op::FConst:
                        type     = parse_type();
                        inst.imm = number();
                        break;
                    case Op::SymAddr:
                        type     = Type::Ptr;
                        inst.imm = parse_symbol();
                        break;
                    case Op::Alloca:
                    {
                        type     = Type::Ptr;
                        inst.imm = number();
                        expect("align");
                        auto const align = static_cast<std::uint32_t>(number());
                        inst.a           = 0;
                        while ((1u << inst.a) < align && inst.a < 31u)
                        {
                            ++inst.a;
                        }
                        break;
                    }
                    case Op::ICmp:
                    case Op::FCmp:
                    {
                        bool                   found = false;
                        std::string_view const pred  = word();
                        if (op == Op::ICmp)
                        {
                            for (std::uint8_t i = 0; i < icmp_names.size(); ++i)
                            {
                                if (pred == icmp_names[i])
                                {
                                    inst.cc = i;
                                    found   = true;
                                    break;
                                }
                            }
                        }
                        else
                        {
                            for (std::uint8_t i = 0; i < fcmp_names.size(); ++i)
                            {
                                if (pred == fcmp_names[i])
                                {
                                    inst.cc = i;
                                    found   = true;
                                    break;
                                }
                            }
                        }
                        if (!found)
                        {
                            fail("bad predicate");
                        }
                        (void)parse_type();
                        type   = Type::I1;
                        inst.a = parse_prefixed('%');
                        expect(",");
                        inst.b = parse_prefixed('%');
                        break;
                    }
                    case Op::Select:
                        type   = parse_type();
                        inst.a = parse_prefixed('%');
                        expect(",");
                        inst.b = parse_prefixed('%');
                        expect(",");
                        inst.c = parse_prefixed('%');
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
                        type   = parse_type();
                        inst.a = parse_prefixed('%');
                        break;
                    case Op::Load:
                        type   = parse_type();
                        inst.a = parse_prefixed('%');
                        expect(",");
                        inst.imm = number();
                        break;
                    case Op::Store:
                        type   = parse_type();
                        inst.b = parse_prefixed('%');
                        expect(",");
                        inst.a = parse_prefixed('%');
                        expect(",");
                        inst.imm = number();
                        break;
                    case Op::MemCpy:
                    case Op::MemSet:
                        inst.a = parse_prefixed('%');
                        expect(",");
                        inst.b = parse_prefixed('%');
                        expect(",");
                        inst.imm = number();
                        break;
                    case Op::Call:
                        if (accept("variadic"))
                        {
                            inst.flags |= call_variadic;
                        }
                        type = parse_type();
                        inst.b =
                            static_cast<std::uint32_t>(func.operands.size());
                        skip_blanks();
                        if (cursor < end && *cursor == '@')
                        {
                            inst.imm = parse_symbol();
                        }
                        else
                        {
                            inst.imm = -1;
                            inst.a   = parse_prefixed('%');
                        }
                        expect("(");
                        if (!accept(")"))
                        {
                            do
                            {
                                func.operands.push_back(parse_prefixed('%'));
                                ++inst.c;
                            }
                            while (accept(","));
                            expect(")");
                        }
                        break;
                    case Op::Phi:
                        type = parse_type();
                        inst.b =
                            static_cast<std::uint32_t>(func.operands.size());
                        do
                        {
                            expect("[");
                            ValueId const val = parse_prefixed('%');
                            expect(",");
                            BlockId const from = parse_prefixed('b');
                            expect("]");
                            func.operands.push_back(val);
                            func.operands.push_back(from);
                            ++inst.c;
                        }
                        while (!failed && accept(","));
                        break;
                    case Op::Br:
                        inst.a = parse_prefixed('b');
                        ensure_block(func, inst.a);
                        break;
                    case Op::CondBr:
                        inst.a = parse_prefixed('%');
                        expect(",");
                        inst.b = parse_prefixed('b');
                        expect(",");
                        inst.c = parse_prefixed('b');
                        ensure_block(func, inst.b);
                        ensure_block(func, inst.c);
                        break;
                    case Op::Ret:
                        if (accept("void"))
                        {
                            inst.a = invalid_id;
                        }
                        else
                        {
                            (void)parse_type();
                            inst.a = parse_prefixed('%');
                        }
                        break;
                    case Op::Unreachable:
                    case Op::Fence:
                    case Op::Pause:
                    case Op::Trap:
                        break;
                    case Op::ReadGs64:
                        type     = Type::I64;
                        inst.imm = number();
                        break;
                    case Op::VAArea:
                    case Op::StackSave:
                        type = Type::Ptr;
                        break;
                    case Op::Xchg:
                    case Op::XAdd:
                    case Op::Cas:
                        type   = parse_type();
                        inst.a = parse_prefixed('%');
                        expect(",");
                        inst.b = parse_prefixed('%');
                        if (inst.op == Op::Cas)
                        {
                            expect(",");
                            inst.c = parse_prefixed('%');
                        }
                        break;
                    case Op::StackRestore:
                        inst.a = parse_prefixed('%');
                        break;
                    case Op::DynAlloca:
                        type   = Type::Ptr;
                        inst.a = parse_prefixed('%');
                        break;
                    default:
                        type   = parse_type();
                        inst.a = parse_prefixed('%');
                        expect(",");
                        inst.b = parse_prefixed('%');
                        break;
                }
                if (failed)
                {
                    return;
                }
                inst.type         = type;
                auto const ins_id = static_cast<InstId>(func.insts.size());
                if (dst != invalid_id && type != Type::Void)
                {
                    inst.dst = dst;
                    define_value(func, dst, type, ins_id);
                }
                func.insts.push_back(inst);
                func.blocks[block].insts.push_back(ins_id);
                if (!at_eol())
                {
                    fail("trailing text");
                }
            }

            void parse_function()
            {
                expect("@");
                std::string_view const name = word();
                std::vector<Type>      params;
                bool                   variadic = false;
                expect("(");
                if (!accept(")"))
                {
                    do
                    {
                        if (accept("..."))
                        {
                            variadic = true;
                            break;
                        }
                        if (params.size() == 64)
                        {
                            fail("too many parameters");
                            return;
                        }
                        params.push_back(parse_type());
                    }
                    while (!failed && accept(","));
                    expect(")");
                }
                expect("->");
                Type const             ret_type = parse_type();
                std::string_view const bword    = word();
                Binding                binding  = Binding::Global;
                for (std::uint8_t i = 0; i < binding_names.size(); ++i)
                {
                    if (bword == binding_names[i])
                    {
                        binding = static_cast<Binding>(i);
                        break;
                    }
                }
                expect("{");
                if (failed)
                {
                    return;
                }
                Func* func = module->add_function(
                    name,
                    ret_type,
                    params,
                    variadic,
                    binding
                );
                if (func == nullptr)
                {
                    fail("cannot define function");
                    return;
                }
                skip_line();
                BlockId block = invalid_id;
                while (!failed && cursor < end)
                {
                    skip_blanks();
                    if (cursor >= end)
                    {
                        break;
                    }
                    if (*cursor == '\n')
                    {
                        skip_line();
                        continue;
                    }
                    if (*cursor == '}')
                    {
                        skip_line();
                        return;
                    }
                    if (*cursor == 'b' && cursor + 1 < end && cursor[1] >= '0'
                        && cursor[1] <= '9')
                    {
                        block = parse_prefixed('b');
                        expect(":");
                        ensure_block(*func, block);
                        skip_line();
                        continue;
                    }
                    if (block == invalid_id)
                    {
                        fail("instruction outside a block");
                        return;
                    }
                    parse_inst(*func, block);
                    skip_line();
                }
                fail("unterminated function");
            }

            void parse_global()
            {
                expect("@");
                std::string_view const name    = word();
                std::string_view const bword   = word();
                Binding                binding = Binding::Global;
                for (std::uint8_t i = 0; i < binding_names.size(); ++i)
                {
                    if (bword == binding_names[i])
                    {
                        binding = static_cast<Binding>(i);
                        break;
                    }
                }
                std::string_view const sword   = word();
                DataSec                section = DataSec::RW;
                for (std::uint8_t i = 0; i < section_names.size(); ++i)
                {
                    if (sword == section_names[i])
                    {
                        section = static_cast<DataSec>(i);
                        break;
                    }
                }
                auto const align = static_cast<std::uint32_t>(number());
                auto const size  = static_cast<std::uint32_t>(number());
                if (failed)
                {
                    return;
                }
                std::vector<std::uint8_t> init;
                bool                      has_init = false;
                if (section != DataSec::BSS && accept("="))
                {
                    has_init = true;
                    init.assign(size, 0u);
                    skip_blanks();
                    for (std::uint32_t i = 0; i < size; ++i)
                    {
                        int digits[2];
                        for (int half = 0; half < 2; ++half)
                        {
                            char const c = (cursor < end) ? *cursor : '\0';
                            digits[half] =
                                (c >= '0' && c <= '9')   ? (c - '0')
                                : (c >= 'a' && c <= 'f') ? (c - 'a' + 10)
                                : (c >= 'A' && c <= 'F') ? (c - 'A' + 10)
                                                         : -1;
                            if (digits[half] < 0)
                            {
                                fail("hex data expected");
                                return;
                            }
                            ++cursor;
                        }
                        init[i] = static_cast<std::uint8_t>(
                            digits[0] * 16 + digits[1]
                        );
                    }
                }
                SymbolId const sym = module->add_data(
                    name,
                    size,
                    align,
                    has_init ? init.data() : nullptr,
                    section,
                    binding
                );
                if (sym == invalid_id)
                {
                    fail("cannot define data");
                }
            }
        };
    }  // namespace detail

    inline bool print_function(
        Module const& module,
        Func const&   func,
        ByteBuffer&   out
    )
    {
        auto const& info = module.symbols[func.symbol];
        detail::emit_fmt(out, "func @{}(", module.symbol_name(func.symbol));
        for (std::uint32_t i = 0; i < func.param_count; ++i)
        {
            detail::emit_fmt(
                out,
                "{}{}",
                i ? ", " : "",
                type_name(func.value_type(i))
            );
        }
        detail::emit_fmt(
            out,
            "{}) -> {} {} {{\n",
            func.variadic ? ", ..." : "",
            type_name(func.ret_type),
            detail::binding_names[static_cast<std::size_t>(info.binding)]
        );
        for (BlockId b = 0; b < func.blocks.size(); ++b)
        {
            detail::emit_fmt(out, "b{}:\n", b);
            for (InstId ins_id : func.blocks[b].insts)
            {
                Inst const& inst = func.insts[ins_id];
                if (inst.op == Op::Param)
                {
                    continue;
                }
                detail::print_inst(module, func, inst, out);
            }
        }
        out.push_text("}\n");
        return true;
    }

    inline bool print_module(Module const& module, ByteBuffer& out)
    {
        for (SymbolId sym = 0; sym < module.symbols.size(); ++sym)
        {
            auto const& info = module.symbols[sym];
            if (info.kind == SymKind::Data && info.defined)
            {
                detail::emit_fmt(
                    out,
                    "global @{} {} {} {} {}",
                    module.symbol_name(sym),
                    detail::binding_names
                        [static_cast<std::size_t>(info.binding)],
                    detail::section_names
                        [static_cast<std::size_t>(info.section)],
                    info.align,
                    info.size
                );
                if (info.section != DataSec::BSS)
                {
                    out.push_text(" =");
                    for (std::uint32_t i = 0; i < info.size; ++i)
                    {
                        detail::emit_fmt(
                            out,
                            "{}{:02x}",
                            i == 0 ? " " : "",
                            module.data.data()[info.data_offset + i]
                        );
                    }
                }
                out.push_char('\n');
            }
            else if (info.kind == SymKind::Func && !info.defined)
            {
                detail::emit_fmt(out, "declare @{}\n", module.symbol_name(sym));
            }
            else if (info.kind == SymKind::Unknown)
            {
                detail::emit_fmt(out, "extern @{}\n", module.symbol_name(sym));
            }
        }
        for (auto const& reloc : module.relocs)
        {
            detail::emit_fmt(
                out,
                "reloc @{} {} @{} {}\n",
                module.symbol_name(reloc.owner),
                reloc.offset,
                module.symbol_name(reloc.target),
                reloc.addend
            );
        }
        for (auto const& fn : module.funcs)
        {
            print_function(module, *fn, out);
        }
        return true;
    }

    [[nodiscard]] inline std::unique_ptr<Module> parse_module(
        std::string_view text,
        Diag*            diag = nullptr
    )
    {
        auto             mod = std::make_unique<Module>();
        detail::IRParser p{
            text.data(),
            text.data() + text.size(),
            mod.get(),
            diag,
            1,
            false
        };
        while (!p.failed && p.cursor < p.end)
        {
            p.skip_blanks();
            if (p.cursor >= p.end)
            {
                break;
            }
            if (*p.cursor == '\n')
            {
                p.skip_line();
                continue;
            }
            std::string_view const w = p.word();
            if (w == "func")
            {
                p.parse_function();
                continue;
            }
            if (w == "global")
            {
                p.parse_global();
            }
            else if (w == "declare")
            {
                SymbolId const sym = p.parse_symbol();
                if (sym != invalid_id
                    && mod->symbols[sym].kind == SymKind::Unknown)
                {
                    mod->symbols[sym].kind = SymKind::Func;
                }
            }
            else if (w == "extern")
            {
                (void)p.parse_symbol();
            }
            else if (w == "reloc")
            {
                SymbolId const owner  = p.parse_symbol();
                auto const     offset = static_cast<std::uint32_t>(p.number());
                SymbolId const target = p.parse_symbol();
                auto const     addend = p.number();
                if (!p.failed)
                {
                    mod->add_data_reloc(owner, offset, target, addend);
                }
            }
            else
            {
                p.fail("unknown top-level item");
            }
            if (!p.failed && !p.at_eol())
            {
                p.fail("trailing text");
            }
            p.skip_line();
        }
        if (p.failed)
        {
            return nullptr;
        }
        return mod;
    }

}  // namespace light::codegen
