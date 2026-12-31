/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Bridge.Construction;

export namespace luna::bridge
{
    struct Assignment
    {
        using K = lex::Kind;

        auto Store(Expression& expression, skarn::Function& f, unsigned slot,
                   unsigned value, bool moving) noexcept -> unsigned
        {
            auto& storage = expression.storage;
            auto layout = storage.types[slot];
            if (storage.immutable[slot] || value == skarn::none
                || storage.tags.values[value] != layout + 1) return skarn::none;
            const auto& record = storage.records[layout];
            auto base = expression.values[slot];
            bool move = moving && record.moveAssignment;
            if (!move && !record.copyAssignment)
            {
                // Implicit assignment cannot rebind reference fields.
                if (record.references || record.moveConstructor || record.moveAssignment) return skarn::none;
                if (!storage.Copy(expression.builder, f, expression.memory, base, value, layout)) return skarn::none;
                return base;
            }
            if (f.calls == skarn::call_limit) return skarn::none;
            auto& site = f.sites[f.calls];
            site.symbol = move ? text("~moveAssign") : text("~copyAssign");
            site.tokens = 1;
            site.count = 1;
            site.args[0] = value;
            return expression.Invoke(f, base);
        }

        auto Initializer(StatementCursor& body, skarn::Function& f, Construction& construction,
                         unsigned layout, unsigned stop, bool& moving) noexcept -> unsigned
        {
            unsigned begin = body.next;
            bool wrapped = body.Take(K::LeftParen);
            if (body.next + 1 < stop && body.columns[body.next].token == K::Identifier
                && body.columns[body.next + 1].token == K::Assign)
            {
                auto slot = body.expression.Lookup(body.Identifier(body.source.source));
                const auto& storage = body.expression.storage;
                if (slot == skarn::none || storage.kinds[slot] != Place::Record
                    || storage.types[slot] != layout) return skarn::none;
                ++body.next;
                auto result = Apply(body, f, construction, slot, wrapped ? stop - 1 : stop);
                if (wrapped && !body.Take(K::RightParen)) return skarn::none;
                return result;
            }
            body.next = begin;
            return construction.Source(body, f, layout, stop, moving);
        }

        // Walk the original tokens backwards instead of allocating a stack
        // of destinations. A temporary survives the entire chain. Only the
        // innermost assignment can consume it as an rvalue.
        auto Apply(StatementCursor& body, skarn::Function& f, Construction& construction,
                   unsigned slot, unsigned stop) noexcept -> unsigned
        {
            auto& storage = body.expression.storage;
            unsigned begin = body.next;
            auto layout = storage.types[slot];
            while (body.next + 1 < stop && body.columns[body.next].token == K::Identifier
                   && body.columns[body.next + 1].token == K::Assign) body.next += 2;
            unsigned end = body.next;
            bool moving = false;
            auto value = construction.Source(body, f, layout, stop, moving);
            if (value == skarn::none) return skarn::none;
            for (unsigned i = 0; i < storage.pending; ++i)
                if (storage.temporaries[i] == value) moving = true;
            while (end > begin)
            {
                end -= 2;
                body.next = end;
                auto next = body.expression.Lookup(body.Identifier(body.source.source));
                if (next == skarn::none || storage.kinds[next] != Place::Record
                    || storage.types[next] != layout) return skarn::none;
                value = Store(body.expression, f, next, value, moving);
                if (value == skarn::none) return skarn::none;
                moving = false;
            }
            body.next = stop;
            return Store(body.expression, f, slot, value, moving);
        }
    };
}
