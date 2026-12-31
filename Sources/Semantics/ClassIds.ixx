/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Namespaces;

export namespace luna::sema
{
    // The same AST node can occur at different source positions and in
    // different instantiations. Use the latest binding at this occurrence.
    auto ClassBinding(Store& s, Cursor use, Id end) noexcept -> Id
    {
        for (Id i = s.reference_count; i && s.Step(); --i)
        {
            const auto& ref = s.references[i - 1];
            if (ref.begin == use.begin && ref.end == end && s.symbols[ref.symbol].specialization_name.size())
                return ref.symbol;
        }
        return none;
    }

    auto ClassInstance(Store& s, Id pattern, const Signature& arguments) noexcept -> Id
    {
        for (Id i = s.symbols[pattern].instances; i != none && s.Step(); i = s.symbols[i].overload)
            if (arguments.Same(s.signatures[s.symbols[i].signature])) return i;
        return none;
    }
}
