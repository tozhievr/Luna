/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Expressions;

export namespace luna::sema
{
    // Check the initializer in its declaration context. Its calls contribute
    // to noexcept only when the caller omits this parameter.
    auto DefaultArgument(Expressions& e, Cursor clause, Type target, Signature& signature, Id index) noexcept -> void
    {
        auto& s = e.store;
        Id start = s.reference_count;
        Id errors = s.issue_count;
        ++s.probing;
        auto value = e.InitializerValue(target, clause);
        if (value.type != Type::Invalid && !Converted(s, value.GetArgument(), target, clause.begin, e.End(clause)))
            e.Problem(Code::FunctionInvalidDefaultArgument, clause);
        --s.probing;
        if (s.issue_count != errors || !s.Step()) return;
        for (Id i = start; i < s.reference_count && s.Step(); ++i)
        {
            const auto& item = s.symbols[s.references[i].symbol];
            if (item.kind == NameKind::Parameter || (item.kind == NameKind::Variable
                && s.scopes[item.scope].owner != none && item.scope == s.active_class))
            {
                e.Problem(Code::FunctionInvalidDefaultArgument, clause);
                return;
            }
        }
        if (!NonthrowingCalls(s, start)) signature.throwing_defaults |= 1u << index;
    }
}
