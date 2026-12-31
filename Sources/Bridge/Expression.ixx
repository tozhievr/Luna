/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import AST.Document;
export import Bridge.Storage;
import Semantics.Store;

export namespace luna::bridge
{
    // The caller supplies the common integer type after semantic analysis.
    // Unsupported conversions must not silently acquire wrapping semantics.
    enum class Arithmetic : unsigned { Signed64, Unsigned64 };

    struct Expression
    {
        slice<unsigned> ids;
        Arithmetic mode = Arithmetic::Signed64;
        skarn::Reader builder;
        Storage storage;
        const sema::Store* semantics = nullptr;
        bool hasTemplates = false;

        // Resolve a template-id by its physical use, not its spelling.
        // The same name may denote an ordinary overload or another constraint.
        auto Specialization(unsigned begin) const noexcept -> unsigned
        {
            if (!semantics) return skarn::none;
            for (unsigned i = 0; i < semantics->reference_count; ++i)
            {
                const auto& use = semantics->references[i];
                if (use.begin != begin || use.symbol >= semantics->symbol_count) continue;
                for (unsigned j = 0; j < storage.layouts; ++j)
                    if (storage.records[j].instance == use.symbol) return j;
            }
            return skarn::none;
        }

        auto Pattern(unsigned begin) const noexcept -> unsigned
        {
            if (!semantics || !hasTemplates) return skarn::none;
            for (unsigned i = 0; i < semantics->reference_count; ++i)
            {
                const auto& use = semantics->references[i];
                if (use.begin != begin || use.symbol >= semantics->symbol_count) continue;
                const auto& fn = semantics->symbols[use.symbol];
                if (fn.kind == sema::NameKind::Function && fn.signature < semantics->signature_count
                    && semantics->signatures[fn.signature].generic) return use.symbol;
            }
            return skarn::none;
        }
        Text names[skarn::block_limit];
        unsigned values[skarn::block_limit];
        unsigned variables = 0;

        auto Lookup(Text name) const noexcept -> unsigned
        {
            for (unsigned i = variables; i; --i)
            {
                if (skarn::Equal(names[i - 1], name)) return i - 1;
            }
            return skarn::none;
        }

        auto Operation(ast::NodeKind kind, Text spelling) const noexcept -> skarn::Op
        {
            if (kind == ast::NodeKind::AdditiveExpression)
            {
                if (skarn::Equal(spelling, text("+"))) return skarn::Op::Add;
                if (skarn::Equal(spelling, text("-"))) return skarn::Op::Sub;
            }
            if (kind == ast::NodeKind::MultiplicativeExpression)
            {
                if (skarn::Equal(spelling, text("*"))) return skarn::Op::Mul;
                if (mode == Arithmetic::Unsigned64 && skarn::Equal(spelling, text("/"))) return skarn::Op::UDiv;
            }
            if (kind == ast::NodeKind::AndExpression && skarn::Equal(spelling, text("&"))) return skarn::Op::And;
            if (kind == ast::NodeKind::InclusiveOrExpression && skarn::Equal(spelling, text("|"))) return skarn::Op::Or;
            if (kind == ast::NodeKind::ExclusiveOrExpression && skarn::Equal(spelling, text("^"))) return skarn::Op::Xor;
            return skarn::Op::Count;
        }

        // Thread calls and aliasing stores through one ordered memory chain.
        unsigned memory = skarn::none;

        // Skarn holds scalar integers in 64 bits. Narrow a long expression
        // at an int conversion boundary and restore the sign for comparisons.
        auto AsInt(skarn::Function& f, unsigned value) noexcept -> unsigned
        {
            if (value == skarn::none) return value;
            auto op = f.nodes[value].op;
            if (op == skarn::Op::Param || op == skarn::Op::Call || op == skarn::Op::Load) return value;
            if (op == skarn::Op::Const && f.info[value].immediate <= 2147483647ull) return value;
            skarn::Node bits{skarn::Op::Const, 0, skarn::Type::I64, skarn::none, skarn::none};
            auto shift = builder.Define(f, Text{}, bits, 32, skarn::none, false);
            skarn::Node left{skarn::Op::Shl, 0, skarn::Type::I64, value, shift};
            auto high = builder.Define(f, Text{}, left, 0, skarn::none, false);
            skarn::Node right{skarn::Op::AShr, 0, skarn::Type::I64, high, shift};
            return builder.Define(f, Text{}, right, 0, skarn::none, false);
        }

        // A cast belongs to the expression, never to the object. Two
        // arguments may name the same slot with different value categories.
        auto MoveSlot(const ast::Tree& tree, ast::Cursor cursor) const noexcept -> unsigned
        {
            if (!storage.tags.visibility.Utility(storage.tags.point)) return skarn::none;
            while (tree.nodes[cursor.id].count == 1) cursor = tree.Child(cursor, 0);
            const auto& node = tree.nodes[cursor.id];
            if (node.kind != ast::NodeKind::FunctionCallExpression || node.count != 4
                || !skarn::Equal(tree.Spelling(tree.Child(cursor, 0)), text("std::move"))) return skarn::none;
            auto slot = Lookup(tree.Spelling(tree.Child(cursor, 2)));
            if (slot == skarn::none || storage.kinds[slot] != Place::Record) return skarn::none;
            return slot;
        }

        auto Moving(const ast::Tree& tree, ast::Cursor cursor) const noexcept -> bool
        {
            auto slot = MoveSlot(tree, cursor);
            return slot != skarn::none && !storage.immutable[slot];
        }

        auto Call(const ast::Tree& tree, ast::Cursor cursor, skarn::Function& f) noexcept -> unsigned
        {
            using N = ast::NodeKind;
            auto count = tree.nodes[cursor.id].count;
            auto moved = MoveSlot(tree, cursor);
            if (moved != skarn::none) return values[moved];
            unsigned moves = 0;
            bool braced = count == 2;
            if (memory == skarn::none || count < 2 || count > 4) return skarn::none;
            if (f.calls == skarn::call_limit)
            {
                builder.error = skarn::Error::Limit;
                return skarn::none;
            }
            auto& site = f.sites[f.calls];
            auto callee = tree.Child(cursor, 0);
            unsigned pattern = Pattern(callee.begin);
            site.symbol = pattern == skarn::none ? tree.Spelling(callee) : semantics->symbols[pattern].name;
            while (tree.nodes[callee.id].count == 1) callee = tree.Child(callee, 0);
            auto kind = tree.nodes[callee.id].kind;
            // Class arguments were validated when indexing the primary.
            // Constructors share its unqualified name, even in Box<int>{}.
            if (kind == N::SimpleTemplateId && pattern == skarn::none)
                site.symbol = tree.Spelling(tree.Child(callee, 0));
            unsigned binding = skarn::none;
            if (semantics && pattern == skarn::none
                && (kind == N::QualifiedId || kind == N::Token))
            {
                auto end = callee.begin + tree.nodes[callee.id].width;
                for (unsigned i = semantics->reference_count; i; --i)
                {
                    const auto& use = semantics->references[i - 1];
                    if (use.begin < callee.begin || use.end != end || use.symbol >= semantics->symbol_count) continue;
                    const auto& fn = semantics->symbols[use.symbol];
                    if (fn.kind != sema::NameKind::Function || !fn.scope || !semantics->scopes[fn.scope].named) break;
                    site.symbol = fn.name;
                    binding = fn.point;
                    break;
                }
            }
            auto layout = binding == skarn::none ? storage.Find(site.symbol) : skarn::none;
            if (layout != skarn::none && storage.records[layout].generic && kind == N::SimpleTemplateId)
                layout = Specialization(callee.begin);
            if (braced && layout == skarn::none) return skarn::none;
            unsigned receiver = skarn::none;
            if (kind == N::ClassMemberAccessExpression || kind == N::MemberAccessExpression
                || kind == N::ArrowMemberAccessExpression)
            {
                receiver = ids[tree.Child(callee, 0).id];
                if (receiver == skarn::none || !storage.tags.values[receiver]) return skarn::none;
                site.symbol = tree.Spelling(tree.Child(callee, tree.nodes[callee.id].count - 1));
            }
            site.tokens = 1;
            site.count = 0;

            // The grammar stores a left-recursive list. Only split list
            // nodes, keeping nested calls intact as individual arguments.
            auto arguments = braced ? tree.Child(cursor, 1) : cursor;
            unsigned first = braced ? 1 : 2;
            if (tree.nodes[arguments.id].count > first + 1)
            {
                auto list = tree.Child(arguments, first);
                while (tree.nodes[list.id].count == 1 && ids[list.id] == skarn::none)
                {
                    list = tree.Child(list, 0);
                }
                while (tree.nodes[list.id].kind == N::InitializerList
                       && tree.nodes[list.id].count == 3)
                {
                    if (site.count + 1 >= skarn::signature_limit) return skarn::none;
                    auto argument = tree.Child(list, 2);
                    moves = (moves << 1) | (Moving(tree, argument) ? 1u : 0u);
                    auto value = ids[argument.id];
                    if (value == skarn::none) return skarn::none;
                    site.args[site.count++] = value;
                    list = tree.Child(list, 0);
                }
                if (ids[list.id] == skarn::none) return skarn::none;
                moves = (moves << 1) | (Moving(tree, list) ? 1u : 0u);
                site.args[site.count++] = ids[list.id];
                for (unsigned i = 0; i < site.count / 2; ++i)
                {
                    auto other = site.count - i - 1;
                    auto saved = site.args[i];
                    site.args[i] = site.args[other];
                    site.args[other] = saved;
                }
            }
            if (layout != skarn::none && receiver == skarn::none)
            {
                const auto& record = storage.records[layout];
                if (!record.constructed && (!braced || record.references || site.count != record.count))
                    return skarn::none;
                auto base = storage.ReserveRecord(builder, f, layout);
                if (base == skarn::none) return skarn::none;
                storage.tags.values[base] = static_cast<unsigned short>(layout + 1);
                if (!record.constructed)
                {
                    // The initializer list is already in source order.
                    // Materialize each integer field without a constructor call.
                    for (unsigned i = 0; i < record.count; ++i)
                    {
                        auto address = storage.FieldAddress(builder, f, memory, base, i);
                        if (storage.tags.values[site.args[i]] || address == skarn::none
                            || !storage.Write(builder, f, memory, address, site.args[i])) return skarn::none;
                    }
                    return storage.Temporary(base);
                }
                if (site.count == 1 && storage.tags.values[site.args[0]] == layout + 1)
                {
                    auto source = site.args[0];
                    if (storage.Adopt(source)) return storage.Temporary(source);
                    return Transfer(f, base, source, layout, moves != 0) ? storage.Temporary(base) : skarn::none;
                }
                return Invoke(f, base) == skarn::none ? skarn::none : storage.Temporary(base);
            }
            if (binding == skarn::none && receiver == skarn::none && storage.tags.owner)
            {
                for (unsigned i = 0; i < storage.tags.count; ++i)
                {
                    const auto& member = storage.tags.signatures[i];
                    if (member.owner == storage.tags.owner && skarn::Equal(site.symbol, member.name))
                    {
                        receiver = values[0];
                        break;
                    }
                }
            }
            unsigned point = pattern == skarn::none ? binding : semantics->symbols[pattern].point;
            return Invoke(f, receiver, moves, point);
        }

        // A moved-from object stays alive. Only the constructor decides
        // which resources are transferred and how to reset its source.
        auto Transfer(skarn::Function& f, unsigned base,
                      unsigned source, unsigned layout, bool moving) noexcept -> bool
        {
            if (base == skarn::none || source == skarn::none
                || storage.tags.values[source] != layout + 1) return false;
            const auto& record = storage.records[layout];
            bool move = moving && record.moveConstructor;
            if (!move && !record.copyConstructor)
            {
                if (record.moveConstructor || record.moveAssignment) return false;
                return storage.Copy(builder, f, memory, base, source, layout);
            }
            if (f.calls == skarn::call_limit) return false;
            storage.tags.values[base] = static_cast<unsigned short>(layout + 1);
            auto& site = f.sites[f.calls];
            site.symbol = move ? text("~move") : text("~copy");
            site.tokens = 1;
            site.count = 1;
            site.args[0] = source;
            return Invoke(f, base) != skarn::none;
        }

        // Pass the receiver before user arguments. Keep the result address
        // last, as for a free function returning a record.
        auto Invoke(skarn::Function& f, unsigned receiver, unsigned moves = 0,
                    unsigned pattern = skarn::none) noexcept -> unsigned
        {
            if (f.calls >= skarn::call_limit) return skarn::none;
            auto site = f.sites[f.calls];
            unsigned owner = 0;
            if (receiver != skarn::none)
            {
                if (site.count == skarn::signature_limit) return skarn::none;
                owner = storage.tags.values[receiver];
                if (!owner) return skarn::none;
                for (unsigned i = site.count; i; --i) site.args[i] = site.args[i - 1];
                site.args[0] = receiver;
                moves <<= 1;
                ++site.count;
            }
            for (unsigned i = 0; i < site.count; ++i)
            {
                if (f.nodes[site.args[i]].type != skarn::Type::Ptr) site.args[i] = AsInt(f, site.args[i]);
            }
            auto target = storage.tags.Find(site.symbol, site.count, &site, owner, pattern);
            if (target == skarn::none) return skarn::none;
            // Materialize by-value arguments in the caller. A prvalue
            // already owns its storage and needs no second construction.
            const auto& signature = storage.tags.signatures[target];
            while (site.count < signature.arity)
            {
                skarn::Node literal{skarn::Op::Const, 0, skarn::Type::I64, skarn::none, skarn::none};
                auto bit = (signature.trueDefaults >> site.count) & 1u;
                auto value = builder.Define(f, Text{}, literal, bit, skarn::none, false);
                if (value == skarn::none) return skarn::none;
                site.args[site.count++] = value;
            }
            for (unsigned i = 0; i < signature.arity; ++i)
            {
                if (!signature.records[i] || ((signature.pointers | signature.references) & (1u << i))) continue;
                if (storage.Adopt(site.args[i])) continue;
                unsigned layout = signature.records[i] - 1;
                auto base = storage.ReserveRecord(builder, f, layout);
                if (!Transfer(f, base, site.args[i], layout, (moves & (1u << i)) != 0)) return skarn::none;
                site.args[i] = base;
            }
            if (f.calls >= skarn::call_limit) return skarn::none;
            storage.tags.targets[f.calls] = target;
            auto returned = storage.tags.signatures[target].result;
            auto type = signature.returnsReference ? skarn::Type::Ptr : skarn::Type::I64;
            if (returned)
            {
                if (site.count == skarn::signature_limit) return skarn::none;
                auto destination = storage.ReserveRecord(builder, f, returned - 1);
                if (destination == skarn::none) return skarn::none;
                site.args[site.count++] = destination;
                type = skarn::Type::Ptr;
            }
            f.sites[f.calls] = site;
            skarn::Node call{skarn::Op::Call, 0, type, memory, f.calls};
            ++f.calls;
            auto result = builder.Define(f, Text{}, call, 0, skarn::none, false);
            if (result == skarn::none) return result;
            storage.tags.values[result] = static_cast<unsigned short>(signature.returnsReference ? owner : returned);
            skarn::Node effect{skarn::Op::CallMemory, 0, skarn::Type::Memory, result, skarn::none};
            memory = builder.Define(f, Text{}, effect, 0, skarn::none, false);
            return returned ? storage.Temporary(result) : result;
        }

        auto Field(skarn::Function& f, Text name) noexcept -> unsigned
        {
            if (!storage.tags.owner) return skarn::none;
            auto field = storage.Member(storage.tags.owner - 1, name);
            if (field == skarn::none) return skarn::none;
            return storage.FieldAddress(builder, f, memory, values[0], field);
        }

        auto Translate(const ast::Tree& tree, ast::Id id, skarn::Function& f) noexcept -> unsigned
        {
            const auto& n = tree.nodes[id];
            if (semantics && n.kind == ast::NodeKind::IdExpression && n.count == 1
                && tree.nodes[tree.edges[n.first].child].kind == ast::NodeKind::QualifiedId)
            {
                // Resolve the entire qualified use so identical spellings in
                // different namespaces never alias in the generated code.
                for (unsigned i = semantics->reference_count; i; --i)
                {
                    const auto& use = semantics->references[i - 1];
                    if (use.begin < n.begin || use.end != n.begin + n.width
                        || use.symbol >= semantics->symbol_count) continue;
                    const auto& item = semantics->symbols[use.symbol];
                    if (!item.has_constant || !item.readonly) break;
                    if (item.kind != sema::NameKind::Enumerator
                        && (item.point >= storage.interfaceEnd || !sema::Integral(item.type))) break;
                    skarn::Node node{skarn::Op::Const, 0, skarn::Type::I64, skarn::none, skarn::none};
                    return builder.Define(f, Text{}, node, item.constant_value, skarn::none, false);
                }
            }
            if (n.kind == ast::NodeKind::Token)
            {
                auto spelling = tree.source.sub(n.begin, n.width);
                if (spelling.empty()) return skarn::none;
                if (skarn::Equal(spelling, text("true")) || skarn::Equal(spelling, text("false")))
                {
                    skarn::Node literal{skarn::Op::Const, 0, skarn::Type::I64, skarn::none, skarn::none};
                    return builder.Define(f, Text{}, literal, spelling[0] == 't', skarn::none, false);
                }
                if (skarn::Letter(spelling[0]))
                {
                    auto slot = Lookup(spelling);
                    if (slot == skarn::none)
                    {
                        auto address = Field(f, spelling);
                        return storage.Read(builder, f, memory, address);
                    }
                    if (storage.kinds[slot] == Place::Object)
                        return storage.Read(builder, f, memory, values[slot]);
                    return values[slot];
                }
                if (!skarn::Digit(spelling[0]) || (spelling[0] == '0' && spelling.size() > 1)) return skarn::none;
                skarn::Reader r{};
                r.input = spelling;
                auto number = r.Number();
                if (r.error != skarn::Error::Ok || r.pos != spelling.size() || (number >> 63)) return skarn::none;
                skarn::Node node{skarn::Op::Const, 0, skarn::Type::I64, skarn::none, skarn::none};
                return builder.Define(f, Text{}, node, number, skarn::none, false);
            }
            if (n.count == 1) return ids[tree.edges[n.first].child];

            ast::Cursor cursor{};
            cursor.id = id;
            cursor.begin = n.begin;
            if (n.kind == ast::NodeKind::SubscriptExpression
                || n.kind == ast::NodeKind::ArrowMemberAccessExpression
                || n.kind == ast::NodeKind::ClassMemberAccessExpression
                || n.kind == ast::NodeKind::MemberAccessExpression)
            {
                if (n.count < 3) return skarn::none;
                auto slot = Lookup(tree.Spelling(tree.Child(cursor, 0)));
                auto base = ids[tree.Child(cursor, 0).id];
                if (base == skarn::none) return skarn::none;
                unsigned extent = 0;
                unsigned index = skarn::none;
                if (n.kind == ast::NodeKind::SubscriptExpression)
                {
                    if (slot == skarn::none || storage.kinds[slot] != Place::Array) return skarn::none;
                    extent = storage.extents[slot];
                    index = ids[tree.Child(cursor, 2).id];
                }
                else
                {
                    auto record = storage.tags.values[base];
                    if (!record) return skarn::none;
                    extent = storage.records[record - 1].count;
                    auto field = storage.Member(record - 1, tree.Spelling(tree.Child(cursor, n.count - 1)));
                    if (field == skarn::none) return skarn::none;
                    auto member = storage.FieldAddress(builder, f, memory, base, field);
                    return storage.Read(builder, f, memory, member);
                }
                auto address = storage.Element(builder, f, base, index, extent);
                return storage.Read(builder, f, memory, address);
            }
            if (n.kind == ast::NodeKind::FunctionCallExpression
                || n.kind == ast::NodeKind::TypeConversionExpression) return Call(tree, cursor, f);
            if (n.count == 2 && (n.kind == ast::NodeKind::UnaryExpression
                || n.kind == ast::NodeKind::UnaryOperatorExpression))
            {
                auto sign = tree.Spelling(tree.Child(cursor, 0));
                auto operand = ids[tree.Child(cursor, 1).id];
                if (operand == skarn::none) return skarn::none;
                if (skarn::Equal(sign, text("*")) && storage.tags.values[operand]) return operand;
                if (skarn::Equal(sign, text("*"))) return storage.Read(builder, f, memory, operand);
                if (skarn::Equal(sign, text("&")) && storage.tags.values[operand]) return operand;
                if (skarn::Equal(sign, text("&")))
                    return f.nodes[operand].op == skarn::Op::Load ? f.nodes[operand].b : skarn::none;
                if (skarn::Equal(sign, text("+"))) return operand;
                if (operand == skarn::none || !skarn::Equal(sign, text("-"))) return skarn::none;
                skarn::Node zero{skarn::Op::Const, 0, skarn::Type::I64, skarn::none, skarn::none};
                auto origin = builder.Define(f, Text{}, zero, 0, skarn::none, false);
                skarn::Node negate{skarn::Op::Sub, 0, skarn::Type::I64, origin, operand};
                return builder.Define(f, Text{}, negate, 0, skarn::none, false);
            }
            if (n.count != 3) return skarn::none;
            auto left = tree.Child(cursor, 0);
            auto middle = tree.Child(cursor, 1);
            auto right = tree.Child(cursor, 2);
            if (n.kind == ast::NodeKind::PrimaryExpression && skarn::Equal(tree.Spelling(left), text("("))
                && skarn::Equal(tree.Spelling(right), text(")"))) return ids[middle.id];
            auto op = Operation(n.kind, tree.Spelling(middle));
            if (op == skarn::Op::Count || ids[left.id] == skarn::none || ids[right.id] == skarn::none) return skarn::none;
            skarn::Node node{op, 0, skarn::Type::I64, ids[left.id], ids[right.id]};
            if (mode == Arithmetic::Signed64 && (op == skarn::Op::Add || op == skarn::Op::Sub || op == skarn::Op::Mul))
                node.flags = 1;
            return builder.Define(f, Text{}, node, 0, skarn::none, false);
        }

        auto Begin(slice<const Text> parameters, skarn::Function& f, bool calls,
                   unsigned pointers = 0) noexcept -> skarn::Error
        {
            if (parameters.size() > skarn::signature_limit) return skarn::Error::Limit;
            builder.error = skarn::Error::Ok;
            f.result = skarn::Type::I64;
            f.localBytes = 0;
            f.calls = 0;
            f.count = 0;
            f.blocks = 0;
            f.name = text("expression");
            variables = parameters.size();
            for (unsigned i = 0; i < parameters.size(); ++i)
            {
                // Unnamed parameters occupy ABI slots without entering name lookup.
                skarn::Node param{skarn::Op::Param, 0, skarn::Type::I64, skarn::none, skarn::none};
                storage.kinds[i] = Place::Scalar;
                if (pointers & (1u << i))
                {
                    param.type = skarn::Type::Ptr;
                    storage.kinds[i] = Place::Pointer;
                }
                names[i] = parameters[i];
                values[i] = builder.Define(f, parameters[i], param, 0, skarn::none, false);
            }
            if (storage.tags.result)
            {
                if (f.count >= skarn::signature_limit) return skarn::Error::Limit;
                skarn::Node output{skarn::Op::Param, 0, skarn::Type::Ptr, skarn::none, skarn::none};
                storage.tags.destination = builder.Define(f, Text{}, output, 0, skarn::none, false);
                f.result = skarn::Type::Ptr;
            }
            memory = skarn::none;
            if (calls)
            {
                if (f.count >= skarn::signature_limit) return skarn::Error::Limit;
                skarn::Node token{skarn::Op::Param, 0, skarn::Type::Memory, skarn::none, skarn::none};
                memory = builder.Define(f, Text{}, token, 0, skarn::none, false);
            }
            f.inputs = f.count;
            f.blocks = 1;
            auto& b = f.cfg[0];
            b.label = text("entry");
            b.first = f.inputs;
            b.params = 0;
            b.term = skarn::Term::Return;
            b.tokens = 0;
            return builder.error;
        }

        auto Evaluate(const ast::Tree& tree, skarn::Function& f) noexcept -> unsigned
        {
            if (tree.status != ast::Status::Ok || tree.root.id >= tree.nodes.size()
                || tree.nodes[tree.root.id].flags || ids.size() <= tree.root.id) return skarn::none;
            // Mark reachable nodes only. The store may contain older roots.
            for (unsigned i = 0; i <= tree.root.id; ++i) ids[i] = skarn::none;
            ids[tree.root.id] = 0;
            for (unsigned k = tree.root.id + 1; k; --k)
            {
                unsigned i = k - 1;
                if (ids[i] == skarn::none) continue;
                const auto& n = tree.nodes[i];
                // The member name is metadata. Evaluating it as an implicit
                // this->field could read an uninitialized reference in a constructor.
                bool member = n.kind == ast::NodeKind::ClassMemberAccessExpression
                    || n.kind == ast::NodeKind::MemberAccessExpression
                    || n.kind == ast::NodeKind::ArrowMemberAccessExpression;
                unsigned children = member && n.count ? 1u : n.count;
                for (unsigned j = 0; j < children; ++j) ids[tree.edges[n.first + j].child] = 0;
            }
            for (unsigned i = 0; i <= tree.root.id; ++i)
                if (ids[i] != skarn::none) ids[i] = Translate(tree, i, f);
            return ids[tree.root.id];
        }

        auto Lower(const ast::Tree& tree, slice<const Text> parameters, skarn::Function& f,
                   bool calls = false) noexcept -> skarn::Error
        {
            auto status = Begin(parameters, f, calls);
            if (status != skarn::Error::Ok) return status;
            auto& b = f.cfg[0];
            b.value = Evaluate(tree, f);
            if (calls)
            {
                b.tokens = 1;
                b.memory[0] = memory;
            }
            b.end = f.count;

            if (builder.error != skarn::Error::Ok) return builder.error;
            return b.value == skarn::none ? skarn::Error::Unsupported : skarn::Error::Ok;
        }
    };
}
