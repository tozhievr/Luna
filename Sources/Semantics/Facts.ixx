/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Types;
export import Core.Visibility;
export import AST.Frontend;

export namespace luna::sema
{
    struct Alias
    {
        Id begin;
        Id end;
        Id visible;
        Id until;
        bool generic = false;
        bool concept_name = false;
        Id declaration = none;
    };

    // Collect names only from completed productions in the parse forest.
    // Use physical offsets: the AST may intern two equally spelled names.
    struct Facts
    {
        Visibility visibility;
        Text source;
        slice<Alias> aliases;
        Id size = 0;

        slice<const parse::Column> context;

        // Reconstruct the enclosing namespace only on a same-name miss
        // beyond a closing brace. Never extend the lifetime of local aliases.
        struct NamespacePath
        {
            Id parts[64];
            Id count = 0;
        };

        auto Path(Id column, bool declaration, NamespacePath& path) const noexcept -> bool
        {
            using K = lex::Kind;
            Id depth = 0;
            while (column)
            {
                auto token = context[column--].token;
                if (token == K::RightBrace) ++depth;
                if (token != K::LeftBrace) continue;
                if (depth)
                {
                    --depth;
                    continue;
                }
                Id mark = path.count;
                Id i = column;
                while (i && context[i].token == K::Identifier)
                {
                    if (path.count == 64) return false;
                    path.parts[path.count++] = i--;
                    if (!i || context[i].token != K::ScopeResolution) break;
                    --i;
                }
                if (!i || context[i].token != K::KwNamespace || mark == path.count)
                {
                    if (declaration) return false;
                    path.count = mark;
                }
            }
            return path.count != 0;
        }

        auto Reopened(Id declaration, Id use) const noexcept -> bool
        {
            if (declaration == none || context.empty()) return false;
            Id low = 0;
            Id high = context.size();
            while (low + 1 < high)
            {
                Id mid = low + (high - low) / 2;
                if (context[mid].next_begin <= use) low = mid;
                else high = mid;
            }
            NamespacePath origin{};
            NamespacePath target{};
            if (!Path(declaration, true, origin) || !Path(low, false, target)
                || origin.count > target.count) return false;
            // Components were collected from innermost to outermost.
            for (Id i = 1; i <= origin.count; ++i)
            {
                Id a = origin.parts[origin.count - i];
                Id b = target.parts[target.count - i];
                Id x = context[a - 1].next_begin;
                Id y = context[b - 1].next_begin;
                if (!Equal(source.sub(x, context[a].previous_end - x),
                           source.sub(y, context[b].previous_end - y))) return false;
            }
            return true;
        }

        auto Collect(const parse::Forest& forest, Id imported = 0) noexcept -> bool
        {
            if (imported > aliases.size()) return false;
            size = imported;
            context = forest.columns;
            auto alias = parse::Find(text("alias-declaration"));
            auto head = parse::Find(text("class-head"));
            auto generic = parse::Find(text("template-declaration"));
            auto enumeration = parse::Find(text("enum-head"));
            const auto& columns = forest.columns;
            for (Id i = 0; i < forest.states.size(); ++i)
            {
                const auto& item = forest.states[i];
                auto rule = parse::tables::lhs[item.rule];
                if (item.Next() != parse::none) continue;
                if (rule == generic && item.end > item.origin + 5)
                {
                    Id j = item.origin + 3;
                    while (j + 1 < item.end)
                    {
                        auto key = columns[j].token;
                        bool constrained = key == lex::Kind::Identifier
                            && (*this)(parse::Predicate::ConceptName, parse::Range{columns[j - 1].next_begin,
                                columns[j].previous_end}) == parse::Evidence::Proven;
                        // In C<N, U> T the parameter name follows the complete
                        // concept-id, including any nested template arguments.
                        if (constrained && columns[j + 1].token == lex::Kind::Less)
                        {
                            Id depth = 1;
                            ++j;
                            while (j + 1 < item.end && depth)
                            {
                                auto token = columns[++j].token;
                                if (token == lex::Kind::Less) ++depth;
                                else if (token == lex::Kind::Greater) --depth;
                            }
                            if (depth || j + 1 >= item.end) break;
                        }
                        if ((key == lex::Kind::KwClass || key == lex::Kind::KwTypename || constrained)
                            && columns[j + 1].token == lex::Kind::Identifier)
                        {
                            if (size == aliases.size()) return false;
                            auto& param = aliases[size++];
                            param.concept_name = false;
                            param.generic = false;
                            param.declaration = none;
                            param.begin = columns[j].next_begin;
                            param.end = columns[j + 1].previous_end;
                            param.visible = param.end;
                            param.until = columns[item.end].previous_end;
                        }
                        while (j < item.end && columns[j].token != lex::Kind::Comma
                            && columns[j].token != lex::Kind::Greater) ++j;
                        if (j == item.end || columns[j].token == lex::Kind::Greater) break;
                        ++j;
                    }
                    for (++j; j < item.end; ++j)
                    {
                        if (columns[j].token == lex::Kind::LeftBrace) break;
                        if (columns[j].token != lex::Kind::Identifier) continue;
                        auto key = columns[j - 1].token;
                        if (columns[j + 1].token != lex::Kind::LeftParen
                            && key != lex::Kind::KwClass && key != lex::Kind::KwStruct && key != lex::Kind::KwConcept) continue;
                        if (size == aliases.size()) return false;
                        auto& entity = aliases[size++];
                        entity.concept_name = key == lex::Kind::KwConcept;
                        entity.generic = true;
                        entity.begin = columns[j - 1].next_begin;
                        entity.end = columns[j].previous_end;
                        entity.visible = entity.end;
                        entity.until = source.size();
                        break;
                    }
                    continue;
                }
                if (rule != alias && rule != head && rule != enumeration) continue;
                if (rule == head && (item.end + 1 >= columns.size() || columns[item.end + 1].token != lex::Kind::LeftBrace
                    || item.end < item.origin + 2 || columns[item.origin + 2].token != lex::Kind::Identifier)) continue;
                Id offset = rule == enumeration ? 2 : 1;
                if (rule == enumeration && (item.end < item.origin + 3
                    || columns[item.origin + 3].token != lex::Kind::Identifier)) continue;
                if (size == aliases.size()) return false;
                auto& record = aliases[size++];
                record.concept_name = false;
                record.generic = false;
                record.declaration = item.origin;
                record.begin = columns[item.origin + offset].next_begin;
                record.end = columns[item.origin + offset + 1].previous_end;
                record.visible = columns[rule == head ? item.origin + 2 : item.end].previous_end;
                record.until = source.size();
                unsigned depth = 0;
                for (Id j = item.end + 1; j < columns.size(); ++j)
                {
                    if (columns[j].token == lex::Kind::LeftBrace) ++depth;
                    if (columns[j].token != lex::Kind::RightBrace) continue;
                    if (!depth)
                    {
                        record.until = columns[j - 1].next_begin;
                        break;
                    }
                    --depth;
                }
            }
            return true;
        }

        auto operator()(parse::Predicate p, parse::Range range) const noexcept -> parse::Evidence
        {
            // Keep qualified names in the tree for lookup at the actual point of use.
            if (p == parse::Predicate::NoTypeFunction || p == parse::Predicate::ScopeName || p == parse::Predicate::NamespaceName)
                return parse::Evidence::Proven;
            if (p != parse::Predicate::ConceptName && p != parse::Predicate::TemplateName && p != parse::Predicate::TypeName && p != parse::Predicate::ValueName) return parse::Evidence::Refuted;
            if (range.end > source.size() || range.begin > range.end) return parse::Evidence::Unknown;
            Id prefix = range.begin;
            while (prefix && (source[prefix - 1] == ' ' || source[prefix - 1] == 9
                || source[prefix - 1] == 10 || source[prefix - 1] == 13)) --prefix;
            bool qualified = prefix >= 2 && source[prefix - 2] == ':' && source[prefix - 1] == ':';
            bool type = false;
            auto name = source.sub(range.begin, range.end - range.begin);
            if (name.size() && name[name.size() - 1] == '>')
            {
                Id n = 0;
                while (n < name.size() && name[n] != '<') ++n;
                while (n && (name[n - 1] == ' ' || name[n - 1] == 9 || name[n - 1] == 10)) --n;
                name = name.sub(0, n);
            }
            for (Id j = size; j; --j)
            {
                const auto& a = aliases[j - 1];
                if (p == parse::Predicate::ConceptName)
                {
                    if (!a.concept_name) continue;
                }
                else if (a.generic != (p == parse::Predicate::TemplateName)) continue;
                if (range.begin < a.visible || !Equal(name, source.sub(a.begin, a.end - a.begin))) continue;
                if (!qualified && range.begin >= a.until && !Reopened(a.declaration, range.begin)) continue;
                if (visibility.Allows(range.begin, a.begin))
                {
                    type = true;
                    break;
                }
            }
            return type == (p != parse::Predicate::ValueName) ? parse::Evidence::Proven : parse::Evidence::Refuted;
        }
    };

}
