/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Expressions;

export namespace luna::sema
{
    auto ArrayBound(Expressions& e, Cursor c, Id offset, Id& extent) noexcept -> bool
    {
        Id count = e.tree.nodes[c.id].count;
        if (extent || count < offset + 2 || count > offset + 3 || !e.Is(e.Child(c, offset), text("["))
            || !e.Is(e.Child(c, count - 1), text("]"))) return false;
        extent = none;
        if (count == offset + 2) return true;
        auto expr = e.Child(c, offset + 1);
        auto value = e.Evaluate(expr);
        if (value.type == Type::Invalid) return false;
        auto bound = FoldBound(e.store, e.tree, expr);
        if (!Integral(value.type) || !bound.known)
        {
            e.Problem(Code::TypeSystemInvalidArrayBound, expr);
            return false;
        }
        if (bound.value <= 0)
        {
            e.Problem(Code::TypeSystemNonPositiveArrayBound, expr);
            return false;
        }
        if (bound.value >= none)
        {
            e.store.status = Status::Limit;
            return false;
        }
        extent = static_cast<Id>(bound.value);
        return true;
    }

    // A declarator is visited from its last suffix back to the identifier.
    struct Shape
    {
        Id sizes[8];
        Id rank = 0;

        auto Push(Expressions& e, Cursor suffix) noexcept -> bool
        {
            if (rank == 8)
            {
                e.store.status = Status::Limit;
                return false;
            }
            if (rank && sizes[rank - 1] == none)
            {
                e.Problem(Code::TypeSystemInvalidArrayBound, suffix);
                return false;
            }
            Id size = 0;
            if (!ArrayBound(e, suffix, 1, size)) return false;
            sizes[rank++] = size;
            return true;
        }

        auto Install(Declaration& item) const noexcept -> void
        {
            item.rank = rank;
            for (Id i = 0; i < rank; ++i) item.dimensions[i] = sizes[rank - i - 1];
            item.extent = item.dimensions[0];
        }
    };
}
