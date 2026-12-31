/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Conversions;

export namespace luna::sema
{
    auto ReplaceParameter(Type pattern, Type argument) noexcept -> Type
    {
        if (Base(pattern) != Type::Dependent) return pattern;
        if (argument == Type::Invalid || Depth(pattern) + Depth(argument) > pointer_limit) return Type::Invalid;
        Type result = GetObject(argument);
        bool readonly = Constant(argument);
        for (Id i = 0; i < Depth(pattern); ++i)
        {
            result = Address(result, readonly || (Bits(pattern) & Qualifier(i)));
            readonly = false;
        }
        if (GetReference(pattern)) result = BindType(result, Lref(pattern), readonly || Constant(pattern));
        return result;
    }

    auto Specialize(const Store& store, const Signature& pattern, const Signature& args, Signature& result, Type& argument, Type supplied) noexcept -> bool
    {
        if (!pattern.AcceptsCount(args.count)) return false;
        result = pattern;
        argument = supplied;
        if (!pattern.generic) return supplied == Type::Invalid;
        for (Id i = 0; supplied == Type::Invalid && i < args.count; ++i)
        {
            Type param = pattern.types[i];
            if (Base(param) != Type::Dependent) continue;
            Type actual = GetObject(args.types[i]);
            if (Lref(param) && Constant(args.types[i]) && !Constant(param))
                actual = static_cast<Type>(Bits(actual) | Qualifier(Depth(actual)));
            for (Id j = 0; j < Depth(param); ++j)
            {
                if (!Pointer(actual)) return false;
                actual = Pointee(actual);
                if (Bits(param) & Qualifier(Depth(param) - j - 1)) actual = GetObject(actual);
            }
            if (RecordId(param) > parameter_limit)
            {
                if (Indirect(actual) || !GetRecord(actual)) return false;
                const auto& item = store.symbols[RecordId(actual)];
                if (item.pattern != RecordId(param) - parameter_limit - 1 || item.signature == none) return false;
                const auto& argsForClass = store.signatures[item.signature];
                if (argsForClass.count != 1) return false;
                actual = argsForClass.types[0];
            }
            if (actual == Type::Invalid || (argument != Type::Invalid && actual != argument)) return false;
            argument = actual;
        }
        if (argument == Type::Invalid) return false;
        for (Id i = 0; i < pattern.count; ++i)
        {
            Type parameter = pattern.types[i];
            Type value = argument;
            if (Base(parameter) == Type::Dependent && RecordId(parameter) > parameter_limit)
            {
                Id model = RecordId(parameter) - parameter_limit - 1;
                Id id = store.symbols[model].instances;
                while (id != none)
                {
                    const auto& item = store.symbols[id];
                    const auto& actual = store.signatures[item.signature];
                    if (actual.count == 1 && actual.types[0] == argument) break;
                    id = item.overload;
                }
                if (id == none) return false;
                value = store.symbols[id].type;
            }
            result.types[i] = ReplaceParameter(parameter, value);
            if (result.types[i] == Type::Invalid) return false;
        }
        return true;
    }

    // An instance is queued once per deduced type. It is not inserted in
    // the lexical overload set. Recursive calls find the existing entry.
    auto Instance(Store& s, Id pattern, Type argument, Type result, Id point) noexcept -> Id
    {
        auto& fn = s.symbols[pattern];
        for (Id i = fn.instances; i != none; i = s.symbols[i].instances)
        {
            if (!s.Step()) return none;
            if (s.symbols[i].argument == argument) return i;
        }
        if (s.symbol_count == s.symbols.size())
        {
            s.status = Status::Limit;
            return none;
        }
        Declaration entry{};
        entry.kind = NameKind::Specialization;
        entry.type = result;
        entry.argument = argument;
        entry.pattern = pattern;
        entry.point = point;
        entry.scope = fn.scope;
        entry.name = fn.name;
        entry.instances = fn.instances;
        Id id = s.symbol_count++;
        s.symbols[id] = entry;
        fn.instances = id;
        return id;
    }
}
