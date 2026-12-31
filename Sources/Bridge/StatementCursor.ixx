/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import AST.Frontend;
export import Bridge.Expression;

export namespace luna::bridge
{
    struct StatementCursor
    {
        using K = lex::Kind;
        using Op = skarn::Op;
        using Type = skarn::Type;
        using Term = skarn::Term;
        using Error = skarn::Error;
        slice<const parse::Column> columns;
        unsigned next = 1;
        Expression expression;
        ast::Tree source;
        auto Take(lex::Kind kind) noexcept -> bool
        {
            if (next >= columns.size() || columns[next].token != kind)
            {
                return false;
            }
            ++next;
            return true;
        }

        bool booleanType = false;

        // Only scalar enum parameters use the integer calling convention.
        auto Enumeration(Text input) noexcept -> bool
        {
            auto store = expression.semantics;
            if (!store) return false;
            unsigned start = next;
            if (Identifier(input).empty()) return false;
            while (Take(K::ScopeResolution))
            {
                if (Identifier(input).empty()) break;
            }
            auto point = columns[next - 1].next_begin;
            for (unsigned i = store->symbol_count; i; --i)
            {
                const auto& item = store->symbols[i - 1];
                if (item.point != point || item.kind != sema::NameKind::Parameter) continue;
                if (sema::GetEnumeration(item.type) && !sema::Pointer(item.type)
                    && !sema::GetReference(item.type)) return true;
                break;
            }
            next = start;
            return false;
        }

        auto Integer(Text input) noexcept -> bool
        {
            booleanType = false;
            if (Take(K::KwInt)) return true;
            if (Take(K::KwBool))
            {
                booleanType = true;
                return true;
            }
            auto& storage = expression.storage;
            if (!storage.aliasCount) return false;
            unsigned start = next;
            auto name = Identifier(input);
            for (unsigned i = 0; i < storage.aliasCount; ++i)
            {
                if (!skarn::Equal(name, storage.aliases[i])) continue;
                booleanType = (storage.booleanAliases & (1u << i)) != 0;
                return true;
            }
            next = start;
            return false;
        }

        auto Record(Text input) noexcept -> unsigned
        {
            unsigned start = next;
            auto& storage = expression.storage;
            auto name = Identifier(input);
            // The semantic pass validates each qualifier. The layout index
            // rejects duplicate visible names instead of selecting by order.
            while (!name.empty() && Take(K::ScopeResolution)) name = Identifier(input);
            auto layout = storage.Find(name);
            if (layout != skarn::none)
            {
                if (!storage.records[layout].generic) return layout;
                layout = expression.Specialization(columns[start - 1].next_begin);
                if (layout == skarn::none)
                {
                    next = start;
                    return skarn::none;
                }
                // Semantic analysis resolved defaults and constraints.
                if (Take(K::Less))
                {
                    if (Take(K::Greater)) return layout;
                    while (Take(K::KwInt) || Take(K::KwBool))
                    {
                        if (Take(K::Greater)) return layout;
                        if (!Take(K::Comma)) break;
                    }
                }
            }
            next = start;
            return skarn::none;
        }

        auto Identifier(Text source) noexcept -> Text
        {
            if (!Take(lex::Kind::Identifier))
            {
                return Text{};
            }
            auto begin = columns[next - 2].next_begin;
            auto name = source.sub(begin, columns[next - 1].previous_end - begin);
            for (unsigned i = 0; i < name.size(); ++i)
            {
                if (!skarn::Letter(name[i]) && !(i && skarn::Digit(name[i])))
                {
                    return Text{};
                }
            }
            return name;
        }

        // Select an occurrence by its source range. A shared AST node may
        // occur at more than one offset in the translation unit.
        auto SelectBody(ast::Tree& tree, unsigned stop) const noexcept -> bool
        {
            auto begin = columns[next - 1].next_begin;
            auto end = columns[stop - 1].previous_end;
            auto cursor = tree.root;
            for (;;)
            {
                const auto& node = tree.nodes[cursor.id];
                if (cursor.begin == begin && cursor.begin + node.width == end)
                {
                    tree.root = cursor;
                    return true;
                }
                unsigned i = 0;
                for (; i < node.count; ++i)
                {
                    auto child = tree.Child(cursor, i);
                    if (child.begin <= begin && child.begin + tree.nodes[child.id].width >= end)
                    {
                        cursor = child;
                        break;
                    }
                }
                if (i == node.count)
                {
                    return false;
                }
            }
        }

        auto Value(skarn::Function& f, unsigned stop) noexcept -> unsigned
        {
            auto tree = source;
            if (next >= stop || !SelectBody(tree, stop)) return skarn::none;
            next = stop;
            return expression.Evaluate(tree, f);
        }

        auto Define(skarn::Function& f, Op op, unsigned left, unsigned right,
                    Type type, skarn::Word immediate = 0) noexcept -> unsigned
        {
            skarn::Node node{op, 0, type, left, right};
            return expression.builder.Define(f, Text{}, node, immediate, skarn::none, false);
        }

        auto Constant(skarn::Function& f, skarn::Word value) noexcept -> unsigned
        {
            return Define(f, Op::Const, skarn::none, skarn::none, Type::I64, value);
        }
    };
}
