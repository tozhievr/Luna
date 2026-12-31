/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Core.CachedFunctions;

export namespace luna
{
    // A record opens a scope. Its members follow in declaration order.
    // Local variables and method parameter scopes never enter the stream.
    struct RecordPrefix
    {
        using Id = sema::Id;
        using Kind = sema::NameKind;
        static constexpr Id none = sema::none;
        static constexpr unsigned Record = 1;
        static constexpr unsigned Field = 2;
        static constexpr unsigned Method = 3;
        static constexpr unsigned Function = 4;
        static constexpr unsigned Destructor = 5;
        static constexpr unsigned Assignment = 6;
        CachedFunctions codec;

        // Special names span two tokens. Resolve the end from the token
        // map because trivia can shrink between scanning and packing.
        auto NameEnd(const Session& s, unsigned token, unsigned tag) const noexcept -> unsigned
        {
            using K = lex::Kind;
            if (token >= s.originCount) return none;
            auto kind = s.tokens[token].kind;
            if (tag != Destructor && tag != Assignment)
                return kind == K::Identifier ? token : none;
            if (token + 1 >= s.originCount) return none;
            auto next = s.tokens[token + 1].kind;
            if (tag == Destructor && kind == K::BitwiseNot && next == K::Identifier) return token + 1;
            if (tag == Assignment && kind == K::KwOperator && next == K::Assign) return token + 1;
            return none;
        }

        auto Encode(Session& s, unsigned definitions) noexcept -> bool
        {
            const auto& store = s.analyzer.expressions.store;
            auto& wire = codec.wire;
            Id members = none;
            unsigned functions = 0;
            for (Id i = s.retained.symbols; i < store.symbol_count; ++i)
            {
                const auto& item = s.symbols[i];
                if (item.scope && item.scope != members) continue;
                if (!item.scope) members = none;
                Id token = codec.Token(s, item.point);
                if (token == none || item.hidden || item.restricted || item.is_final || item.abstract) return false;
                unsigned tag = 0;
                if (item.kind == Kind::Type && !item.scope && item.type == sema::RecordType(i))
                {
                    if (item.members >= store.scope_count) return false;
                    const auto& scope = s.scopes[item.members];
                    if (scope.owner != i || scope.first_base != none || scope.first_virtual != none
                        || scope.first_conversion != none)
                        return false;
                    members = item.members;
                    tag = Record;
                }
                else if (item.kind == Kind::Variable && item.scope)
                {
                    if (item.body.id != none || item.rank || item.has_constant) return false;
                    tag = Field;
                }
                else if (item.kind == Kind::Function)
                {
                    tag = item.scope ? Method : Function;
                    if (!item.scope) ++functions;
                    else if (s.scopes[members].destructor == i) tag = Destructor;
                    else if (s.tokens[token].kind == lex::Kind::KwOperator) tag = Assignment;
                }
                else return false;
                Id end = NameEnd(s, token, tag);
                if (end == none || s.choices[end] + s.tokens[end].length - item.point != item.name.size())
                    return false;
                unsigned flags = (item.readonly ? 8u : 0u) | (item.nonthrowing ? 16u : 0u)
                    | (item.implicit_nonthrowing ? 32u : 0u) | (item.exception_specified ? 64u : 0u);
                wire.Put(((token - codec.first) << 8) | flags | tag);
                if (tag != Record && !codec.WriteType(s, item.type)) return false;
                if (item.kind == Kind::Function && !codec.WriteSignature(s, item)) return false;
            }
            return !wire.failed && wire.pos && functions == s.definitionCount - definitions;
        }

        auto Decode(Session& s, sema::Interface& table) noexcept -> bool
        {
            auto& wire = codec.wire;
            Id scope = none;
            Id last = none;
            while (!wire.failed && wire.pos < wire.bytes.size())
            {
                unsigned header = wire.Get();
                unsigned tag = header & 7;
                unsigned token = codec.first + (header >> 8);
                Id end = NameEnd(s, token, tag);
                if (end == none
                    || table.symbols >= sizeof(s.symbols) / sizeof(s.symbols[0])) return false;
                Id id = table.symbols;
                sema::Declaration item{};
                item.point = s.origins[token].position;
                unsigned length = s.origins[end].position + s.tokens[end].length - item.point;
                item.name = written(buffer(s.source), item.point + length).sub(item.point, length);
                item.definition = item.point;
                item.readonly = (header & 8) != 0;
                item.nonthrowing = (header & 16) != 0;
                item.implicit_nonthrowing = (header & 32) != 0;
                item.exception_specified = (header & 64) != 0;
                if (tag == Record || tag == Function)
                {
                    scope = none;
                    item.scope = 0;
                    item.previous = table.head;
                }
                else
                {
                    if (scope == none || (tag != Method && tag != Field
                        && tag != Destructor && tag != Assignment)) return false;
                    item.scope = scope;
                    item.previous = s.scopes[scope].head;
                }
                if (tag == Record)
                {
                    if (table.scopes >= sizeof(s.scopes) / sizeof(s.scopes[0])
                        || table.scopes > sizeof(s.aliases) / sizeof(s.aliases[0])) return false;
                    scope = table.scopes++;
                    last = none;
                    s.scopes[scope] = sema::Scope{0, none, item.point, item.point + length};
                    s.scopes[scope].owner = id;
                    item.members = scope;
                    item.type = sema::RecordType(id);
                    item.kind = Kind::Type;
                }
                else
                {
                    item.type = codec.ReadType(s, table, item.point);
                    if (item.type == sema::Type::Invalid) return false;
                    if (tag == Field)
                    {
                        if (last == none) s.symbols[s.scopes[scope].owner].first_field = id;
                        else s.symbols[last].next_field = id;
                        last = id;
                    }
                    else
                    {
                        item.kind = Kind::Function;
                        if (!codec.ReadSignature(s, table, item)) return false;
                        if (tag == Destructor)
                        {
                            if (s.scopes[scope].destructor != none) return false;
                            s.scopes[scope].destructor = id;
                        }
                        if (tag == Assignment) s.scopes[scope].assignment = id;
                    }
                }
                if (item.scope) s.scopes[scope].head = id;
                else table.head = id;
                s.symbols[table.symbols++] = item;
            }
            return !wire.failed && table.symbols > s.retained.symbols;
        }
    };
}
