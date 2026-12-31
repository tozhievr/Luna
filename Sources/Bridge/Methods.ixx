/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Bridge.Statements;
import Bridge.Fields;

export namespace luna::bridge
{
    struct Methods
    {
        using K = lex::Kind;

        struct Definition
        {
            unsigned signature;
            unsigned begin;
            unsigned initializers;
            bool procedure;
            bool booleanResult;
            unsigned booleanParameters;
            Text names[skarn::signature_limit];
        };

        Definition members[RecordTypes::capacity];
        // All pending methods belong to the most recently indexed record.
        bool generic = false;
        bool instantiated = false;
        unsigned memberPoint = skarn::none;
        unsigned index = 0;
        unsigned count = 0;

        auto Skip(Statements& body, K open, K close) noexcept -> bool
        {
            if (!body.cursor.Take(open)) return false;
            unsigned depth = 1;
            while (body.cursor.next < body.cursor.columns.size())
            {
                auto token = body.cursor.columns[body.cursor.next++].token;
                if (token == open) ++depth;
                if (token == close && !--depth) return true;
            }
            return false;
        }

        // Index the whole definition first so later fields and methods
        // participate in class scope lookup without retaining extra trees.
        auto Index(Statements& body, Text source, bool visible) noexcept -> bool
        {
            auto& storage = body.cursor.expression.storage;
            auto& tags = storage.tags;
            memberPoint = skarn::none;
            Fields fields{};
            if (!generic) fields.Begin(body.cursor, body.cursor.columns[body.cursor.next - 1].next_begin);
            auto name = body.cursor.Identifier(source);
            if (name.empty() || storage.layouts == Storage::layoutLimit
                || (!generic && storage.Find(name) != skarn::none)) return false;
            if (generic && body.cursor.next < body.cursor.columns.size()
                && body.cursor.columns[body.cursor.next].token == K::Less
                && !Skip(body, K::Less, K::Greater)) return false;
            if (!body.cursor.Take(K::LeftBrace)) return false;
            auto& record = storage.records[storage.layouts++];
            record.Begin(name, tags.point);
            record.generic = generic;
            while (!body.cursor.Take(K::RightBrace))
            {
                if (body.cursor.Take(K::KwPublic))
                {
                    if (!body.cursor.Take(K::Colon)) return false;
                    continue;
                }
                if (body.cursor.next >= body.cursor.columns.size()) return false;
                memberPoint = body.cursor.columns[body.cursor.next - 1].next_begin;
                bool consumed = false;
                if (!fields.Read(body.cursor, source, record, consumed)) return false;
                if (consumed) continue;
                // nodiscard is checked by the frontend and has no ABI effect.
                while (body.cursor.Take(K::LeftBracket))
                {
                    if (!body.cursor.Take(K::LeftBracket)
                        || !skarn::Equal(body.cursor.Identifier(source), text("nodiscard"))
                        || !body.cursor.Take(K::RightBracket)
                        || !body.cursor.Take(K::RightBracket)) return false;
                }
                bool destructor = body.cursor.Take(K::BitwiseNot);
                bool trailing = !destructor && body.cursor.Take(K::KwAuto);
                bool integer = trailing || (!destructor && body.cursor.Integer(source));
                bool natural = !integer && !destructor && body.cursor.Take(K::KwUnsigned);
                if (natural) integer = true;
                bool reference = integer && body.cursor.Take(K::BitwiseAnd);
                bool procedure = !integer && body.cursor.Take(K::KwVoid);
                bool constructor = !destructor && !integer && !procedure;
                auto member = body.cursor.Identifier(source);
                bool assignment = constructor && body.cursor.Take(K::BitwiseAnd);
                if (procedure && body.cursor.Take(K::KwOperator))
                {
                    if (!body.cursor.Take(K::Assign)) return false;
                    assignment = true;
                    member = name;
                }
                else if (assignment)
                {
                    if (!skarn::Equal(member, name) || !body.cursor.Take(K::KwOperator)
                        || !body.cursor.Take(K::Assign)) return false;
                    constructor = false;
                }
                unsigned result = 0;
                if (constructor && body.cursor.next < body.cursor.columns.size()
                    && body.cursor.columns[body.cursor.next].token == K::Identifier)
                {
                    auto layout = storage.Find(member);
                    if (layout == skarn::none) return false;
                    result = layout + 1;
                    member = body.cursor.Identifier(source);
                    constructor = false;
                }
                if (member.empty()) return false;
                if (!trailing && integer && !reference && body.cursor.Take(K::Assign))
                {
                    unsigned value = 0;
                    if (body.cursor.Take(K::KwTrue)) value = 1;
                    else if (!body.cursor.Take(K::KwFalse))
                    {
                        if (!body.cursor.Take(K::IntegerLiteralDecimal))
                        {
                            // The lexer classifies the single digit zero as octal.
                            if (!body.cursor.Take(K::IntegerLiteralOctal)
                                || body.cursor.columns[body.cursor.next - 1].previous_end
                                    != body.cursor.columns[body.cursor.next - 2].next_begin + 1) return false;
                        }
                        auto begin = body.cursor.columns[body.cursor.next - 2].next_begin;
                        skarn::Reader reader{};
                        reader.input = source.sub(begin, body.cursor.columns[body.cursor.next - 1].previous_end - begin);
                        auto number = reader.Number();
                        if (reader.error != skarn::Error::Ok || reader.pos != reader.input.size()
                            || number > 2147483647) return false;
                        value = static_cast<unsigned>(number);
                    }
                    if (!body.cursor.Take(K::Semicolon) || !record.Field(member, false, body.cursor.booleanType ? sema::Type::Bool : sema::Type::Int)) return false;
                    if (body.cursor.booleanType)
                    {
                        record.booleanFields |= 1u << (record.count - 1);
                        value = value != 0;
                    }
                    record.initialized |= 1u << (record.count - 1);
                    record.defaults[record.count - 1] = value;
                    storage.hasFieldDefaults = true;
                    continue;
                }
                if (natural) return false;
                if (integer && body.cursor.Take(K::Semicolon))
                {
                    if (!record.Field(member, reference, body.cursor.booleanType ? sema::Type::Bool : sema::Type::Int)) return false;
                    if (body.cursor.booleanType) record.booleanFields |= 1u << (record.count - 1);
                    continue;
                }
                if (reference || skarn::Equal(member, text("main"))) return false;
                if (destructor)
                {
                    if (record.destructor || !skarn::Equal(member, name)) return false;
                    record.destructor = true;
                    member = text("~");
                    procedure = true;
                }
                if (constructor && !skarn::Equal(member, name)) return false;
                if (!body.cursor.Take(K::LeftParen) || count == RecordTypes::capacity) return false;
                tags.Reset();
                tags.owner = storage.layouts;
                tags.result = result;
                tags.parameters[0] = static_cast<unsigned short>(tags.owner);
                auto& method = members[count++];
                method.booleanResult = integer && body.cursor.booleanType;
                method.booleanParameters = 0;
                method.names[0] = text("this");
                unsigned defaults = 0;
                unsigned trueDefaults = 0;
                unsigned arity = 1;
                unsigned references = 0;
                unsigned pointers = 1;
                if (!body.cursor.Take(K::RightParen))
                {
                    do
                    {
                        if (arity == skarn::signature_limit || ((constructor || assignment) && tags.parameters[1])) return false;
                        if (!body.cursor.Integer(source))
                        {
                            if (body.cursor.Enumeration(source))
                            {
                                method.names[arity++] = body.cursor.Identifier(source);
                                continue;
                            }
                            if (!constructor && !assignment)
                            {
                                auto layout = body.cursor.Record(source);
                                if (layout == skarn::none) return false;
                                tags.parameters[arity] = static_cast<unsigned short>(layout + 1);
                                method.names[arity++] = body.cursor.Identifier(source);
                                continue;
                            }
                            if (arity != 1) return false;
                            bool copy = body.cursor.Take(K::KwConst);
                            if (!skarn::Equal(body.cursor.Identifier(source), name)
                                || !body.cursor.Take(copy ? K::BitwiseAnd : K::LogicalAnd)) return false;
                            tags.parameters[1] = tags.parameters[0];
                            references |= 1u << arity;
                            // Internal names distinguish identical address signatures.
                            member = record.Special(assignment, copy);
                        }
                        else
                        {
                            if (body.cursor.booleanType) method.booleanParameters |= 1u << arity;
                            if (body.cursor.Take(K::Star)) pointers |= 1u << arity;
                            else if (body.cursor.Take(K::BitwiseAnd))
                            {
                                references |= 1u << arity;
                                if (visible) storage.referenceCalls = true;
                            }
                        }
                        method.names[arity] = body.cursor.Identifier(source);
                        if (body.cursor.Take(K::Assign))
                        {
                            unsigned bit = 1u << arity;
                            if (!(method.booleanParameters & bit) || ((references | pointers) & bit)) return false;
                            if (body.cursor.Take(K::KwTrue)) trueDefaults |= bit;
                            else if (!body.cursor.Take(K::KwFalse)) return false;
                            defaults |= bit;
                        }
                        ++arity;
                    }
                    while (body.cursor.Take(K::Comma));
                    if (!body.cursor.Take(K::RightParen)) return false;
                }
                if (destructor && arity != 1) return false;
                if (assignment && (arity != 2 || !tags.parameters[1])) return false;
                if (!constructor && !destructor && !assignment) body.cursor.Take(K::KwConst);
                body.cursor.Take(K::KwNoexcept);
                if (trailing)
                {
                    if (!body.cursor.Take(K::Arrow)) return false;
                    procedure = body.cursor.Take(K::KwVoid);
                    if (!procedure && !body.cursor.Integer(source))
                    {
                        auto layout = body.cursor.Record(source);
                        if (layout == skarn::none) return false;
                        tags.result = layout + 1;
                    }
                    method.booleanResult = !procedure && body.cursor.booleanType;
                }
                // Deleted members suppress implicit generation but have no
                // callable symbol. Keep overload selection and skip emission.
                if ((constructor || assignment) && tags.parameters[1] && body.cursor.Take(K::Assign))
                {
                    if (!body.cursor.Take(K::KwDelete) || !body.cursor.Take(K::Semicolon)) return false;
                    if (constructor) record.constructed = true;
                    --count;
                    continue;
                }
                if (tags.Declare(member, arity, pointers, references) != skarn::Error::Ok) return false;
                method.signature = tags.current;
                tags.signatures[tags.current].defaults = defaults;
                tags.signatures[tags.current].trueDefaults = trueDefaults;
                tags.signatures[tags.current].returnsReference = assignment && !procedure;
                method.procedure = procedure || constructor;
                method.initializers = 0;
                if (constructor)
                {
                    record.constructed = true;
                    method.initializers = skarn::none;
                    if (body.cursor.Take(K::Colon))
                    {
                        method.initializers = body.cursor.next;
                        do
                        {
                            if (!body.cursor.Take(K::Identifier)) return false;
                            if (!Skip(body, K::LeftParen, K::RightParen)
                                && !Skip(body, K::LeftBrace, K::RightBrace)) return false;
                        }
                        while (body.cursor.Take(K::Comma));
                    }
                }
                method.begin = body.cursor.next + 1;
                if (!Skip(body, K::LeftBrace, K::RightBrace)) return false;
            }
            return record.Finish() && body.cursor.Take(K::Semicolon);
        }

        auto Emit(Statements& body, const ast::Tree& tree, skarn::Function& f) noexcept -> skarn::Error
        {
            const auto& method = members[index++];
            auto& tags = body.cursor.expression.storage.tags;
            tags.Reset();
            tags.current = method.signature;
            const auto& signature = tags.signatures[tags.current];
            tags.point = signature.point;
            tags.owner = signature.owner;
            tags.result = signature.result;
            for (unsigned i = 0; i < signature.arity; ++i)
            {
                tags.parameters[i] = signature.records[i];
                if (signature.records[i]) tags.mask |= 1u << i;
            }
            tags.procedure = method.procedure;
            slice<const Text> parameters;
            parameters.bind(method.names);
            unsigned resume = body.cursor.next;
            body.cursor.next = method.begin;
            auto& storage = body.cursor.expression.storage;
            storage.booleanParameters = method.booleanParameters;
            storage.booleanResult = method.booleanResult;
            auto status = body.Lower(tree, parameters.sub(0, signature.arity), f, signature.pointers, signature.references, method.initializers);
            storage.booleanParameters = 0;
            storage.booleanResult = false;
            body.cursor.next = resume;
            f.name = signature.name;
            return status;
        }
    };
}
