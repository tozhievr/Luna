/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Semantics.Partials;
import Bridge.Storage;

export namespace luna::bridge
{
    struct ClassVariants
    {
        unsigned instances[Storage::layoutLimit];
        unsigned masks[Storage::layoutLimit];
        unsigned count = 0;
        unsigned index = 0;
        unsigned anchor = 0;
        unsigned start = 0;
        unsigned point = 0;

        auto Collect(const sema::Store& context, const sema::Declaration& item,
                     const Storage& storage) noexcept -> bool
        {
            // One declaration layout anchors the methods. Only materialize
            // other masks which semantic analysis actually instantiated.
            count = 1;
            index = 0;
            masks[0] = 0;
            instances[0] = sema::none;
            for (unsigned id = 0; id < context.symbol_count; ++id)
            {
                const auto& type = context.symbols[id];
                if (type.kind != sema::NameKind::Type || type.pattern == sema::none
                    || type.body.id != item.body.id || type.body.begin != item.body.begin) continue;
                if (type.signature >= context.signature_count || type.template_head.id != ast::invalid)
                    return false;
                const auto& args = context.signatures[type.signature];
                sema::Signature bound{};
                if (item.signature != sema::none)
                {
                    if (item.signature >= context.signature_count
                        || !sema::MatchArguments(context, context.signatures[item.signature], args, bound))
                        return false;
                }
                const auto& bindings = item.signature == sema::none ? args : bound;
                if (bindings.count != storage.aliasCount) return false;
                unsigned mask = 0;
                for (unsigned i = 0; i < bindings.count; ++i)
                {
                    if (bindings.types[i] == sema::Type::Bool) mask |= 1u << i;
                    else if (bindings.types[i] != sema::Type::Int) return false;
                }
                unsigned slot = 0;
                while (slot < count && masks[slot] < mask) ++slot;
                if (slot == count || masks[slot] != mask)
                {
                    if (count == Storage::layoutLimit) return false;
                    for (unsigned j = count++; j > slot; --j)
                    {
                        masks[j] = masks[j - 1];
                        instances[j] = instances[j - 1];
                    }
                    masks[slot] = mask;
                }
                else if (instances[slot] != sema::none) return false;
                instances[slot] = id;
            }
            return true;
        }

        auto Mask() const noexcept -> unsigned
        {
            return masks[index];
        }
    };
}
