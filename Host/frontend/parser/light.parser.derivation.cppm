// Selected grammar derivations. No session identifiers or host pointers.
export module light.parser.derivation;
import std;
import light.parser.earley;

export namespace light::parser::generalized::derivation
{
    // The recipe uses generated rule ordinals. Reject an incompatible table
    // even when the outer module container version has not changed.
    inline constexpr std::uint64_t schema = [] {
        std::uint64_t hash = 14695981039346656037ull;
        auto mix = [&](std::uint64_t n) { hash = (hash ^ n) * 1099511628211ull; };
        for (auto const& s : cfg::symbols)
        {
            for (unsigned char c : s.name) mix(c);
            mix(unsigned(s.token));
            mix(unsigned(s.terminal));
        }
        for (auto const& r : cfg::rules)
        {
            mix(r.lhs);
            mix(r.size);
            mix(unsigned(r.kind));
            mix(unsigned(r.predicate));
            mix(unsigned(r.feature));
            mix(r.draft29);
            for (auto child : cfg::Right(r)) mix(child);
        }
        return hash;
    }();

    inline void put(std::string& bytes, std::uint64_t n)
    {
        while (n >= 128)
        {
            bytes.push_back(static_cast<char>((n & 127) | 128));
            n >>= 7;
        }
        bytes.push_back(static_cast<char>(n));
    }

    [[noreturn]] inline void invalid()
    {
        throw std::invalid_argument("invalid LBMI syntax section");
    }

    inline std::uint32_t take(std::string_view& bytes)
    {
        std::uint32_t n{};
        for (unsigned shift = 0; shift <= 28; shift += 7)
        {
            if (bytes.empty()) invalid();
            auto c = static_cast<unsigned char>(bytes.front());
            bytes.remove_prefix(1);
            if (shift == 28 && c > 15) invalid();
            n |= std::uint32_t(c & 127) << shift;
            if (!(c & 128))
            {
                if (shift && !c) invalid();
                return n;
            }
        }
        invalid();
    }

    inline void write_range(std::string& bytes, ByteRange r)
    {
        put(bytes, r.begin);
        put(bytes, r.length);
    }

    inline ByteRange read_range(std::string_view& bytes, std::size_t length)
    {
        ByteRange r{take(bytes), take(bytes)};
        if (!r.fits(length)) invalid();
        return r;
    }

    // Records are emitted in postorder. A reduction normally spans the
    // first and last child, so only exceptional ranges need explicit offsets.
    inline constexpr Index reference = 2 + 2 * std::size(cfg::rules);

    // Region 4 has no history references. The two first unused opcodes
    // encode one-token type specifiers and plain declarator names.
    inline constexpr Index type_leaf = reference;
    inline constexpr Index name_leaf = reference + 1;
    inline constexpr auto type_symbol = cfg::Find("decl-specifier-seq");
    inline constexpr auto name_symbol = cfg::Find("declarator");
    inline constexpr auto signature_rule = std::numeric_limits<std::uint16_t>::max();
    static_assert(std::size(cfg::rules) < signature_rule);

    inline bool simple_type(T t) noexcept
    {
        switch (t)
        {
            case T::Identifier:
            case T::KwInt: case T::KwSigned: case T::KwUnsigned:
            case T::KwLong: case T::KwShort: case T::KwChar:
            case T::KwBool: case T::KwFloat: case T::KwDouble:
            case T::KwVoid: return true;
            default: return false;
        }
    }

    struct Writer
    {
        std::string bytes;
        ByteOffset cursor{};
        std::size_t depth{};
        bool valid = true, shared = false;
        struct Leaf
        {
            std::size_t begin, end, token;
            Index code;
        };
        std::vector<Leaf> leaves;
        std::size_t last_token{};
        T last_kind = T::Invalid;
        ByteRange last_range{};

        void signature(cfg::Symbol symbol, ByteRange range, std::size_t start)
        {
            if (shared || (symbol != type_symbol && symbol != name_symbol)
                || range != last_range || !range.length || last_token < start
                || (!leaves.empty() && leaves.back().end > start)) return;
            if (symbol == name_symbol ? last_kind != T::Identifier : !simple_type(last_kind))
                return;
            leaves.push_back({start, bytes.size(), last_token,
                              symbol == type_symbol ? type_leaf : name_leaf});
        }

        std::string finish()
        {
            // Do not invalidate postorder ordinals used by a shared subtree.
            // Only commit substitutions after the entire region is known.
            if (shared || leaves.empty())
            {
                bytes.insert(bytes.begin(), char(0));
                bytes.push_back(char(0));
                return std::move(bytes);
            }
            std::string result(1, char(4));
            std::size_t offset = 0;
            for (auto leaf : leaves)
            {
                result.append(bytes, offset, leaf.begin - offset);
                put(result, leaf.code);
                auto tail = std::string_view(bytes).substr(leaf.token + 1);
                auto before = tail.size();
                // Retain the original token kind, gap and width. The next
                // token is still relative to the very same byte offset.
                take(tail);
                take(tail);
                take(tail);
                result.append(bytes, leaf.token + 1, before - tail.size());
                offset = leaf.end;
            }
            result.append(bytes, offset);
            result.push_back(char(0));
            return result;
        }

        void token(T kind, ByteRange r)
        {
            if (r.begin < cursor) valid = false;
            last_token = bytes.size();
            last_kind = kind;
            last_range = r;
            put(bytes, 1);
            put(bytes, unsigned(kind));
            put(bytes, r.begin - cursor);
            put(bytes, r.length);
            cursor = r.end();
            ++depth;
        }

        void reduce(cfg::RuleId rule, ByteRange range, Forest const& forest,
                    std::span<Index const> children)
        {
            if (children.size() > depth) valid = false;
            depth = depth + 1 - children.size();
            bool explicit_range = children.empty()
                || forest.node(children.front()).range.begin != range.begin
                || forest.node(children.back()).range.end() != range.end();
            put(bytes, 2 + 2 * rule + unsigned(explicit_range));
            if (explicit_range) write_range(bytes, range);
        }
    };
}
