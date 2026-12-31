/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Bridge.StatementCursor;
import Lexer.Number;

export namespace luna::bridge
{
    struct Fields
    {
        using K = lex::Kind;
        using T = sema::Type;
        unsigned next = sema::none;

        // Match by declaration position, not by spelling. Aliases with the
        // same name can resolve to different scalar types in sibling scopes.
        auto Begin(const StatementCursor& cursor, unsigned point) noexcept -> void
        {
            auto store = cursor.expression.semantics;
            if (!store) return;
            for (unsigned i = store->symbol_count; i; --i)
            {
                const auto& item = store->symbols[i - 1];
                if (item.point == point && item.kind == sema::NameKind::Type && sema::GetRecord(item.type))
                {
                    next = item.first_field;
                    return;
                }
            }
        }

        auto Initializer(StatementCursor& cursor, Text source, T type, skarn::Word& value) noexcept -> bool
        {
            if (cursor.next >= cursor.columns.size()) return false;
            if (sema::GetEnumeration(type))
            {
                const auto& store = *cursor.expression.semantics;
                unsigned owner = sema::RecordId(type);
                if (owner >= store.symbol_count) return false;
                auto scope = store.symbols[owner].members;
                if (scope >= store.scope_count) return false;
                auto name = cursor.Identifier(source);
                while (!name.empty() && cursor.Take(K::ScopeResolution)) name = cursor.Identifier(source);
                for (auto id = store.scopes[scope].head; id != sema::none; id = store.symbols[id].previous)
                {
                    const auto& item = store.symbols[id];
                    if (item.kind != sema::NameKind::Enumerator || !item.has_constant
                        || !skarn::Equal(item.name, name)) continue;
                    value = static_cast<skarn::Word>(item.constant_value);
                    return true;
                }
                return false;
            }
            if (cursor.Take(K::KwTrue))
            {
                if (type == T::Double) value = __builtin_bit_cast(skarn::Word, 1.0);
                else if (type == T::Float) value = __builtin_bit_cast(unsigned, 1.0f);
                else value = 1;
                return true;
            }
            if (cursor.Take(K::KwFalse)) return true;
            bool negative = cursor.Take(K::Minus);
            if (cursor.next >= cursor.columns.size()) return false;
            unsigned begin = cursor.columns[cursor.next - 1].next_begin;
            auto input = source.sub(begin, cursor.columns[cursor.next].previous_end - begin);
            if (input.empty() || !skarn::Digit(input[0])) return false;
            lex::Options options{};
            lex::Token literal{};
            lex::Number(input, options, literal);
            if (literal.code != lex::Code::Unknown || literal.end != input.size()) return false;
            if (type == T::Double || type == T::Float)
            {
                if (!literal.has_floating && !literal.has_integer) return false;
                auto number = literal.has_floating ? literal.floating : static_cast<double>(literal.integer);
                if (negative) number = -number;
                if (type == T::Double) value = __builtin_bit_cast(skarn::Word, number);
                else value = __builtin_bit_cast(unsigned, static_cast<float>(number));
            }
            else
            {
                if (!literal.has_integer) return false;
                value = negative ? 0ull - literal.integer : literal.integer;
                if (type == T::Bool) value = value != 0;
            }
            ++cursor.next;
            return true;
        }

        // The semantic field chain omits methods. Consume only a declaration
        // whose identifier is in the current declarator, never a later one.
        auto Read(StatementCursor& cursor, Text source, Storage::Layout& record, bool& consumed) noexcept -> bool
        {
            consumed = false;
            if (next == sema::none) return true;
            const auto& store = *cursor.expression.semantics;
            if (next >= store.symbol_count) return false;
            const auto& item = store.symbols[next];
            unsigned pos = cursor.next;
            while (pos < cursor.columns.size() && cursor.columns[pos - 1].next_begin < item.point)
            {
                auto k = cursor.columns[pos++].token;
                if (k == K::LeftParen || k == K::Semicolon || k == K::LeftBrace) return true;
            }
            if (pos >= cursor.columns.size() || cursor.columns[pos - 1].next_begin != item.point) return true;
            T type = item.type;
            if (sema::GetEnumeration(type))
            {
                unsigned owner = sema::RecordId(type);
                if (owner >= store.symbol_count || sema::Pointer(type) || sema::GetReference(type)) return false;
                type = store.symbols[owner].element_type;
            }
            if (item.rank || !record.Field(item.name, sema::GetReference(item.type), type)) return false;
            cursor.next = pos + 1;
            if (cursor.Take(K::Assign))
            {
                auto field = record.count - 1;
                if (sema::GetReference(type) || !Initializer(cursor, source, item.type, record.defaults[field]))
                    return false;
                record.initialized |= 1u << field;
                cursor.expression.storage.hasFieldDefaults = true;
            }
            if (!cursor.Take(K::Semicolon)) return false;
            consumed = true;
            next = item.next_field;
            return true;
        }
    };
}
