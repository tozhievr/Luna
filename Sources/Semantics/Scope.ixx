/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Store;

export namespace luna::sema
{
    auto Insert(Store& store, Declaration item) noexcept -> Id
    {
        if (store.current >= store.scope_count || store.symbol_count == store.symbols.size())
        {
            store.status = Status::Limit;
            return none;
        }
        auto& scope = store.scopes[store.current];
        item.previous = scope.head;
        item.scope = store.current;
        store.symbols[store.symbol_count] = item;
        scope.head = store.symbol_count++;
        return scope.head;
    }

    auto Declare(Store& store, Text name, Id point, Type type, NameKind kind, bool readonly = false) noexcept -> Id
    {
        Id prior = store.Local(name, store.current, point);
        if (prior != none && store.symbols[prior].scope == store.current)
        {
            const auto& old = store.symbols[prior];
            if (kind == NameKind::Type && old.kind == kind && type == old.type && old.readonly == readonly) return prior;
            auto code = type == old.type && kind == old.kind ? Code::DeclarationRedefinition
                                                             : Code::DeclarationConflictingDeclaration;
            store.Report(code, point, point + name.size(), prior);
            return none;
        }
        Declaration item{};
        item.name = name;
        item.point = point;
        item.kind = kind;
        item.type = type;
        item.readonly = readonly;
        item.definition = point;
        return Insert(store, item);
    }

    auto GetFunction(Store& store, Text name, Id point, Type result, const Signature& sig, bool definition) noexcept -> Id
    {
        if (!definition && !store.current && store.visibility.Defined(point)) definition = true;
        Id head = store.Local(name, store.current, point);
        if (head != none && store.symbols[head].scope != store.current) head = none;
        for (Id i = head; i != none; i = store.NextCandidate(i, point))
        {
            if (!store.Step()) return none;
            auto& old = store.symbols[i];
            if (old.kind != NameKind::Function)
            {
                store.Report(Code::DeclarationConflictingDeclaration, point, point + name.size(), i);
                return none;
            }
            auto& prior = store.signatures[old.signature];
            if ((sig.ref == RefQualifier::Unqualified) != (prior.ref == RefQualifier::Unqualified)
                && sig.count == prior.count)
            {
                bool same_parameters = true;
                for (Id j = 0; j < sig.count; ++j)
                    if (sig.types[j] != prior.types[j]) same_parameters = false;
                if (same_parameters)
                {
                    store.Report(Code::DeclarationConflictingDeclaration, point, point + name.size(), i);
                    return none;
                }
            }
            if (!sig.Same(prior)) continue;
            if ((old.placeholder != Type::Invalid ? old.placeholder : old.type) != result)
                store.Report(Code::FunctionConflictingReturnType, point, point + name.size(), i);
            else if (definition && old.definition != none)
                store.Report(Code::DeclarationRedefinition, point, point + name.size(), i);
            else
            {
                if (prior.defaults & sig.defaults)
                    store.Report(Code::FunctionRedefinedDefaultArgument, point, point + name.size(), i);
                else
                {
                    prior.defaults |= sig.defaults;
                    if (!prior.ValidDefaults())
                        store.Report(Code::FunctionMissingDefaultArgument, point, point + name.size(), i);
                }
                if (definition) old.definition = point;
                return i;
            }
            return none;
        }
        if (!sig.ValidDefaults()) store.Report(Code::FunctionMissingDefaultArgument, point, point + name.size());
        if (store.signature_count >= store.signatures.size() || sig.count > parameter_limit)
        {
            store.status = Status::Limit;
            return none;
        }
        Declaration item{};
        item.name = name;
        item.point = point;
        item.type = result;
        if (Base(result) == Type::Auto) item.placeholder = result;
        item.kind = NameKind::Function;
        item.signature = store.signature_count;
        item.overload = head;
        if (definition) item.definition = point;
        Id id = Insert(store, item);
        if (id != none) store.signatures[store.signature_count++] = sig;
        return id;
    }
}
