/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Reader;

export namespace luna::skarn
{
    struct Writer
    {
        Buffer bytes;
        unsigned size = 0;
        bool full = false;

        auto Put(char c) noexcept -> void
        {
            if (size < bytes.size()) bytes[size++] = c;
            else full = true;
        }

        auto Emit(Text t) noexcept -> void
        {
            for (unsigned i = 0; i < t.size(); ++i) Put(t[i]);
        }

        auto Number(Word x) noexcept -> void
        {
            if (x >= 10) Number(x / 10);
            Put(static_cast<char>(48 + x % 10));
        }

        auto GetId(Index i) noexcept -> void
        {
            Emit(text("%v"));
            Number(i);
        }

        auto GetTypeName(Type type, Word region = 0) noexcept -> void
        {
            if (type == Type::Memory)
            {
                Emit(text("mem<"));
                Number(region);
                Put('>');
            }
            else if (type == Type::Ptr) Emit(text("ptr"));
            else if (type == Type::I1) Emit(text("i1"));
            else Emit(text("i64"));
        }

        auto Params(const Function& f, Index first, Index count) noexcept -> void
        {
            Put('(');
            for (Index i = first; i < first + count; ++i)
            {
                if (i != first) Emit(text(", "));
                GetId(i);
                Emit(text(": "));
                if (f.info[i].secret) Emit(text("secret "));
                GetTypeName(f.nodes[i].type, f.info[i].immediate);
            }
            Put(')');
        }

        auto GetEdge(const Edge& e) noexcept -> void
        {
            Put('^');
            Emit(e.label);
            Put('(');
            for (unsigned j = 0; j < e.count; ++j)
            {
                if (j) Emit(text(", "));
                GetId(e.args[j]);
            }
            Put(')');
        }

        auto Print(const Function& f) noexcept -> void
        {
            Emit(text("fn @"));
            Emit(f.name);
            Params(f, 0, f.inputs);
            Emit(text(" -> "));
            GetTypeName(f.result);
            Emit(text(" {\n"));
            for (Index i = 0; i < f.blocks; ++i)
            {
                const auto& b = f.cfg[i];
                Put('^');
                Emit(b.label);
                if (b.params) Params(f, b.first, b.params);
                Emit(text(":\n"));
                for (Index k = b.first + b.params; k < b.end; ++k)
                {
                    const auto& n = f.nodes[k];
                    Emit(text("  "));
                    GetId(k);
                    if (n.op == Op::Call)
                    {
                        const auto& site = f.sites[n.b];
                        for (Index j = 1; j <= site.tokens; ++j)
                        {
                            Emit(text(", "));
                            GetId(k + j);
                        }
                        Emit(text(" = call."));
                        GetTypeName(n.type);
                        Emit(text(" @"));
                        Emit(site.symbol);
                        Put('(');
                        for (unsigned j = 0; j < site.count; ++j)
                        {
                            if (j) Emit(text(", "));
                            GetId(site.args[j]);
                        }
                        Put(')');
                        for (Index j = 0; j < site.tokens; ++j)
                        {
                            Emit(text(", "));
                            GetId(Operand(f, k, j));
                        }
                        Put(10);
                        k += site.tokens;
                        continue;
                    }
                    Emit(text(" = "));
                    Emit(Mnemonic(n.op));
                    if (n.flags & no_signed_wrap) Emit(text(".nsw"));
                    if (n.flags & no_unsigned_wrap) Emit(text(".nuw"));
                    if (n.flags & exact_result) Emit(text(".exact"));
                    for (unsigned j = 0; j < GetSpec(n.op).arity; ++j)
                    {
                        if (j) Put(',');
                        Put(' ');
                        GetId(Operand(f, k, j));
                    }
                    if (n.op == Op::Const || n.op == Op::Gep)
                    {
                        if (n.op == Op::Gep) Put(',');
                        Put(' ');
                        Number(f.info[k].immediate);
                    }
                    Put(10);
                }
                if (b.term == Term::Return)
                {
                    Emit(text("  ret "));
                    GetId(b.value);
                    for (Index j = 0; j < b.tokens; ++j)
                    {
                        Emit(text(", "));
                        GetId(b.memory[j]);
                    }
                }
                else if (b.term == Term::Branch)
                {
                    Emit(text("  br "));
                    GetId(b.value);
                    Emit(text(", "));
                    GetEdge(b.yes);
                    Emit(text(", "));
                    GetEdge(b.no);
                }
                else if (b.term == Term::Jump)
                {
                    Emit(text("  jump "));
                    GetEdge(b.yes);
                }
                else Emit(text("  unreachable"));
                Put(10);
            }
            Emit(text("}\n"));
        }
    };
}
