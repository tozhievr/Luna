/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Bounds;
import Lexer.Literal;

export namespace luna::sema
{
    auto AdjustedArray(Expressions& e, Cursor c, Type element, bool readonly) noexcept -> Type
    {
        if (GetRecord(element) && !Pointer(element) && e.store.symbols[RecordId(element)].abstract)
        {
            e.Problem(Code::ClassAbstractClassInstantiation, c, element);
            return Type::Invalid;
        }
        if (element == Type::Void || GetReference(element) || Base(element) == Type::Auto)
        {
            e.Problem(Code::TypeSystemInvalidArrayElement, c, element);
            return Type::Invalid;
        }
        if (Depth(element) == pointer_limit) e.store.status = Status::Limit;
        return Address(element, readonly);
    }

    // Array extents count UTF-8 bytes, including the final zero. An escape
    // such as \x00 contributes one byte even in the middle of the literal.
    auto StringExtent(Expressions& e, Cursor init) noexcept -> Id
    {
        while (init.id != none && e.store.Step())
        {
            auto count = e.tree.nodes[init.id].count;
            if (e.GetKind(init) == Kind::StringLiteral)
            {
                auto raw = e.tree.Spelling(init);
                if (raw.size() < 2 || raw[0] != '"' || raw[raw.size() - 1] != '"') break;
                lex::Size p = 1;
                Id extent = 1;
                while (p + 1 < raw.size())
                {
                    if (raw[p] == '"') return 0;
                    if (raw[p] != 92)
                    {
                        ++p;
                        ++extent;
                        continue;
                    }
                    lex::Options options{};
                    lex::Token token{};
                    bool unicode = lex::Ucn(raw, p);
                    auto value = lex::Escape(raw, p, 8, options, token);
                    if (p >= raw.size()) return 0;
                    if (!unicode || value < 128) ++extent;
                    else if (value < 2048) extent += 2;
                    else if (value < 65536) extent += 3;
                    else extent += 4;
                }
                return extent;
            }
            if (count == 1) init = e.Child(init, 0);
            else if (count == 2 && e.Is(e.Child(init, 0), text("="))) init = e.Child(init, 1);
            else break;
        }
        return 0;
    }

    // The stride counts scalar slots occupied by one subarray. Explicit
    // braces complete that subarray even when the tail is value-initialized.
    struct ArrayInit
    {
        using Count = unsigned long long;
        Count stride[8];

        auto MaxElements(Type type, bool long32) const noexcept -> Count
        {
            Id bytes = 1;
            if (Pointer(type) || type == Type::LongLong || type == Type::ULongLong || type == Type::Double) bytes = 8;
            else if (type == Type::LongDouble) bytes = long32 ? 8 : 16;
            else if (type == Type::Int || type == Type::UInt || type == Type::Float) bytes = 4;
            else if (type == Type::Long || type == Type::ULong) bytes = long32 ? 4 : 8;
            else if (type == Type::Short || type == Type::UShort) bytes = 2;
            return 0x7fffffffffffffffull / bytes;
        }
        Id symbol;
        Cursor name;
        bool overflow;
        bool omitted = false;

        auto Items(Expressions& e, Cursor c, Id level, Count& used) noexcept -> void
        {
            if (overflow || !e.store.Step()) return;
            if (e.GetKind(c) == Kind::InitializerList)
            {
                for (Id i = 0; i < e.tree.nodes[c.id].count; i += 2)
                    Items(e, e.Child(c, i), level, used);
                return;
            }
            if (e.GetKind(c) != Kind::InitializerClause)
            {
                e.store.Unsupported();
                return;
            }
            const auto& array = e.store.symbols[symbol];
            Count width = stride[level];
            if (used / width >= array.dimensions[level])
            {
                e.Problem(Code::InitializationTooManyInitializers, name);
                overflow = true;
                return;
            }
            if (e.tree.nodes[c.id].count == 1 && e.GetKind(e.Child(c, 0)) == Kind::BracedInitList
                && !(level + 1 == array.rank && GetRecord(array.element_type)))
            {
                auto braces = e.Child(c, 0);
                if (level + 1 >= array.rank || used % width)
                {
                    e.store.Unsupported();
                    return;
                }
                Count nested = 0;
                if (e.tree.nodes[braces.id].count > 2)
                    Items(e, e.Child(braces, 1), level + 1, nested);
                if (nested < width) omitted = true;
                if (used > 0x7fffffffffffffffull - width) e.store.status = Status::Limit;
                else used += width;
                return;
            }
            ++used;
            auto value = e.Initialized(array.element_type, c);
            if (value.type == Type::Invalid) return;
            Type type = array.element_type;
            if (!Converted(e.store, value.GetArgument(), type, c.begin, e.End(c)))
                e.Problem(Code::ConversionNoImplicitConversion, c, value.type, type);
            else if (value.type >= Type::Float && value.type <= Type::LongDouble && Integral(type))
                e.Problem(Code::ConversionNarrowingConversion, c, value.type, type);
        }

        auto Read(Expressions& e, Cursor variable, Cursor init, Id id) noexcept -> void
        {
            symbol = id;
            name = variable;
            overflow = false;
            auto& item = e.store.symbols[id];
            Count product = 1;
            Count maximum = MaxElements(item.element_type, e.long32);
            for (Id i = item.rank; i; --i)
            {
                stride[i - 1] = product;
                Id size = item.dimensions[i - 1];
                if (size == none) continue;
                if (size > maximum / product)
                {
                    e.Problem(Code::TypeSystemArrayTooLarge, name);
                    return;
                }
                product *= size;
            }
            if (init.id == none)
            {
                if (item.extent == none || item.readonly) e.Problem(Code::InitializationMissingInitializer, name);
                return;
            }
            while (e.GetKind(init) != Kind::BracedInitList && e.store.Step())
            {
                auto count = e.tree.nodes[init.id].count;
                if (count == 1) init = e.Child(init, 0);
                else if (count == 2 && e.Is(e.Child(init, 0), text("="))) init = e.Child(init, 1);
                else
                {
                    e.store.Unsupported();
                    return;
                }
            }
            if (e.GetKind(init) != Kind::BracedInitList) return;
            Count used = 0;
            if (e.tree.nodes[init.id].count > 2) Items(e, e.Child(init, 1), 0, used);
            if (item.extent == none)
            {
                if (!used) e.Problem(Code::TypeSystemNonPositiveArrayBound, name);
                else
                {
                    Count rows = 1 + (used - 1) / stride[0];
                    if (rows >= none || rows > maximum / stride[0])
                    {
                        e.Problem(Code::TypeSystemArrayTooLarge, name);
                        return;
                    }
                    item.extent = static_cast<Id>(rows);
                    item.dimensions[0] = item.extent;
                }
            }
            if (item.extent != none && used < stride[0] * item.extent) omitted = true;
        }
    };

    auto DeclareArray(Expressions& e, Cursor name, Type type, bool readonly, const Shape& shape) noexcept -> Id
    {
        Type adjusted = AdjustedArray(e, name, type, readonly);
        if (adjusted == Type::Invalid) return none;
        Id id = Declare(e.store, e.tree.Spelling(name), name.begin, adjusted, NameKind::Variable, readonly);
        if (id == none) return none;
        shape.Install(e.store.symbols[id]);
        e.store.symbols[id].element_type = type;
        return id;
    }

    auto ArrayVariable(Expressions& e, Cursor name, Cursor init, Type type, bool readonly, const Shape& shape) noexcept -> bool
    {
        auto id = DeclareArray(e, name, type, readonly, shape);
        if (id == none) return false;
        ArrayInit checker;
        checker.Read(e, name, init, id);
        return checker.omitted && e.store.status == Status::Valid;
    }
}
