/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Types;

export namespace luna::native
{
    auto LiteralType(Workspace& w, Id prefix) noexcept -> Id
    {
        prefix &= ~RawText;
        if (prefix == Utf8Text) return UChar;
        if (prefix == Utf16Text) return UShort;
        if (prefix == Utf32Text) return UInt;
        if (prefix == WideText) return w.Options & WindowsHost ? UShort : Int;
        return Char;
    }

    auto StringType(Workspace& w, Id first, Id last) noexcept -> Id
    {
        Id prefix = 0;
        for (Id i = first; i < last; ++i)
        {
            Id other = w.Stream[i].Link & ~RawText;
            if (!other) continue;
            if (prefix && prefix != other) return Fail(w, "incompatible string literal prefixes");
            prefix = other;
        }
        return LiteralType(w, prefix);
    }

    auto CharacterArray(Id type) noexcept -> bool
    {
        return type == Char || type == SChar || type == UChar || type == UShort || type == UInt || type == Int;
    }

    // A numeric escape contributes one code unit, while a Unicode
    // character contributes as many units as its execution encoding needs.
    auto LiteralPoint(Workspace& w, Id& pos, Id end, Id width, bool raw, bool& numeric) noexcept -> Id
    {
        if (pos >= end) return Fail(w, "expected a character");
        if (raw && w.Source[pos] == 92)
        {
            ++pos;
            return 92;
        }
        if (w.Source[pos] != 92 || w.Source[pos + 1] == 'u' || w.Source[pos + 1] == 'U' ||
            w.Source[pos + 1] == 'N') return CodePoint(w, pos, end);
        if (++pos >= end) return Fail(w, "incomplete character escape");
        char c = w.Source[pos++];
        if (c == 'n') return 10;
        if (c == 'r') return 13;
        if (c == 't') return 9;
        if (c == 'f') return 12;
        if (c == 'v') return 11;
        if (c == 'a') return 7;
        if (c == 'b') return 8;
        if (c == '"' || c == 39 || c == 92 || c == '?') return static_cast<Id>(c);
        bool octal = c >= '0' && c <= '7';
        if (!octal && c != 'o' && c != 'x') return Fail(w, "unsupported escape sequence");
        numeric = true;
        Id base = c == 'x' ? 16 : 8;
        bool braces = !octal && pos < end && w.Source[pos] == '{';
        if (c == 'o' && !braces) return Fail(w, "expected braced octal escape");
        if (braces) ++pos;
        if (octal) --pos;
        Id start = pos;
        Word value = 0;
        Word limit = 1ull << (width * 8);
        while (pos < end && (!octal || pos - start < 3) && Hex(w.Source[pos]) < base)
        {
            value = value * base + Hex(w.Source[pos++]);
            if (value >= limit) return Fail(w, "numeric escape out of range");
        }
        if (pos == start || (braces && (pos == end || w.Source[pos++] != '}')))
            return Fail(w, "incomplete numeric escape");
        return static_cast<Id>(value);
    }

    auto UnevaluatedString(Workspace& w) noexcept -> bool
    {
        if (Kind(w) != String) return Fail(w, "expected an ordinary string");
        while (Take(w, String))
        {
            const auto& token = w.Stream[w.Position - 1];
            if (token.Link & ~RawText) return Fail(w, "unexpected prefix on an unevaluated string");
            Id i = token.Begin + 1;
            Id end = token.Begin + token.Length - 1;
            while (i < end && !w.Status)
            {
                bool numeric = false;
                LiteralPoint(w, i, end, 1, (token.Link & RawText) != 0, numeric);
                if (numeric) return Fail(w, "numeric escape in unevaluated string");
            }
        }
        return !w.Status;
    }

    struct StringOutput
    {
        Id Count;
        Id Width;
        Byte* Data;
        Word* Values;
    };

    auto CodeUnit(StringOutput& output, Id value) noexcept -> void
    {
        if (output.Data)
        {
            Id offset = output.Count * output.Width;
            for (Id i = 0; i < output.Width; ++i)
                output.Data[offset + i] = static_cast<Byte>(value >> (i * 8));
        }
        if (output.Values) output.Values[output.Count] = value;
        ++output.Count;
    }

    // Counting, constant evaluation and the image writer use exactly the
    // same decoder. Adjacent tokens share one terminating zero.
    auto StringUnits(Workspace& w, Id first, Id last, Id element, Byte* data = nullptr,
        Word* values = nullptr) noexcept -> Id
    {
        StringOutput out{};
        out.Width = w.Shapes[element].Size;
        out.Data = data;
        out.Values = values;
        for (Id i = first; i < last && !w.Status; ++i)
        {
            const auto& token = w.Stream[i];
            Id pos = token.Begin + 1;
            Id end = token.Begin + token.Length - 1;
            while (pos < end && !w.Status)
            {
                bool numeric = false;
                Id cp = LiteralPoint(w, pos, end, out.Width, (token.Link & RawText) != 0, numeric);
                if (numeric || cp < 128 || out.Width == 4) CodeUnit(out, cp);
                else if (out.Width == 2)
                {
                    if (cp < 65536) CodeUnit(out, cp);
                    else
                    {
                        cp -= 65536;
                        CodeUnit(out, 0xd800u | (cp >> 10));
                        CodeUnit(out, 0xdc00u | (cp & 1023u));
                    }
                }
                else
                {
                    Id n = cp < 2048 ? 1 : cp < 65536 ? 2 : 3;
                    Id lead = n == 1 ? 0xc0 : n == 2 ? 0xe0 : 0xf0;
                    CodeUnit(out, lead | (cp >> (n * 6)));
                    while (n) CodeUnit(out, 0x80u | ((cp >> (--n * 6)) & 63u));
                }
            }
        }
        CodeUnit(out, 0);
        return out.Count;
    }

    auto MessageText(Workspace& w, Id first, Id count) noexcept -> void
    {
        w.DetailLength = count < sizeof(w.Detail) ? count : sizeof(w.Detail);
        for (Id i = 0; i < w.DetailLength; ++i)
        {
            Id c = static_cast<Id>(w.StaticData[first + i]);
            w.Detail[i] = c < 32 || c == 127 ? ' ' : static_cast<char>(c);
        }
    }

    auto StringLength(Workspace& w, Id* type = nullptr) noexcept -> Id
    {
        Id first = w.Position;
        while (Take(w, String)) {}
        Id element = StringType(w, first, w.Position);
        if (type) *type = element;
        return StringUnits(w, first, w.Position, element);
    }
}
