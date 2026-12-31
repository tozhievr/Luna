/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Fabric;

export namespace luna::skarn
{
    auto Letter(char c) noexcept -> bool
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    }

    auto Digit(char c) noexcept -> bool { return c >= '0' && c <= '9'; }

    struct Reader
    {
        Text input;
        unsigned pos = 0;
        Error error = Error::Ok;

        auto Skip() noexcept -> void
        {
            while (pos < input.size())
            {
                char c = input[pos];
                if (c == ';')
                    while (pos < input.size() && input[pos] != 10) ++pos;
                else if (c == ' ' || c == 10 || c == 13 || c == 9) ++pos;
                else break;
            }
        }

        auto Take(char c) noexcept -> bool
        {
            Skip();
            if (pos >= input.size() || input[pos] != c) return false;
            ++pos;
            return true;
        }

        auto Need(char c) noexcept -> void
        {
            if (error == Error::Ok && !Take(c)) error = Error::Syntax;
        }

        auto GetWord() noexcept -> Text
        {
            Skip();
            auto start = pos;
            while (pos < input.size() && (Letter(input[pos]) || Digit(input[pos]) || input[pos] == '.')) ++pos;
            if ((pos == start || pos - start > 128) && error == Error::Ok) error = Error::Syntax;
            return input.sub(start, pos - start);
        }

        auto Number() noexcept -> Word
        {
            bool minus = Take('-');
            if (pos == input.size() || !Digit(input[pos])) error = Error::Syntax;
            Word n = 0;
            while (pos < input.size() && Digit(input[pos]))
            {
                Word d = static_cast<Word>(input[pos++] - '0');
                if (n > (0xffffffffffffffffull - d) / 10) error = Error::Limit;
                n = n * 10 + d;
            }
            return minus ? 0ull - n : n;
        }

        auto Lookup(const Function& f, Text name) const noexcept -> Index
        {
            for (Index i = f.count; i; --i)
                if (Equal(name, f.info[i - 1].name)) return i - 1;
            return none;
        }

        auto Define(Function& f, Text name, Node node, Word imm, Index extra, bool secret) noexcept -> Index
        {
            if (error != Error::Ok) return none;
            if (f.count >= value_limit) error = Error::Limit;
            else if (!name.empty() && Lookup(f, name) != none) error = Error::Duplicate;
            if (error != Error::Ok) return none;
            Index id = f.count++;
            f.nodes[id] = node;
            auto& info = f.info[id];
            info.name = name;
            info.immediate = imm;
            info.extra = extra;
            info.block = f.blocks ? f.blocks - 1 : 0;
            info.secret = secret;
            return id;
        }

        auto Parameters(Function& f, Index limit = arity_limit) noexcept -> void
        {
            if (Take(')')) return;
            auto start = f.count;
            do
            {
                Need('%');
                auto name = GetWord();
                Need(':');
                auto type = GetWord();
                bool secret = Equal(type, text("secret"));
                if (secret) type = GetWord();
                Node n{Op::Param, 0, Type::Invalid, none, none};
                if (Equal(type, text("ptr"))) n.type = Type::Ptr;
                if (Equal(type, text("i64"))) n.type = Type::I64;
                if (Equal(type, text("i1"))) n.type = Type::I1;
                Word region = 0;
                if (Equal(type, text("mem")))
                {
                    Need('<');
                    region = Number();
                    if (region >= class_limit) error = Error::Limit;
                    Need('>');
                    n.type = Type::Memory;
                }
                if (n.type == Type::Invalid) error = Error::TypeMismatch;
                if (f.count - start >= limit) error = Error::Limit;
                Define(f, name, n, region, none, secret);
            } while (error == Error::Ok && Take(','));
            Need(')');
        }

        auto GetValue(Function& f, unsigned depth = 0) noexcept -> Index
        {
            if (error != Error::Ok) return none;
            if (Take('('))
            {
                if (depth > 48)
                {
                    error = Error::Limit;
                    return none;
                }
                auto id = GetExpression(f, Text{}, depth + 1);
                Need(')');
                return id;
            }
            Need('%');
            auto id = Lookup(f, GetWord());
            if (id == none && error == Error::Ok) error = Error::Undefined;
            return id;
        }

        auto GetExpression(Function& f, Text name, unsigned depth) noexcept -> Index
        {
            auto token = GetWord();
            Node n{Op::Count, 0, Type::Invalid, none, none};
            while (token.size() > 4)
            {
                unsigned width = 4;
                auto suffix = token.sub(token.size() - width, width);
                unsigned flag = 0;
                if (Equal(suffix, text(".nsw"))) flag = no_signed_wrap;
                else if (Equal(suffix, text(".nuw"))) flag = no_unsigned_wrap;
                else if (token.size() > 6 && Equal(token.sub(token.size() - 6, 6), text(".exact")))
                {
                    flag = exact_result;
                    width = 6;
                }
                else break;
                if (n.flags & flag)
                {
                    error = Error::Syntax;
                    return none;
                }
                n.flags = static_cast<std::uint16_t>(n.flags | flag);
                token = token.sub(0, token.size() - width);
            }
            for (unsigned i = 1; i < static_cast<unsigned>(Op::Count); ++i)
                if (Equal(Mnemonic(static_cast<Op>(i)), token)) n.op = static_cast<Op>(i);
            if (n.op == Op::Frame || n.op == Op::Element || n.op == Op::Call || n.op == Op::CallMemory || n.op == Op::Count || !ValidFlags(n.op, n.flags))
            {
                error = Error::Unsupported;
                return none;
            }
            auto s = GetSpec(n.op);
            n.type = s.result;
            Index extra = none;
            Word imm = 0;
            if (s.arity) n.a = GetValue(f, depth);
            if (s.arity >= 2)
            {
                Need(',');
                n.b = GetValue(f, depth);
            }
            if (s.arity == 3)
            {
                Need(',');
                extra = GetValue(f, depth);
            }
            if (n.op == Op::Gep) Need(',');
            if (n.op == Op::Const || n.op == Op::Gep) imm = Number();
            return Define(f, name, n, imm, extra, false);
        }

        auto GetEdge(Function& f, Edge& e) noexcept -> void
        {
            Need('^');
            e.label = GetWord();
            e.count = 0;
            if (Take('(') && !Take(')'))
            {
                do
                {
                    if (e.count >= arity_limit)
                    {
                        error = Error::Limit;
                        return;
                    }
                    e.args[e.count++] = GetValue(f);
                } while (error == Error::Ok && Take(','));
                Need(')');
            }
        }

        auto Call(Function& f, Text result) noexcept -> void
        {
            Text outputs[class_limit];
            Index tokens = 0;
            do
            {
                if (tokens == class_limit)
                {
                    error = Error::Limit;
                    return;
                }
                Need('%');
                outputs[tokens++] = GetWord();
            } while (error == Error::Ok && Take(','));
            Need('=');
            auto opcode = GetWord();
            Type type = Type::I64;
            if (Equal(opcode, text("call.ptr"))) type = Type::Ptr;
            else if (Equal(opcode, text("call.i1"))) type = Type::I1;
            else if (!Equal(opcode, text("call.i64"))) error = Error::Syntax;
            Need('@');
            if (f.calls >= call_limit)
            {
                error = Error::Limit;
                return;
            }
            Index site = f.calls++;
            auto& callsite = f.sites[site];
            callsite.symbol = GetWord();
            callsite.count = 0;
            if (!SymbolName(callsite.symbol)) error = Error::Syntax;
            Need('(');
            if (!Take(')'))
            {
                do
                {
                    if (callsite.count == signature_limit)
                    {
                        error = Error::Limit;
                        return;
                    }
                    callsite.args[callsite.count++] = GetValue(f);
                } while (error == Error::Ok && Take(','));
                Need(')');
            }
            Need(',');
            auto token = GetValue(f);
            callsite.tokens = tokens;
            for (Index k = 1; k < tokens; ++k)
            {
                Need(',');
                callsite.extra[k - 1] = GetValue(f);
            }
            Node callee{Op::Call, 0, type, token, site};
            Index id = Define(f, result, callee, 0, none, false);
            Node effect{Op::CallMemory, 0, Type::Memory, id, none};
            for (Index k = 0; k < tokens; ++k) Define(f, outputs[k], effect, 0, none, false);
        }

        auto GetBlock(Function& f) noexcept -> void
        {
            if (f.blocks >= block_limit)
            {
                error = Error::Limit;
                return;
            }
            Need('^');
            auto& b = f.cfg[f.blocks++];
            b.label = GetWord();
            b.first = f.count;
            if (Take('(')) Parameters(f);
            b.params = f.count - b.first;
            Need(':');
            while (error == Error::Ok && Take('%'))
            {
                auto name = GetWord();
                if (Take(',')) Call(f, name);
                else
                {
                    Need('=');
                    GetExpression(f, name, 0);
                }
            }
            if (error != Error::Ok) return;
            auto t = GetWord();
            b.value = none;
            b.tokens = 0;
            if (Equal(t, text("ret")))
            {
                b.term = Term::Return;
                b.value = GetValue(f);
                while (error == Error::Ok && Take(','))
                {
                    if (b.tokens >= class_limit)
                    {
                        error = Error::Limit;
                        return;
                    }
                    b.memory[b.tokens++] = GetValue(f);
                }
            }
            else if (Equal(t, text("br")))
            {
                b.term = Term::Branch;
                b.value = GetValue(f);
                Need(',');
                GetEdge(f, b.yes);
                Need(',');
                GetEdge(f, b.no);
            }
            else if (Equal(t, text("jump")))
            {
                b.term = Term::Jump;
                GetEdge(f, b.yes);
            }
            else if (Equal(t, text("unreachable"))) b.term = Term::Unreachable;
            else error = Error::Syntax;
            b.end = f.count;
        }

        auto Read(Text source, Function& f) noexcept -> Error
        {
            input = source;
            pos = 0;
            error = Error::Ok;
            f.localBytes = 0;
            f.calls = 0;
            f.blocks = 0;
            f.count = 0;
            if (source.size() > 1048576) return Error::Limit;
            if (!Equal(GetWord(), text("fn"))) return Error::Syntax;
            Need('@');
            f.name = GetWord();
            if (f.name.empty() || !Letter(f.name[0])) return Error::Syntax;
            Need('(');
            Parameters(f, signature_limit);
            if (error != Error::Ok) return error;
            f.inputs = f.count;
            Need('-');
            Need('>');
            auto result = GetWord();
            if (Equal(result, text("i64"))) f.result = Type::I64;
            else if (Equal(result, text("ptr"))) f.result = Type::Ptr;
            else if (Equal(result, text("i1"))) f.result = Type::I1;
            else return Error::TypeMismatch;
            Need('{');
            while (error == Error::Ok && !Take('}')) GetBlock(f);
            if (error != Error::Ok) return error;
            Skip();
            if (!f.blocks || pos != input.size()) return Error::Syntax;
            for (Index i = 0; i < f.blocks; ++i)
            {
                auto& b = f.cfg[i];
                for (Index k = 0; k < i; ++k)
                    if (Equal(f.cfg[k].label, b.label)) return Error::Duplicate;
                for (unsigned j = 0; j < Successors(b.term); ++j)
                {
                    auto& e = j ? b.no : b.yes;
                    e.target = none;
                    for (Index k = 0; k < f.blocks; ++k)
                        if (Equal(f.cfg[k].label, e.label)) e.target = k;
                    if (e.target == none) return Error::Undefined;
                }
            }
            return Error::Ok;
        }
    };
}
