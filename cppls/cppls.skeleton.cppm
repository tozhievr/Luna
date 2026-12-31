// RFC-0001 §6.3 / §7: `skeleton` precision mode.
//
// Built on the compiler's own lexer (import light.lexer.*): lossless token
// stream with exact byte ranges (R8) and no preprocessor, so every position
// maps 1:1 to the file. A single pass over the tokens produces the declaration
// skeleton: module header + imports, namespaces, records, enums, concepts,
// functions, members, variables, aliases, doc comments, and per-function
// locals/parameters with lexical scope ranges.
//
// The skeleton is a pure function of the text (R10): same bytes -> same facts
// and the same content hash, which is what the query layer keys caches on.
export module cppls.skeleton;

import std;
import light.lexer.types;
import light.lexer.rules;
import light.diagnostics.broker;
import cppls.text;
import cppls.query;

export namespace cppls::skeleton
{

    using text::ByteRange;

    enum class Kind : std::uint8_t
    {
        Module,
        Namespace,
        Class,
        Struct,
        Union,
        Enum,
        EnumValue,
        Concept,
        Function,
        Method,
        Variable,
        Field,
        Alias,
    };

    [[nodiscard]] constexpr bool is_type_kind(Kind k) noexcept
    {
        return k == Kind::Class || k == Kind::Struct || k == Kind::Union
               || k == Kind::Enum || k == Kind::Alias || k == Kind::Concept;
    }

    [[nodiscard]] constexpr bool is_record_kind(Kind k) noexcept
    {
        return k == Kind::Class || k == Kind::Struct || k == Kind::Union;
    }

    struct Symbol
    {
        Kind        kind = Kind::Function;
        std::string name;
        std::string
            parent;  // qualified name of the owning namespace/record/enum
        std::string qualified;  // parent::name
        ByteRange   name_range;
        ByteRange   full_range;
        std::string signature;  // normalized declaration text without body
        std::string type;       // variable/field type, or function return type
        std::string params;     // function parameter list text
        std::string doc;
        std::vector<std::string> bases;  // records: base class names as written
        std::string              alias_of;  // aliases: target type text
        bool                     exported    = false;
        bool                     is_static   = false;
        bool                     is_public   = true;
        bool                     is_template = false;
        bool is_const = false;  // const-qualified member function
        std::vector<std::string>
            tparams;  // template parameter names (`T`, `N`, `Ts`) of a template
                      // declaration
    };

    struct Local
    {
        std::string name;
        std::string type;        // as written ("auto" when deduced)
        std::string init_chain;  // `a.b`, `ns::f` when initializer is `chain(`
                                 // / `chain{`: lets nav deduce `auto`
        bool        is_param = false;
        ByteRange   name_range;
        std::size_t scope_begin = 0,
                    scope_end   = 0;  // byte range where the name is visible
    };

    struct Import
    {
        std::string name;
        ByteRange   range;
        bool        exported = false;
    };

    struct Skeleton
    {
        std::string         module_name;  // "" for non-module files
        bool                is_interface = false;
        ByteRange           module_range;
        std::vector<Import> imports;
        std::vector<Symbol> symbols;
        std::vector<Local>  locals;
        std::uint64_t       text_hash = 0;
        std::uint64_t       public_hash =
            0;  // hash of exported surface: early cutoff for dependents (§8.3)

        [[nodiscard]] std::uint64_t content_hash() const noexcept
        {
            return text_hash;
        }
    };

    namespace detail
    {

        namespace lx = light::lexer;

        struct Tok
        {
            std::uint16_t type = 0;
            std::size_t   b = 0, e = 0;
            std::size_t all = 0;  // index in the full (trivia-including) stream
        };

        enum class Cls
        {
            Trivia,
            Ident,
            Literal,
            Keyword,
            Punct
        };

        [[nodiscard]] inline Cls classify(std::uint16_t t) noexcept
        {
            if (t >= 0x0002 && t <= 0x0005)
            {
                return Cls::Trivia;
            }
            if (t == 0x0010)
            {
                return Cls::Ident;
            }
            if (t >= 0x0100 && t < 0x0200)
            {
                return Cls::Literal;
            }
            if (t >= 0x0200 && t < 0x0400)
            {
                return Cls::Keyword;
            }
            return Cls::Punct;
        }

        inline constexpr std::array<std::string_view, 24> kBuiltinTypes = {
            "int",      "unsigned", "signed",    "long",     "short",
            "char",     "bool",     "float",     "double",   "void",
            "wchar_t",  "char8_t",  "char16_t",  "char32_t", "auto",
            "decltype", "size_t",   "ptrdiff_t", "int8_t",   "int16_t",
            "int32_t",  "int64_t",  "uint8_t",   "uint64_t"
        };
        inline constexpr std::array<std::string_view, 12> kQualifiers = {
            "const",
            "constexpr",
            "static",
            "volatile",
            "thread_local",
            "mutable",
            "inline",
            "constinit",
            "consteval",
            "register",
            "extern",
            "typename"
        };
        inline constexpr std::array<std::string_view, 30> kNotLocal = {
            "return",   "delete",   "new",      "throw",     "goto",
            "break",    "continue", "case",     "default",   "co_return",
            "co_yield", "co_await", "sizeof",   "typeid",    "if",
            "for",      "while",    "switch",   "else",      "do",
            "try",      "catch",    "using",    "namespace", "static_assert",
            "typedef",  "this",     "operator", "alignof",   "noexcept"
        };
        inline constexpr std::array<std::string_view, 14> kDeclSpecs = {
            "static",
            "inline",
            "constexpr",
            "virtual",
            "explicit",
            "friend",
            "extern",
            "consteval",
            "constinit",
            "thread_local",
            "mutable",
            "export",
            "register",
            "typename"
        };

        template <std::size_t N>
        [[nodiscard]] constexpr bool in(
            std::array<std::string_view, N> const& a,
            std::string_view                       s
        ) noexcept
        {
            return std::find(a.begin(), a.end(), s) != a.end();
        }

        class Scanner
        {
          public:

            Scanner(std::string_view src, Skeleton& out)
                : src_(src)
                , out_(out)
            {}

            void run()
            {
                lex();
                pair_brackets();
                std::size_t i = 0;
                while (i < t_.size())
                {
                    i = decl(i, t_.size());
                }
                finish();
            }

            [[nodiscard]] std::vector<Tok> take_tokens()
            {
                return std::move(t_);
            }

            // Byte ranges of every identifier token spelled `name` (strings and
            // comments are not tokens of this kind).
            [[nodiscard]] std::vector<ByteRange> identifiers(
                std::string_view name
            )
            {
                lex();
                std::vector<ByteRange> out;
                for (std::size_t i = 0; i < t_.size(); ++i)
                {
                    if (ident(i) && lex_(i) == name)
                    {
                        out.push_back({t_[i].b, t_[i].e});
                    }
                }
                return out;
            }

            // True when `s` lexes as exactly one identifier token (not a
            // keyword, literal or operator).
            [[nodiscard]] bool single_identifier()
            {
                lex();
                return t_.size() == 1 && ident(0) && t_[0].b == 0
                       && t_[0].e == src_.size();
            }

          private:

            struct Scope
            {
                std::string name;  // qualified
                Kind        kind      = Kind::Namespace;
                bool        is_public = true;
                bool        exported  = false;
            };

            // ── token stream ──
            void lex()
            {
                // Lexical errors are expected while typing (unterminated
                // string, ...): the LS reports diagnostics through the analysis
                // worker, so the lexer's own console sink is silenced.
                struct NullBuf final : std::streambuf
                {
                    int overflow(int c) override
                    {
                        return c;
                    }

                    std::streamsize xsputn(
                        char const*,
                        std::streamsize n
                    ) override
                    {
                        return n;
                    }
                };

                static NullBuf      quiet_buf;
                static std::ostream quiet_stream(&quiet_buf);
                static auto         quiet_broker =
                    light::diagnostics::DiagnosticMessageBroker::Create(
                        light::diagnostics::DiagnosticBrokerOptions{
                            .sinks = {
                                light::diagnostics::MakeTextDiagnosticSink(
                                    quiet_stream
                                )
                            }
                        }
                    );
                lx::LexerOptions lo;
                lo.preserve_trivia = true;
                lo.broker          = quiet_broker.get();
                auto        lexer  = lx::MakeDefaultLexer(lo);
                std::size_t off    = 0;
                for (auto const& tok : lexer.process(src_))
                {
                    auto        ty  = static_cast<std::uint16_t>(tok.type);
                    std::size_t len = tok.lexeme.size();
                    if (ty == 0x0001)
                    {
                        break;  // EndOfFile
                    }
                    if (off + len > src_.size()
                        || src_.compare(off, len, tok.lexeme) != 0)
                    {
                        // Lexer substituted the lexeme (e.g. normalized
                        // newline): resync on the source text.
                        len = std::min(len, src_.size() - off);
                    }
                    all_.push_back(Tok{ty, off, off + len, all_.size()});
                    if (classify(ty) != Cls::Trivia)
                    {
                        t_.push_back(all_.back());
                    }
                    off += len;
                }
            }

            void pair_brackets()
            {
                pair_.assign(t_.size(), t_.size());
                std::vector<std::size_t> st;
                for (std::size_t i = 0; i < t_.size(); ++i)
                {
                    auto l = lex_(i);
                    if (l == "(" || l == "[" || l == "{")
                    {
                        st.push_back(i);
                    }
                    else if (l == ")" || l == "]" || l == "}")
                    {
                        char open = l == ")" ? '(' : l == "]" ? '[' : '{';
                        while (!st.empty() && lex_(st.back())[0] != open)
                        {
                            st.pop_back();
                        }
                        if (!st.empty())
                        {
                            pair_[st.back()] = i;
                            pair_[i]         = st.back();
                            st.pop_back();
                        }
                    }
                }
            }

            // ── helpers ──
            [[nodiscard]] std::string_view lex_(std::size_t i) const noexcept
            {
                return i < t_.size() ? src_.substr(t_[i].b, t_[i].e - t_[i].b)
                                     : std::string_view{};
            }

            [[nodiscard]] bool is(
                std::size_t      i,
                std::string_view s
            ) const noexcept
            {
                return i < t_.size() && lex_(i) == s;
            }

            [[nodiscard]] bool ident(std::size_t i) const noexcept
            {
                return i < t_.size() && classify(t_[i].type) == Cls::Ident;
            }

            [[nodiscard]] bool keyword(std::size_t i) const noexcept
            {
                return i < t_.size() && classify(t_[i].type) == Cls::Keyword;
            }

            [[nodiscard]] bool opener(std::size_t i) const noexcept
            {
                return is(i, "(") || is(i, "[") || is(i, "{");
            }

            // Index after the group that opens at i (only for ( [ {).
            [[nodiscard]] std::size_t after(std::size_t i) const noexcept
            {
                return std::min(pair_[i] + 1, t_.size());
            }

            [[nodiscard]] std::string join(std::size_t a, std::size_t b) const
            {
                if (a >= b || a >= t_.size())
                {
                    return {};
                }
                return normalize(src_.substr(
                    t_[a].b,
                    t_[std::min(b, t_.size()) - 1].e - t_[a].b
                ));
            }

            [[nodiscard]] static std::string normalize(std::string_view s)
            {
                std::string o;
                bool        sp = false;
                for (char c : s)
                {
                    if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
                    {
                        sp = !o.empty();
                        continue;
                    }
                    if (sp)
                    {
                        o += ' ';
                    }
                    sp = false;
                    o += c;
                }
                return o;
            }

            // '<' at i -> index after the matching '>' (npos when it does not
            // look like a template argument list).
            [[nodiscard]] std::size_t skip_angle(std::size_t i) const
            {
                int depth = 0;
                for (std::size_t j = i; j < t_.size(); ++j)
                {
                    auto l = lex_(j);
                    if (l == "<")
                    {
                        ++depth;
                    }
                    else if (l == ">")
                    {
                        if (--depth == 0)
                        {
                            return j + 1;
                        }
                    }
                    else if (l == ">>")
                    {
                        depth -= 2;
                        if (depth <= 0)
                        {
                            return depth == 0 ? j + 1 : npos;
                        }
                    }
                    else if (l == "(" || l == "[")
                    {
                        j = pair_[j];
                        if (j >= t_.size())
                        {
                            return npos;
                        }
                    }
                    else if (l == ";" || l == "{" || l == "}")
                    {
                        return npos;
                    }
                }
                return npos;
            }

            static constexpr std::size_t npos =
                std::numeric_limits<std::size_t>::max();

            // ── doc comments ──
            [[nodiscard]] std::string leading_doc(std::size_t sig_tok) const
            {
                if (sig_tok >= t_.size())
                {
                    return {};
                }
                std::vector<std::string> parts;
                int                      newlines = 0;
                for (std::size_t j = t_[sig_tok].all; j-- > 0;)
                {
                    auto const& tk = all_[j];
                    if (tk.type == 0x0002)
                    {
                        continue;
                    }
                    if (tk.type == 0x0003)
                    {
                        if (++newlines >= 2)
                        {
                            break;
                        }
                        continue;
                    }
                    if (tk.type == 0x0004 || tk.type == 0x0005)
                    {
                        auto c = src_.substr(tk.b, tk.e - tk.b);
                        if (c.starts_with("///") || c.starts_with("//!"))
                        {
                            c.remove_prefix(3);
                            if (c.starts_with(' '))
                            {
                                c.remove_prefix(1);
                            }
                            while (!c.empty()
                                   && (c.back() == '\r' || c.back() == '\n'))
                            {
                                c.remove_suffix(1);
                            }
                            parts.emplace_back(c);
                        }
                        else if (c.starts_with("/**") && !c.starts_with("/**/"))
                        {
                            c.remove_prefix(3);
                            if (c.ends_with("*/"))
                            {
                                c.remove_suffix(2);
                            }
                            std::string body;
                            std::size_t p = 0;
                            while (p <= c.size())
                            {
                                auto nl   = c.find('\n', p);
                                auto line = c.substr(
                                    p,
                                    nl == std::string_view::npos
                                        ? std::string_view::npos
                                        : nl - p
                                );
                                while (!line.empty()
                                       && (line.front() == ' '
                                           || line.front() == '\t'))
                                {
                                    line.remove_prefix(1);
                                }
                                if (line.starts_with('*'))
                                {
                                    line.remove_prefix(1);
                                    if (line.starts_with(' '))
                                    {
                                        line.remove_prefix(1);
                                    }
                                }
                                while (!line.empty()
                                       && (line.back() == '\r'
                                           || line.back() == ' '))
                                {
                                    line.remove_suffix(1);
                                }
                                if (!body.empty() || !line.empty())
                                {
                                    if (!body.empty())
                                    {
                                        body += '\n';
                                    }
                                    body += line;
                                }
                                if (nl == std::string_view::npos)
                                {
                                    break;
                                }
                                p = nl + 1;
                            }
                            parts.push_back(std::move(body));
                        }
                        else
                        {
                            break;
                        }
                        newlines = 0;
                        continue;
                    }
                    break;
                }
                std::string doc;
                for (auto it = parts.rbegin(); it != parts.rend(); ++it)
                {
                    if (!doc.empty())
                    {
                        doc += '\n';
                    }
                    doc += *it;
                }
                return doc;
            }

            // ── scope plumbing ──
            [[nodiscard]] std::string cur_scope() const
            {
                return scopes_.empty() ? std::string{} : scopes_.back().name;
            }

            [[nodiscard]] bool cur_exported() const
            {
                return export_block_ > 0
                       || (!scopes_.empty() && scopes_.back().exported);
            }

            [[nodiscard]] bool in_record() const
            {
                return !scopes_.empty() && is_record_kind(scopes_.back().kind);
            }

            [[nodiscard]] static std::string qualify(
                std::string const& parent,
                std::string const& n
            )
            {
                return parent.empty() ? n : parent + "::" + n;
            }

            Symbol& add(
                Kind        k,
                std::string name,
                std::size_t name_tok,
                std::size_t first_tok,
                std::size_t last_tok,
                bool        exported_here
            )
            {
                Symbol s;
                s.kind       = k;
                s.name       = std::move(name);
                s.parent     = cur_scope();
                s.qualified  = qualify(s.parent, s.name);
                s.name_range = {t_[name_tok].b, t_[name_tok].e};
                s.full_range = {
                    t_[first_tok].b,
                    t_[std::min(last_tok, t_.size() - 1)].e
                };
                s.exported  = exported_here || cur_exported();
                s.is_public = scopes_.empty() || scopes_.back().is_public;
                s.doc       = leading_doc(first_tok);
                out_.symbols.push_back(std::move(s));
                return out_.symbols.back();
            }

            // ── declarations ──
            std::size_t skip_attrs(std::size_t i) const
            {
                while (is(i, "[") && is(i + 1, "["))
                {
                    i = after(i);
                }
                while (is(i, "alignas") && is(i + 1, "("))
                {
                    i = after(i + 1);
                }
                return i;
            }

            std::size_t skip_to_semicolon(std::size_t i, std::size_t end) const
            {
                while (i < end)
                {
                    if (opener(i))
                    {
                        i = after(i);
                        continue;
                    }
                    if (is(i, ";"))
                    {
                        return i + 1;
                    }
                    ++i;
                }
                return end;
            }

            std::size_t decl(std::size_t i, std::size_t end)
            {
                std::size_t start = i;
                if (i >= end)
                {
                    return end;
                }
                if (is(i, ";"))
                {
                    return i + 1;
                }
                if (is(i, "}"))
                {
                    return i + 1;  // stray
                }
                i = skip_attrs(i);
                if (i >= end)
                {
                    return end;
                }

                bool exported = false;
                if (is(i, "export"))
                {
                    if (is(i + 1, "{"))
                    {  // export { ... }
                        std::size_t close = pair_[i + 1];
                        ++export_block_;
                        std::size_t j = i + 2;
                        while (j < close && j < end)
                        {
                            j = decl(j, close);
                        }
                        --export_block_;
                        return std::min(close + 1, end);
                    }
                    exported = true;
                    ++i;
                }

                auto l = lex_(i);
                if (l == "module" && !in_record())
                {
                    return module_decl(i, end, exported);
                }
                if (l == "import" && !in_record()
                    && (ident(i + 1) || is(i + 1, ":") || is(i + 1, "<")
                        || classify(t_[std::min(i + 1, t_.size() - 1)].type)
                               == Cls::Literal))
                {
                    return import_decl(i, end, exported);
                }
                if (l == "namespace")
                {
                    return namespace_decl(i, end, start, exported);
                }
                if (l == "inline" && is(i + 1, "namespace"))
                {
                    return namespace_decl(i + 1, end, start, exported);
                }
                if (l == "template")
                {
                    return template_decl(i, end, start, exported);
                }
                if (l == "using")
                {
                    return using_decl(i, end, start, exported);
                }
                if (l == "typedef")
                {
                    return typedef_decl(i, end, start, exported);
                }
                if (l == "class" || l == "struct" || l == "union")
                {
                    return record_decl(i, end, start, exported, false);
                }
                if (l == "enum")
                {
                    return enum_decl(i, end, start, exported);
                }
                if (l == "concept")
                {
                    return concept_decl(i, end, start, exported, false);
                }
                if (l == "static_assert")
                {
                    return skip_to_semicolon(i, end);
                }
                if (l == "extern"
                    && classify(t_[std::min(i + 1, t_.size() - 1)].type)
                           == Cls::Literal)
                {
                    std::size_t j = i + 2;
                    if (is(j, "{"))
                    {
                        std::size_t close = pair_[j];
                        ++j;
                        while (j < close && j < end)
                        {
                            j = decl(j, close);
                        }
                        return std::min(close + 1, end);
                    }
                    return decl(j, end);
                }
                if ((l == "public" || l == "private" || l == "protected")
                    && is(i + 1, ":") && in_record())
                {
                    scopes_.back().is_public = l == "public";
                    return i + 2;
                }
                if (l == "friend")
                {
                    return skip_decl_with_body(i, end);
                }
                return general_decl(i, end, start, exported, false);
            }

            std::size_t skip_decl_with_body(
                std::size_t i,
                std::size_t end
            ) const
            {
                while (i < end)
                {
                    if (is(i, ";"))
                    {
                        return i + 1;
                    }
                    if (is(i, "{"))
                    {
                        std::size_t a = after(i);
                        return is(a, ";") ? a + 1 : a;
                    }
                    if (opener(i))
                    {
                        i = after(i);
                        continue;
                    }
                    ++i;
                }
                return end;
            }

            std::size_t module_decl(
                std::size_t i,
                std::size_t end,
                bool        exported
            )
            {
                std::size_t j = i + 1;
                if (is(j, ";"))
                {
                    return j + 1;  // global module fragment `module;`
                }
                std::string name;
                std::size_t first = j;
                while (j < end && !is(j, ";"))
                {
                    name += lex_(j);
                    ++j;
                }
                if (name == ":private")
                {
                    return j + 1;
                }
                if (name.empty())
                {
                    return j + 1;
                }
                if (out_.module_name.empty())
                {
                    out_.module_name  = name;
                    out_.is_interface = exported;
                    out_.module_range = {t_[first].b, t_[j - 1].e};
                    Symbol s;
                    s.kind = Kind::Module;
                    s.name = s.qualified = name;
                    s.name_range         = out_.module_range;
                    s.full_range = {t_[i].b, t_[std::min(j, t_.size() - 1)].e};
                    s.exported   = exported;
                    s.signature =
                        (exported ? "export module " : "module ") + name;
                    s.doc = leading_doc(exported && i > 0 ? i - 1 : i);
                    out_.symbols.push_back(std::move(s));
                }
                return j + 1;
            }

            std::size_t import_decl(
                std::size_t i,
                std::size_t end,
                bool        exported
            )
            {
                std::size_t j = i + 1, first = j;
                std::string name;
                while (j < end && !is(j, ";"))
                {
                    name += lex_(j);
                    ++j;
                }
                if (j > first)
                {
                    if (name.starts_with(":") && !out_.module_name.empty())
                    {
                        auto base = out_.module_name.substr(
                            0,
                            out_.module_name.find(':')
                        );
                        name = base + name;
                    }
                    out_.imports.push_back(
                        Import{name, {t_[first].b, t_[j - 1].e}, exported}
                    );
                }
                return j + 1;
            }

            std::size_t namespace_decl(
                std::size_t i,
                std::size_t end,
                std::size_t start,
                bool        exported
            )
            {
                std::size_t j = skip_attrs(i + 1);
                // namespace alias: `namespace x = a::b;`
                if (ident(j) && is(j + 1, "="))
                {
                    return skip_to_semicolon(j, end);
                }
                std::vector<std::size_t> comps;
                std::size_t              k = j;
                while (ident(k) || is(k, "inline"))
                {
                    if (ident(k))
                    {
                        comps.push_back(k);
                    }
                    ++k;
                    if (is(k, "::"))
                    {
                        ++k;
                    }
                    else
                    {
                        break;
                    }
                }
                if (!is(k, "{"))
                {
                    return skip_to_semicolon(i, end);
                }
                std::size_t close  = pair_[k];
                std::size_t pushed = 0;
                bool        ex     = exported || cur_exported();
                for (auto c : comps)
                {
                    std::string nm(lex_(c));
                    auto& s = add(Kind::Namespace, nm, c, start, k, exported);
                    s.signature = "namespace " + s.qualified;
                    scopes_.push_back(
                        Scope{s.qualified, Kind::Namespace, true, ex}
                    );
                    ++pushed;
                }
                if (comps.empty())
                {
                    scopes_.push_back(
                        Scope{cur_scope(), Kind::Namespace, true, ex}
                    ),
                        ++pushed;
                }
                std::size_t p = k + 1;
                while (p < close && p < end)
                {
                    p = decl(p, close);
                }
                while (pushed--)
                {
                    scopes_.pop_back();
                }
                return std::min(close + 1, end);
            }

            std::size_t template_decl(
                std::size_t i,
                std::size_t end,
                std::size_t start,
                bool        exported
            )
            {
                std::size_t j = i + 1;
                if (!is(j, "<"))
                {
                    return general_decl(i, end, start, exported, false);
                }
                std::size_t lt = j;
                j              = skip_angle(j);
                if (j == npos)
                {
                    return skip_to_semicolon(i, end);
                }
                pending_tparams_ = template_param_names(lt, j);
                // requires-clause after the template header
                if (is(j, "requires"))
                {
                    j = skip_requires(j + 1);
                }
                if (is(j, "template"))
                {
                    return template_decl(
                        j,
                        end,
                        start,
                        exported
                    );  // member template of template
                }
                auto l = lex_(j);
                if (l == "class" || l == "struct" || l == "union")
                {
                    return record_decl(j, end, start, exported, true);
                }
                if (l == "concept")
                {
                    return concept_decl(j, end, start, exported, true);
                }
                if (l == "using")
                {
                    return using_decl(j, end, start, exported);
                }
                return general_decl(j, end, start, exported, true);
            }

            // Names declared by `template <class T, int N = 3, typename... Ts>`
            // (tokens lt..gt-exclusive).
            std::vector<std::string> template_param_names(
                std::size_t lt,
                std::size_t end_tok
            ) const
            {
                std::vector<std::string> names;
                int                      depth      = 0;
                std::size_t              last_ident = npos;
                bool                     in_default = false;
                auto                     flush      = [&]
                {
                    if (last_ident != npos)
                    {
                        names.emplace_back(lex_(last_ident));
                    }
                    last_ident = npos;
                    in_default = false;
                };
                for (std::size_t k = lt + 1; k + 1 < end_tok; ++k)
                {
                    if (opener(k))
                    {
                        std::size_t a = after(k);
                        k             = a > k ? a - 1 : k;
                        continue;
                    }
                    if (is(k, "<"))
                    {
                        ++depth;
                        continue;
                    }
                    if (is(k, ">"))
                    {
                        if (depth > 0)
                        {
                            --depth;
                        }
                        continue;
                    }
                    if (is(k, ">>"))
                    {
                        depth = depth >= 2 ? depth - 2 : 0;
                        continue;
                    }
                    if (depth > 0)
                    {
                        continue;
                    }
                    if (is(k, ","))
                    {
                        flush();
                        continue;
                    }
                    if (is(k, "="))
                    {
                        in_default = true;
                        continue;
                    }
                    if (!in_default && ident(k) && !is(k, "class")
                        && !is(k, "typename") && !is(k, "struct"))
                    {
                        last_ident = k;
                    }
                }
                flush();
                return names;
            }

            std::size_t skip_requires(std::size_t j) const
            {
                // primary-expression (`C<T>`, `(expr)`, `requires(...) { }`)
                // joined by && / ||
                for (;;)
                {
                    if (is(j, "("))
                    {
                        j = after(j);
                    }
                    else if (is(j, "requires"))
                    {
                        ++j;
                        if (is(j, "("))
                        {
                            j = after(j);
                        }
                        if (is(j, "{"))
                        {
                            j = after(j);
                        }
                    }
                    else
                    {
                        while (ident(j) || is(j, "::"))
                        {
                            ++j;
                        }
                        if (is(j, "<"))
                        {
                            auto a = skip_angle(j);
                            if (a != npos)
                            {
                                j = a;
                            }
                        }
                    }
                    if (is(j, "&&") || is(j, "||"))
                    {
                        ++j;
                        continue;
                    }
                    return j;
                }
            }

            std::size_t using_decl(
                std::size_t i,
                std::size_t end,
                std::size_t start,
                bool        exported
            )
            {
                std::size_t j = i + 1;
                if (is(j, "namespace") || is(j, "enum"))
                {
                    return skip_to_semicolon(i, end);
                }
                if (ident(j) && is(j + 1, "="))
                {
                    std::size_t stop = skip_to_semicolon(j, end);
                    auto&       s =
                        add(Kind::Alias,
                            std::string(lex_(j)),
                            j,
                            start,
                            stop - 1,
                            exported);
                    s.alias_of  = join(j + 2, stop - 1);
                    s.signature = join(i, stop - 1);
                    return stop;
                }
                return skip_to_semicolon(i, end);
            }

            std::size_t typedef_decl(
                std::size_t i,
                std::size_t end,
                std::size_t start,
                bool        exported
            )
            {
                std::size_t stop = skip_to_semicolon(i, end);
                std::size_t k    = stop - 1;  // ';'
                if (k > i && ident(k - 1))
                {
                    auto& s =
                        add(Kind::Alias,
                            std::string(lex_(k - 1)),
                            k - 1,
                            start,
                            k,
                            exported);
                    s.alias_of  = join(i + 1, k - 1);
                    s.signature = join(i, k);
                }
                return stop;
            }

            std::size_t concept_decl(
                std::size_t i,
                std::size_t end,
                std::size_t start,
                bool        exported,
                bool        tmpl
            )
            {
                std::size_t j = i + 1;
                if (!ident(j))
                {
                    return skip_to_semicolon(i, end);
                }
                std::size_t stop = skip_to_semicolon(j, end);
                auto&       s =
                    add(Kind::Concept,
                        std::string(lex_(j)),
                        j,
                        start,
                        stop - 1,
                        exported);
                s.is_template = tmpl;
                if (tmpl)
                {
                    s.tparams = pending_tparams_;
                }
                s.signature =
                    (tmpl ? "template<...> concept " : "concept ") + s.name;
                return stop;
            }

            std::size_t record_decl(
                std::size_t i,
                std::size_t end,
                std::size_t start,
                bool        exported,
                bool        tmpl
            )
            {
                Kind        kind     = lex_(i) == "union"    ? Kind::Union
                                       : lex_(i) == "struct" ? Kind::Struct
                                                             : Kind::Class;
                std::size_t j        = skip_attrs(i + 1);
                std::size_t name_tok = npos;
                if (ident(j))
                {
                    name_tok = j;
                    ++j;
                    while (is(j, "::") && ident(j + 1))
                    {
                        name_tok = j + 1;
                        j += 2;
                    }  // out-of-line / qualified
                    if (is(j, "<"))
                    {
                        auto a = skip_angle(j);
                        if (a != npos)
                        {
                            j = a;
                        }
                    }  // specialization
                    if (is(j, "final"))
                    {
                        ++j;
                    }
                }
                std::vector<std::string> bases;
                if (is(j, ":"))
                {
                    ++j;
                    std::size_t seg   = j;
                    auto        flush = [&](std::size_t e)
                    {
                        std::size_t a = seg;
                        while (a < e
                               && (is(a, "public") || is(a, "private")
                                   || is(a, "protected") || is(a, "virtual")))
                        {
                            ++a;
                        }
                        if (a < e)
                        {
                            bases.push_back(join(a, e));
                        }
                    };
                    while (j < end && !is(j, "{") && !is(j, ";"))
                    {
                        if (is(j, "<"))
                        {
                            auto a = skip_angle(j);
                            j      = a == npos ? j + 1 : a;
                            continue;
                        }
                        if (opener(j))
                        {
                            j = after(j);
                            continue;
                        }
                        if (is(j, ","))
                        {
                            flush(j);
                            seg = j + 1;
                        }
                        ++j;
                    }
                    flush(j);
                }
                if (!is(j, "{"))
                {
                    if (is(j, ";"))
                    {
                        return j + 1;  // forward declaration
                    }
                    return general_decl(
                        i,
                        end,
                        start,
                        exported,
                        tmpl
                    );  // elaborated type specifier in a declaration
                }
                std::size_t close = pair_[j];
                bool        ex    = exported || cur_exported();
                std::string qname;
                if (name_tok != npos)
                {
                    auto& s =
                        add(kind,
                            std::string(lex_(name_tok)),
                            name_tok,
                            start,
                            close,
                            exported);
                    s.bases       = std::move(bases);
                    s.is_template = tmpl;
                    if (tmpl)
                    {
                        s.tparams = pending_tparams_;
                    }
                    s.signature = join(start, j);
                    if (s.signature.empty())
                    {
                        s.signature = std::string(
                                          kind == Kind::Class    ? "class "
                                          : kind == Kind::Struct ? "struct "
                                                                 : "union "
                                      )
                                      + s.name;
                    }
                    qname = s.qualified;
                    scopes_.push_back(
                        Scope{qname, kind, kind != Kind::Class, ex}
                    );
                }
                else
                {
                    scopes_.push_back(
                        Scope{cur_scope(), kind, kind != Kind::Class, ex}
                    );  // anonymous: members join the enclosing scope
                }
                std::size_t p = j + 1;
                while (p < close && p < end)
                {
                    p = decl(p, close);
                }
                scopes_.pop_back();
                p = std::min(close + 1, end);
                // trailing declarators: `struct S { } s;`
                return is(p, ";") ? p + 1 : skip_to_semicolon(p, end);
            }

            std::size_t enum_decl(
                std::size_t i,
                std::size_t end,
                std::size_t start,
                bool        exported
            )
            {
                std::size_t j = i + 1;
                if (is(j, "class") || is(j, "struct"))
                {
                    ++j;
                }
                j                    = skip_attrs(j);
                std::size_t name_tok = npos;
                if (ident(j))
                {
                    name_tok = j;
                    ++j;
                }
                if (is(j, ":"))
                {
                    while (j < end && !is(j, "{") && !is(j, ";"))
                    {
                        ++j;
                    }
                }
                if (!is(j, "{"))
                {
                    return general_decl(i, end, start, exported, false);
                }
                std::size_t close = pair_[j];
                std::string qname;
                if (name_tok != npos)
                {
                    auto& s =
                        add(Kind::Enum,
                            std::string(lex_(name_tok)),
                            name_tok,
                            start,
                            close,
                            exported);
                    s.signature = join(start, j);
                    qname       = s.qualified;
                }
                // enumerators
                std::size_t p = j + 1;
                while (p < close)
                {
                    if (ident(p))
                    {
                        Symbol s;
                        s.kind       = Kind::EnumValue;
                        s.name       = std::string(lex_(p));
                        s.parent     = qname.empty() ? cur_scope() : qname;
                        s.qualified  = qualify(s.parent, s.name);
                        s.name_range = {t_[p].b, t_[p].e};
                        s.full_range = s.name_range;
                        s.exported   = exported || cur_exported();
                        s.doc        = leading_doc(p);
                        s.signature  = s.qualified;
                        out_.symbols.push_back(std::move(s));
                    }
                    while (p < close && !is(p, ","))
                    {
                        if (opener(p))
                        {
                            p = after(p);
                        }
                        else
                        {
                            ++p;
                        }
                    }
                    ++p;
                }
                std::size_t q = close + 1;
                return is(q, ";") ? q + 1 : skip_to_semicolon(q, end);
            }

            // ── functions and variables ──
            struct Param
            {
                std::string type, name;
                ByteRange   name_range;
                bool        has_name = false;
            };

            std::vector<Param> parse_params(std::size_t open) const
            {
                std::vector<Param> out;
                std::size_t        close = pair_[open];
                std::size_t        seg   = open + 1;
                auto               flush = [&](std::size_t e)
                {
                    if (seg >= e)
                    {
                        return;
                    }
                    // strip default value
                    std::size_t stop = e;
                    for (std::size_t k = seg; k < e;)
                    {
                        if (opener(k))
                        {
                            k = after(k);
                            continue;
                        }
                        if (is(k, "<"))
                        {
                            auto a = skip_angle(k);
                            if (a != npos && a <= e)
                            {
                                k = a;
                                continue;
                            }
                        }
                        if (is(k, "="))
                        {
                            stop = k;
                            break;
                        }
                        ++k;
                    }
                    Param       p;
                    std::size_t last = stop - 1;
                    if (stop - seg >= 2 && ident(last) && !is(last, "const")
                        && !(
                            last > seg
                            && (is(last - 1, "::") || is(last - 1, "."))
                        ))
                    {
                        // `Type name` vs `Type` (unnamed): need at least two
                        // "type-ish" tokens before a name
                        bool prev_typeish =
                            ident(last - 1) || keyword(last - 1)
                            || is(last - 1, "*") || is(last - 1, "&")
                            || is(last - 1, "&&") || is(last - 1, ">")
                            || is(last - 1, ">>") || is(last - 1, ")");
                        if (prev_typeish)
                        {
                            p.has_name   = true;
                            p.name       = std::string(lex_(last));
                            p.name_range = {t_[last].b, t_[last].e};
                            p.type       = join(seg, last);
                        }
                    }
                    if (!p.has_name)
                    {
                        p.type = join(seg, stop);
                    }
                    out.push_back(std::move(p));
                };
                for (std::size_t k = open + 1; k < close;)
                {
                    if (opener(k))
                    {
                        k = after(k);
                        continue;
                    }
                    if (is(k, "<"))
                    {
                        auto a = skip_angle(k);
                        if (a != npos && a <= close)
                        {
                            k = a;
                            continue;
                        }
                    }
                    if (is(k, ","))
                    {
                        flush(k);
                        seg = k + 1;
                    }
                    ++k;
                }
                flush(close);
                return out;
            }

            std::size_t general_decl(
                std::size_t i,
                std::size_t end,
                std::size_t start,
                bool        exported,
                bool        tmpl
            )
            {
                // Skip leading specifiers; remember them.
                bool        is_static = false, is_virtual = false;
                std::size_t spec_begin = i;
                while (i < end && (keyword(i) || ident(i))
                       && in(kDeclSpecs, lex_(i)))
                {
                    if (lex_(i) == "static")
                    {
                        is_static = true;
                    }
                    if (lex_(i) == "virtual")
                    {
                        is_virtual = true;
                    }
                    ++i;
                    i = skip_attrs(i);
                }
                (void)is_virtual;
                std::size_t decl_begin = i;

                // Find the declarator: first `(` that follows a declarator-id,
                // or a variable name.
                std::size_t k = i, name_tok = npos, qual_begin = npos;
                std::size_t paren      = npos;
                bool        destructor = false;
                std::string op_name;
                std::size_t scan = k;
                while (scan < end)
                {
                    auto l = lex_(scan);
                    if (l == ";" || l == "{" || l == "}")
                    {
                        break;
                    }
                    if (l == "=")
                    {
                        break;
                    }
                    if (l == "operator")
                    {
                        std::size_t o = scan + 1;
                        op_name       = "operator";
                        if (is(o, "(") && is(o + 1, ")"))
                        {
                            op_name += "()";
                            o += 2;
                        }
                        else if (is(o, "[") && is(o + 1, "]"))
                        {
                            op_name += "[]";
                            o += 2;
                        }
                        else if (is(o, "\"\""))
                        {
                            op_name += "\"\"";
                            ++o;
                            if (ident(o))
                            {
                                op_name += lex_(o);
                                ++o;
                            }
                        }
                        else
                        {
                            while (o < end && !is(o, "("))
                            {
                                op_name += (keyword(o) || ident(o)) ? " " : "";
                                op_name += lex_(o);
                                ++o;
                            }
                        }
                        if (is(o, "("))
                        {
                            name_tok = scan;
                            paren    = o;
                            break;
                        }
                        break;
                    }
                    if (l == "(")
                    {
                        // function-pointer declarator `T (*name)(...)`
                        if (is(scan + 1, "*") || is(scan + 1, "&"))
                        {
                            std::size_t g = scan + 1, close = pair_[scan];
                            while (g < close && !ident(g))
                            {
                                ++g;
                            }
                            if (g < close && ident(g))
                            {
                                name_tok = g;
                                paren    = npos;
                            }
                            scan = after(scan);
                            scan = is(scan, "(") ? after(scan) : scan;
                            break;
                        }
                        if (scan > k
                            && (ident(scan - 1) || is(scan - 1, ">")
                                || is(scan - 1, ">>"))
                            && !in(kNotLocal, lex_(scan - 1)))
                        {
                            // walk back to the declarator-id start (qualified
                            // names, ~)
                            std::size_t b = scan - 1;
                            if (is(b, ">") || is(b, ">>"))
                            {
                                // template-id: find the matching '<' backwards
                                int         d = 0;
                                std::size_t m = b;
                                for (;;)
                                {
                                    if (is(m, ">"))
                                    {
                                        ++d;
                                    }
                                    else if (is(m, ">>"))
                                    {
                                        d += 2;
                                    }
                                    else if (is(m, "<") && --d <= 0)
                                    {
                                        break;
                                    }
                                    if (m == k)
                                    {
                                        m = npos;
                                        break;
                                    }
                                    --m;
                                }
                                if (m == npos || m == 0)
                                {
                                    scan = after(scan);
                                    continue;
                                }
                                b = m - 1;
                            }
                            if (!ident(b))
                            {
                                scan = after(scan);
                                continue;
                            }
                            name_tok   = b;
                            qual_begin = b;
                            while (qual_begin >= k + 2
                                   && is(qual_begin - 1, "::"))
                            {
                                std::size_t p = qual_begin - 2;
                                if (is(p, ">") || is(p, ">>"))
                                {  // `Box<int>::name`: step back over the
                                   // template argument list
                                    int         d = 0;
                                    std::size_t m = p;
                                    for (;;)
                                    {
                                        if (is(m, ">"))
                                        {
                                            ++d;
                                        }
                                        else if (is(m, ">>"))
                                        {
                                            d += 2;
                                        }
                                        else if (is(m, "<") && --d <= 0)
                                        {
                                            break;
                                        }
                                        if (m <= k)
                                        {
                                            m = npos;
                                            break;
                                        }
                                        --m;
                                    }
                                    if (m == npos || m == 0 || !ident(m - 1))
                                    {
                                        break;
                                    }
                                    qual_begin = m - 1;
                                    continue;
                                }
                                if (!ident(p))
                                {
                                    break;
                                }
                                qual_begin = p;
                            }
                            if (qual_begin > k && is(qual_begin - 1, "~"))
                            {
                                destructor = true;
                                --qual_begin;
                            }
                            paren = scan;
                            break;
                        }
                        if (scan > k && is(scan - 1, "~"))
                        {
                            scan = after(scan);
                            continue;
                        }
                        scan = after(scan);
                        continue;
                    }
                    if (l == "~" && ident(scan + 1) && is(scan + 2, "("))
                    {
                        destructor = true;
                        name_tok   = scan + 1;
                        qual_begin = scan;
                        paren      = scan + 2;
                        break;
                    }
                    if (l == "[")
                    {
                        scan = after(scan);
                        continue;
                    }
                    if (l == "<")
                    {
                        auto a = skip_angle(scan);
                        if (a != npos)
                        {
                            scan = a;
                            continue;
                        }
                    }
                    ++scan;
                }

                if (paren != npos && is(paren, "(") && name_tok != npos)
                {
                    return function_decl(
                        i,
                        end,
                        start,
                        exported,
                        tmpl,
                        is_static,
                        decl_begin,
                        name_tok,
                        qual_begin,
                        paren,
                        destructor,
                        op_name
                    );
                }
                return variable_decl(
                    spec_begin,
                    decl_begin,
                    end,
                    start,
                    exported,
                    tmpl,
                    is_static
                );
            }

            std::size_t function_decl(
                std::size_t,
                std::size_t        end,
                std::size_t        start,
                bool               exported,
                bool               tmpl,
                bool               is_static,
                std::size_t        decl_begin,
                std::size_t        name_tok,
                std::size_t        qual_begin,
                std::size_t        paren,
                bool               destructor,
                std::string const& op_name
            )
            {
                std::size_t close     = pair_[paren];
                std::size_t k         = std::min(close + 1, end);
                bool        is_const  = false;
                std::size_t sig_end   = k;  // exclusive token index
                std::size_t body_open = npos;
                // trailing specifiers
                while (k < end)
                {
                    if (is(k, ";"))
                    {
                        sig_end = k;
                        ++k;
                        break;
                    }
                    if (is(k, "{"))
                    {
                        body_open = k;
                        sig_end   = k;
                        break;
                    }
                    if (is(k, "const"))
                    {
                        is_const = true;
                        ++k;
                        continue;
                    }
                    if (is(k, ":"))
                    {  // constructor initializer list
                        sig_end = std::min(sig_end, k);
                        ++k;
                        for (;;)
                        {
                            while (k < end
                                   && (ident(k) || is(k, "::") || is(k, ".")))
                            {
                                ++k;
                            }
                            if (is(k, "<"))
                            {
                                auto a = skip_angle(k);
                                if (a != npos)
                                {
                                    k = a;
                                }
                            }
                            if (opener(k))
                            {
                                k = after(k);
                            }
                            else
                            {
                                break;
                            }
                            if (is(k, "..."))
                            {
                                ++k;
                            }
                            if (is(k, ","))
                            {
                                ++k;
                                continue;
                            }
                            break;
                        }
                        if (is(k, "{"))
                        {
                            body_open = k;
                        }
                        break;
                    }
                    if (is(k, "="))
                    {  // = 0 / default / delete
                        sig_end = std::min(sig_end, k);
                        while (k < end && !is(k, ";") && !is(k, "{"))
                        {
                            if (opener(k))
                            {
                                k = after(k);
                            }
                            else
                            {
                                ++k;
                            }
                        }
                        if (is(k, ";"))
                        {
                            ++k;
                        }
                        break;
                    }
                    if (is(k, "->"))
                    {  // trailing return type
                        ++k;
                        while (k < end && !is(k, "{") && !is(k, ";")
                               && !is(k, "="))
                        {
                            if (opener(k))
                            {
                                k = after(k);
                            }
                            else
                            {
                                ++k;
                            }
                        }
                        sig_end = k;
                        continue;
                    }
                    if (is(k, "try"))
                    {
                        ++k;
                        continue;
                    }
                    if (opener(k))
                    {
                        k = after(k);
                        continue;
                    }  // noexcept(...), requires(...), attributes
                    ++k;
                    sig_end = k;
                }
                if (body_open == npos && k < t_.size()
                    && is(k - 1 < t_.size() ? k - 1 : 0, ";"))
                {
                }

                // Parent and kind
                std::string parent = cur_scope();
                std::string name =
                    op_name.empty() ? std::string(lex_(name_tok)) : op_name;
                if (destructor)
                {
                    name = "~" + name;
                }
                if (qual_begin != npos && qual_begin < name_tok)
                {
                    std::string q;
                    int         ad = 0;
                    for (std::size_t c = qual_begin; c < name_tok; ++c)
                    {
                        if (is(c, "<"))
                        {
                            ++ad;
                        }
                        else if (is(c, ">"))
                        {
                            --ad;
                        }
                        else if (is(c, ">>"))
                        {
                            ad -= 2;
                        }
                        else if (ad == 0 && ident(c))
                        {
                            if (!q.empty())
                            {
                                q += "::";
                            }
                            q += lex_(c);
                        }
                    }
                    if (!q.empty())
                    {
                        parent = qualify(parent, q);
                    }
                }
                bool member = in_record()
                              || (qual_begin != npos && qual_begin < name_tok);
                Symbol s;
                s.kind           = member ? Kind::Method : Kind::Function;
                s.name           = name;
                s.parent         = parent;
                s.qualified      = qualify(parent, name);
                s.name_range     = {t_[name_tok].b, t_[name_tok].e};
                std::size_t last = body_open != npos
                                       ? pair_[body_open]
                                       : std::min(k, t_.size()) - 1;
                s.full_range     = {
                    t_[start].b,
                    t_[std::min(last, t_.size() - 1)].e
                };
                s.exported    = exported || cur_exported();
                s.is_public   = scopes_.empty() || scopes_.back().is_public;
                s.is_static   = is_static;
                s.is_template = tmpl;
                if (tmpl)
                {
                    s.tparams = pending_tparams_;
                }
                s.is_const = is_const;
                s.doc      = leading_doc(start);
                std::size_t ret_end =
                    qual_begin != npos && qual_begin < name_tok ? qual_begin
                                                                : name_tok;
                if (!op_name.empty())
                {
                    ret_end = name_tok;
                }
                s.type      = join(decl_begin, ret_end);
                s.params    = join(paren + 1, close);
                s.signature = join(decl_begin, std::max(sig_end, close + 1));
                auto        params    = parse_params(paren);
                std::size_t sym_index = out_.symbols.size();
                out_.symbols.push_back(std::move(s));
                (void)sym_index;

                if (body_open != npos)
                {
                    std::size_t body_close = pair_[body_open];
                    std::size_t sb         = t_[body_open].b,
                                se = body_close < t_.size() ? t_[body_close].e
                                                            : src_.size();
                    for (auto& p : params)
                    {
                        if (p.has_name)
                        {
                            out_.locals.push_back(
                                Local{
                                    p.name,
                                    p.type,
                                    {},
                                    true,
                                    p.name_range,
                                    sb,
                                    se
                                }
                            );
                        }
                    }
                    scan_body(
                        body_open + 1,
                        std::min(body_close, t_.size()),
                        se
                    );
                    return std::min(body_close + 1, end);
                }
                return std::min(k, end);
            }

            std::size_t variable_decl(
                std::size_t spec_begin,
                std::size_t decl_begin,
                std::size_t end,
                std::size_t start,
                bool        exported,
                bool        tmpl,
                bool        is_static
            )
            {
                // Collect declarators separated by top-level commas.
                std::size_t k = decl_begin;
                std::size_t type_end =
                    npos;  // end of the shared specifier part (up to first
                           // declarator-name)
                bool        first = true;
                std::string base_type;
                while (k < end)
                {
                    std::size_t seg = k, name_tok = npos;
                    // find declarator name: last identifier before = { ; , [ :
                    // at depth 0
                    std::size_t j = k;
                    while (j < end)
                    {
                        auto l = lex_(j);
                        if (l == ";" || l == "," || l == "=" || l == "{"
                            || l == "}")
                        {
                            break;
                        }
                        if (l == ":" && !is(j, "::"))
                        {
                            break;  // bit-field
                        }
                        if (l == "[")
                        {
                            if (is(j + 1, "["))
                            {
                                j = after(j);
                                continue;
                            }
                            break;
                        }
                        if (l == "(")
                        {
                            if (is(j + 1, "*") || is(j + 1, "&"))
                            {  // function pointer / reference declarator `T
                               // (*name)(args)`
                                for (std::size_t g = j + 1; g < pair_[j]; ++g)
                                {
                                    if (ident(g))
                                    {
                                        name_tok = g;
                                    }
                                }
                                j = after(j);
                                if (is(j, "("))
                                {
                                    j = after(j);
                                }
                                break;
                            }
                            j = after(j);
                            continue;
                        }
                        if (l == "<")
                        {
                            auto a = skip_angle(j);
                            if (a != npos)
                            {
                                j = a;
                                continue;
                            }
                        }
                        if (ident(j) && !in(kQualifiers, l))
                        {
                            name_tok = j;
                        }
                        ++j;
                    }
                    if (name_tok == npos || name_tok < seg)
                    {
                        return skip_decl_with_body(k, end);
                    }
                    if (first)
                    {
                        type_end  = name_tok;
                        base_type = join(decl_begin, type_end);
                        // `struct S s;` / `enum E e;`: keep as written
                    }
                    std::string type = first ? base_type : base_type;
                    // pointer/ref operators between specifiers and name belong
                    // to the type as written for this declarator
                    if (!first)
                    {
                        std::size_t a = seg;
                        std::string ptr;
                        while (a < name_tok
                               && (is(a, "*") || is(a, "&") || is(a, "&&")))
                        {
                            ptr += lex_(a);
                            ++a;
                        }
                        type = ptr.empty() ? base_type : base_type + " " + ptr;
                    }
                    if (!base_type.empty() || !first)
                    {
                        Symbol s;
                        bool   field = in_record();
                        s.kind       = field ? Kind::Field : Kind::Variable;
                        s.name       = std::string(lex_(name_tok));
                        s.parent     = cur_scope();
                        s.qualified  = qualify(s.parent, s.name);
                        s.name_range = {t_[name_tok].b, t_[name_tok].e};
                        s.exported   = exported || cur_exported();
                        s.is_public =
                            scopes_.empty() || scopes_.back().is_public;
                        s.is_static   = is_static;
                        s.is_template = tmpl;
                        if (tmpl)
                        {
                            s.tparams = pending_tparams_;
                        }
                        s.type           = type;
                        s.doc            = leading_doc(start);
                        std::size_t stop = j;
                        s.signature =
                            (is_static ? "static " : "") + type + " " + s.name;
                        s.full_range = {
                            t_[start].b,
                            t_[std::
                                   min(std::max(stop, name_tok), t_.size() - 1)]
                                .e
                        };
                        if (first && spec_begin < decl_begin)
                        { /* leading specifiers kept in signature */
                        }
                        out_.symbols.push_back(std::move(s));
                    }
                    first = false;
                    // skip initializer / bit-field to next ',' or ';'
                    while (j < end && !is(j, ",") && !is(j, ";"))
                    {
                        if (opener(j))
                        {
                            j = after(j);
                            continue;
                        }
                        if (is(j, "<"))
                        {
                            auto a = skip_angle(j);
                            if (a != npos && lex_(a - 1) == ">")
                            { /* template args in initializer */
                            }
                        }
                        ++j;
                    }
                    if (is(j, ","))
                    {
                        k = j + 1;
                        continue;
                    }
                    return std::min(j + 1, end);
                }
                return end;
            }

            // ── function bodies: local variables ──
            void scan_body(
                std::size_t i,
                std::size_t close,
                std::size_t body_end_byte
            )
            {
                std::vector<std::size_t> blocks;  // open-brace token indexes
                auto                     scope_end_byte = [&]()
                {
                    if (blocks.empty())
                    {
                        return body_end_byte;
                    }
                    std::size_t c = pair_[blocks.back()];
                    return c < t_.size() ? t_[c].e : body_end_byte;
                };
                for (std::size_t k = i; k < close; ++k)
                {
                    auto l = lex_(k);
                    if (l == "{")
                    {
                        blocks.push_back(k);
                        continue;
                    }
                    if (l == "}")
                    {
                        if (!blocks.empty())
                        {
                            blocks.pop_back();
                        }
                        continue;
                    }
                    if (!stmt_start(k, i))
                    {
                        continue;
                    }
                    try_local(k, close, scope_end_byte());
                }
            }

            [[nodiscard]] bool stmt_start(
                std::size_t k,
                std::size_t body_first
            ) const
            {
                if (k == body_first)
                {
                    return true;
                }
                auto p = lex_(k - 1);
                if (p == ";" || p == "{" || p == "}" || p == "else"
                    || p == "do")
                {
                    return true;
                }
                if (p == "(" && k >= 2)
                {
                    auto pp = lex_(k - 2);
                    return pp == "for" || pp == "if" || pp == "while"
                           || pp == "switch" || pp == "catch";
                }
                if (p == ":" && k >= 2
                    && (is(k - 2, "default") || ident(k - 2)))
                {
                    return true;  // label / case-less
                }
                return false;
            }

            void try_local(
                std::size_t k,
                std::size_t limit,
                std::size_t scope_end
            )
            {
                std::size_t j = k;
                if (in(kNotLocal, lex_(j)))
                {
                    return;
                }
                while (j < limit && in(kQualifiers, lex_(j)))
                {
                    ++j;
                }
                std::size_t type_begin = k;
                // type-name
                if (is(j, "decltype") && is(j + 1, "("))
                {
                    j = after(j + 1);
                }
                else if (keyword(j) && in(kBuiltinTypes, lex_(j)))
                {
                    while (j < limit && keyword(j)
                           && in(kBuiltinTypes, lex_(j)))
                    {
                        ++j;
                    }
                }
                else if (ident(j) || is(j, "::"))
                {
                    if (is(j, "::"))
                    {
                        ++j;
                    }
                    for (;;)
                    {
                        if (!ident(j))
                        {
                            return;
                        }
                        ++j;
                        if (is(j, "<"))
                        {
                            auto a = skip_angle(j);
                            if (a == npos)
                            {
                                return;
                            }
                            j = a;
                        }
                        if (is(j, "::") && ident(j + 1))
                        {
                            ++j;
                            continue;
                        }
                        break;
                    }
                }
                else
                {
                    return;
                }
                while (j < limit && (is(j, "const") || is(j, "volatile")))
                {
                    ++j;
                }
                std::size_t ptr_begin = j;
                while (j < limit
                       && (is(j, "*") || is(j, "&") || is(j, "&&")
                           || is(j, "const")))
                {
                    ++j;
                }
                if (is(j, "[") && is(j + 1, "["))
                {
                    return;
                }
                // structured bindings `auto [a, b] = ...`
                if (!ident(j) || in(kNotLocal, lex_(j)))
                {
                    return;
                }
                std::size_t name_tok = j;
                auto        nx       = lex_(name_tok + 1);
                if (!(nx == "=" || nx == ";" || nx == "{" || nx == "("
                      || nx == "," || nx == "[" || nx == ":" || nx == ")"))
                {
                    return;
                }
                if (nx == "(" && ptr_begin == j && false)
                {
                    return;
                }
                std::string type = join(type_begin, name_tok);
                std::string base = join(type_begin, ptr_begin);
                Local       lv;
                lv.name        = std::string(lex_(name_tok));
                lv.type        = type;
                lv.name_range  = {t_[name_tok].b, t_[name_tok].e};
                lv.scope_begin = t_[name_tok].e;
                lv.scope_end   = scope_end;
                if (nx == "=" || nx == "{" || nx == "(")
                {
                    std::size_t a = name_tok + 2;
                    if (nx == "=" && is(a, "new"))
                    {
                        ++a;
                    }
                    std::size_t c = a;
                    std::string chain;
                    while (c < limit
                           && (ident(c) || is(c, "::") || is(c, ".")
                               || is(c, "->")))
                    {
                        chain += lex_(c);
                        ++c;
                    }
                    if (c < limit && is(c, "<"))
                    {
                        auto an = skip_angle(c);
                        if (an != npos)
                        {
                            chain += join(c, an);
                            c = an;
                        }
                    }
                    if (!chain.empty() && c < limit
                        && (is(c, "(") || is(c, "{")))
                    {
                        lv.init_chain = chain;
                        if (nx == "=" && is(name_tok + 2, "new"))
                        {
                            lv.init_chain = "new " + chain;
                        }
                    }
                }
                out_.locals.push_back(lv);
                // additional declarators `int a = 1, b;`
                std::size_t m = name_tok + 1;
                while (m < limit && !is(m, ";") && !is(m, "{"))
                {
                    if (opener(m))
                    {
                        m = after(m);
                        continue;
                    }
                    if (is(m, "<"))
                    {
                        auto a = skip_angle(m);
                        if (a != npos)
                        {
                            m = a;
                            continue;
                        }
                    }
                    if (is(m, ","))
                    {
                        std::size_t n = m + 1;
                        std::string ptr;
                        while (n < limit && (is(n, "*") || is(n, "&")))
                        {
                            ptr += lex_(n);
                            ++n;
                        }
                        if (ident(n) && !in(kNotLocal, lex_(n))
                            && (is(n + 1, "=") || is(n + 1, ";")
                                || is(n + 1, ",") || is(n + 1, "{")
                                || is(n + 1, "(")))
                        {
                            Local l2 = lv;
                            l2.name  = std::string(lex_(n));
                            l2.type  = ptr.empty() ? base : base + " " + ptr;
                            l2.init_chain.clear();
                            l2.name_range  = {t_[n].b, t_[n].e};
                            l2.scope_begin = t_[n].e;
                            out_.locals.push_back(std::move(l2));
                        }
                    }
                    if (is(m, ")"))
                    {
                        break;
                    }
                    ++m;
                }
            }

            void finish()
            {
                // Public surface hash: exported (or, for non-modules, all)
                // declarations by signature.
                std::uint64_t h = query::fnv1a(out_.module_name);
                for (auto const& im : out_.imports)
                {
                    if (im.exported)
                    {
                        h = query::combine(h, query::fnv1a(im.name));
                    }
                }
                for (auto const& s : out_.symbols)
                {
                    if (s.exported || out_.module_name.empty())
                    {
                        h = query::combine(h, query::fnv1a(s.qualified));
                        h = query::combine(h, query::fnv1a(s.signature));
                    }
                }
                out_.public_hash = h;
            }

            std::string_view         src_;
            Skeleton&                out_;
            std::vector<Tok>         all_, t_;
            std::vector<std::size_t> pair_;
            std::vector<Scope>       scopes_;
            std::vector<std::string> pending_tparams_;
            int                      export_block_ = 0;
        };

    }  // namespace detail

    [[nodiscard]] inline std::shared_ptr<Skeleton const> analyze(
        std::string_view source
    )
    {
        auto sk       = std::make_shared<Skeleton>();
        sk->text_hash = query::fnv1a(source);
        detail::Scanner(source, *sk).run();
        return sk;
    }

    [[nodiscard]] inline std::vector<ByteRange> identifier_occurrences(
        std::string_view source,
        std::string_view name
    )
    {
        Skeleton scratch;
        return detail::Scanner(source, scratch).identifiers(name);
    }

    [[nodiscard]] inline bool is_identifier(std::string_view s)
    {
        if (s.empty())
        {
            return false;
        }
        Skeleton scratch;
        return detail::Scanner(s, scratch).single_identifier();
    }

}  // namespace cppls::skeleton
