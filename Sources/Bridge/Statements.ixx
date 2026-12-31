/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Bridge.Construction;
import Bridge.Lifetime;
import Bridge.Assignment;

export namespace luna::bridge
{
    struct Statements
    {
        using K = lex::Kind;
        using Op = skarn::Op;
        using Type = skarn::Type;
        using Term = skarn::Term;
        using Error = skarn::Error;
        StatementCursor cursor;
        Construction construction;
        Assignment assignment;
        Lifetime lifetime;
        bool closed = false;
        bool limited = false;

        // Block parameters represent the current values of all visible names.
        // The last parameter, when present, orders calls along this path.
        auto Edge(skarn::Edge& edge, unsigned target) noexcept -> bool
        {
            unsigned count = cursor.expression.variables;
            if (cursor.expression.memory != skarn::none) ++count;
            if (count > skarn::arity_limit)
            {
                limited = true;
                return false;
            }
            edge.target = target;
            edge.count = count;
            for (unsigned i = 0; i < cursor.expression.variables; ++i) edge.args[i] = cursor.expression.values[i];
            if (cursor.expression.memory != skarn::none) edge.args[count - 1] = cursor.expression.memory;
            return true;
        }

        auto Start(skarn::Function& f) noexcept -> bool
        {
            if (f.blocks == skarn::block_limit)
            {
                limited = true;
                return false;
            }
            auto& block = f.cfg[f.blocks++];
            block.first = f.count;
            block.tokens = 0;
            block.label = Text{};
            for (unsigned i = 0; i < cursor.expression.variables; ++i)
            {
                auto type = cursor.expression.storage.kinds[i] == Place::Scalar ? Type::I64 : Type::Ptr;
                auto original = cursor.expression.values[i];
                cursor.expression.values[i] = cursor.Define(f, Op::Param, skarn::none, skarn::none, type);
                if (cursor.expression.values[i] == skarn::none) return false;
                auto& storage = cursor.expression.storage;
                if (type == Type::Ptr && original < skarn::value_limit
                    && (storage.tags.booleanAddresses[original / 64] & (1ull << (original % 64))))
                {
                    auto value = cursor.expression.values[i];
                    storage.tags.booleanAddresses[value / 64] |= 1ull << (value % 64);
                }
                if (storage.kinds[i] == Place::Record || storage.kinds[i] == Place::RecordPointer)
                {
                    storage.tags.values[cursor.expression.values[i]] = static_cast<unsigned short>(storage.types[i] + 1);
                }
            }
            if (cursor.expression.memory != skarn::none)
            {
                cursor.expression.memory = cursor.Define(f, Op::Param, skarn::none, skarn::none, Type::Memory);
            }
            block.params = f.count - block.first;
            closed = false;
            return cursor.expression.builder.error == Error::Ok;
        }

        auto Jump(skarn::Function& f, unsigned target) noexcept -> bool
        {
            auto& block = f.cfg[f.blocks - 1];
            block.end = f.count;
            block.term = Term::Jump;
            return Edge(block.yes, target);
        }

        // Edges are unresolved until the start of the RHS or the body is
        // known. Only patch the blocks emitted for this operand.
        static constexpr unsigned OnTrue = skarn::none;
        static constexpr unsigned OnFalse = skarn::none - 1;

        auto Resolve(skarn::Function& f, unsigned first, unsigned end, unsigned side) noexcept -> void
        {
            for (unsigned i = first; i < end; ++i)
            {
                auto& block = f.cfg[i];
                if (block.yes.target == side) block.yes.target = f.blocks;
                if (block.no.target == side) block.no.target = f.blocks;
            }
        }

        auto Predicate(skarn::Function& f, unsigned stop, unsigned level, bool negate) noexcept -> bool
        {
            if (cursor.next >= stop || level >= skarn::block_limit) return false;
            unsigned split = skarn::none;
            unsigned logic = skarn::none;
            unsigned depth = 0;
            bool grouped = cursor.columns[cursor.next].token == K::LeftParen;
            for (unsigned i = cursor.next; i < stop; ++i)
            {
                auto token = cursor.columns[i].token;
                if (token == K::LeftParen) ++depth;
                if (token == K::RightParen)
                {
                    if (!depth) return false;
                    if (!--depth && i + 1 != stop) grouped = false;
                }
                if (depth) continue;
                if (token == K::LogicalOr || (token == K::LogicalAnd && logic == skarn::none))
                    logic = i;
                if (token == K::Equal || token == K::NotEqual || token == K::Less
                    || token == K::Greater || token == K::LessEqual || token == K::GreaterEqual)
                    split = i;
            }
            if (depth) return false;
            if (grouped)
            {
                ++cursor.next;
                return Predicate(f, stop - 1, level + 1, negate) && cursor.Take(K::RightParen);
            }
            if (logic != skarn::none)
            {
                auto first = f.blocks - 1;
                bool conjunction = cursor.columns[logic].token == K::LogicalAnd;
                if (!Predicate(f, logic, level + 1, negate)) return false;
                Resolve(f, first, f.blocks, conjunction != negate ? OnTrue : OnFalse);
                ++cursor.next;
                return Start(f) && Predicate(f, stop, level + 1, negate);
            }
            if (split == skarn::none && cursor.Take(K::LogicalNot))
                return Predicate(f, stop, level + 1, !negate);
            auto left = cursor.Value(f, split == skarn::none ? stop : split);
            if (left == skarn::none) return false;
            Op op = Op::Ne;
            bool inverted = negate;
            unsigned right = skarn::none;
            if (split == skarn::none)
            {
                right = cursor.Define(f, Op::Const, skarn::none, skarn::none, Type::I64);
            }
            else
            {
                auto token = cursor.columns[cursor.next++].token;
                if (token == K::Equal) op = Op::Eq;
                if (token == K::Less || token == K::GreaterEqual) op = Op::Slt;
                if (token == K::Greater || token == K::LessEqual) op = Op::Sgt;
                inverted = negate != (token == K::GreaterEqual || token == K::LessEqual);
                right = cursor.Value(f, stop);
            }
            if (right == skarn::none || cursor.next != stop) return false;
            if (!lifetime.Finish(cursor.expression, f)) return false;
            auto& block = f.cfg[f.blocks - 1];
            block.value = cursor.Define(f, op, left, right, Type::I1);
            block.term = Term::Branch;
            block.end = f.count;
            if (!Edge(block.yes, inverted ? OnFalse : OnTrue)
                || !Edge(block.no, inverted ? OnTrue : OnFalse)) return false;
            return cursor.expression.builder.error == Error::Ok;
        }

        // Emit both successors before choosing a merge point. Paths that
        // returned already have no outgoing edge and need no join.
        auto Control(skarn::Function& f, unsigned depth, K kind) noexcept -> bool
        {
            bool loop = kind != K::KwIf;
            bool counted = kind == K::KwFor;
            unsigned outer = cursor.expression.variables;
            if (!cursor.Take(K::LeftParen)) return false;
            if (counted && !cursor.Take(K::Semicolon) && !Simple(f, K::Semicolon)) return false;
            if (loop && (!Jump(f, f.blocks) || !Start(f))) return false;
            unsigned header = f.blocks - 1;
            auto terminator = counted ? K::Semicolon : K::RightParen;
            unsigned stop = cursor.next;
            unsigned nestingDepth = 0;
            while (stop < cursor.columns.size())
            {
                auto token = cursor.columns[stop].token;
                if (!nestingDepth && token == terminator) break;
                if (token == K::LeftParen) ++nestingDepth;
                if (token == K::RightParen && !nestingDepth--) return false;
                ++stop;
            }
            if (stop == cursor.columns.size() || !Predicate(f, stop, 0, false)
                || !cursor.Take(terminator)) return false;
            unsigned conditionEnd = f.blocks;
            Resolve(f, header, conditionEnd, OnTrue);
            unsigned step = cursor.next;
            if (counted)
            {
                // The increment is written before the body but runs on its
                // back edge. Remember its token range without copying the AST.
                unsigned nesting = 0;
                while (cursor.next < cursor.columns.size())
                {
                    if (cursor.Take(K::RightParen))
                    {
                        if (!nesting) break;
                        --nesting;
                    }
                    else if (cursor.Take(K::LeftParen)) ++nesting;
                    else ++cursor.next;
                }
            }
            unsigned visible = cursor.expression.variables;
            if (!Start(f) || !Statement(f, depth + 1)) return false;
            if (!closed && !lifetime.Leave(cursor.expression, f, visible)) return false;
            cursor.expression.variables = visible;
            if (counted && !closed)
            {
                unsigned resume = cursor.next;
                cursor.next = step;
                if (!cursor.Take(K::RightParen) && !Simple(f, K::RightParen)) return false;
                cursor.next = resume;
            }
            auto first = f.blocks - 1;
            bool returns = closed;
            if (!closed && !Jump(f, header)) return false;
            Resolve(f, header, conditionEnd, OnFalse);
            if (!Start(f)) return false;
            if (loop)
            {
                if (!closed && !lifetime.Leave(cursor.expression, f, outer)) return false;
                cursor.expression.variables = outer;
                return true;
            }
            if (cursor.Take(K::KwElse) && !Statement(f, depth + 1)) return false;
            if (!closed && !lifetime.Leave(cursor.expression, f, visible)) return false;
            cursor.expression.variables = visible;
            if (returns) return true;
            f.cfg[first].yes.target = f.blocks;
            if (!closed && !Jump(f, f.blocks)) return false;
            return Start(f);
        }

        auto FinishProcedure(skarn::Function& f) noexcept -> bool
        {
            auto& block = f.cfg[f.blocks - 1];
            block.term = Term::Return;
            block.value = cursor.Constant(f, 0);
            if (!lifetime.Leave(cursor.expression, f, 0)) return false;
            block.end = f.count;
            block.tokens = 1;
            block.memory[0] = cursor.expression.memory;
            closed = true;
            return block.value != skarn::none;
        }

        auto Simple(skarn::Function& f, K terminator) noexcept -> bool
        {
            if (!SimpleBody(f, terminator)) return false;
            return closed || lifetime.Finish(cursor.expression, f);
        }

        auto SimpleBody(skarn::Function& f, K terminator) noexcept -> bool
        {
            unsigned stop = cursor.next;
            unsigned nesting = 0;
            while (stop < cursor.columns.size())
            {
                auto token = cursor.columns[stop].token;
                if (!nesting && token == terminator) break;
                if (token == K::LeftParen) ++nesting;
                if (token == K::RightParen && nesting) --nesting;
                ++stop;
            }
            if (stop == cursor.columns.size()) return false;
            if (terminator == K::Semicolon && stop == cursor.next + 3
                && cursor.columns[cursor.next].token == K::Identifier)
            {
                unsigned saved = cursor.next;
                auto name = cursor.Identifier(cursor.source.source);
                if (skarn::Equal(name, text("__builtin_trap")) && cursor.Take(K::LeftParen)
                    && cursor.Take(K::RightParen) && cursor.Take(terminator))
                {
                    // A trap has no outgoing edge and must not run cleanup
                    // or fall through to a later store.
                    auto& block = f.cfg[f.blocks - 1];
                    block.term = Term::Unreachable;
                    block.end = f.count;
                    closed = true;
                    return true;
                }
                cursor.next = saved;
            }
            if (cursor.Take(K::KwReturn))
            {
                if (cursor.expression.storage.tags.procedure && cursor.next == stop)
                    return FinishProcedure(f) && cursor.Take(terminator);
                auto& objects = cursor.expression.storage;
                auto& block = f.cfg[f.blocks - 1];
                block.term = Term::Return;
                if (objects.tags.owner && objects.tags.signatures[objects.tags.current].returnsReference)
                {
                    if (!cursor.Take(K::Star) || !cursor.Take(K::KwThis) || cursor.next != stop) return false;
                    block.value = cursor.expression.values[0];
                }
                else if (objects.tags.result)
                {
                    auto layout = objects.tags.result - 1;
                    auto output = objects.tags.destination;
                    if (output == skarn::none) return false;
                    objects.tags.values[output] = static_cast<unsigned short>(layout + 1);
                    bool explicitType = construction.TakeType(cursor, layout, stop);
                    if (objects.records[layout].constructed
                        && (explicitType || (cursor.next < stop && cursor.columns[cursor.next].token == K::LeftBrace)))
                    {
                        if (!construction.Construct(cursor, f, output, layout, stop)) return false;
                    }
                    else if (cursor.Take(K::LeftBrace))
                    {
                        if (!construction.Initialize(cursor, f, output, objects.records[layout].count, stop, layout)) return false;
                    }
                    else
                    {
                        bool moving = false;
                        auto value = construction.Source(cursor, f, layout, stop, moving);
                        if (value == skarn::none) return false;
                        if (!moving && objects.Adopt(value))
                        {
                            if (!objects.Copy(cursor.expression.builder, f, cursor.expression.memory, output, value, layout)) return false;
                        }
                        else
                        {
                            for (unsigned i = 0; i < cursor.expression.variables; ++i)
                                if (objects.kinds[i] == Place::Record && objects.owned[i] && !objects.immutable[i]
                                    && cursor.expression.values[i] == value) moving = true;
                            if (!cursor.expression.Transfer(f, output, value, layout, moving)) return false;
                        }
                    }
                    block.value = output;
                }
                else
                {
                    auto value = cursor.Value(f, stop);
                    if (value == skarn::none || f.nodes[value].type != Type::I64) return false;
                    block.value = cursor.expression.AsInt(f, value);
                    if (objects.booleanResult && block.value != skarn::none)
                        block.value = objects.Boolean(cursor.expression.builder, f, block.value);
                    if (block.value == skarn::none) return false;
                }
                if (!lifetime.Leave(cursor.expression, f, 0)) return false;
                block.end = f.count;
                if (cursor.expression.memory != skarn::none)
                {
                    block.tokens = 1;
                    block.memory[0] = cursor.expression.memory;
                }
                closed = true;
                return cursor.Take(terminator);
            }
            auto& storage = cursor.expression.storage;
            bool memberCall = cursor.next + 3 < stop && (cursor.columns[cursor.next + 1].token == K::Dot
                || cursor.columns[cursor.next + 1].token == K::Arrow) && cursor.columns[cursor.next + 3].token == K::LeftParen;
            if (memberCall || (cursor.next + 1 < stop && cursor.columns[cursor.next].token == K::Identifier
                && (cursor.columns[cursor.next + 1].token == K::LeftParen
                    || (cursor.columns[cursor.next + 1].token == K::Less
                        && cursor.expression.Pattern(cursor.columns[cursor.next - 1].next_begin) != skarn::none))))
            {
                // Discard the result but retain the call's memory token.
                auto result = cursor.Value(f, stop);
                return result != skarn::none && f.nodes[result].op == Op::Call && cursor.Take(terminator);
            }
            bool immutable = cursor.Take(K::KwConst);
            bool local = cursor.Integer(cursor.source.source);
            unsigned layout = skarn::none;
            if (!local && cursor.next < stop && cursor.columns[cursor.next].token == K::Identifier)
            {
                layout = cursor.Record(cursor.source.source);
                local = layout != skarn::none;
            }
            if (immutable && !local) return false;
            bool pointer = local && cursor.Take(K::Star);
            bool reference = local && !pointer && cursor.Take(K::BitwiseAnd);
            K prefix = K::Assign;
            if (!local && cursor.next < stop && (cursor.columns[cursor.next].token == K::Increment
                || cursor.columns[cursor.next].token == K::Decrement)) prefix = cursor.columns[cursor.next++].token;
            bool indirect = !local && cursor.Take(K::Star);
            auto name = cursor.Take(K::KwThis) ? text("this") : cursor.Identifier(cursor.source.source);
            if (name.empty()) return false;
            auto slot = cursor.expression.Lookup(name);
            if (local)
            {
                if (slot != skarn::none || cursor.expression.variables == skarn::block_limit) return false;
                slot = cursor.expression.variables;
                storage.immutable[slot] = immutable;
                storage.booleans[slot] = local && layout == skarn::none && cursor.booleanType;
            }
            unsigned address = skarn::none;
            if (!local && slot == skarn::none)
            {
                address = cursor.expression.Field(f, name);
                if (address == skarn::none || indirect) return false;
                slot = 0;
            }
            if (local && layout != skarn::none && !pointer && !reference
                && cursor.next < stop && cursor.columns[cursor.next].token == K::Assign)
            {
                ++cursor.next;
                if (!construction.TakeType(cursor, layout, stop)) --cursor.next;
            }
            if (local && layout != skarn::none && cursor.next + 1 < stop
                && cursor.columns[cursor.next].token == K::Assign && cursor.columns[cursor.next + 1].token != K::LeftBrace)
            {
                ++cursor.next;
                bool moving = false;
                auto initial = assignment.Initializer(cursor, f, construction, layout, stop, moving);
                if (initial == skarn::none || storage.tags.values[initial] != layout + 1) return false;
                auto base = initial;
                bool extended = !pointer && !moving && storage.Adopt(base);
                if (!pointer && !reference && !extended)
                {
                    base = storage.ReserveRecord(cursor.expression.builder, f, layout);
                    if (!cursor.expression.Transfer(f, base, initial, layout, moving)) return false;
                }
                storage.BindRecord(slot, layout, base, pointer);
                storage.owned[slot] = !pointer && (!reference || extended);
                cursor.expression.names[slot] = name;
                cursor.expression.values[slot] = base;
                ++cursor.expression.variables;
                return cursor.Take(terminator);
            }
            if (!local && address == skarn::none
                && storage.kinds[slot] == (indirect ? Place::RecordPointer : Place::Record)
                && cursor.Take(K::Assign))
            {
                return assignment.Apply(cursor, f, construction, slot, stop) != skarn::none
                    && cursor.Take(terminator);
            }
            if (local && layout != skarn::none && storage.records[layout].constructed)
            {
                if (pointer || reference) return false;
                auto base = storage.ReserveRecord(cursor.expression.builder, f, layout);
                if (!construction.Construct(cursor, f, base, layout, stop)) return false;
                storage.BindRecord(slot, layout, base, false);
                cursor.expression.values[slot] = base;
                cursor.expression.names[slot] = name;
                ++cursor.expression.variables;
                return cursor.Take(terminator);
            }
            if (local && (layout != skarn::none || cursor.Take(K::LeftBracket)))
            {
                if (pointer || reference || !construction.Aggregate(cursor, f, slot, layout, stop)) return false;
                cursor.expression.names[slot] = name;
                ++cursor.expression.variables;
                return cursor.Take(terminator);
            }
            if (!local && address == skarn::none)
            {
                auto kind = storage.kinds[slot];
                if (indirect != (kind == Place::Pointer)) return false;
                if (kind == Place::Pointer || kind == Place::Object) address = cursor.expression.values[slot];
                if (kind == Place::Record || kind == Place::RecordPointer || kind == Place::Array)
                {
                    address = construction.Destination(cursor, f, slot, stop);
                    if (address == skarn::none) return false;
                }
            }
            if (prefix == K::Assign && cursor.next >= stop) return false;
            auto token = prefix == K::Assign ? cursor.columns[cursor.next++].token : prefix;
            unsigned value = skarn::none;
            if (!local && (token == K::Increment || token == K::Decrement))
            {
                if (cursor.next != stop) return false;
                value = cursor.Define(f, Op::Const, skarn::none, skarn::none, Type::I64, 1);
            }
            else value = cursor.Value(f, stop);
            if (value == skarn::none) return false;
            if (token != K::Assign)
            {
                if (local) return false;
                Op op = Op::Count;
                if (token == K::PlusAssign || token == K::Increment) op = Op::Add;
                if (token == K::MinusAssign || token == K::Decrement) op = Op::Sub;
                if (token == K::StarAssign) op = Op::Mul;
                if (op == Op::Count) return false;
                auto previous = cursor.expression.values[slot];
                if (address != skarn::none)
                    previous = storage.Read(cursor.expression.builder, f, cursor.expression.memory, address);
                if (previous == skarn::none) return false;
                value = cursor.Define(f, op, previous, value, Type::I64);
            }
            if (local)
            {
                cursor.expression.names[slot] = name;
                ++cursor.expression.variables;
                if (value == skarn::none) return false;
                if (pointer || reference)
                {
                    if (reference && f.nodes[value].op != Op::Load) return false;
                    if (pointer && f.nodes[value].type != Type::Ptr) return false;
                    storage.kinds[slot] = reference ? Place::Object : Place::Pointer;
                    cursor.expression.values[slot] = reference ? f.nodes[value].b : value;
                    return cursor.Take(terminator);
                }
                storage.kinds[slot] = Place::Scalar;
                if (storage.addressable)
                {
                    address = storage.Reserve(cursor.expression.builder, f, 1);
                    if (address == skarn::none) return false;
                    storage.kinds[slot] = Place::Object;
                    cursor.expression.values[slot] = address;
                }
            }
            if (slot != skarn::none && storage.booleans[slot])
            {
                if (address != skarn::none) storage.tags.booleanAddresses[address / 64] |= 1ull << (address % 64);
                if (value == skarn::none) return false;
                value = storage.Boolean(cursor.expression.builder, f, value);
                if (value == skarn::none) return false;
            }
            if (address != skarn::none)
            {
                if (!storage.Write(cursor.expression.builder, f, cursor.expression.memory, address, value)) return false;
            }
            else cursor.expression.values[slot] = cursor.expression.AsInt(f, value);
            return cursor.Take(terminator);
        }

        auto Statement(skarn::Function& f, unsigned depth) noexcept -> bool
        {
            if (depth > skarn::block_limit || closed) return false;
            unsigned outer = cursor.expression.variables;
            if (cursor.Take(K::LeftBrace))
            {
                while (!cursor.Take(K::RightBrace))
                {
                    if (!Statement(f, depth + 1)) return false;
                }
                if (!closed && !lifetime.Leave(cursor.expression, f, outer)) return false;
                cursor.expression.variables = outer;
                return true;
            }
            if (cursor.Take(K::KwIf)) return Control(f, depth, K::KwIf);
            if (cursor.Take(K::KwWhile)) return Control(f, depth, K::KwWhile);
            if (cursor.Take(K::KwFor)) return Control(f, depth, K::KwFor);
            return Simple(f, K::Semicolon);
        }

        auto Lower(const ast::Tree& tree, slice<const Text> names,
                   skarn::Function& f, unsigned pointers, unsigned references,
                   unsigned initializers = 0, unsigned constants = 0) noexcept -> Error
        {
            cursor.expression.storage.pending = 0;
            limited = false;
            cursor.source = tree;
            closed = false;
            auto& storage = cursor.expression.storage;
            bool calls = (pointers | references | storage.tags.mask | storage.tags.result) != 0;
            cursor.expression.storage.addressable = false;
            unsigned depth = 1;
            for (unsigned i = cursor.next; i < cursor.columns.size() && depth; ++i)
            {
                auto token = cursor.columns[i].token;
                if (token == K::BitwiseAnd && (cursor.columns[i - 1].token == K::KwInt
                    || cursor.columns[i - 1].token == K::KwBool
                    || (storage.aliasCount && cursor.columns[i - 1].token == K::Identifier)
                    || cursor.columns[i - 1].token == K::Assign || cursor.columns[i - 1].token == K::LeftParen
                    || cursor.columns[i - 1].token == K::Comma)) cursor.expression.storage.addressable = true;
                if (token == K::LeftBracket || token == K::Dot
                    || (storage.visibleRecords && (token == K::LeftBrace
                        || (token == K::Identifier && cursor.columns[i - 1].token == K::Identifier)))) calls = true;
                if (token == K::LeftBrace) ++depth;
                if (token == K::RightBrace) --depth;
                if (token == K::LeftParen && (cursor.columns[i - 1].token == K::Identifier
                    || cursor.columns[i - 1].token == K::Greater))
                {
                    calls = true;
                    if (cursor.expression.storage.referenceCalls) cursor.expression.storage.addressable = true;
                }
            }
            auto status = cursor.expression.Begin(names, f, calls || cursor.expression.storage.addressable, pointers | references | storage.tags.mask);
            if (status != Error::Ok) return status;
            if (storage.tags.owner && storage.tags.signatures[storage.tags.current].returnsReference)
                f.result = Type::Ptr;
            for (unsigned i = 0; i < names.size(); ++i)
            {
                storage.immutable[i] = (constants & (1u << i)) != 0;
                storage.booleans[i] = (storage.booleanParameters & (1u << i)) != 0;
                if (storage.booleans[i] && ((pointers | references) & (1u << i)))
                {
                    auto address = cursor.expression.values[i];
                    if (address == skarn::none) return Error::Limit;
                    storage.tags.booleanAddresses[address / 64] |= 1ull << (address % 64);
                }
                if (storage.booleans[i] && !((pointers | references) & (1u << i)))
                {
                    auto& value = cursor.expression.values[i];
                    value = storage.Boolean(cursor.expression.builder, f, value);
                    if (value == skarn::none) return Error::Limit;
                }
                if (storage.tags.parameters[i])
                {
                    unsigned layout = storage.tags.parameters[i] - 1;
                    unsigned base = cursor.expression.values[i];
                    storage.tags.values[base] = storage.tags.parameters[i];
                    storage.BindRecord(i, layout, base, (pointers & (1u << i)) != 0);
                    storage.owned[i] = !((references | pointers) & (1u << i));
                    cursor.expression.values[i] = base;
                    continue;
                }
                if (references & (1u << i)) cursor.expression.storage.kinds[i] = Place::Object;
                if (!cursor.expression.storage.addressable || cursor.expression.storage.kinds[i] != Place::Scalar) continue;
                auto address = cursor.expression.storage.Reserve(cursor.expression.builder, f, 1);
                if (address != skarn::none && storage.booleans[i])
                    storage.tags.booleanAddresses[address / 64] |= 1ull << (address % 64);
                if (!cursor.expression.storage.Write(cursor.expression.builder, f, cursor.expression.memory,
                                              address, cursor.expression.values[i])) return Error::Limit;
                cursor.expression.values[i] = address;
                cursor.expression.storage.kinds[i] = Place::Object;
            }
            if (initializers && !construction.InitializeFields(cursor, f, initializers)) return Error::Unsupported;
            if (!lifetime.Finish(cursor.expression, f)) return Error::Unsupported;
            while (!cursor.Take(K::RightBrace))
            {
                if (!Statement(f, 0))
                {
                    if (limited || cursor.expression.builder.error == Error::Limit) return Error::Limit;
                    return Error::Unsupported;
                }
                if (cursor.expression.builder.error != Error::Ok) return cursor.expression.builder.error;
            }
            if (!closed && storage.tags.procedure && !FinishProcedure(f)) return Error::Limit;
            return closed ? Error::Ok : Error::Unsupported;
        }
    };
}
