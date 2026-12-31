// P3951R2 experimental adapter. The dispatcher requires exactly one token per
// consumed source span. A complete t-string is a physical envelope; expansion
// into the proposal-inspired meta-token stream is a separate, explicit step.
export module light.lexer.rules.template_string;
import std;
import light.lexer.types;
import light.lexer.rules.common;
import light.lexer.rules.unicode;
import light.lexer.rules.trivia;
import light.lexer.rules.identifier;
import light.lexer.rules.number;
import light.lexer.rules.literal;
import light.lexer.rules.operators;

export namespace light::lexer
{
    namespace rules_detail
    {
        struct Piece
        {
            TT          type;
            std::size_t offset, length;
            TokenValue  value{};
        };

        using Pieces = std::vector<Piece>;

        inline void append_pieces(Pieces& a, Pieces&& b)
        {
            a.insert(
                a.end(),
                std::make_move_iterator(b.begin()),
                std::make_move_iterator(b.end())
            );
        }

        constexpr bool trivia_type(TT t) noexcept
        {
            return t == TT::Whitespace || t == TT::NewLine
                   || t == TT::LineComment || t == TT::BlockComment;
        }

        inline std::string_view trim(std::string_view s)
        {
            while (!s.empty() && horizontal(s.front()))
            {
                s.remove_prefix(1);
            }
            while (!s.empty() && horizontal(s.back()))
            {
                s.remove_suffix(1);
            }
            return s;
        }

        inline Scan ordinary_scan(
            std::string_view        s,
            LexerRuleOptions const& opts,
            bool                    build
        )
        {
            LightLexerContext c{s, 0, 0, {}};
            Scan              best;
            auto              probe = [&](auto const& rule)
            {
                if (rule.starts(c))
                {
                    auto r = rule.scan(c, build);
                    if (r.length > best.length)
                    {
                        best = std::move(r);
                    }
                }
            };
            probe(NewLineRule{opts});
            probe(LineCommentRule{opts});
            probe(BlockCommentRule{opts});
            // BOM is only legal at translation-unit start, not an expression
            // start.
            if (!s.starts_with("\xEF\xBB\xBF"))
            {
                probe(WhitespaceRule{opts});
            }
            probe(RawStringLiteralRule{opts});
            probe(StringLiteralRule{opts});
            probe(CharacterLiteralRule{opts});
            probe(NumericLiteralRule{opts});
            probe(IdentifierRule{opts});
            probe(OperatorRule{opts});
            probe(InvalidCharacterRule{opts});
            return best;
        }

        class TemplateScanner
        {
          public:

            TemplateScanner(
                std::string_view        input,
                LexerRuleOptions const& opts,
                bool                    build
            )
                : s(input)
                , options(opts)
                , materialize(build)
            {}

            struct Result
            {
                Scan   scan;
                Pieces pieces;
            };

            Result run()
            {
                Pieces pieces;
                if (!parse_template(pieces, 0))
                {
                    result.diagnostic(Code::ExperimentalInvalidInterpolation);
                    // Recover at the physical line boundary, not past it. A
                    // failed nested string can already have consumed the
                    // remainder of the line.
                    while (p < s.size() && !newline(s[p]))
                    {
                        ++p;
                    }
                }
                result.length = std::max<std::size_t>(2, p);
                result.type   = TT::ExperimentalTemplateStringBegin;
                return {std::move(result), std::move(pieces)};
            }

          private:

            std::string_view        s;
            LexerRuleOptions const& options;
            bool                    materialize;
            std::size_t             p = 0;
            Scan                    result{};

            [[nodiscard]] bool depth_ok(unsigned depth) const noexcept
            {
                return depth < options.max_interpolation_depth && depth < 256;
            }

            void absorb(Scan const& q)
            {
                if (q.code != Code::Unknown)
                {
                    result.diagnostic(q.code, q.arg0, q.arg1, q.promote);
                }
            }

            void put(
                Pieces&     out,
                TT          t,
                std::size_t start,
                std::size_t n     = 0,
                TokenValue  value = {}
            )
            {
                if (materialize)
                {
                    out.push_back({t, start, n, std::move(value)});
                }
            }

            bool text_character(std::string& value)
            {
                if (p >= s.size() || newline(s[p]))
                {
                    return false;
                }
                if (s[p] == '\\')
                {
                    auto e = read_escape(s, p, options);
                    p += e.length;
                    if (e.code != Code::Unknown)
                    {
                        result.diagnostic(e.code, e.arg);
                        return false;
                    }
                    if (e.numeric)
                    {
                        if (e.value > 255)
                        {
                            result.diagnostic(Code::LexerEscapeOutOfRange);
                            return false;
                        }
                        if (materialize)
                        {
                            value += static_cast<char>(e.value);
                        }
                    }
                    else if (materialize)
                    {
                        append_utf8(value, e.value);
                    }
                    return true;
                }
                auto c = decode(s, p);
                p += c.length;
                if (!c.valid)
                {
                    result.diagnostic(Code::LexerInvalidUtf8);
                    return false;
                }
                if (options.warn_bidi_controls && bidi_control(c.value))
                {
                    result.diagnostic(Code::LexerBidirectionalControl);
                }
                if (materialize)
                {
                    append_utf8(value, c.value);
                }
                return true;
            }

            bool parse_template(Pieces& out, unsigned depth)
            {
                if (!depth_ok(depth) || !s.substr(p).starts_with("t\""))
                {
                    return false;
                }
                auto const begin = p;
                p += 2;
                put(out, TT::ExperimentalTemplateStringBegin, begin, 2);
                std::string text;
                std::size_t text_start = p;
                while (p < s.size() && !newline(s[p]))
                {
                    if (s[p] == '"')
                    {
                        put(out,
                            TT::StringLiteral,
                            text_start,
                            p - text_start,
                            std::move(text));
                        auto close = p++;
                        auto id =
                            scan_identifier(s.substr(p), options, materialize);
                        if (id.length)
                        {
                            if (id.code != Code::Unknown)
                            {
                                result.diagnostic(id.code, id.argument);
                            }
                            p += id.length;
                        }
                        // The end marker carries the optional UDL suffix as its
                        // value.
                        put(out,
                            TT::ExperimentalTemplateStringEnd,
                            close,
                            p - close,
                            id.length ? TokenValue{std::move(id.decoded)}
                                      : TokenValue{});
                        return true;
                    }
                    if (s.substr(p).starts_with("{{")
                        || s.substr(p).starts_with("}}"))
                    {
                        if (materialize)
                        {
                            text += s[p];
                        }
                        p += 2;
                        continue;
                    }
                    if (s[p] == '}')
                    {
                        return false;
                    }
                    if (s[p] == '{')
                    {
                        auto        field_start = p++;
                        Pieces      field;
                        std::string debug;
                        if (!parse_field(field, debug, field_start, depth + 1))
                        {
                            return false;
                        }
                        if (materialize)
                        {
                            text += debug;
                        }
                        put(out,
                            TT::StringLiteral,
                            text_start,
                            field_start - text_start,
                            std::move(text));
                        append_pieces(out, std::move(field));
                        text       = {};
                        text_start = p;
                        continue;
                    }
                    if (!text_character(text))
                    {
                        return false;
                    }
                }
                return false;
            }

            struct Expression
            {
                std::size_t start = 0, end = 0;
                Pieces      tokens;
                bool        any = false;
                std::string name, debug;
            };

            bool parse_expression(Expression& expr, unsigned depth)
            {
                if (!depth_ok(depth))
                {
                    return false;
                }
                expr.start = p;
                std::vector<TT> stack;
                bool last_decltype_paren = false, after_paren = false;
                bool current_paren_decltype = false;
                std::string_view previous;
                TT               last_significant = TT::Invalid;
                std::size_t      last_offset = p, last_piece = 0;
                while (p < s.size() && !newline(s[p]))
                {
                    auto tail = s.substr(p);
                    if (stack.empty())
                    {
                        if (tail[0] == '}' || tail[0] == ';')
                        {
                            break;
                        }
                        if (tail[0] == ':'
                            && (!tail.starts_with("::")
                                || (after_paren && !last_decltype_paren)))
                        {
                            break;
                        }
                    }
                    if (tail.starts_with("t\""))
                    {
                        if (!parse_template(expr.tokens, depth + 1))
                        {
                            return false;
                        }
                        expr.any         = true;
                        last_significant = TT::ExperimentalTemplateStringEnd;
                        after_paren      = false;
                        previous         = {};
                        continue;
                    }
                    auto q = ordinary_scan(tail, options, materialize);
                    if (!q.length)
                    {
                        return false;
                    }
                    absorb(q);
                    if (q.bad())
                    {
                        return false;
                    }
                    auto t   = q.type;
                    auto raw = tail.substr(0, q.length);
                    if (t == TT::NewLine || t == TT::LineComment
                        || raw.find_first_of("\r\n") != std::string_view::npos)
                    {
                        return false;
                    }
                    if (trivia_type(t))
                    {
                        put(expr.tokens, t, p, q.length, std::move(q.value));
                        p += q.length;
                        continue;
                    }
                    expr.any         = true;
                    last_significant = t;
                    last_offset      = p;
                    last_piece       = expr.tokens.size();
                    after_paren      = false;
                    if (t == TT::ExperimentalBacktick)
                    {
                        if (!stack.empty() && stack.back() == t)
                        {
                            stack.pop_back();
                        }
                        else
                        {
                            stack.push_back(t);
                        }
                        if (stack.size() > 4096)
                        {
                            return false;
                        }
                    }
                    else if (
                        t == TT::LeftParen || t == TT::LeftBracket
                        || t == TT::LeftBrace || t == TT::SpliceBegin
                    )
                    {
                        if (stack.empty())
                        {
                            current_paren_decltype =
                                t == TT::LeftParen && previous == "decltype";
                        }
                        stack.push_back(t);
                        if (stack.size() > 4096)
                        {
                            return false;
                        }
                    }
                    else if (
                        t == TT::RightParen || t == TT::RightBracket
                        || t == TT::RightBrace || t == TT::SpliceEnd
                    )
                    {
                        const TT want = t == TT::RightParen ? TT::LeftParen
                                        : t == TT::RightBracket
                                            ? TT::LeftBracket
                                        : t == TT::RightBrace ? TT::LeftBrace
                                                              : TT::SpliceBegin;
                        if (stack.empty() || stack.back() != want)
                        {
                            return false;
                        }
                        stack.pop_back();
                        if (stack.empty() && t == TT::RightParen)
                        {
                            after_paren         = true;
                            last_decltype_paren = current_paren_decltype;
                        }
                    }
                    put(expr.tokens, t, p, q.length, std::move(q.value));
                    p += q.length;
                    previous = raw;
                }
                if (!stack.empty())
                {
                    return false;
                }
                expr.end = p;
                if (last_significant == TT::Assign)
                {
                    if (materialize)
                    {
                        expr.debug =
                            std::string(s.substr(expr.start, p - expr.start));
                        expr.tokens.resize(last_piece);
                    }
                    expr.end = last_offset;
                    expr.any =
                        !trim(s.substr(expr.start, expr.end - expr.start))
                             .empty();
                }
                if (materialize)
                {
                    expr.name = std::string(
                        trim(s.substr(expr.start, expr.end - expr.start))
                    );
                }
                return true;
            }

            bool custom_name(Expression& e)
            {
                if (at(s, p) != ';')
                {
                    return true;
                }
                ++p;
                while (p < s.size() && horizontal(s[p]))
                {
                    ++p;
                }
                auto h = literal_head(s.substr(p));
                if (!h.size || h.quote != '"'
                    || h.encoding != Encoding::Ordinary)
                {
                    return false;
                }
                auto q = scan_literal(s.substr(p), options, materialize);
                absorb(q);
                if (q.bad() || q.type == TT::UserDefinedStringLiteral)
                {
                    return false;
                }
                if (materialize)
                {
                    auto v = std::get_if<std::string>(&q.value);
                    if (!v)
                    {
                        return false;
                    }
                    e.name = *v;
                }
                p += q.length;
                while (p < s.size() && horizontal(s[p]))
                {
                    ++p;
                }
                return true;
            }

            // Read format text, preserving nested empty fields and flattening
            // nested expressions. Format semantics are intentionally
            // type-agnostic.
            bool format_spec(
                std::string&             format,
                std::vector<Expression>& expressions,
                unsigned                 depth
            )
            {
                if (!depth_ok(depth))
                {
                    return false;
                }
                while (p < s.size() && !newline(s[p]))
                {
                    if (s[p] == '}')
                    {
                        return true;
                    }
                    if (s[p] == '"')
                    {
                        return false;
                    }
                    if (s[p] == '{')
                    {
                        ++p;
                        Expression e;
                        if (!parse_expression(e, depth + 1))
                        {
                            return false;
                        }
                        if (e.any && !custom_name(e))
                        {
                            return false;
                        }
                        if (materialize)
                        {
                            format += '{';
                        }
                        if (e.any)
                        {
                            expressions.push_back(std::move(e));
                        }
                        if (at(s, p) == ':')
                        {
                            if (materialize)
                            {
                                format += ':';
                            }
                            ++p;
                            if (!format_spec(format, expressions, depth + 1))
                            {
                                return false;
                            }
                        }
                        if (at(s, p) != '}')
                        {
                            return false;
                        }
                        ++p;
                        if (materialize)
                        {
                            format += '}';
                        }
                        continue;
                    }
                    if (!text_character(format))
                    {
                        return false;
                    }
                }
                return false;
            }

            bool parse_field(
                Pieces&      out,
                std::string& debug,
                std::size_t  start,
                unsigned     depth
            )
            {
                if (!depth_ok(depth))
                {
                    return false;
                }
                Expression main;
                if (!parse_expression(main, depth + 1) || !main.any
                    || !custom_name(main))
                {
                    return false;
                }
                debug                          = std::move(main.debug);
                std::string             format = "{";
                std::vector<Expression> expressions;
                expressions.push_back(std::move(main));
                if (at(s, p) == ':')
                {
                    ++p;
                    if (materialize)
                    {
                        format += ':';
                    }
                    if (!format_spec(format, expressions, depth + 1))
                    {
                        return false;
                    }
                }
                if (at(s, p) != '}')
                {
                    return false;
                }
                auto end = p++;
                if (materialize)
                {
                    format += '}';
                }
                put(out,
                    TT::ExperimentalTemplateStringInterpolationBegin,
                    start,
                    1);
                // Synthetic metadata tokens have zero physical length, value
                // carries decoded text. Consumers must not reconstitute source
                // from expanded stream.
                put(out, TT::StringLiteral, start, 0, std::move(format));
                put(out, TT::Comma, start);
                put(out,
                    TT::StringLiteral,
                    expressions.front().start,
                    0,
                    expressions.front().name);
                for (auto& e : expressions)
                {
                    put(out,
                        TT::ExperimentalTemplateStringExpressionBegin,
                        e.start);
                    append_pieces(out, std::move(e.tokens));
                    put(out,
                        TT::ExperimentalTemplateStringExpressionEnd,
                        e.end);
                }
                put(out,
                    TT::ExperimentalTemplateStringInterpolationEnd,
                    end,
                    1);
                return true;
            }
        };

        inline std::uint64_t offset_position(
            std::uint64_t    packed,
            std::string_view source,
            std::size_t      offset
        )
        {
            auto           row = static_cast<std::uint32_t>(packed),
                           col = static_cast<std::uint32_t>(packed >> 32);
            constexpr auto max = std::numeric_limits<std::uint32_t>::max();
            for (std::size_t i = 0; i < offset; ++i)
            {
                char c = source[i];
                if (c == '\r'
                    || (c == '\n' && (i == 0 || source[i - 1] != '\r')))
                {
                    if (row == max)
                    {
                        throw std::overflow_error("row overflow");
                    }
                    ++row;
                    col = 1;
                }
                else if (c != '\n')
                {
                    if (col == max)
                    {
                        throw std::overflow_error("column overflow");
                    }
                    ++col;
                }
            }
            return row | (static_cast<std::uint64_t>(col) << 32);
        }
    }  // namespace rules_detail

    class TemplateStringRule final
        : public rules_detail::RuleBase<TemplateStringRule>
    {
      public:

        using RuleBase::RuleBase;

        bool starts(LightLexerContext const& ctx) const noexcept
        {
            return options_.template_strings
                   && rules_detail::remaining(ctx).starts_with("t\"");
        }

        rules_detail::Scan scan(LightLexerContext const& ctx, bool) const
        {
            // The envelope alone enters the original dispatcher; expansion is
            // materialized only by ExpandTemplateString. Still validate all
            // syntax.
            auto parsed = rules_detail::TemplateScanner(
                              rules_detail::remaining(ctx),
                              options_,
                              true
            )
                              .run();
            return std::move(parsed.scan);
        }
    };

    [[nodiscard]] inline std::vector<Token> ExpandTemplateString(
        Token const&     envelope,
        LexerRuleOptions opts                       = {},
        bool             preserve_expression_trivia = false
    )
    {
        using namespace rules_detail;
        if (envelope.type != TT::ExperimentalTemplateStringBegin
            || !envelope.lexeme.starts_with("t\""))
        {
            throw std::invalid_argument("not a template string envelope");
        }
        opts.template_strings = true;
        auto parsed = TemplateScanner(envelope.lexeme, opts, true).run();
        if (parsed.scan.bad() || parsed.scan.length != envelope.lexeme.size())
        {
            throw std::invalid_argument("invalid template string envelope");
        }
        std::vector<Token> out;
        out.reserve(parsed.pieces.size());
        // Template strings are single-line. Positions are UTF-8 byte offsets;
        // synthetic metadata shares the position of its enclosing source field.
        for (auto& x : parsed.pieces)
        {
            if (!preserve_expression_trivia && trivia_type(x.type))
            {
                continue;
            }
            auto const col = static_cast<std::uint32_t>(envelope.pos >> 32);
            if (x.offset > std::numeric_limits<std::uint32_t>::max() - col)
            {
                throw std::overflow_error("column overflow");
            }
            auto const pos =
                static_cast<std::uint32_t>(envelope.pos)
                | (static_cast<std::uint64_t>(col + x.offset) << 32);
            out.push_back(
                {x.type,
                 envelope.lexeme.substr(x.offset, x.length),
                 std::move(x.value),
                 pos}
            );
        }
        return out;
    }
}  // namespace light::lexer
