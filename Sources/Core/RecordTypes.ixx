/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Fabric;
export import Core.Visibility;

export namespace luna
{
    // A zero tag denotes a non-record. Positive tags identify declarations
    // within this translation unit and never become persistent ABI names.
    struct RecordTypes
    {
        static constexpr unsigned capacity = WorkspaceBudget::signatures;

        // A module pass rebuilds signatures in source order. Machine code
        // from earlier consumers keeps its original physical symbol numbers.
        struct Slots
        {
            unsigned long long keys[capacity]{};
            unsigned physical[capacity]{};
            unsigned total = 0;
            unsigned next = 0;
            unsigned anchor = 0;
            unsigned mask = 0;
            unsigned member = 0;

            auto Begin(unsigned existing, unsigned indexed) noexcept -> void
            {
                total = existing;
                next = indexed;
                mask = 0;
                for (unsigned i = 0; i < indexed; ++i) physical[i] = i;
            }

            auto Add(unsigned logical) noexcept -> bool
            {
                unsigned id = 0;
                if (mask)
                {
                    // The upper word identifies the final declaration of the
                    // primary layout. Remaining bits sort by mask and member.
                    unsigned long long key = ((anchor + 1ull) << 32) | (mask << 16) | member++;
                    while (id < total && keys[id] != key) ++id;
                    if (id == capacity) return false;
                    if (id == total) keys[total++] = key;
                }
                else
                {
                    while (next < total && keys[next]) ++next;
                    if (next == capacity) return false;
                    id = next++;
                    if (id == total) keys[total++] = 0;
                }
                physical[logical] = id;
                return true;
            }
        };

        Slots slots;

        struct Signature
        {
            Text name;
            unsigned point;
            unsigned pattern = skarn::none;
            unsigned arity;
            unsigned defaults;
            unsigned trueDefaults;
            unsigned owner;
            unsigned pointers;
            unsigned references;
            unsigned short records[skarn::signature_limit];
            unsigned result;
            bool returnsReference;
        };

        Visibility visibility;
        unsigned point = 0;
        Signature signatures[capacity];
        unsigned count = 0;
        unsigned current = 0;
        unsigned targets[skarn::call_limit];
        unsigned result = 0;
        unsigned destination = skarn::none;
        unsigned short parameters[skarn::signature_limit];
        unsigned short values[skarn::value_limit];
        static constexpr unsigned addressWords = (skarn::value_limit + 63) / 64;
        unsigned long long unsignedAddresses[addressWords];
        unsigned long long floatingAddresses[addressWords];
        unsigned long long booleanAddresses[addressWords];
        unsigned mask = 0;
        unsigned owner = 0;
        bool procedure = false;

        auto Reset() noexcept -> void
        {
            mask = 0;
            owner = 0;
            procedure = false;
            result = 0;
            destination = skarn::none;
            for (unsigned i = 0; i < skarn::signature_limit; ++i) parameters[i] = 0;
            for (unsigned i = 0; i < skarn::value_limit; ++i) values[i] = 0;
            for (unsigned i = 0; i < addressWords; ++i)
                booleanAddresses[i] = unsignedAddresses[i] = floatingAddresses[i] = 0;
        }

        // Resolve before adding the hidden result argument. The source arity
        // stays independent of how a record is returned by the backend.
        auto Find(Text name, unsigned arity, const skarn::CallSite* site,
                  unsigned receiver, unsigned pattern = skarn::none) const noexcept -> unsigned
        {
            for (unsigned i = 0; i < count; ++i)
            {
                const auto& item = signatures[i];
                if (item.pattern != pattern || item.owner != receiver || item.arity < arity || !skarn::Equal(item.name, name)) continue;
                if (item.arity != arity)
                {
                    if (!site) continue;
                    unsigned omitted = (1u << item.arity) - (1u << arity);
                    if ((omitted & item.defaults) != omitted) continue;
                }
                if (!receiver && !visibility.Allows(point, item.point)) continue;
                unsigned j = 0;
                for (; j < arity; ++j)
                {
                    unsigned type = site ? values[site->args[j]] : parameters[j];
                    if (item.records[j] != type) break;
                }
                if (j == arity) return i;
            }
            return skarn::none;
        }

        auto Declare(Text name, unsigned arity, unsigned pointers, unsigned references,
                     unsigned pattern = skarn::none) noexcept -> skarn::Error
        {
            current = Find(name, arity, nullptr, owner, pattern);
            if (current != skarn::none)
            {
                const auto& prior = signatures[current];
                if (prior.pointers != pointers || prior.references != references || prior.result != result)
                    return skarn::Error::Unsupported;
                return skarn::Error::Ok;
            }
            if (count == capacity) return skarn::Error::Limit;
            if (!slots.Add(count)) return skarn::Error::Limit;
            current = count++;
            auto& item = signatures[current];
            item.name = name;
            item.point = point;
            item.pattern = pattern;
            item.arity = arity;
            item.defaults = item.trueDefaults = 0;
            item.owner = owner;
            item.pointers = pointers;
            item.references = references;
            item.result = result;
            item.returnsReference = false;
            for (unsigned i = 0; i < arity; ++i) item.records[i] = parameters[i];
            return skarn::Error::Ok;
        }
    };
}
