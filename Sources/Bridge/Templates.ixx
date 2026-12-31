/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Bridge.Statements;
import Semantics.Deduction;
export import Bridge.ClassVariants;

export namespace luna::bridge
{
    struct Templates
    {
        using K = lex::Kind;
        using Error = skarn::Error;
        bool emitted[RecordTypes::capacity]{};
        bool demanded[RecordTypes::capacity]{};
        ClassVariants classes;
        bool unsupportedRecord = false;
        bool skipped = false;
        bool unsupportedType = false;

        // Semantic analysis has already selected the viable overload and
        // checked the instantiated body. Reserve a symbol even if the first
        // use comes from a later file, but emit the body only on demand.
        auto Lower(Statements& body, const ast::Tree& tree, skarn::Function& function,
                   bool& prototype) noexcept -> Error
        {
            skipped = false;
            auto& cursor = body.cursor;
            auto& expression = cursor.expression;
            auto& storage = expression.storage;
            auto& tags = storage.tags;
            const auto* context = expression.semantics;
            if (!context) return Error::Unsupported;
            auto declaration = tree.Locate(tags.point, ast::NodeKind::TemplateDeclaration);
            if (declaration.id == ast::invalid || declaration.begin != tags.point) return Error::Unsupported;
            unsigned end = declaration.begin + tree.nodes[declaration.id].width;
            unsigned after = cursor.next;
            while (after < cursor.columns.size() && cursor.columns[after - 1].next_begin < end) ++after;

            unsigned index = 0;
            for (; index < context->symbol_count; ++index)
            {
                const auto& item = context->symbols[index];
                if (item.scope || item.point < declaration.begin || item.point >= end) continue;
                if (item.kind == sema::NameKind::ClassTemplate)
                {
                    unsupportedRecord = true;
                    if (item.body.id == ast::invalid
                        || !cursor.Take(K::KwTemplate) || !cursor.Take(K::Less)) return Error::Unsupported;
                    do
                    {
                        if (storage.aliasCount == skarn::signature_limit
                            || (!cursor.Take(K::KwClass) && !cursor.Take(K::KwTypename)
                                && !cursor.Take(K::Identifier))) return Error::Unsupported;
                        auto alias = cursor.Identifier(tree.source);
                        if (alias.empty()) return Error::Unsupported;
                        storage.aliases[storage.aliasCount++] = alias;
                        if (cursor.Take(K::Assign) && !cursor.Take(K::KwInt) && !cursor.Take(K::KwBool)
                            && !cursor.Take(K::Identifier)) return Error::Unsupported;
                    }
                    while (cursor.Take(K::Comma));
                    if (!cursor.Take(K::Greater)) return Error::Unsupported;
                    if (!classes.Collect(*context, item, storage)) return Error::Unsupported;
                    while (cursor.next < after && cursor.columns[cursor.next - 1].next_begin < item.body.begin)
                        ++cursor.next;
                    if (cursor.next >= after || (cursor.columns[cursor.next].token != K::KwStruct
                        && cursor.columns[cursor.next].token != K::KwClass))
                        return Error::Unsupported;
                    tags.point = item.body.begin;
                    unsupportedRecord = false;
                    skipped = true;
                    return Error::Ok;
                }
                if (item.kind == sema::NameKind::Concept)
                {
                    cursor.next = after;
                    skipped = true;
                    return Error::Ok;
                }
                if (item.kind == sema::NameKind::Function && item.pattern != sema::none) break;
            }
            if (index == context->symbol_count) return Error::Unsupported;
            const auto& fn = context->symbols[index];
            if (fn.signature >= context->signature_count || fn.pattern >= context->symbol_count
                || fn.body.id == ast::invalid || skarn::Equal(fn.name, text("main"))) return Error::Unsupported;
            const auto& sig = context->signatures[fn.signature];
            if (!sig.generic || sig.count > skarn::signature_limit) return Error::Unsupported;
            for (unsigned id = fn.instances; id != sema::none; id = context->symbols[id].instances)
            {
                if (context->symbols[id].argument != sema::Type::Int)
                {
                    unsupportedType = true;
                    return Error::Unsupported;
                }
            }

            tags.Reset();
            tags.point = fn.point;
            unsigned pointers = 0;
            unsigned references = 0;
            for (unsigned i = 0; i < sig.count; ++i)
            {
                auto type = sema::ReplaceParameter(sig.types[i], sema::Type::Int);
                if (sema::Base(type) != sema::Type::Int || sema::Depth(type) > 1
                    || (sema::GetReference(type) && sema::Pointer(type))) return Error::Unsupported;
                if (sema::Pointer(type)) pointers |= 1u << i;
                if (sema::GetReference(type)) references |= 1u << i;
            }
            if (references && tags.visibility.Allows(storage.interfaceEnd, fn.point))
                storage.referenceCalls = true;
            auto status = tags.Declare(fn.name, sig.count, pointers, references, fn.point);
            if (status != Error::Ok) return status;
            function.name = fn.name;
            unsigned symbol = tags.slots.physical[tags.current];
            demanded[symbol] = fn.instances != sema::none;
            if (!demanded[symbol] || emitted[symbol])
            {
                prototype = true;
                cursor.next = after;
                return Error::Ok;
            }
            if (sema::ReplaceParameter(fn.type, sema::Type::Int) != sema::Type::Int) return Error::Unsupported;

            // Skip the constraint tokens using the selected definition's
            // AST range. A requires-expression can contain its own braces.
            auto block = tree.Child(fn.body, tree.nodes[fn.body.id].count - 1);
            if (block.id == ast::invalid) return Error::Unsupported;
            while (cursor.next < after && cursor.columns[cursor.next - 1].next_begin < fn.point) ++cursor.next;
            if (!cursor.Take(K::Identifier) || !cursor.Take(K::LeftParen)) return Error::Unsupported;
            Text names[skarn::signature_limit];
            unsigned constants = 0;
            auto alias = context->symbols[fn.pattern].name;
            for (unsigned i = 0; i < sig.count; ++i)
            {
                if (i && !cursor.Take(K::Comma)) return Error::Unsupported;
                if (cursor.Take(K::KwConst)) constants |= 1u << i;
                if (!cursor.Take(K::KwInt) && !skarn::Equal(cursor.Identifier(tree.source), alias))
                    return Error::Unsupported;
                if (cursor.Take(K::KwConst)) constants |= 1u << i;
                if ((pointers & (1u << i)) && !cursor.Take(K::Star)) return Error::Unsupported;
                if ((references & (1u << i)) && !cursor.Take(K::BitwiseAnd)) return Error::Unsupported;
                names[i] = cursor.Identifier(tree.source);
            }
            if (!cursor.Take(K::RightParen)) return Error::Unsupported;
            while (cursor.next < after && cursor.columns[cursor.next - 1].next_begin < block.begin) ++cursor.next;
            if (!cursor.Take(K::LeftBrace)) return Error::Unsupported;
            slice<const Text> parameters;
            parameters.bind(names);
            // Instance code belongs to the pattern's lexical module. The
            // caller may not see its private reference-taking helpers.
            bool priorReferences = storage.referenceCalls;
            bool priorRecords = storage.visibleRecords;
            storage.referenceCalls = false;
            storage.visibleRecords = false;
            for (unsigned i = 0; i < tags.count; ++i)
            {
                const auto& entry = tags.signatures[i];
                if (entry.references && tags.visibility.Allows(fn.point, entry.point))
                    storage.referenceCalls = true;
            }
            for (unsigned i = 0; i < storage.layouts; ++i)
                if (tags.visibility.Allows(fn.point, storage.records[i].point)) storage.visibleRecords = true;
            storage.aliases[0] = alias;
            storage.aliasCount = 1;
            expression.mode = Arithmetic::Signed64;
            status = body.Lower(tree, parameters.sub(0, sig.count), function, pointers, references, 0, constants);
            storage.aliasCount = 0;
            storage.referenceCalls = priorReferences;
            storage.visibleRecords = priorRecords;
            function.name = fn.name;
            if (status == Error::Ok && cursor.next != after) return Error::Unsupported;
            return status;
        }
    };
}
