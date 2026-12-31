/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Opcodes;

export namespace luna::skarn
{
    using Word = std::uint64_t;
    using Index = unsigned;
    constexpr Index none = 0xffffffffu;
    constexpr unsigned local_byte_limit = 4096;
    constexpr unsigned value_limit = 2048;
    constexpr unsigned block_limit = 64;
    constexpr unsigned arity_limit = 8;
    constexpr unsigned class_limit = 8;
    constexpr unsigned signature_limit = 16;
    enum class Stage : unsigned { Semantic, Core, Selected, Allocated };
    enum class Error : unsigned
    {
        Ok, Syntax, Limit, Duplicate, Undefined, TypeMismatch, Dominance, Token,
        Unreachable, Trap, Poison, Budget, Unsupported, Secret, InvalidMachine
    };

    auto Equal(Text a, Text b) noexcept -> bool
    {
        if (a.size() != b.size()) return false;
        for (unsigned i = 0; i < a.size(); ++i)
            if (a[i] != b[i]) return false;
        return true;
    }

    constexpr unsigned no_signed_wrap = 1;
    constexpr unsigned no_unsigned_wrap = 2;
    constexpr unsigned exact_result = 4;

    auto ValidFlags(Op op, unsigned flags) noexcept -> bool
    {
        if (!flags) return true;
        if (op == Op::Add || op == Op::Sub || op == Op::Mul || op == Op::Shl)
            return (flags & ~(no_signed_wrap | no_unsigned_wrap)) == 0;
        return flags == exact_result && (op == Op::UDiv || op == Op::LShr || op == Op::AShr);
    }

    struct Node
    {
        Op op;
        std::uint16_t flags;
        Type type;
        Index a;
        Index b;
    };
    static_assert(sizeof(Node) == 16);

    struct Info
    {
        Text name;
        Word immediate;
        Index block;
        Index extra;
        bool secret;
    };

    struct Edge
    {
        Text label;
        Index target;
        unsigned count;
        Index args[arity_limit];
    };

    enum class Term : unsigned { Return, Jump, Branch, Unreachable };

    struct Block
    {
        Text label;
        Index first;
        Index params;
        Index end;
        Term term;
        Index value;
        Index tokens = 0;
        Index memory[class_limit];
        Edge yes;
        Edge no;
    };

    constexpr unsigned call_limit = 128;

    struct CallSite
    {
        Text symbol;
        unsigned count;
        Index args[signature_limit];
        Index tokens = 1;
        Index extra[class_limit - 1];
    };

    auto SymbolName(Text s) noexcept -> bool
    {
        if (s.empty() || s.size() > 128) return false;
        for (unsigned i = 0; i < s.size(); ++i)
        {
            char c = s[i];
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_') continue;
            if (i && ((c >= '0' && c <= '9') || c == '.')) continue;
            return false;
        }
        return true;
    }

    auto Scalar(Type type) noexcept -> bool
    {
        return type == Type::I1 || type == Type::I64 || type == Type::Ptr;
    }

    struct Function
    {
        Text name;
        Type result = Type::I64;
        Index inputs;
        Index count;
        Index blocks;
        Node nodes[value_limit];
        Info info[value_limit];
        Block cfg[block_limit];
        // Private local objects lie below allocator spill and save slots.
        unsigned localBytes = 0;
        unsigned calls = 0;
        CallSite sites[call_limit];
    };

    auto Successors(Term term) noexcept -> unsigned
    {
        return term == Term::Branch ? 2u : (term == Term::Jump ? 1u : 0u);
    }

    auto Arity(const Function& f, Index id) noexcept -> unsigned
    {
        const auto& n = f.nodes[id];
        if (n.op == Op::Call) return f.sites[n.b].tokens + f.sites[n.b].count;
        return GetSpec(n.op).arity;
    }

    auto Operand(const Function& f, Index id, unsigned i) noexcept -> Index
    {
        if (i == 0) return f.nodes[id].a;
        if (f.nodes[id].op == Op::Call)
        {
            const auto& site = f.sites[f.nodes[id].b];
            return i < site.tokens ? site.extra[i - 1] : site.args[i - site.tokens];
        }
        if (i == 1) return f.nodes[id].b;
        return f.info[id].extra;
    }
}
