/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Bridge.Methods;
import Bridge.Templates;

export namespace luna::bridge
{
    struct TranslationUnit
    {
        Statements body;
        Methods methods;
        Templates templates;
        bool prototype = false;
        bool exhausted = false;
        unsigned namespaceDepth = 0;
        unsigned namespacePoint = skarn::none;
        unsigned interfaceEnd = 0;
        bool dependency = false;
        bool indexed = false;
        slice<const parse::Column> imports;
        unsigned pointers = 0;
        unsigned references = 0;
        Text parameters[skarn::signature_limit];

        // A method body may suspend the walk. Keep namespace depth across
        // Lower calls and resume at the next declaration in the same scope.
        auto NamespaceDeclarations(const ast::Tree& tree) noexcept -> bool
        {
            using K = lex::Kind;
            auto& cursor = body.cursor;
            auto columns = cursor.columns;
            while (cursor.next < columns.size())
            {
                if (cursor.Take(K::KwNamespace))
                {
                    while (cursor.next < columns.size() && !cursor.Take(K::LeftBrace))
                        ++cursor.next;
                    ++namespaceDepth;
                    continue;
                }
                if (!namespaceDepth) return true;
                if (cursor.Take(K::RightBrace))
                {
                    --namespaceDepth;
                    continue;
                }
                if (cursor.Take(K::Semicolon)) continue;
                namespacePoint = columns[cursor.next - 1].next_begin;
                auto k = columns[cursor.next].token;
                if (k == K::KwStruct || k == K::KwInt || k == K::KwBool || k == K::KwAuto)
                    return true;
                if (k == K::KwConstexpr || k == K::LeftBracket)
                {
                    auto begin = columns[cursor.next - 1].next_begin;
                    auto fn = tree.Locate(begin, ast::NodeKind::FunctionDefinition);
                    if (fn.id != ast::invalid && fn.begin == begin)
                    {
                        auto end = begin + tree.nodes[fn.id].width;
                        auto first = cursor.next;
                        while (first < columns.size() && columns[first].token == K::LeftBracket)
                        {
                            auto attrs = tree.Locate(columns[first - 1].next_begin, ast::NodeKind::AttributeSpecifierSeq);
                            if (attrs.id == ast::invalid || attrs.begin != columns[first - 1].next_begin) return false;
                            auto limit = attrs.begin + tree.nodes[attrs.id].width;
                            while (first < columns.size() && columns[first].previous_end <= limit) ++first;
                        }
                        if (first >= columns.size()) return false;
                        if (columns[first].token != K::KwConstexpr)
                        {
                            cursor.next = first;
                            return true;
                        }
                        auto& sem = *cursor.expression.semantics;
                        for (unsigned i = 0; i < sem.reference_count; ++i)
                        {
                            auto& ref = sem.references[i];
                            auto& target = sem.symbols[ref.symbol];
                            if (target.kind == sema::NameKind::Function && target.point >= begin
                                && target.point < end && (ref.begin < begin || ref.begin >= end))
                            {
                                // Calls between inline bodies remain in the AST.
                                // Reject a runtime use outside such a body.
                                auto caller = tree.Locate(ref.begin, ast::NodeKind::FunctionDefinition);
                                if (caller.id == ast::invalid) return false;
                                auto head = tree.Child(caller, 0);
                                if (tree.nodes[head.id].kind == ast::NodeKind::AttributeSpecifierSeq)
                                    head = tree.Child(caller, 1);
                                if (tree.Locate(head.begin, ast::NodeKind::DeclSpecifierSeq).id == ast::invalid)
                                    return false;
                                auto word = tree.Locate(head.begin);
                                if (!skarn::Equal(tree.Spelling(word), text("constexpr"))) return false;
                            }
                        }
                        while (cursor.next < columns.size() && columns[cursor.next].previous_end <= end)
                            ++cursor.next;
                        continue;
                    }
                }
                if (k != K::KwConstexpr && k != K::KwEnum
                    && k != K::KwTemplate && k != K::KwUsing) break;
                auto point = columns[cursor.next - 1].next_begin;
                if (k == K::KwTemplate)
                {
                    auto pattern = tree.Locate(point, ast::NodeKind::TemplateDeclaration);
                    if (pattern.id == ast::invalid || pattern.begin != point) break;
                    auto end = point + tree.nodes[pattern.id].width;
                    if (columns[cursor.next].previous_end > end) break;
                    while (cursor.next < columns.size() && columns[cursor.next].previous_end <= end)
                        ++cursor.next;
                    continue;
                }
                // A constexpr function still has a runtime entry point.
                // Only accept variable declarations and enumeration types.
                unsigned braces = 0;
                while (cursor.next < columns.size())
                {
                    auto token = columns[cursor.next++].token;
                    if (!braces && ((token == K::LeftParen && k != K::KwUsing) || token == K::RightBrace))
                    {
                        return false;
                    }
                    if (token == K::LeftBrace) ++braces;
                    if (token == K::RightBrace) --braces;
                    if (!braces && token == K::Semicolon) break;
                }
            }
            return !namespaceDepth;
        }

        auto Lower(const ast::Result& result, skarn::Function& function,
                   bool vela = false, bool first = true) noexcept -> skarn::Error
        {
            using K = lex::Kind;
            constexpr auto unsupported = skarn::Error::Unsupported;
            if (!result.Complete())
            {
                return skarn::Error::Syntax;
            }
            namespacePoint = skarn::none;
            body.cursor.columns = imports.empty() ? result.syntax.forest.columns : imports;
            auto& storage = body.cursor.expression.storage;
            pointers = 0;
            references = 0;
            unsigned constants = 0;
            if (first)
            {
                namespaceDepth = 0;
                body.cursor.next = 1;
                body.cursor.expression.hasTemplates = false;
                storage.interfaceEnd = interfaceEnd;
                templates.classes.count = 0;
                templates.classes.index = 0;
                methods.count = 0;
                methods.index = 0;
                if (!indexed)
                {
                    storage.tags.count = 0;
                    storage.layouts = 0;
                    storage.referenceCalls = false;
                    storage.visibleRecords = false;
                }
            }
            prototype = false;
            exhausted = false;
            storage.booleanParameters = 0;
            storage.booleanResult = false;
            while (vela && methods.index == methods.count)
            {
                auto& classes = templates.classes;
                if (classes.index < classes.count)
                {
                    // Revisit just the record body. Its template head,
                    // bindings and semantic lookup are shared by all slots.
                    body.cursor.next = classes.start;
                    storage.tags.point = classes.point;
                }
                else
                {
                    if (body.cursor.next < body.cursor.columns.size()
                        && (namespaceDepth || body.cursor.columns[body.cursor.next].token == K::KwNamespace))
                    {
                        if (!NamespaceDeclarations(result.tree)) return unsupported;
                        if (!namespaceDepth) namespacePoint = skarn::none;
                    }
                    storage.aliasCount = 0;
                    storage.booleanAliases = 0;
                    storage.tags.point = body.cursor.columns[body.cursor.next - 1].next_begin;
                    if (body.cursor.next < body.cursor.columns.size()
                        && body.cursor.columns[body.cursor.next].token == K::KwTemplate)
                    {
                        body.cursor.expression.hasTemplates = true;
                        auto status = templates.Lower(body, result.tree, function, prototype);
                        if (status != skarn::Error::Ok || !templates.skipped) return status;
                        if (!storage.aliasCount) continue;
                    }
                    if (!body.cursor.Take(K::KwStruct)
                        && (!storage.aliasCount || !body.cursor.Take(K::KwClass))) break;
                    classes.start = body.cursor.next;
                    classes.point = storage.tags.point;
                }
                // Imports from unrelated branches still contribute layout
                // indices, but must not change this function's stack plan.
                bool visible = storage.tags.visibility.Allows(interfaceEnd, storage.tags.point);
                if (visible) storage.visibleRecords = true;
                methods.generic = storage.aliasCount != 0;
                methods.instantiated = methods.generic && classes.instances[classes.index] != skarn::none;
                if (methods.generic) storage.booleanAliases = classes.Mask();
                auto& slots = storage.tags.slots;
                slots.mask = storage.booleanAliases;
                slots.anchor = classes.anchor;
                slots.member = 0;
                unsigned before = methods.count;
                if (!methods.Index(body, result.tree.source, visible))
                {
                    if (methods.memberPoint != skarn::none) namespacePoint = methods.memberPoint;
                    return unsupported;
                }
                slots.mask = 0;
                if (methods.generic && !classes.index && methods.count > before)
                    classes.anchor = slots.physical[methods.members[methods.count - 1].signature];
                if (methods.generic)
                {
                    storage.records[storage.layouts - 1].instance = classes.instances[classes.index++];
                }
                if (!methods.generic && storage.tags.point < interfaceEnd) methods.index = methods.count;
            }
            if (methods.index < methods.count)
            {
                if (methods.generic)
                {
                    // Reserve the same slots in the defining module and
                    // every consumer, including cache replay.
                    unsigned slot = methods.members[methods.index].signature;
                    unsigned id = storage.tags.slots.physical[slot];
                    templates.demanded[id] = methods.instantiated;
                    if (!methods.instantiated || templates.emitted[id])
                    {
                        storage.tags.current = slot;
                        function.name = storage.tags.signatures[slot].name;
                        ++methods.index;
                        prototype = true;
                        return skarn::Error::Ok;
                    }
                }
                return methods.Emit(body, result.tree, function);
            }
            if (body.cursor.next == body.cursor.columns.size())
            {
                exhausted = true;
                return skarn::Error::Ok;
            }
            storage.tags.Reset();
            auto tree = result.tree;
            bool isUnsigned = !vela && body.cursor.Take(K::KwUnsigned);
            bool trailing = vela && body.cursor.Take(K::KwAuto);
            if (trailing || (vela && body.cursor.Take(K::KwBool))) storage.booleanResult = !trailing;
            else if (!body.cursor.Take(vela ? K::KwInt : K::KwLong))
            {
                if (!vela) return unsupported;
                auto layout = body.cursor.Record(tree.source);
                if (layout == skarn::none) return unsupported;
                storage.tags.result = layout + 1;
            }
            auto namePoint = body.cursor.columns[body.cursor.next - 1].next_begin;
            auto name = body.cursor.Identifier(tree.source);
            if (name.empty() || !body.cursor.Take(K::LeftParen))
            {
                return unsupported;
            }
            bool entry = vela && skarn::Equal(name, text("main"));
            const auto& visibility = storage.tags.visibility;
            if (entry && (dependency || namespaceDepth)) return unsupported;
            if (entry && !visibility.scopes.empty()
                && visibility.Owner(storage.tags.point) + 1 != visibility.scopes.size()) return unsupported;
            unsigned count = 0;
            if (vela && body.cursor.Take(K::KwVoid))
            {
                if (!body.cursor.Take(K::RightParen)) return unsupported;
            }
            else if (!body.cursor.Take(K::RightParen))
            {
                if (entry) return unsupported;
                do
                {
                    if (count == skarn::signature_limit) return unsupported;
                    if (vela)
                    {
                        if (body.cursor.Take(K::KwConst)) constants |= 1u << count;
                        if (body.cursor.Take(K::KwBool)) storage.booleanParameters |= 1u << count;
                        else if (!body.cursor.Take(K::KwInt))
                        {
                            auto layout = body.cursor.Record(tree.source);
                            if (layout == skarn::none) return unsupported;
                            storage.tags.parameters[count] = static_cast<unsigned short>(layout + 1);
                            storage.tags.mask |= 1u << count;
                        }
                        if (body.cursor.Take(K::KwConst)) constants |= 1u << count;
                    }
                    else if (body.cursor.Take(K::KwUnsigned) != isUnsigned || !body.cursor.Take(K::KwLong))
                    {
                        return unsupported;
                    }
                    if (vela && body.cursor.Take(K::Star)) pointers |= 1u << count;
                    else if (vela && body.cursor.Take(K::BitwiseAnd))
                    {
                        references |= 1u << count;
                        if (!storage.tags.parameters[count] && visibility.Allows(interfaceEnd, storage.tags.point))
                            storage.referenceCalls = true;
                    }
                    auto param = body.cursor.Identifier(tree.source);
                    if (param.empty() && !vela) return unsupported;
                    parameters[count++] = param;
                }
                while (body.cursor.Take(K::Comma));
                if (!body.cursor.Take(K::RightParen))
                {
                    return unsupported;
                }
            }
            if (vela)
            {
                body.cursor.Take(K::KwNoexcept);
                if (trailing)
                {
                    if (!body.cursor.Take(K::Arrow)) return unsupported;
                    storage.booleanResult = body.cursor.Take(K::KwBool);
                    if (!storage.booleanResult && !body.cursor.Take(K::KwInt)) return unsupported;
                }
                if (entry && (storage.tags.result || storage.booleanResult)) return unsupported;
                // A namespace function and an unrelated overload may have
                // identical spellings. Use the semantic declaration offset.
                auto status = storage.tags.Declare(name, count, pointers, references,
                                                   namespaceDepth ? namePoint : skarn::none);
                if (status != skarn::Error::Ok) return status;
            }
            // Namespace bodies remain in a replayed interface. Their code
            // has already been emitted when the defining module was built.
            if (vela && namespaceDepth && namePoint < interfaceEnd
                && methods.Skip(body, K::LeftBrace, K::RightBrace))
            {
                prototype = true;
                function.name = name;
                return skarn::Error::Ok;
            }
            if (vela && body.cursor.Take(K::Semicolon))
            {
                prototype = true;
                function.name = name;
                return skarn::Error::Ok;
            }
            if (!body.cursor.Take(K::LeftBrace)) return unsupported;
            slice<const Text> names;
            names.bind(parameters);
            body.cursor.expression.mode = isUnsigned ? Arithmetic::Unsigned64 : Arithmetic::Signed64;
            if (vela)
            {
                auto status = body.Lower(tree, names.sub(0, count), function, pointers, references, 0, constants);
                function.name = name;
                return status;
            }
            if (!body.cursor.Take(K::KwReturn)) return unsupported;
            unsigned stop = body.cursor.columns.size() - 2;
            if (body.cursor.next >= stop || body.cursor.columns[stop].token != K::Semicolon
                || body.cursor.columns[stop + 1].token != K::RightBrace || !body.cursor.SelectBody(tree, stop))
            {
                return unsupported;
            }
            auto status = body.cursor.expression.Lower(tree, names.sub(0, count), function);
            function.name = name;
            return status;
        }
    };
}
