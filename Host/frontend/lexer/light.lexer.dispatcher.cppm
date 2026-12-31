/*
    Модуль диспетчеризации правил лексического анализа Light.
    Правила определяются вне этого модуля. Препроцессор отсутствует.
*/

export module light.lexer.dispatcher;

import std;
import light.lexer.types;
import light.diagnostics.broker;

export namespace light::lexer
{

    // Правила с исходным интерфейсом handle/process не требуют изменений.
    // Дополнительный контракт для разрешения пересекающихся правил:
    // match_length() — точная длина совпадения в байтах, 0 — нет совпадения.
    // Метод не должен менять состояние правила и иметь внешние side effects.
    template <class T>
    concept LightLexerMeasuredRule =
        LightLexerRule<T>
        && requires(T const& rule, LightLexerContext const& ctx) {
               {
                   rule.match_length(ctx)
               } -> std::same_as<std::uint64_t>;
           };

    enum class LexerRuleResolution : std::uint8_t
    {
        Auto,     // MaximalMunch, если ВСЕ правила измеряемые; иначе Ordered.
        Ordered,  // Первое успешно применённое правило в порядке Rules...
        MaximalMunch  // Самое длинное совпадение; при равенстве — порядок
                      // Rules...
    };

    struct LexerOptions
    {
        LexerRuleResolution   resolution      = LexerRuleResolution::Auto;
        bool                  preserve_trivia = false;
        diagnostics::Language language        = diagnostics::Language::English;
        std::string           filename;
        std::uint64_t         document_version    = 0;
        std::uint64_t         compilation_id      = 0;
        std::uint64_t         translation_unit_id = 0;
        std::uint64_t         producer_id         = 0;
        // nullptr: глобальный брокер. Иначе брокер должен пережить генератор.
        diagnostics::DiagnosticMessageBroker const* broker = nullptr;
    };

    // Контракт применения правила:
    //   handle(ctx)     — чистый предикат на копии контекста;
    //   process(ctx)    — изменяет current_pos (абсолютный UTF-8 byte offset),
    //                     при необходимости msg, возвращает optional<Token>.
    //   token + progress    : выдать токен;
    //   nullopt + progress  : пропустить лексему (или выдать Invalid при
    //   ошибке); nullopt + no progress + Unknown: мягкий отказ (только
    //   Ordered); nullopt + no progress + Error  : восстановление на одном
    //   символе;
    //                                     в MaximalMunch длина обязана
    //                                     совпасть.
    //   token + no progress : нарушение контракта.
    // Диспетчер владеет координатами pos_rc и Token::pos. Старт (1,1),
    // row — младшие 32 бита, col — старшие 32; столбцы в UTF-8 байтах.
    // CRLF считается одним переводом строки даже на границе двух правил.
    // Правило не меняет source, не выдаёт EOF и не выполняет доставку msg само.
    // Отклонённые правила не должны менять своё состояние и внешний мир.
    // Для lossless-режима правила trivia возвращают токены, а не nullopt.
    template <LightLexerRule... Rules>
    class Lexer final
    {
      public:

        static constexpr bool kSupportsMaximalMunch =
            (LightLexerMeasuredRule<Rules> && ...);

        Lexer() noexcept(
            (std::is_nothrow_default_constructible_v<Rules> && ...)
        )
            requires(std::default_initializable<Rules> && ...)
        = default;

        explicit Lexer(LexerOptions options)
            requires(std::default_initializable<Rules> && ...)
            : m_options(std::move(options))
        {
            ValidateOptions();
        }

        explicit Lexer(std::tuple<Rules...> rules, LexerOptions options = {})
            requires(std::move_constructible<Rules> && ...)
            : m_rules(std::move(rules))
            , m_options(std::move(options))
        {
            ValidateOptions();
        }

        ~Lexer() noexcept = default;

        Lexer(Lexer const&)            = delete;
        Lexer& operator=(Lexer const&) = delete;
        Lexer(Lexer&&)                 = delete;
        Lexer& operator=(Lexer&&)      = delete;

        [[nodiscard]] constexpr LexerRuleResolution resolution() const noexcept
        {
            if (m_options.resolution == LexerRuleResolution::Auto)
            {
                return kSupportsMaximalMunch ? LexerRuleResolution::MaximalMunch
                                             : LexerRuleResolution::Ordered;
            }
            return m_options.resolution;
        }

        // Borrowed source: input и Lexer должны пережить весь генератор,
        // включая его уничтожение. Один активный генератор на экземпляр.
        // Для временной/владеющей строки используйте process_owned().
        [[nodiscard]] std::generator<Token> process(std::string_view input) &
        {
            ActiveGuard       active(m_active);
            LightLexerContext ctx{input, 0, PackPosition(1, 1), EmptyMessage()};

            while (ctx.current_pos < input.size())
            {
                std::optional<Token> token;
                bool                 applied = false;

                if constexpr (kSupportsMaximalMunch)
                {
                    if (resolution() == LexerRuleResolution::MaximalMunch)
                    {
                        applied = ResolveLongest(ctx, token);
                    }
                    else
                    {
                        applied = ResolveOrdered(ctx, token);
                    }
                }
                else
                {
                    applied = ResolveOrdered(ctx, token);
                }

                // Гарантированный прогресс, даже если ни одно правило не
                // подошло.
                if (!applied)
                {
                    token = Recover(ctx);
                }

                if (token
                    && (m_options.preserve_trivia || !IsTrivia(token->type)))
                {
                    co_yield std::move(*token);
                }
            }

            // EOF создаётся только диспетчером и только при нормальном
            // завершении.
            co_yield Token{
                TokenType::EndOfFile,
                {},
                std::monostate{},
                ctx.pos_rc
            };
        }

        std::generator<Token> process(std::string_view) && = delete;

        // Копия/перемещение входа в coroutine frame. Lexer всё равно должен
        // жить.
        [[nodiscard]] std::generator<Token> process_owned(std::string input) &
        {
            auto stream = process(input);
            for (auto&& token : stream)
            {
                co_yield std::move(token);
            }
        }

        std::generator<Token> process_owned(std::string) && = delete;

      private:

        using Message  = diagnostics::DiagnosticEngineMessageProps;
        using Code     = diagnostics::ErrorCode;
        using Severity = diagnostics::Severity;

        // Не удерживает mutex во время co_yield и освобождается при исключении
        // или уничтожении приостановленного генератора. Не делает сам Lexer
        // пригодным для уничтожения одновременно с активной компиляцией.
        struct ActiveGuard
        {
            std::atomic_flag& flag;

            explicit ActiveGuard(std::atomic_flag& f)
                : flag(f)
            {
                if (flag.test_and_set(std::memory_order_acquire))
                {
                    throw std::logic_error(
                        "Light: lexer already has an active token stream"
                    );
                }
            }

            ~ActiveGuard() noexcept
            {
                flag.clear(std::memory_order_release);
            }

            ActiveGuard(ActiveGuard const&)            = delete;
            ActiveGuard& operator=(ActiveGuard const&) = delete;
        };

        std::tuple<Rules...> m_rules;
        LexerOptions         m_options{};
        std::atomic_flag     m_active{};

        void ValidateOptions() const
        {
            switch (m_options.resolution)
            {
                case LexerRuleResolution::Auto:
                case LexerRuleResolution::Ordered:
                    break;
                case LexerRuleResolution::MaximalMunch:
                    if constexpr (!kSupportsMaximalMunch)
                    {
                        throw std::invalid_argument(
                            "Light: maximal munch requires match_length on "
                            "every rule"
                        );
                    }
                    break;
                default:
                    throw std::invalid_argument(
                        "Light: invalid lexer resolution mode"
                    );
            }
            if (m_options.language != diagnostics::Language::English
                && m_options.language != diagnostics::Language::Russian)
            {
                throw std::invalid_argument(
                    "Light: invalid diagnostic language"
                );
            }
        }

        [[nodiscard]] constexpr Message EmptyMessage() const noexcept
        {
            Message msg{};
            msg.lang_id = m_options.language;
            return msg;
        }

        [[nodiscard]] static constexpr std::uint64_t PackPosition(
            std::uint32_t row,
            std::uint32_t col
        ) noexcept
        {
            return static_cast<std::uint64_t>(row)
                   | (static_cast<std::uint64_t>(col) << 32);
        }

        [[nodiscard]] static constexpr std::uint32_t Row(
            std::uint64_t pos
        ) noexcept
        {
            return static_cast<std::uint32_t>(pos);
        }

        [[nodiscard]] static constexpr std::uint32_t Column(
            std::uint64_t pos
        ) noexcept
        {
            return static_cast<std::uint32_t>(pos >> 32);
        }

        [[nodiscard]] static constexpr bool IsTrivia(TokenType type) noexcept
        {
            return type == TokenType::Whitespace || type == TokenType::NewLine
                   || type == TokenType::LineComment
                   || type == TokenType::BlockComment;
        }

        [[nodiscard]] static std::uint64_t AdvancePosition(
            LightLexerContext const& start,
            std::uint64_t            end
        )
        {
            auto           row = Row(start.pos_rc);
            auto           col = Column(start.pos_rc);
            constexpr auto max = std::numeric_limits<std::uint32_t>::max();

            for (auto i = start.current_pos; i < end; ++i)
            {
                char const ch = start.source[i];
                if (ch == '\r'
                    || (ch == '\n' && (i == 0 || start.source[i - 1] != '\r')))
                {
                    if (row == max)
                    {
                        throw std::overflow_error("Light: source row overflow");
                    }
                    ++row;
                    col = 1;
                }
                else if (ch != '\n')
                {
                    if (col == max)
                    {
                        throw std::overflow_error(
                            "Light: source column overflow"
                        );
                    }
                    ++col;
                }
            }
            return PackPosition(row, col);
        }

        // UTF-8 recovery: consume one complete well-formed scalar, one invalid
        // byte, or a CRLF pair. This is recovery, NOT a substitute for a rule's
        // own Unicode validation / identifier policy / literal scanner.
        struct RecoveryUnit
        {
            std::uint64_t size;
            bool          valid_utf8;
        };

        [[nodiscard]] static constexpr RecoveryUnit GetRecoveryUnit(
            std::string_view text
        ) noexcept
        {
            if (text.empty())
            {
                return {0, true};
            }
            auto const b0 = static_cast<unsigned char>(text[0]);
            if (b0 < 0x80)
            {
                return {
                    b0 == '\r' && text.size() > 1 && text[1] == '\n' ? 2u : 1u,
                    true
                };
            }

            std::size_t const n = b0 >= 0xC2 && b0 <= 0xDF   ? 2
                                  : b0 >= 0xE0 && b0 <= 0xEF ? 3
                                  : b0 >= 0xF0 && b0 <= 0xF4 ? 4
                                                             : 0;
            if (!n || text.size() < n)
            {
                return {1, false};
            }
            for (std::size_t i = 1; i < n; ++i)
            {
                auto const b = static_cast<unsigned char>(text[i]);
                if ((b & 0xC0) != 0x80)
                {
                    return {1, false};
                }
                if (i == 1
                    && ((b0 == 0xE0 && b < 0xA0) || (b0 == 0xED && b > 0x9F)
                        || (b0 == 0xF0 && b < 0x90)
                        || (b0 == 0xF4 && b > 0x8F)))
                {
                    return {1, false};
                }
            }
            return {n, true};
        }

        // Ограниченный фрагмент для диагностик; полный текст остаётся в Token.
        [[nodiscard]] static std::string Preview(std::string_view text)
        {
            // Результат всегда валидный UTF-8: некорректные байты
            // экранируются как hex-escape (XNN), лимит применяется после
            // экранирования. Token::lexeme не затрагивается
            // (lossless-контракт).
            constexpr std::size_t limit = 256;
            constexpr char        hex[] = "0123456789ABCDEF";
            std::string           result;
            std::size_t           i = 0;
            while (i < text.size())
            {
                auto const        unit = GetRecoveryUnit(text.substr(i));
                std::size_t const add  = unit.valid_utf8 ? unit.size : 4;
                if (result.size() + add > limit)
                {
                    result += "...";
                    return result;
                }
                if (unit.valid_utf8)
                {
                    result.append(text.substr(i, unit.size));
                }
                else
                {
                    auto const b = static_cast<unsigned char>(text[i]);
                    result += "\\x";
                    result += hex[b >> 4];
                    result += hex[b & 15];
                }
                i += unit.size;
            }
            return result;
        }

        void Deliver(
            Message                  msg,
            LightLexerContext const& start,
            LightLexerContext const& end,
            std::vector<std::string> args
        ) const
        {
            diagnostics::DiagnosticsEngineRequest req{};
            msg.lang_id       = m_options.language;
            req.msg           = msg;
            req.position      = start.current_pos;
            req.filename      = m_options.filename;
            req.context       = Preview(start.source.substr(
                start.current_pos,
                end.current_pos - start.current_pos
            ));
            req.arguments     = std::move(args);
            req.primary_range = {
                .filename         = m_options.filename,
                .begin            = start.current_pos,
                .end              = end.current_pos,
                .line             = Row(start.pos_rc),
                .column           = Column(start.pos_rc),
                .end_line         = Row(end.pos_rc),
                .end_column       = Column(end.pos_rc),
                .document_version = m_options.document_version
            };
            req.compilation_id      = m_options.compilation_id;
            req.translation_unit_id = m_options.translation_unit_id;
            req.producer_id         = m_options.producer_id;

            auto const& broker =
                m_options.broker
                    ? *m_options.broker
                    : diagnostics::DiagnosticMessageBroker::Instance();
            // Брокер асинхронный, но на редком пути диагностики ждём ACK:
            // rejected / failed Delivery не теряется при раннем выходе из
            // generator.
            if (!broker.Delivery(std::move(req)).get())
            {
                throw std::runtime_error(
                    "Light: lexer diagnostic delivery failed"
                );
            }
        }

        [[noreturn]] void Invariant(
            LightLexerContext const& ctx,
            std::string_view         why
        ) const
        {
            Deliver(
                Message::InternalInvariantViolation(m_options.language),
                ctx,
                ctx,
                {std::string(why)}
            );
            throw std::logic_error(std::string(why));
        }

        template <class Rule>
        [[nodiscard]] static bool Handles(
            Rule const&              rule,
            LightLexerContext const& ctx
        )
        {
            auto probe = ctx;  // handle() принимает mutable ctx; изменения не
                               // коммитятся.
            return rule.handle(probe);
        }

        // Опциональный hook правила для точных параметров диагностик:
        // vector<string> diagnostic_arguments(const LightLexerContext& after,
        //                                     string_view consumed) const;
        // Для 0 аргументов hook не нужен; для одного без hook берётся лексема.
        // Для нескольких аргументов (напр. invalid digit + base) hook
        // обязателен.
        template <class Rule>
        [[nodiscard]] std::vector<std::string> DiagnosticArguments(
            Rule const&              rule,
            LightLexerContext const& start,
            LightLexerContext const& after,
            std::string_view         consumed
        ) const
        {
            auto const* desc = diagnostics::FindDescriptor(after.msg.e_code);
            if (!desc)
            {
                Invariant(
                    start,
                    "Light: rule returned an unknown diagnostic code"
                );
            }
            if (desc->argument_count == 0)
            {
                return {};
            }
            if constexpr (requires {
                              {
                                  rule.diagnostic_arguments(after, consumed)
                              } -> std::same_as<std::vector<std::string>>;
                          })
            {
                auto args = rule.diagnostic_arguments(after, consumed);
                if (args.size() != desc->argument_count)
                {
                    Invariant(
                        start,
                        "Light: rule returned an incorrect diagnostic argument "
                        "count"
                    );
                }
                return args;
            }
            else
            {
                if (desc->argument_count == 1)
                {
                    return {Preview(consumed)};
                }
                Invariant(
                    start,
                    "Light: rule needs diagnostic_arguments() for this "
                    "diagnostic"
                );
            }
        }

        template <class Rule>
        bool Apply(
            Rule&                 rule,
            LightLexerContext&    ctx,
            std::optional<Token>& output,
            std::uint64_t         expected_length = 0
        ) const
        {
            auto trial = ctx;
            trial.msg  = EmptyMessage();
            auto token = rule.process(
                trial
            );  // Only the selected rule in maximal-munch mode.

            if (trial.source.data() != ctx.source.data()
                || trial.source.size() != ctx.source.size())
            {
                Invariant(ctx, "Light: rule modified the input source view");
            }
            if (trial.current_pos < ctx.current_pos
                || trial.current_pos > ctx.source.size())
            {
                Invariant(
                    ctx,
                    "Light: rule moved the cursor outside the valid range"
                );
            }
            if (token && token->type == TokenType::EndOfFile)
            {
                Invariant(ctx, "Light: rules must not emit EndOfFile");
            }
            if (token && !IsKnownTokenType(token->type))
            {
                Invariant(ctx, "Light: rule emitted an unregistered TokenType");
            }

            auto length = trial.current_pos - ctx.current_pos;
            if (expected_length && length != expected_length)
            {
                Invariant(
                    ctx,
                    "Light: process() consumed a different length than "
                    "match_length()"
                );
            }

            bool const has_diagnostic = trial.msg.e_code != Code::Unknown;
            if (!length)
            {
                if (token)
                {
                    Invariant(
                        ctx,
                        "Light: rule emitted a token without advancing the "
                        "cursor"
                    );
                }
                if (!has_diagnostic)
                {
                    return false;  // мягкий отказ, исходный ctx не изменён
                }
                if (!diagnostics::IsError(trial.msg.m_sev))
                {
                    Invariant(
                        ctx,
                        "Light: non-error diagnostic without cursor progress"
                    );
                }
                length =
                    GetRecoveryUnit(ctx.source.substr(ctx.current_pos)).size;
                trial.current_pos = ctx.current_pos + length;
            }

            auto const consumed = ctx.source.substr(ctx.current_pos, length);
            trial.pos_rc        = AdvancePosition(ctx, trial.current_pos);
            bool const invalid  = token && token->type == TokenType::Invalid;
            bool       report   = has_diagnostic;
            if (invalid && !has_diagnostic)
            {
                trial.msg = Message::LexerUnexpectedToken(m_options.language);
                report    = true;
            }
            if (token && !invalid && has_diagnostic
                && diagnostics::IsError(trial.msg.m_sev))
            {
                // Ошибка правила делает токен непригодным: потребители потока,
                // смотрящие только на тип, не должны принять его за валидный.
                token->type = TokenType::Invalid;
            }
            if (invalid && !diagnostics::IsError(trial.msg.m_sev))
            {
                Invariant(
                    ctx,
                    "Light: Invalid token requires an error diagnostic"
                );
            }

            if (token)
            {
                if (token->lexeme.empty())
                {
                    token->lexeme.assign(consumed);
                }
                else if (token->lexeme != consumed)
                {
                    Invariant(
                        ctx,
                        "Light: token lexeme differs from the consumed source"
                    );
                }
                token->pos = ctx.pos_rc;
            }
            else if (report && diagnostics::IsError(trial.msg.m_sev))
            {
                token.emplace(
                    Token{
                        TokenType::Invalid,
                        std::string(consumed),
                        std::monostate{},
                        ctx.pos_rc
                    }
                );
            }

            if (report)
            {
                if (invalid && !has_diagnostic)
                {
                    Deliver(trial.msg, ctx, trial, {Preview(consumed)});
                }
                else
                {
                    Deliver(
                        trial.msg,
                        ctx,
                        trial,
                        DiagnosticArguments(
                            std::as_const(rule),
                            ctx,
                            trial,
                            consumed
                        )
                    );
                }
                if (trial.msg.m_sev == Severity::Fatal)
                {
                    throw std::runtime_error("Light: fatal lexer diagnostic");
                }
            }

            ctx.current_pos = trial.current_pos;
            ctx.pos_rc      = trial.pos_rc;
            ctx.msg         = EmptyMessage();
            output          = std::move(token);
            return true;
        }

        // Compile-time tuple expansion; no virtual dispatch, RTTI or rule list
        // allocation. Short-circuit stops once a rule actually commits input.
        bool ResolveOrdered(
            LightLexerContext&    ctx,
            std::optional<Token>& output
        )
        {
            return std::apply(
                [&](auto&... rule)
                {
                    return (
                        (Handles(std::as_const(rule), ctx)
                         && Apply(rule, ctx, output))
                        || ...
                    );
                },
                m_rules
            );
        }

        bool ResolveLongest(
            LightLexerContext&    ctx,
            std::optional<Token>& output
        )
            requires kSupportsMaximalMunch
        {
            std::size_t   selected = sizeof...(Rules);
            std::uint64_t best     = 0;
            std::size_t   index    = 0;

            auto probe = [&](auto const& rule)
            {
                auto const i = index++;
                if (!Handles(rule, ctx))
                {
                    return;
                }
                auto const length = rule.match_length(std::as_const(ctx));
                if (length > ctx.source.size() - ctx.current_pos)
                {
                    Invariant(
                        ctx,
                        "Light: match_length() exceeds remaining source"
                    );
                }
                if (length > best)
                {  // strict > preserves tuple order for ties
                    best     = length;
                    selected = i;
                }
            };
            std::apply(
                [&](auto const&... rule)
                {
                    (probe(rule), ...);
                },
                std::as_const(m_rules)
            );
            if (!best)
            {
                return false;
            }

            index              = 0;
            bool const applied = std::apply(
                [&](auto&... rule)
                {
                    return (
                        ((index++ == selected)
                         && Apply(rule, ctx, output, best))
                        || ...
                    );
                },
                m_rules
            );
            if (!applied)
            {
                Invariant(
                    ctx,
                    "Light: maximal-munch winner declined after matching"
                );
            }
            return true;
        }

        [[nodiscard]] Token Recover(LightLexerContext& ctx) const
        {
            auto const unit =
                GetRecoveryUnit(ctx.source.substr(ctx.current_pos));
            auto next = ctx;
            next.current_pos += unit.size;
            next.pos_rc    = AdvancePosition(ctx, next.current_pos);
            auto const raw = ctx.source.substr(ctx.current_pos, unit.size);

            Token invalid{
                TokenType::Invalid,
                std::string(raw),
                std::monostate{},
                ctx.pos_rc
            };
            if (unit.valid_utf8)
            {
                Deliver(
                    Message::LexerUnexpectedToken(m_options.language),
                    ctx,
                    next,
                    {Preview(raw)}
                );
            }
            else
            {
                Deliver(
                    Message::LexerInvalidUtf8(m_options.language),
                    ctx,
                    next,
                    {}
                );
            }

            ctx.current_pos = next.current_pos;
            ctx.pos_rc      = next.pos_rc;
            ctx.msg         = EmptyMessage();
            return invalid;
        }
    };

}  // namespace light::lexer
