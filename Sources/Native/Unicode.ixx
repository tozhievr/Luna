/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Diagnostics;
import Lexer.UnicodeCore;
import Lexer.UnicodeData;

export namespace luna::native
{
    auto Hex(char c) noexcept -> Id
    {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return 16;
    }

    auto CodePoint(Workspace& w, Id& cursor, Id end) noexcept -> Id
    {
        if (cursor >= end) return Fail(w, "missing character");
        Id first = static_cast<Byte>(w.Source[cursor++]);
        if (first == 92)
        {
            if (cursor >= end) return Fail(w, "incomplete universal character");
            char kind = w.Source[cursor++];
            bool braces = cursor < end && w.Source[cursor] == '{' && kind != 'U';
            if (braces) ++cursor;
            Id start = cursor;
            if (kind == 'N' && braces)
            {
                while (cursor < end && w.Source[cursor] != '}' && w.Source[cursor] != '\n') ++cursor;
                if (cursor >= end || w.Source[cursor] != '}') return Fail(w, "incomplete character name");
                Id value = lex::UnicodeByName(w.Source + start, cursor - start);
                ++cursor;
                if (!lex::Scalar(value)) return Fail(w, "unknown Unicode character name");
                return value;
            }
            if (kind != 'u' && kind != 'U') return Fail(w, "invalid universal character");
            Id digits = kind == 'u' ? 4 : 8;
            Id value = 0;
            while (cursor < end && (braces || cursor - start < digits) && Hex(w.Source[cursor]) < 16)
            {
                if (value > 0x10fff) return Fail(w, "Unicode character out of range");
                value = value * 16 + Hex(w.Source[cursor++]);
            }
            if (start == cursor || (braces ? cursor == end || w.Source[cursor++] != '}' : cursor - start != digits))
                return Fail(w, "incomplete universal character");
            if (!lex::Scalar(value)) return Fail(w, "invalid Unicode scalar value");
            return value;
        }
        if (first < 128) return first;
        if (first < 194 || first > 244) return Fail(w, "invalid UTF-8 lead byte");
        Id count = first < 224 ? 1 : first < 240 ? 2 : 3;
        if (count > end - cursor) return Fail(w, "incomplete UTF-8 character");
        Id value = first & (127u >> (count + 1));
        for (Id i = 0; i < count; ++i)
        {
            Id c = static_cast<Byte>(w.Source[cursor++]);
            if ((c & 192u) != 128u) return Fail(w, "invalid UTF-8 continuation byte");
            value = (value << 6u) | (c & 63u);
        }
        if (!lex::Scalar(value) || (count == 2 && value < 2048) || (count == 3 && value < 65536))
            return Fail(w, "invalid UTF-8 character");
        return value;
    }

    auto ReadIdentifier(Workspace& w, Id& pos, Id end, bool draft) noexcept -> bool
    {
        Id first = pos;
        Id starter = 0;
        Id previous = 0;
        while (pos < end && !w.Status)
        {
            Id value = static_cast<Byte>(w.Source[pos]);
            if (value < 128 && value != 92)
            {
                if (value != '_' && !(value >= 'a' && value <= 'z') && !(value >= 'A' && value <= 'Z') &&
                    (pos == first || value < '0' || value > '9')) break;
                starter = value;
                previous = 0;
                ++pos;
                continue;
            }
            Id start = pos;
            value = CodePoint(w, pos, end);
            if (value < 160) return Fail(w, "invalid universal character in identifier");
            bool valid = start == first ? lex::InRanges(lex::unicode_data::kStart, value)
                : lex::InRanges(lex::unicode_data::kContinue, value);
            if (!valid && !(draft && (value == 0x2202 || value == 0x2207)))
                return Fail(w, "invalid Unicode identifier character");
            Id current = lex::Combining(value);
            if (lex::InRanges(lex::unicode_data::kNfcNo, value) || (current && previous > current) ||
                ((!previous || previous < current) && lex::Composes(starter, value)))
                return Fail(w, "identifier is not in Unicode normalization form C");
            if (!current) starter = value;
            previous = current;
        }
        return !w.Status;
    }

    // Keep the source and its physical offsets intact, including in LBMI.
    // Different spellings of one scalar denote the same identifier.
    auto SameIdentifier(Workspace& w, const Token& a, const Token& b) noexcept -> bool
    {
        if (a.Length == b.Length && Same(w.Source + a.Begin, w.Source + b.Begin, a.Length)) return true;
        Id left = a.Begin;
        Id right = b.Begin;
        while (left < a.Begin + a.Length && right < b.Begin + b.Length && !w.Status)
        {
            Id x = CodePoint(w, left, a.Begin + a.Length);
            if (x != CodePoint(w, right, b.Begin + b.Length)) return false;
        }
        return left == a.Begin + a.Length && right == b.Begin + b.Length;
    }
}
