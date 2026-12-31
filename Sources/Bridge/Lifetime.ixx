/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Bridge.Expression;

export namespace luna::bridge
{
    struct Lifetime
    {
        auto Destroy(Expression& expression, skarn::Function& f, unsigned base) noexcept -> bool
        {
            auto& storage = expression.storage;
            if (base == skarn::none || !storage.tags.values[base]) return false;
            if (!storage.records[storage.tags.values[base] - 1].destructor) return true;
            if (f.calls == skarn::call_limit)
            {
                expression.builder.error = skarn::Error::Limit;
                return false;
            }
            auto& site = f.sites[f.calls];
            site.symbol = text("~");
            site.count = 0;
            site.tokens = 1;
            return expression.Invoke(f, base) != skarn::none;
        }

        auto Finish(Expression& expression, skarn::Function& f) noexcept -> bool
        {
            auto& storage = expression.storage;
            while (storage.pending)
            {
                auto base = storage.temporaries[--storage.pending];
                if (base != skarn::none && !Destroy(expression, f, base)) return false;
            }
            return true;
        }

        // Emit cleanup on this control-flow path only. The sibling of an
        // early return still owns its live objects at the branch point.
        auto Leave(Expression& expression, skarn::Function& f, unsigned outer) noexcept -> bool
        {
            if (!Finish(expression, f)) return false;
            auto& storage = expression.storage;
            for (unsigned i = expression.variables; i > outer; --i)
            {
                unsigned slot = i - 1;
                if (storage.kinds[slot] != Place::Record || !storage.owned[slot]) continue;
                if (!Destroy(expression, f, expression.values[slot])) return false;
            }
            return true;
        }
    };
}
