/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Bridge.StatementCursor;

export namespace luna::bridge
{
    struct Construction
    {
        using K = lex::Kind;

        auto Source(StatementCursor& body, skarn::Function& f, unsigned layout,
                    unsigned stop, bool& moving) noexcept -> unsigned
        {
            moving = body.Take(K::KwStaticCast);
            if (!moving)
            {
                auto tree = body.source;
                if (body.next >= stop || !body.SelectBody(tree, stop)) return skarn::none;
                body.next = stop;
                moving = body.expression.Moving(tree, tree.root);
                return body.expression.Evaluate(tree, f);
            }
            if (!body.Take(K::Less) || body.Record(body.source.source) != layout
                || !body.Take(K::LogicalAnd) || !body.Take(K::Greater)
                || !body.Take(K::LeftParen) || body.next >= stop) return skarn::none;
            auto value = body.Value(f, stop - 1);
            if (!body.Take(K::RightParen) || body.next != stop) return skarn::none;
            return value;
        }

        // Constructor arguments may themselves contain calls. Build them
        // before taking a call-site slot, since nested calls use the same arena.
        auto Construct(StatementCursor& body, skarn::Function& f, unsigned base, unsigned layout, unsigned stop) noexcept -> bool
        {
            auto& storage = body.expression.storage;
            const auto& record = storage.records[layout];
            if (base == skarn::none) return false;
            storage.tags.values[base] = static_cast<unsigned short>(layout + 1);
            unsigned args[skarn::signature_limit];
            unsigned count = 0;
            bool moving = false;
            if (body.next != stop)
            {
                body.Take(K::Assign);
                auto close = K::RightParen;
                if (body.Take(K::LeftBrace)) close = K::RightBrace;
                else if (!body.Take(K::LeftParen)) return false;
                while (!body.Take(close))
                {
                    if (count + 1 >= skarn::signature_limit || body.next >= stop) return false;
                    unsigned end = body.next;
                    unsigned nesting = 0;
                    while (end < stop)
                    {
                        auto token = body.columns[end].token;
                        if (!nesting && (token == K::Comma || token == close)) break;
                        if (token == K::LeftParen) ++nesting;
                        if (token == K::RightParen && nesting) --nesting;
                        ++end;
                    }
                    if (moving) return false;
                    auto value = Source(body, f, layout, end, moving);
                    if (value == skarn::none) return false;
                    args[count++] = value;
                    body.Take(K::Comma);
                }
            }
            if (body.next != stop || f.calls == skarn::call_limit) return false;
            auto& site = f.sites[f.calls];
            if (count == 1 && storage.tags.values[args[0]] == layout + 1)
            {
                if (!moving && storage.Adopt(args[0]))
                    return storage.Copy(body.expression.builder, f, body.expression.memory, base, args[0], layout);
                return body.expression.Transfer(f, base, args[0], layout, moving);
            }
            if (moving) return false;
            site.symbol = record.name;
            site.tokens = 1;
            site.count = count;
            for (unsigned i = 0; i < count; ++i) site.args[i] = args[i];
            return body.expression.Invoke(f, base) != skarn::none;
        }

        // The order of fields in the class determines initialization order,
        // even when the constructor lists them in a different order.
        auto InitializeFields(StatementCursor& body, skarn::Function& f, unsigned first) noexcept -> bool
        {
            auto& storage = body.expression.storage;
            auto layout = storage.tags.owner - 1;
            unsigned begin[Storage::fieldLimit]{};
            unsigned end[Storage::fieldLimit]{};
            unsigned resume = body.next;
            if (first != skarn::none)
            {
                body.next = first;
                do
                {
                    auto field = storage.Member(layout, body.Identifier(body.source.source));
                    if (field == skarn::none || begin[field]) return false;
                    auto close = K::RightParen;
                    if (body.Take(K::LeftBrace)) close = K::RightBrace;
                    else if (!body.Take(K::LeftParen)) return false;
                    begin[field] = body.next;
                    unsigned depth = 0;
                    while (body.next < resume)
                    {
                        auto token = body.columns[body.next].token;
                        if (!depth && token == close) break;
                        if (token == K::LeftParen) ++depth;
                        if (token == K::RightParen && depth) --depth;
                        ++body.next;
                    }
                    end[field] = body.next;
                    if (!body.Take(close)) return false;
                }
                while (body.Take(K::Comma));
            }
            const auto& record = storage.records[layout];
            for (unsigned i = 0; i < record.count; ++i)
            {
                if (!begin[i])
                {
                    if (record.references & (1u << i)) return false;
                    if (record.initialized & (1u << i))
                    {
                        auto address = body.expression.Field(f, record.fields[i]);
                        auto value = body.Constant(f, record.defaults[i]);
                        if (!storage.Write(body.expression.builder, f, body.expression.memory, address, value)) return false;
                    }
                    continue;
                }
                body.next = begin[i];
                if (record.references & (1u << i))
                {
                    // Never retain an address into the constructor's own frame.
                    auto slot = body.expression.Lookup(body.Identifier(body.source.source));
                    const auto& signature = storage.tags.signatures[storage.tags.current];
                    if (slot >= signature.arity || !(signature.references & (1u << slot))) return false;
                    auto address = body.expression.values[slot];
                    if (storage.kinds[slot] == Place::Record)
                    {
                        if (!body.Take(K::Dot)) return false;
                        auto field = storage.Field(slot, body.Identifier(body.source.source));
                        if (field == skarn::none || !(record.references & (1u << field))) return false;
                        address = storage.FieldAddress(body.expression.builder, f, body.expression.memory, address, field);
                    }
                    if (body.next != end[i] || address == skarn::none
                        || !storage.BindReference(body.expression.builder, f, body.expression.memory,
                                                  body.expression.values[0], i, address)) return false;
                    continue;
                }
                auto value = body.next == end[i] ? body.Constant(f, 0) : body.Value(f, end[i]);
                auto address = body.expression.Field(f, record.fields[i]);
                if (!storage.Write(body.expression.builder, f, body.expression.memory, address, value)) return false;
            }
            body.next = resume;
            return true;
        }

        auto Aggregate(StatementCursor& body, skarn::Function& f, unsigned slot, unsigned layout, unsigned stop) noexcept -> bool
        {
            auto& storage = body.expression.storage;
            unsigned count = 0;
            if (layout != skarn::none)
            {
                count = storage.records[layout].count;
                storage.kinds[slot] = Place::Record;
                storage.types[slot] = layout;
            }
            else
            {
                if (!body.Take(K::IntegerLiteralDecimal)) return false;
                unsigned begin = body.columns[body.next - 2].next_begin;
                skarn::Reader reader{};
                reader.input = body.source.source.sub(begin, body.columns[body.next - 1].previous_end - begin);
                auto length = reader.Number();
                if (reader.error != skarn::Error::Ok || reader.pos != reader.input.size()
                    || !length || length > skarn::value_limit || !body.Take(K::RightBracket)) return false;
                count = static_cast<unsigned>(length);
                storage.kinds[slot] = Place::Array;
            }
            body.Take(K::Assign);
            if (!body.Take(K::LeftBrace)) return false;
            auto base = layout == skarn::none
                ? storage.Reserve(body.expression.builder, f, count)
                : storage.ReserveRecord(body.expression.builder, f, layout);
            if (base == skarn::none) return false;
            if (layout != skarn::none) storage.BindRecord(slot, layout, base, false);
            storage.extents[slot] = count;
            body.expression.values[slot] = base;
            return Initialize(body, f, base, count, stop, layout);
        }

        auto Initialize(StatementCursor& body, skarn::Function& f, unsigned base, unsigned count, unsigned stop, unsigned layout) noexcept -> bool
        {
            auto& storage = body.expression.storage;
            for (unsigned i = 0; i < count; ++i)
            {
                unsigned value = skarn::none;
                if (body.next >= stop) return false;
                bool omitted = body.columns[body.next].token == K::RightBrace;
                if (omitted)
                {
                    auto valueDefault = layout == skarn::none ? 0u : storage.records[layout].defaults[i];
                    value = body.Constant(f, valueDefault);
                }
                else
                {
                    unsigned end = body.next;
                    unsigned nesting = 0;
                    while (end < stop)
                    {
                        auto kind = body.columns[end].token;
                        if (!nesting && (kind == K::Comma || kind == K::RightBrace)) break;
                        if (kind == K::LeftParen) ++nesting;
                        if (kind == K::RightParen && nesting) --nesting;
                        ++end;
                    }
                    value = body.Value(f, end);
                    body.Take(K::Comma);
                }
                auto address = layout == skarn::none
                    ? storage.Element(body.expression.builder, f, base, body.Constant(f, i), count)
                    : storage.FieldAddress(body.expression.builder, f, body.expression.memory, base, i);
                if (!storage.Write(body.expression.builder, f, body.expression.memory, address, value, omitted)) return false;
            }
            return body.Take(K::RightBrace) && body.next == stop;
        }

        auto Destination(StatementCursor& body, skarn::Function& f, unsigned slot, unsigned stop) noexcept -> unsigned
        {
            auto& storage = body.expression.storage;
            auto base = body.expression.values[slot];
            unsigned index = skarn::none;
            if ((storage.kinds[slot] == Place::Record && body.Take(K::Dot))
                || (storage.kinds[slot] == Place::RecordPointer && body.Take(K::Arrow)))
            {
                auto field = storage.Field(slot, body.Identifier(body.source.source));
                if (field == skarn::none) return skarn::none;
                return storage.FieldAddress(body.expression.builder, f, body.expression.memory, base, field);
            }
            else if (storage.kinds[slot] == Place::Array && body.Take(K::LeftBracket))
            {
                unsigned end = body.next;
                while (end < stop && body.columns[end].token != K::RightBracket) ++end;
                index = body.Value(f, end);
                if (!body.Take(K::RightBracket)) return skarn::none;
            }
            else return skarn::none;
            return storage.Element(body.expression.builder, f, base, index, storage.extents[slot]);
        }

        auto TakeType(StatementCursor& body, unsigned layout, unsigned stop) noexcept -> bool
        {
            if (body.next + 1 >= stop || body.columns[body.next].token != K::Identifier) return false;
            unsigned saved = body.next;
            if (body.Record(body.source.source) == layout && body.next < stop
                && (body.columns[body.next].token == K::LeftBrace
                    || body.columns[body.next].token == K::LeftParen)) return true;
            body.next = saved;
            return false;
        }
    };
}
