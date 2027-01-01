/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Leaf;

export namespace luna::native
{
    // LMIR integers are signless. Signedness is chosen by the operation.
    auto MicroType(Workspace& w, Id tag, bool sign = false) noexcept -> Id
    {
        if (!tag) return VoidType;
        if (tag == 1) return Boolean;
        if (tag == 2) return sign ? Char : UChar;
        if (tag == 3) return sign ? Short : UShort;
        if (tag == 4) return sign ? Int : UInt;
        if (tag == 5 || tag == 8) return sign ? Long : ULong;
        if (tag == 6) return Float;
        if (tag == 7) return Double;
        return Fail(w, "unsupported vector type in LMIR function");
    }

    auto MicroTag(Workspace& w, Id type) noexcept -> Id
    {
        if (type == VoidType) return 0;
        if (type == Boolean) return 1;
        if (type == Float) return 6;
        if (type == Double || type == LongDouble) return 7;
        const auto& shape = w.Shapes[type];
        if (shape.Kind == PointerType || shape.Kind == ReferenceType || shape.Kind == FunctionType)
            return 8;
        if (shape.Kind == RecordType || shape.Kind == ArrayType) return 255;
        if (shape.Size == 1) return 2;
        if (shape.Size == 2) return 3;
        if (shape.Size == 4) return 4;
        if (shape.Size == 8) return 5;
        return 255;
    }

    auto ValueTag(Workspace& w, const MicroFunction& fn, Id id) noexcept -> Id
    {
        if (id >= fn.Values) return Fail(w, "invalid LMIR operand");
        return static_cast<Byte>(w.Source[fn.Types + id * 5]);
    }

    auto MicroName(Workspace& w, const MicroSymbol& symbol, Id token) noexcept -> bool
    {
        const auto& name = w.Stream[token];
        const char* text = w.Source + symbol.Name;
        Id length = symbol.Length;
        if (length > 8 && Same(text, "__lto_u", 7))
        {
            Id i = 7;
            while (i < length && Digit(text[i])) ++i;
            if (i > 7 && i < length && text[i] == '_')
            {
                text += i + 1;
                length -= i + 1;
            }
        }
        if (name.Length > length || !Same(text, w.Source + name.Begin, name.Length)) return false;
        if (length == name.Length) return true;
        Id suffix = name.Length;
        if (length - suffix <= 3 || !Same(text + suffix, "__f", 3)) return false;
        for (Id i = suffix + 3; i < length; ++i)
            if (!Digit(text[i])) return false;
        return true;
    }

    auto MatchCode(Workspace& w, const MicroFunction& body, Id index) noexcept -> bool
    {
        const auto& fn = w.Routines[index];
        if (!fn.SymbolId || fn.Owner || fn.Body || fn.Count != body.Parameters ||
            bitcode.Bound[index]) return false;
        const auto& name = w.Names[fn.SymbolId];
        const auto& module = bitcode.Units[body.Unit];
        if (!name.Name || name.Name >= TokenLimit || archives.Files[name.ModuleId] != module.ProviderId ||
            !MicroName(w, bitcode.SymbolsById[body.Symbol], name.Name) ||
            MicroTag(w, name.TypeId) != body.Result) return false;
        for (Id j = 0; j < fn.Count; ++j)
            if (MicroTag(w, w.Arguments[fn.First + j].TypeId) != ValueTag(w, body, j))
                return false;
        return true;
    }

    auto BindBitcode(Workspace& w) noexcept -> void
    {
        // Declarations and bodies use the same source order. A suffix
        // __fN distinguishes overloads with the same machine-level shape.
        for (Id id = 1; id <= bitcode.Functions; ++id)
        {
            const auto& body = bitcode.Routines[id];
            auto& symbol = bitcode.SymbolsById[body.Symbol];
            for (Id i = 1; i <= w.Functions; ++i)
            {
                if (!MatchCode(w, body, i)) continue;
                bitcode.Bound[i] = id;
                symbol.Routine = i;
                break;
            }
        }
    }
}
