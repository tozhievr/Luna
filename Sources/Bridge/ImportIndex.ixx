/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Bridge.Storage;
import Core.Session;

export namespace luna::bridge
{
    // Only the stable part of the lowering tables is retained. The current
    // module writes into the tail, which may borrow uncompacted source.
    struct ImportIndex
    {
        unsigned symbols = 0;
        unsigned signatures = 0;
        unsigned layouts = 0;
        ModuleSet references;
        ModuleSet records;
        bool disabled = false;

        auto Layout(const Session& s, sema::Type type) const noexcept -> unsigned
        {
            if (!sema::GetRecord(type)) return 0;
            unsigned owner = sema::RecordId(type);
            if (owner >= s.retained.symbols) return skarn::none;
            return s.symbols[owner].members;
        }

        auto Expose(const Visibility& visibility, ModuleSet& set, unsigned point) noexcept -> void
        {
            if (point / 64 < visibility.exports.size()
                && (visibility.exports[point / 64] & (1ull << (point % 64))))
                set.Include(visibility.Owner(point));
        }

        auto Function(const Session& s, Storage& storage, unsigned id) noexcept -> bool
        {
            const auto& item = s.symbols[id];
            const auto& sig = s.signatures[item.signature];
            // Default expressions require replaying the declaration tokens.
            if (sig.defaults) return false;
            auto& tags = storage.tags;
            unsigned owner = item.scope;
            unsigned extra = owner ? 1u : 0u;
            if (owner > storage.layouts || sig.count + extra > skarn::signature_limit) return false;
            Text name = item.name;
            unsigned point = item.point;
            bool assignment = false;
            if (owner)
            {
                auto& record = storage.records[owner - 1];
                point = record.point;
                const auto& scope = s.scopes[owner];
                if (scope.destructor == id)
                {
                    record.destructor = true;
                    name = text("~");
                }
                else
                {
                    bool constructor = skarn::Equal(name, record.name);
                    assignment = scope.assignment != sema::none && name.size() >= 9
                        && skarn::Equal(name.sub(0, 8), text("operator")) && name[name.size() - 1] == '=';
                    if (constructor) record.constructed = true;
                    if ((constructor || assignment) && sig.count == 1
                        && sema::SelfParameter(sig, sema::RecordType(scope.owner)))
                        name = record.Special(assignment, !sema::Rref(sig.types[0]));
                }
            }
            // A deleted overload participates in selection but contributes
            // no body or linker slot.
            if (item.deleted) return true;
            if (tags.count == RecordTypes::capacity) return false;
            auto& target = tags.signatures[tags.count++];
            target.name = name;
            target.point = point;
            target.pattern = skarn::none;
            target.owner = owner;
            target.arity = sig.count + extra;
            target.defaults = target.trueDefaults = 0;
            target.pointers = extra;
            target.references = 0;
            target.returnsReference = assignment && sema::GetReference(item.type);
            target.result = assignment ? 0 : Layout(s, item.type);
            if (target.result > storage.layouts) return false;
            if (owner) target.records[0] = static_cast<unsigned short>(owner);
            for (unsigned i = 0; i < sig.count; ++i)
            {
                unsigned slot = i + extra;
                auto type = sig.types[i];
                unsigned layout = Layout(s, type);
                if (layout > storage.layouts) return false;
                target.records[slot] = static_cast<unsigned short>(layout);
                if (sema::Pointer(type)) target.pointers |= 1u << slot;
                if (sema::GetReference(type))
                {
                    target.references |= 1u << slot;
                    if (!layout) Expose(tags.visibility, references, point);
                }
            }
            return true;
        }

        auto Append(const Session& s, Storage& storage) noexcept -> bool
        {
            for (unsigned i = symbols; i < s.retained.symbols; ++i)
            {
                const auto& item = s.symbols[i];
                if (item.kind == sema::NameKind::Type)
                {
                    if (storage.layouts == Storage::layoutLimit || item.members != storage.layouts + 1)
                        return false;
                    storage.records[storage.layouts++].Begin(item.name, item.point);
                    Expose(storage.tags.visibility, records, item.point);
                }
                else if (item.kind == sema::NameKind::Variable)
                {
                    if (!item.scope || item.scope > storage.layouts
                        || !storage.records[item.scope - 1].Field(item.name, sema::GetReference(item.type), item.type))
                        return false;
                    auto& record = storage.records[item.scope - 1];
                    if (sema::Base(item.type) == sema::Type::Bool)
                        record.booleanFields |= 1u << (record.count - 1);
                }
                else if (item.kind != sema::NameKind::Function || !Function(s, storage, i)) return false;
            }
            for (unsigned i = layouts; i < storage.layouts; ++i)
                if (!storage.records[i].Finish()) return false;
            return true;
        }

        auto Extend(const Session& s, Storage& storage, unsigned expected) noexcept -> bool
        {
            // A semantic field symbol alone cannot reproduce its initializer.
            // Keep the declaration tokens available for those layouts.
            if (storage.hasFieldDefaults) disabled = true;
            if (disabled || !s.fileCount) return false;
            storage.layouts = layouts;
            storage.tags.count = signatures;
            if (!Append(s, storage) || storage.tags.count != expected)
            {
                // Preserve the full token path for unsupported interfaces.
                disabled = true;
                return false;
            }
            symbols = s.retained.symbols;
            layouts = storage.layouts;
            signatures = storage.tags.count;
            const auto& visible = s.modules[s.fileCount - 1].visible;
            storage.referenceCalls = references.Intersects(visible);
            storage.visibleRecords = records.Intersects(visible);
            return true;
        }
    };
}
