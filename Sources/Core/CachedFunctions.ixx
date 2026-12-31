/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Core.CacheWire;
export import Core.Session;

export namespace luna
{
    // Record identifiers in sema::Type are indices in a single analysis
    // arena. Persist the spelling and rebind it in the importing scope.
    struct CachedFunctions
    {
        using Type = sema::Type;
        using Kind = sema::NameKind;
        using Id = sema::Id;
        static constexpr Id none = sema::none;
        CacheWire wire;
        unsigned first = 0;

        auto Token(const Session& session, Id point) const noexcept -> Id
        {
            Id low = first;
            Id high = session.originCount;
            while (low < high)
            {
                Id mid = low + (high - low) / 2;
                if (session.choices[mid] < point) low = mid + 1;
                else high = mid;
            }
            if (low == session.originCount || session.choices[low] != point) return none;
            return low;
        }

        auto WriteType(Session& session, Type type) noexcept -> bool
        {
            auto base = sema::Base(type);
            if (base != Type::Int && base != Type::Void && base != Type::Record) return false;
            wire.Put(static_cast<unsigned>(sema::Bits(type)));
            if (base != Type::Record) return true;
            Id id = sema::RecordId(type);
            if (id >= session.analyzer.expressions.store.symbol_count) return false;
            const auto& record = session.symbols[id];
            if (record.kind != Kind::Type || record.members == none) return false;
            Id point = record.point;
            if (id >= session.retained.symbols)
            {
                auto token = Token(session, point);
                if (token == none || session.tokens[token].kind != lex::Kind::Identifier
                    || record.name.size() != session.tokens[token].length) return false;
                point = session.origins[token].position;
            }
            wire.Put(record.name.size());
            wire.Copy(session.source + point, record.name.size());
            return !wire.failed;
        }

        auto ReadType(Session& session, const sema::Interface& table, Id point) noexcept -> Type
        {
            auto type = static_cast<Type>(wire.Get());
            auto base = sema::Base(type);
            if (base == Type::Int || type == Type::Void) return type;
            if (base != Type::Record) return Type::Invalid;
            unsigned length = wire.Get();
            unsigned position = wire.Take(length);
            if (!length || wire.failed) return Type::Invalid;
            auto name = written(wire.bytes, wire.pos).sub(position, length);
            auto visibility = session.Lookup();
            for (Id id = table.head; id != none; id = session.symbols[id].previous)
            {
                const auto& record = session.symbols[id];
                if (record.kind == Kind::Type && sema::Equal(record.name, name)
                    && visibility.Allows(point, record.point))
                    return static_cast<Type>(sema::Bits(sema::RecordType(id)) | sema::Bits(type));
            }
            return Type::Invalid;
        }

        auto WriteSignature(Session& session, const sema::Declaration& fn) noexcept -> bool
        {
            if (fn.signature >= session.analyzer.expressions.store.signature_count
                || fn.definition != fn.point || !fn.deletion_reason.empty()
                || fn.is_virtual || fn.pure || fn.conversion_function || fn.explicit_specifier
                || fn.pattern != none || fn.template_head.id != none || fn.constraint.id != none
                || fn.trailing.id != none || fn.placeholder != Type::Invalid) return false;
            const auto& sig = session.signatures[fn.signature];
            if (sig.defaults || sig.generic || sig.constraint != none
                || sig.ref != sema::RefQualifier::Unqualified) return false;
            wire.Put((sig.count << 3) | (sig.method_const ? 1u : 0u)
                | (fn.deleted ? 2u : 0u) | (fn.defaulted ? 4u : 0u));
            for (unsigned i = 0; i < sig.count; ++i)
                if (!WriteType(session, sig.types[i])) return false;
            return !wire.failed;
        }

        auto ReadSignature(Session& session, sema::Interface& table, sema::Declaration& fn) noexcept -> bool
        {
            unsigned flags = wire.Get();
            sema::Signature sig{};
            sig.count = flags >> 3;
            fn.deleted = (flags & 2) != 0;
            fn.defaulted = (flags & 4) != 0;
            if (fn.deleted && fn.defaulted) return false;
            sig.method_const = (flags & 1) != 0;
            if (sig.count > sema::parameter_limit
                || table.signatures >= sizeof(session.signatures) / sizeof(session.signatures[0])) return false;
            for (unsigned i = 0; i < sig.count; ++i)
            {
                sig.types[i] = ReadType(session, table, fn.point);
                if (sig.types[i] == Type::Invalid || sig.types[i] == Type::Void) return false;
            }
            fn.signature = table.signatures;
            session.signatures[table.signatures++] = sig;
            fn.checked = true;
            auto visibility = session.Lookup();
            for (Id i = fn.previous; i != none; i = session.symbols[i].previous)
            {
                const auto& old = session.symbols[i];
                if (old.kind != Kind::Function || !sema::Equal(old.name, fn.name)) continue;
                if (!fn.scope && !visibility.Allows(fn.point, old.point)) continue;
                fn.overload = i;
                break;
            }
            return !wire.failed;
        }
    };
}
