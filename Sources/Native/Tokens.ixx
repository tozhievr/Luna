/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Unicode;

export namespace luna::native
{
    // ASCII punctuation is its own token. Multi-byte operators have distinct
    // codes so that a spaced pair of tokens cannot silently become a shift.
    constexpr Id Identifier = 256;
    constexpr Id Literal = 257;
    constexpr Id String = 258;
    constexpr Id Character = 259;
    constexpr Id Qualify = 260;
    constexpr Id Arrow = 261;
    constexpr Id Equal = 262;
    constexpr Id Different = 263;
    constexpr Id AtMost = 264;
    constexpr Id AtLeast = 265;
    constexpr Id Both = 266;
    constexpr Id Either = 267;
    constexpr Id PlusPlus = 268;
    constexpr Id MinusMinus = 269;
    constexpr Id ShiftLeft = 270;
    constexpr Id ShiftRight = 271;
    constexpr Id Dots = 272;
    constexpr Id RawText = 1;
    constexpr Id Utf8Text = 2;
    constexpr Id Utf16Text = 4;
    constexpr Id Utf32Text = 6;
    constexpr Id WideText = 8;
    constexpr Id Compound = 512;

    auto Letter(char c) noexcept -> bool
    {
        return c == '_' || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
    }

    auto Digit(char c) noexcept -> bool
    {
        return c >= '0' && c <= '9';
    }

    auto Punctuation(const char* input, Id& length) noexcept -> Id
    {
        char a = input[0];
        char b = input[1];
        length = 2;
        if (a == ':' && b == ':') return Qualify;
        // The <:: exception leaves a following global qualifier intact.
        if (a == '<' && b == ':' && (input[2] != ':' || input[3] == ':' || input[3] == '>')) return '[';
        if (a == ':' && b == '>') return ']';
        if (a == '<' && b == '%') return '{';
        if (a == '%' && b == '>') return '}';
        if (a == '-' && b == '>') return Arrow;
        if (a == '.' && b == '.' && input[2] == '.')
        {
            length = 3;
            return Dots;
        }
        if (a == b)
        {
            if (a == '&') return Both;
            if (a == '|') return Either;
            if (a == '+') return PlusPlus;
            if (a == '-') return MinusMinus;
            if (a == '<' || a == '>')
            {
                Id op = a == '<' ? ShiftLeft : ShiftRight;
                if (input[2] != '=') return op;
                length = 3;
                return op + Compound;
            }
        }
        if (b == '=')
        {
            if (a == '=') return Equal;
            if (a == '!') return Different;
            if (a == '<') return AtMost;
            if (a == '>') return AtLeast;
            if (a == '+' || a == '-' || a == '*' || a == '/' || a == '%'
                || a == '&' || a == '|' || a == '^') return Compound + a;
        }
        length = 1;
        return static_cast<Byte>(a);
    }

    auto Is(Workspace& w, Id token, const char* word) noexcept -> bool;

    auto AlternativeToken(Workspace& w, Id token) noexcept -> Id
    {
        switch (w.Source[w.Stream[token].Begin])
        {
            case 'a':
                if (Is(w, token, "and")) return Both;
                if (Is(w, token, "and_eq")) return Compound + '&';
                break;
            case 'b':
                if (Is(w, token, "bitand")) return '&';
                if (Is(w, token, "bitor")) return '|';
                break;
            case 'c':
                if (Is(w, token, "compl")) return '~';
                break;
            case 'n':
                if (Is(w, token, "not")) return '!';
                if (Is(w, token, "not_eq")) return Different;
                break;
            case 'o':
                if (Is(w, token, "or")) return Either;
                if (Is(w, token, "or_eq")) return Compound + '|';
                break;
            case 'x':
                if (Is(w, token, "xor")) return '^';
                if (Is(w, token, "xor_eq")) return Compound + '^';
                break;
        }
        return Identifier;
    }

    auto InternName(Workspace& w, Id token) noexcept -> Id
    {
        const auto& item = w.Stream[token];
        Id hash = 2166136261u;
        Id cursor = item.Begin;
        while (cursor < item.Begin + item.Length && !w.Status)
        {
            Id byte = static_cast<Byte>(w.Source[cursor]);
            Id value = byte < 128 && byte != 92 ? static_cast<Id>(w.Source[cursor++])
                : CodePoint(w, cursor, item.Begin + item.Length);
            hash = (hash ^ value) * 16777619u;
        }
        for (Id i = 0; i < InternerSize; ++i)
        {
            auto& slot = w.Intern[(hash + i) & (InternerSize - 1)];
            if (!slot)
            {
                slot = token;
                return token;
            }
            const auto& match = w.Stream[slot];
            if (SameIdentifier(w, match, item)) return slot;
        }
        return Limit(w, "identifier table exhausted");
    }

    auto Scan(Workspace& w, Module& file, bool draft) noexcept -> bool
    {
        file.First = w.Tokens + 1;
        Id i = file.Start;
        Id open = 0;
        if (file.End - i >= 3 && Same(w.Source + i, "\xef\xbb\xbf", 3)) i += 3;
        while (i < file.End && !w.Status)
        {
            char c = w.Source[i];
            char d = w.Source[i + 1];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f')
            {
                ++i;
                continue;
            }
            if (c == '/' && d == '/')
            {
                while (i < file.End && w.Source[i] != '\n') ++i;
                continue;
            }
            if (c == '/' && d == '*')
            {
                i += 2;
                while (i < file.End && !(w.Source[i] == '*' && w.Source[i + 1] == '/')) ++i;
                if (i == file.End) return Fail(w, "unterminated comment");
                i += 2;
                continue;
            }
            if (w.Tokens >= TokenLimit - 8) return Limit(w, "token storage exhausted");
            w.Position = ++w.Tokens;
            auto& token = w.Stream[w.Position];
            token.Begin = i;
            if (c == '#' || (c == '%' && d == ':'))
                return Fail(w, "preprocessor directives are not part of Luna, use a named module import");
            if (c == 'u' || c == 'U' || c == 'L')
            {
                bool utf8 = c == 'u' && d == '8';
                Id start = i + (utf8 ? 2 : 1);
                char next = w.Source[start];
                if (next == '"' || next == 39 || (next == 'R' && w.Source[start + 1] == '"'))
                {
                    token.Link = utf8 ? Utf8Text : c == 'u' ? Utf16Text : c == 'U' ? Utf32Text : WideText;
                    token.Begin = start;
                    i = start;
                    c = next;
                    d = w.Source[i + 1];
                }
            }
            if (c == 'R' && d == '"')
            {
                // Keep the bytes between the two parentheses as one
                // token. Backslashes in shader source are ordinary data.
                Id delimiter = i + 2;
                i = delimiter;
                while (i < file.End && w.Source[i] != '(')
                {
                    if (i - delimiter == 16 || w.Source[i] <= ' '
                        || w.Source[i] == ')' || w.Source[i] == 92)
                        return Fail(w, "invalid raw string delimiter");
                    ++i;
                }
                if (i >= file.End) return Fail(w, "missing raw string body");
                Id n = i - delimiter;
                token.Begin = i++;
                token.Kind = String;
                token.Link |= RawText;
                while (i + n + 1 < file.End)
                {
                    if (w.Source[i] == ')' && w.Source[i + n + 1] == '"'
                        && Same(w.Source + i + 1, w.Source + delimiter, n)) break;
                    ++i;
                }
                if (i + n + 1 >= file.End) return Fail(w, "unterminated raw string");
                token.Length = i - token.Begin + 1;
                i += n + 2;
                continue;
            }
            if (Letter(c) || static_cast<Byte>(c) >= 128 || c == 92)
            {
                token.Kind = Identifier;
                if (!ReadIdentifier(w, i, file.End, draft)) return false;
                token.Length = i - token.Begin;
                token.Kind = AlternativeToken(w, w.Position);
                if (token.Kind == Identifier) token.Link = InternName(w, w.Position);
                continue;
            }
            if (Digit(c) || (c == '.' && Digit(d)))
            {
                token.Kind = Literal;
                ++i;
                while (i < file.End)
                {
                    char ch = w.Source[i];
                    char prev = w.Source[i - 1];
                    if (ch == '_') break;
                    if (!Letter(ch) && !Digit(ch) && ch != '.' && ch != '\''
                        && !((ch == '+' || ch == '-') &&
                            ((prev == 'e' || prev == 'E') && d != 'x' && d != 'X'
                            || (prev == 'p' || prev == 'P') && (d == 'x' || d == 'X')))) break;
                    ++i;
                }
            }
            else if (c == '"' || c == '\'')
            {
                token.Kind = c == '"' ? String : Character;
                ++i;
                while (i < file.End && w.Source[i] != c)
                {
                    if (w.Source[i] == '\n') break;
                    if (w.Source[i] == '\\')
                    {
                        ++i;
                        if (i >= file.End || w.Source[i] == '\n' || w.Source[i] == '\r')
                            return Fail(w, "unterminated literal");
                    }
                    ++i;
                }
                if (i >= file.End || w.Source[i] != c) return Fail(w, "unterminated literal");
                ++i;
            }
            else
            {
                if (!c) return Fail(w, "invalid character in file module");
                Id length = 0;
                token.Kind = Punctuation(w.Source + i, length);
                i += length;
                if (token.Kind < 128) c = static_cast<char>(token.Kind);
                if (c == '(' || c == '[' || c == '{')
                {
                    token.Link = open;
                    open = w.Position;
                }
                if (c == ')' || c == ']' || c == '}')
                {
                    Id left = w.Stream[open].Kind;
                    if (!open || (c == ')' && left != '(') || (c == ']' && left != '[')
                        || (c == '}' && left != '{')) return Fail(w, "unbalanced delimiters");
                    token.Link = open;
                    open = w.Stream[token.Link].Link;
                    w.Stream[token.Link].Link = w.Position;
                }
            }
            token.Length = i - token.Begin;
        }
        if (open)
        {
            w.Position = open;
            return Fail(w, "missing closing delimiter");
        }
        file.Last = w.Tokens + 1;
        w.Tokens += 4;
        return !w.Status;
    }

    auto Is(Workspace& w, Id token, const char* word) noexcept -> bool
    {
        if (token >= TokenLimit) return false;
        const auto& t = w.Stream[token];
        if (t.Kind != Identifier) return false;
        for (Id i = 0; i < t.Length; ++i)
        {
            if (!word[i] || word[i] != w.Source[t.Begin + i]) return false;
        }
        return !word[t.Length];
    }

    auto Kind(Workspace& w) noexcept -> Id
    {
        if (w.Status) return 0;
        if (w.HalfAngle && w.Position == w.HalfAngle) return '>';
        return w.Stream[w.Position].Kind;
    }

    auto At(Workspace& w, const char* word) noexcept -> bool
    {
        return !w.Status && Is(w, w.Position, word);
    }

    auto Take(Workspace& w, Id kind) noexcept -> bool
    {
        if (Kind(w) != kind) return false;
        if (w.Position == w.HalfAngle) w.HalfAngle = 0;
        ++w.Position;
        return true;
    }

    auto Eat(Workspace& w, const char* word) noexcept -> bool
    {
        if (!At(w, word)) return false;
        ++w.Position;
        return true;
    }

    auto Need(Workspace& w, Id kind) noexcept -> bool
    {
        if (Take(w, kind)) return true;
        if (!w.Status) w.Expected = kind;
        return Fail(w, "expected punctuation");
    }

    auto Name(Workspace& w) noexcept -> Id
    {
        if (!Take(w, Identifier)) return Fail(w, "expected an identifier");
        return w.Stream[w.Position - 1].Link;
    }

    // The parser uses identifier tokens to recognize keywords in grammar
    // productions. Only a declaration requires a non-keyword identifier.
    auto ReservedWord(Workspace& w, Id name) noexcept -> bool
    {
        switch (w.Source[w.Stream[name].Begin])
        {
            case 'a': return Is(w, name, "alignas") || Is(w, name, "alignof") || Is(w, name, "asm") ||
                    Is(w, name, "auto");
            case 'b': return Is(w, name, "bool") || Is(w, name, "break");
            case 'c': return Is(w, name, "case") || Is(w, name, "catch") || Is(w, name, "char") ||
                    Is(w, name, "char16_t") || Is(w, name, "char32_t") || Is(w, name, "char8_t") ||
                    Is(w, name, "class") || Is(w, name, "co_await") || Is(w, name, "co_return") ||
                    Is(w, name, "co_yield") || Is(w, name, "concept") || Is(w, name, "const") ||
                    Is(w, name, "const_cast") || Is(w, name, "consteval") || Is(w, name, "constexpr") ||
                    Is(w, name, "constinit") || Is(w, name, "continue") || Is(w, name, "contract_assert");
            case 'd': return Is(w, name, "decltype") || Is(w, name, "default") || Is(w, name, "delete") ||
                    Is(w, name, "do") || Is(w, name, "double") || Is(w, name, "dynamic_cast");
            case 'e': return Is(w, name, "else") || Is(w, name, "enum") || Is(w, name, "explicit") ||
                    Is(w, name, "export") || Is(w, name, "extern");
            case 'f': return Is(w, name, "false") || Is(w, name, "float") || Is(w, name, "for") ||
                    Is(w, name, "friend");
            case 'g': return Is(w, name, "goto");
            case 'i': return Is(w, name, "if") || Is(w, name, "inline") || Is(w, name, "int");
            case 'l': return Is(w, name, "long");
            case 'm': return Is(w, name, "mutable");
            case 'n': return Is(w, name, "namespace") || Is(w, name, "new") || Is(w, name, "noexcept") ||
                    Is(w, name, "nullptr");
            case 'o': return Is(w, name, "operator");
            case 'p': return Is(w, name, "private") || Is(w, name, "protected") || Is(w, name, "public");
            case 'r': return Is(w, name, "register") || Is(w, name, "reinterpret_cast") || Is(w, name, "requires") ||
                    Is(w, name, "return");
            case 's': return Is(w, name, "short") || Is(w, name, "signed") || Is(w, name, "sizeof") ||
                    Is(w, name, "static") || Is(w, name, "static_assert") || Is(w, name, "static_cast") ||
                    Is(w, name, "struct") || Is(w, name, "switch");
            case 't': return Is(w, name, "template") || Is(w, name, "this") || Is(w, name, "thread_local") ||
                    Is(w, name, "throw") || Is(w, name, "true") || Is(w, name, "try") ||
                    Is(w, name, "typedef") || Is(w, name, "typeid") || Is(w, name, "typename");
            case 'u': return Is(w, name, "union") || Is(w, name, "unsigned") || Is(w, name, "using");
            case 'v': return Is(w, name, "virtual") || Is(w, name, "void") || Is(w, name, "volatile");
            case 'w': return Is(w, name, "wchar_t") || Is(w, name, "while");
        }
        return false;
    }

    auto DeclaredName(Workspace& w) noexcept -> Id
    {
        Id name = Name(w);
        if (name && ReservedWord(w, name)) return Fail(w, "keyword in place of a declared name");
        return name;
    }

    auto Group(Workspace& w) noexcept -> void
    {
        Id kind = Kind(w);
        if (kind == '(' || kind == '[' || kind == '{')
            w.Position = w.Stream[w.Position].Link + 1;
        else if (kind) ++w.Position;
        else Fail(w, "unexpected end of source");
    }
}
