/*
    Модуль типов для лексического анализа
    Автор: Роман
*/

export module light.lexer.types;

import std;
import light.diagnostics.broker;

export namespace light::lexer
{

    // Лексический профиль Light, состояние WG21 на 2026-12-03.
    // C++26 + принятые изменения рабочего проекта C++29 + opt-in proposals.
    // Только именованные модули: header units и препроцессор отсутствуют.
    // Источники: [lex.key], [lex.name], [lex.operators], [lex.literal];
    // https://eel.is/c++draft/lex
    // https://wg21.link/p2996r13
    // https://wg21.link/p0085r5
    // https://wg21.link/p3568r4
    // https://wg21.link/p4451r2
    // https://wg21.link/p4235r1
    // https://wg21.link/p2688r6
    // https://wg21.link/p2971r3
    // https://wg21.link/p3951r2
    // https://wg21.link/p4345r0
    // https://wg21.link/p4234r2
    // Числовые идентификаторы закреплены явно: добавлять новые виды только
    // в свободные позиции; не перенумеровывать при изменениях каталога.
    // Диапазон 0x8000+ зарезервирован для экспериментальных возможностей.
    enum class TokenType : std::uint16_t
    {
        // -----------------------------------------------------------------
        // Служебные токены Light
        // Invalid — лексическая ошибка с отдельной диагностикой; EndOfFile
        // выдаётся один раз. Whitespace и комментарии — только для
        // lossless-режима, IDE и форматтера; в обычном потоке парсера они
        // пропускаются. NewLine не завершает выражение.
        // -----------------------------------------------------------------
        Invalid    = 0x0000,  // Недопустимый или незавершённый токен
        EndOfFile  = 0x0001,  // Конец входного потока
        Whitespace = 0x0002,  // Пробельные символы, кроме перевода строки
        NewLine =
            0x0003,  // LF, CRLF или поддерживаемая нормализованная новая строка
        LineComment  = 0x0004,  // // ...
        BlockComment = 0x0005,  // /* ... */

        // -----------------------------------------------------------------
        // Идентификаторы
        // Unicode (XID_Start / XID_Continue, NFC), UCN и допустимые расширения
        // алфавита не образуют самостоятельных типов токенов. Имена типов,
        // пространств имён, атрибутов, шаблонов, _, __func__ и имена модулей
        // остаются Identifier; их смысл определяют последующие стадии.
        // -----------------------------------------------------------------
        Identifier = 0x0010,  // Идентификатор, в том числе Unicode

        // -----------------------------------------------------------------
        // Целочисленные литералы [lex.icon]
        // Знак перед числом — отдельный Plus или Minus. Разделители цифр,
        // суффиксы u/U, l/L, ll/LL, z/Z и их допустимые комбинации остаются
        // в lexeme. Значение val — лишь представимое предварительное значение;
        // точное типизирование и проверка диапазона принадлежат следующим
        // стадиям. Стандартная грамматика относит одиночный 0 к octal-literal.
        // -----------------------------------------------------------------
        IntegerLiteralDecimal     = 0x0100,  // 42, 1'000, 42u, 42z
        IntegerLiteralBinary      = 0x0101,  // 0b1010, 0B1010u
        IntegerLiteralOctal       = 0x0102,  // 0, 0755, 077u (legacy spelling)
        IntegerLiteralHexadecimal = 0x0103,  // 0xFF, 0XFFull

        // -----------------------------------------------------------------
        // Вещественные литералы [lex.fcon]
        // Суффиксы f/F, l/L, f16/F16, f32/F32, f64/F64, f128/F128,
        // bf16/BF16 остаются частью lexeme. Наличие расширенных форматов
        // зависит от целевой платформы. Знак экспоненты — часть литерала.
        // -----------------------------------------------------------------
        FloatingLiteralDecimal     = 0x0120,  // 1.0, .5, 1., 1e-3, 1.0f128
        FloatingLiteralHexadecimal = 0x0121,  // 0x1.fp+2, 0X1P0, 0x1p-4f

        // -----------------------------------------------------------------
        // Символьные литералы [lex.ccon]
        // Escape-последовательности и UCN принадлежат литералу.
        // Многосимвольный ordinary literal условно поддерживается стандартом;
        // его допустимость и итоговое значение зависят от целевой реализации.
        // -----------------------------------------------------------------
        CharacterLiteral      = 0x0140,  // 'a', '\n', 'ab'
        CharacterLiteralUtf8  = 0x0141,  // u8'a'
        CharacterLiteralUtf16 = 0x0142,  // u'a'
        CharacterLiteralUtf32 = 0x0143,  // U'a'
        CharacterLiteralWide  = 0x0144,  // L'a'

        // -----------------------------------------------------------------
        // Строковые литералы [lex.string]
        // Каждый исходный литерал является отдельным токеном. Конкатенация
        // соседних строк, выбор кодировки и допустимость unevaluated strings
        // не создают новых лексических категорий. Raw delimiter входит в
        // lexeme.
        // -----------------------------------------------------------------
        StringLiteral         = 0x0160,  // "text"
        StringLiteralUtf8     = 0x0161,  // u8"text"
        StringLiteralUtf16    = 0x0162,  // u"text"
        StringLiteralUtf32    = 0x0163,  // U"text"
        StringLiteralWide     = 0x0164,  // L"text"
        RawStringLiteral      = 0x0165,  // R"(text)"
        RawStringLiteralUtf8  = 0x0166,  // u8R"(text)"
        RawStringLiteralUtf16 = 0x0167,  // uR"(text)"
        RawStringLiteralUtf32 = 0x0168,  // UR"(text)"
        RawStringLiteralWide  = 0x0169,  // LR"(text)"

        // -----------------------------------------------------------------
        // Пользовательские литералы [lex.ext]
        // Полное написание, включая ud-suffix, хранится в lexeme.
        // Для строк и символов префикс кодировки и raw-форма также остаются
        // в lexeme. Суффикс не является отдельным токеном. Стандартные числовые
        // суффиксы имеют приоритет перед совпадающим ud-suffix.
        // -----------------------------------------------------------------
        UserDefinedIntegerLiteral   = 0x0180,  // 42_km, 0xFF_tag
        UserDefinedFloatingLiteral  = 0x0181,  // 3.14_rad, 0x1p0_scale
        UserDefinedCharacterLiteral = 0x0182,  // 'x'_tag, u8'x'_tag
        UserDefinedStringLiteral =
            0x0183,  // "text"_tag, R"(text)"_tag, u8"text"s

        // -----------------------------------------------------------------
        // Ключевые слова [lex.key]
        // Все безусловно зарезервированные слова из таблицы [lex.key].
        // true, false и nullptr имеют по одному виду токена, одновременно
        // представляя соответствующий литерал. В attribute-token допускается
        // предусмотренная грамматикой интерпретация ключевых слов как имён.
        // -----------------------------------------------------------------
        KwAlignas        = 0x0200,  // alignas
        KwAlignof        = 0x0201,  // alignof
        KwAsm            = 0x0202,  // asm
        KwAuto           = 0x0203,  // auto
        KwBool           = 0x0204,  // bool
        KwBreak          = 0x0205,  // break
        KwCase           = 0x0206,  // case
        KwCatch          = 0x0207,  // catch
        KwChar           = 0x0208,  // char
        KwChar8T         = 0x0209,  // char8_t
        KwChar16T        = 0x020A,  // char16_t
        KwChar32T        = 0x020B,  // char32_t
        KwClass          = 0x020C,  // class
        KwConcept        = 0x020D,  // concept
        KwConst          = 0x020E,  // const
        KwConstCast      = 0x020F,  // const_cast
        KwConsteval      = 0x0210,  // consteval
        KwConstexpr      = 0x0211,  // constexpr
        KwConstinit      = 0x0212,  // constinit
        KwContractAssert = 0x0213,  // contract_assert — C++26 contracts
        KwContinue       = 0x0214,  // continue
        KwCoAwait        = 0x0215,  // co_await
        KwCoReturn       = 0x0216,  // co_return
        KwCoYield        = 0x0217,  // co_yield
        KwDecltype       = 0x0218,  // decltype
        KwDefault        = 0x0219,  // default
        KwDelete         = 0x021A,  // delete
        KwDo             = 0x021B,  // do
        KwDouble         = 0x021C,  // double
        KwDynamicCast    = 0x021D,  // dynamic_cast
        KwElse           = 0x021E,  // else
        KwEnum           = 0x021F,  // enum
        KwExplicit       = 0x0220,  // explicit
        KwExport         = 0x0221,  // export
        KwExtern         = 0x0222,  // extern
        KwFalse          = 0x0223,  // false — boolean-literal [lex.bool]
        KwFloat          = 0x0224,  // float
        KwFor            = 0x0225,  // for
        KwFriend         = 0x0226,  // friend
        KwGoto           = 0x0227,  // goto
        KwIf             = 0x0228,  // if
        KwInline         = 0x0229,  // inline
        KwInt            = 0x022A,  // int
        KwLong           = 0x022B,  // long
        KwMutable        = 0x022C,  // mutable
        KwNamespace      = 0x022D,  // namespace
        KwNew            = 0x022E,  // new
        KwNoexcept       = 0x022F,  // noexcept
        KwNullptr        = 0x0230,  // nullptr — pointer-literal [lex.nullptr]
        KwOperator       = 0x0231,  // operator
        KwPrivate        = 0x0232,  // private
        KwProtected      = 0x0233,  // protected
        KwPublic         = 0x0234,  // public
        KwRegister =
            0x0235,  // register — зарезервировано; спецификатор хранения удалён
        KwReinterpretCast = 0x0236,  // reinterpret_cast
        KwRequires        = 0x0237,  // requires
        KwReturn          = 0x0238,  // return
        KwShort           = 0x0239,  // short
        KwSigned          = 0x023A,  // signed
        KwSizeof          = 0x023B,  // sizeof
        KwStatic          = 0x023C,  // static
        KwStaticAssert    = 0x023D,  // static_assert
        KwStaticCast      = 0x023E,  // static_cast
        KwStruct          = 0x023F,  // struct
        KwSwitch          = 0x0240,  // switch
        KwTemplate        = 0x0241,  // template
        KwThis            = 0x0242,  // this
        KwThreadLocal     = 0x0243,  // thread_local
        KwThrow           = 0x0244,  // throw
        KwTrue            = 0x0245,  // true — boolean-literal [lex.bool]
        KwTry             = 0x0246,  // try
        KwTypedef         = 0x0247,  // typedef
        KwTypeid          = 0x0248,  // typeid
        KwTypename        = 0x0249,  // typename
        KwUnion           = 0x024A,  // union
        KwUnsigned        = 0x024B,  // unsigned
        KwUsing           = 0x024C,  // using
        KwVirtual         = 0x024D,  // virtual
        KwVoid            = 0x024E,  // void
        KwVolatile        = 0x024F,  // volatile
        KwWcharT          = 0x0250,  // wchar_t
        KwWhile           = 0x0251,  // while

        // -----------------------------------------------------------------
        // Идентификаторы с контекстным значением [lex.name]
        // Не резервировать эти слова глобально. Базовый лексер может всегда
        // выдавать Identifier; эти типы предназначены для контекстной
        // классификации диспетчером/парсером после проверки грамматики.
        // Для именованных модулей import/module распознаются напрямую,
        // без отдельной стадии обработки директив.
        // -----------------------------------------------------------------
        ContextualFinal    = 0x0300,  // final
        ContextualOverride = 0x0301,  // override
        ContextualImport   = 0x0302,  // import
        ContextualModule   = 0x0303,  // module
        ContextualPre      = 0x0304,  // pre — C++26 contracts
        ContextualPost     = 0x0305,  // post — C++26 contracts

        // -----------------------------------------------------------------
        // Разделители и знаки пунктуации [lex.operators]
        // Используется канонический тип, исходное написание остаётся в lexeme.
        // Диграфы фигурных/квадратных скобок — полноценные языковые токены.
        // P4235R1 предлагает их удалить, но это не принято в C++29 на
        // 2026-12-03.
        // [[ и ]] состоят из двух отдельных скобок. Не вводить отдельные типы
        // для [] () ?:, pack indexing, fold expressions, template for и т. п.
        // -----------------------------------------------------------------
        LeftBrace       = 0x0400,  // {   / <%
        RightBrace      = 0x0401,  // }   / %>
        LeftBracket     = 0x0402,  // [   / <:
        RightBracket    = 0x0403,  // ]   / :>
        LeftParen       = 0x0404,  // (
        RightParen      = 0x0405,  // )
        Semicolon       = 0x0406,  // ;
        Colon           = 0x0407,  // :
        ScopeResolution = 0x0408,  // ::
        Comma           = 0x0409,  // ,
        Dot             = 0x040A,  // .
        Ellipsis        = 0x040B,  // ...
        Question        = 0x040C,  // ?

        // -----------------------------------------------------------------
        // Арифметические операторы
        // Унарное/бинарное значение, разыменование, адрес, ссылки и
        // префиксная/постфиксная форма определяются синтаксисом, не лексером.
        // -----------------------------------------------------------------
        Plus      = 0x0440,  // +
        Minus     = 0x0441,  // -
        Star      = 0x0442,  // *
        Slash     = 0x0443,  // /
        Percent   = 0x0444,  // %
        Increment = 0x0445,  // ++
        Decrement = 0x0446,  // --

        // -----------------------------------------------------------------
        // Побитовые операции и сдвиги
        // Альтернативные словесные представления нормализуются в тот же
        // TokenType (а lexeme сохраняет исходное написание).
        // >> — один токен по maximal munch; в шаблонном контексте парсер
        // разделяет его, когда это требуется грамматикой.
        // -----------------------------------------------------------------
        BitwiseAnd = 0x0460,  // &  / bitand
        BitwiseOr  = 0x0461,  // |  / bitor
        BitwiseXor = 0x0462,  // ^  / xor
        BitwiseNot = 0x0463,  // ~  / compl
        ShiftLeft  = 0x0464,  // <<
        ShiftRight = 0x0465,  // >>

        // -----------------------------------------------------------------
        // Логические операции
        // -----------------------------------------------------------------
        LogicalAnd = 0x0480,  // &&  / and
        LogicalOr  = 0x0481,  // ||  / or
        LogicalNot = 0x0482,  // !   / not

        // -----------------------------------------------------------------
        // Операторы сравнения
        // -----------------------------------------------------------------
        Equal        = 0x04A0,  // ==
        NotEqual     = 0x04A1,  // !=  / not_eq
        Less         = 0x04A2,  // <
        Greater      = 0x04A3,  // >
        LessEqual    = 0x04A4,  // <=
        GreaterEqual = 0x04A5,  // >=
        Spaceship    = 0x04A6,  // <=> — three-way comparison

        // -----------------------------------------------------------------
        // Операторы присваивания
        // -----------------------------------------------------------------
        Assign           = 0x04C0,  // =
        PlusAssign       = 0x04C1,  // +=
        MinusAssign      = 0x04C2,  // -=
        StarAssign       = 0x04C3,  // *=
        SlashAssign      = 0x04C4,  // /=
        PercentAssign    = 0x04C5,  // %=
        BitwiseAndAssign = 0x04C6,  // &=  / and_eq
        BitwiseOrAssign  = 0x04C7,  // |=  / or_eq
        BitwiseXorAssign = 0x04C8,  // ^=  / xor_eq
        ShiftLeftAssign  = 0x04C9,  // <<=
        ShiftRightAssign = 0x04CA,  // >>=

        // -----------------------------------------------------------------
        // Доступ к членам и указатели на члены
        // Символ -> также участвует в trailing return type и других продукциях.
        // Обычная точка находится в группе пунктуации.
        // -----------------------------------------------------------------
        Arrow     = 0x04E0,  // ->
        DotStar   = 0x04E1,  // .*
        ArrowStar = 0x04E2,  // ->*

        // -----------------------------------------------------------------
        // Статическая рефлексия C++26 — P2996R13
        // ^^, [: и :] — самостоятельные токены, а не пары обычных токенов.
        // Применять maximal munch вместе с исключениями для digraph/splice
        // из [lex.pptoken], адаптированными к прямому лексированию Light:
        // <:: при следующем символе не : и не >, [:: при следующем символе
        // не : и [:> не должны поглощаться как начало digraph/splice.
        // -----------------------------------------------------------------
        Reflect     = 0x0500,  // ^^
        SpliceBegin = 0x0501,  // [:
        SpliceEnd   = 0x0502,  // :]

        // -----------------------------------------------------------------
        // Принятые изменения рабочего проекта C++29
        // P0085R5 принят 21 ноября 2026 года: 0o / 0O; прежний префикс 0
        // для восьмеричной записи с дополнительными цифрами объявлен
        // устаревшим. P3568R4 (break label; / continue label;) не добавляет
        // токенов. P2952R5 (deduced return types for defaulted operators) и
        // P4176R2 также не требуют новых лексических категорий.
        // -----------------------------------------------------------------
        IntegerLiteralOctalExplicit = 0x0600,  // 0o755, 0O755u — C++29, P0085R5

        // -----------------------------------------------------------------
        // Экспериментальные предложения WG21: только opt-in
        // Не входят в набор обязательных токенов C++26 или принятых изменений
        // C++29 на 2026-12-03. Включать раздельно по feature flags; без флага
        // match остаётся Identifier, => лексируется как Assign и Greater.
        // P2688R6 не резервирует match, не вводит let и использует обычный
        // Identifier для _. => делят P2688R6 и P2971R3: одна лексема, один тип.
        // P4345R0: пользовательский Unicode-оператор хранит символ в lexeme;
        // допустимый набор кодовых точек проверяет правило лексера.
        // P4234R2 ($ в идентификаторах) расширяет Identifier при включении
        // соответствующей возможности и не требует отдельного вида токена.
        // -----------------------------------------------------------------
        ExperimentalContextualMatch =
            0x8000,  // match — только после контекстной классификации, P2688R6
        ExperimentalFatArrow =
            0x8001,  // => — pattern arm / implication, P2688R6 / P2971R3
        ExperimentalUnicodeOperator =
            0x8002,  // Пользовательский математический оператор, P4345R0
        ExperimentalBacktick =
            0x8003,  // ` — P4307R1; parser resolves name/infix context

        // -----------------------------------------------------------------
        // Экспериментальная интерполяция строк — P3951R2
        // Внутренние границы потока токенов по варианту из раздела 3.5.
        // Содержимое строк и выражений представляется обычными токенами;
        // формат и исходный текст выражения также обычные StringLiteral.
        // Light может формировать этот поток напрямую, без препроцессора.
        // Написание t"..." и форма потока могут измениться в следующих
        // ревизиях.
        // -----------------------------------------------------------------
        ExperimentalTemplateStringBegin = 0x8020,  // Начало t"..."
        ExperimentalTemplateStringEnd   = 0x8021,  // Конец template string
        ExperimentalTemplateStringInterpolationBegin =
            0x8022,  // Начало поля интерполяции
        ExperimentalTemplateStringInterpolationEnd =
            0x8023,  // Конец поля интерполяции
        ExperimentalTemplateStringExpressionBegin =
            0x8024,  // Начало выражения внутри поля
        ExperimentalTemplateStringExpressionEnd =
            0x8025,  // Конец выражения внутри поля
    };

    // -----------------------------------------------------------------
    // Bidirectional token mappings. One catalog, four derived hash tables.
    // A symbolic name exists for EVERY TokenType. Fixed spellings only for
    // keywords, punctuators and operators. Variable lexemes are not keys.
    // -----------------------------------------------------------------
    struct TokenMappingEntry
    {
        TokenType        type;
        std::string_view name;
        std::string_view spelling;  // empty for a variable or synthetic token
    };

    inline constexpr auto kTokenCatalog = std::to_array<TokenMappingEntry>({
        {TokenType::Invalid, "Invalid", ""},
        {TokenType::EndOfFile, "EndOfFile", ""},
        {TokenType::Whitespace, "Whitespace", ""},
        {TokenType::NewLine, "NewLine", ""},
        {TokenType::LineComment, "LineComment", ""},
        {TokenType::BlockComment, "BlockComment", ""},
        {TokenType::Identifier, "Identifier", ""},
        {TokenType::IntegerLiteralDecimal, "IntegerLiteralDecimal", ""},
        {TokenType::IntegerLiteralBinary, "IntegerLiteralBinary", ""},
        {TokenType::IntegerLiteralOctal, "IntegerLiteralOctal", ""},
        {TokenType::IntegerLiteralHexadecimal, "IntegerLiteralHexadecimal", ""},
        {TokenType::FloatingLiteralDecimal, "FloatingLiteralDecimal", ""},
        {TokenType::FloatingLiteralHexadecimal,
         "FloatingLiteralHexadecimal",
         ""},
        {TokenType::CharacterLiteral, "CharacterLiteral", ""},
        {TokenType::CharacterLiteralUtf8, "CharacterLiteralUtf8", ""},
        {TokenType::CharacterLiteralUtf16, "CharacterLiteralUtf16", ""},
        {TokenType::CharacterLiteralUtf32, "CharacterLiteralUtf32", ""},
        {TokenType::CharacterLiteralWide, "CharacterLiteralWide", ""},
        {TokenType::StringLiteral, "StringLiteral", ""},
        {TokenType::StringLiteralUtf8, "StringLiteralUtf8", ""},
        {TokenType::StringLiteralUtf16, "StringLiteralUtf16", ""},
        {TokenType::StringLiteralUtf32, "StringLiteralUtf32", ""},
        {TokenType::StringLiteralWide, "StringLiteralWide", ""},
        {TokenType::RawStringLiteral, "RawStringLiteral", ""},
        {TokenType::RawStringLiteralUtf8, "RawStringLiteralUtf8", ""},
        {TokenType::RawStringLiteralUtf16, "RawStringLiteralUtf16", ""},
        {TokenType::RawStringLiteralUtf32, "RawStringLiteralUtf32", ""},
        {TokenType::RawStringLiteralWide, "RawStringLiteralWide", ""},
        {TokenType::UserDefinedIntegerLiteral, "UserDefinedIntegerLiteral", ""},
        {TokenType::UserDefinedFloatingLiteral,
         "UserDefinedFloatingLiteral",
         ""},
        {TokenType::UserDefinedCharacterLiteral,
         "UserDefinedCharacterLiteral",
         ""},
        {TokenType::UserDefinedStringLiteral, "UserDefinedStringLiteral", ""},
        {TokenType::KwAlignas, "KwAlignas", "alignas"},
        {TokenType::KwAlignof, "KwAlignof", "alignof"},
        {TokenType::KwAsm, "KwAsm", "asm"},
        {TokenType::KwAuto, "KwAuto", "auto"},
        {TokenType::KwBool, "KwBool", "bool"},
        {TokenType::KwBreak, "KwBreak", "break"},
        {TokenType::KwCase, "KwCase", "case"},
        {TokenType::KwCatch, "KwCatch", "catch"},
        {TokenType::KwChar, "KwChar", "char"},
        {TokenType::KwChar8T, "KwChar8T", "char8_t"},
        {TokenType::KwChar16T, "KwChar16T", "char16_t"},
        {TokenType::KwChar32T, "KwChar32T", "char32_t"},
        {TokenType::KwClass, "KwClass", "class"},
        {TokenType::KwConcept, "KwConcept", "concept"},
        {TokenType::KwConst, "KwConst", "const"},
        {TokenType::KwConstCast, "KwConstCast", "const_cast"},
        {TokenType::KwConsteval, "KwConsteval", "consteval"},
        {TokenType::KwConstexpr, "KwConstexpr", "constexpr"},
        {TokenType::KwConstinit, "KwConstinit", "constinit"},
        {TokenType::KwContractAssert, "KwContractAssert", "contract_assert"},
        {TokenType::KwContinue, "KwContinue", "continue"},
        {TokenType::KwCoAwait, "KwCoAwait", "co_await"},
        {TokenType::KwCoReturn, "KwCoReturn", "co_return"},
        {TokenType::KwCoYield, "KwCoYield", "co_yield"},
        {TokenType::KwDecltype, "KwDecltype", "decltype"},
        {TokenType::KwDefault, "KwDefault", "default"},
        {TokenType::KwDelete, "KwDelete", "delete"},
        {TokenType::KwDo, "KwDo", "do"},
        {TokenType::KwDouble, "KwDouble", "double"},
        {TokenType::KwDynamicCast, "KwDynamicCast", "dynamic_cast"},
        {TokenType::KwElse, "KwElse", "else"},
        {TokenType::KwEnum, "KwEnum", "enum"},
        {TokenType::KwExplicit, "KwExplicit", "explicit"},
        {TokenType::KwExport, "KwExport", "export"},
        {TokenType::KwExtern, "KwExtern", "extern"},
        {TokenType::KwFalse, "KwFalse", "false"},
        {TokenType::KwFloat, "KwFloat", "float"},
        {TokenType::KwFor, "KwFor", "for"},
        {TokenType::KwFriend, "KwFriend", "friend"},
        {TokenType::KwGoto, "KwGoto", "goto"},
        {TokenType::KwIf, "KwIf", "if"},
        {TokenType::KwInline, "KwInline", "inline"},
        {TokenType::KwInt, "KwInt", "int"},
        {TokenType::KwLong, "KwLong", "long"},
        {TokenType::KwMutable, "KwMutable", "mutable"},
        {TokenType::KwNamespace, "KwNamespace", "namespace"},
        {TokenType::KwNew, "KwNew", "new"},
        {TokenType::KwNoexcept, "KwNoexcept", "noexcept"},
        {TokenType::KwNullptr, "KwNullptr", "nullptr"},
        {TokenType::KwOperator, "KwOperator", "operator"},
        {TokenType::KwPrivate, "KwPrivate", "private"},
        {TokenType::KwProtected, "KwProtected", "protected"},
        {TokenType::KwPublic, "KwPublic", "public"},
        {TokenType::KwRegister, "KwRegister", "register"},
        {TokenType::KwReinterpretCast, "KwReinterpretCast", "reinterpret_cast"},
        {TokenType::KwRequires, "KwRequires", "requires"},
        {TokenType::KwReturn, "KwReturn", "return"},
        {TokenType::KwShort, "KwShort", "short"},
        {TokenType::KwSigned, "KwSigned", "signed"},
        {TokenType::KwSizeof, "KwSizeof", "sizeof"},
        {TokenType::KwStatic, "KwStatic", "static"},
        {TokenType::KwStaticAssert, "KwStaticAssert", "static_assert"},
        {TokenType::KwStaticCast, "KwStaticCast", "static_cast"},
        {TokenType::KwStruct, "KwStruct", "struct"},
        {TokenType::KwSwitch, "KwSwitch", "switch"},
        {TokenType::KwTemplate, "KwTemplate", "template"},
        {TokenType::KwThis, "KwThis", "this"},
        {TokenType::KwThreadLocal, "KwThreadLocal", "thread_local"},
        {TokenType::KwThrow, "KwThrow", "throw"},
        {TokenType::KwTrue, "KwTrue", "true"},
        {TokenType::KwTry, "KwTry", "try"},
        {TokenType::KwTypedef, "KwTypedef", "typedef"},
        {TokenType::KwTypeid, "KwTypeid", "typeid"},
        {TokenType::KwTypename, "KwTypename", "typename"},
        {TokenType::KwUnion, "KwUnion", "union"},
        {TokenType::KwUnsigned, "KwUnsigned", "unsigned"},
        {TokenType::KwUsing, "KwUsing", "using"},
        {TokenType::KwVirtual, "KwVirtual", "virtual"},
        {TokenType::KwVoid, "KwVoid", "void"},
        {TokenType::KwVolatile, "KwVolatile", "volatile"},
        {TokenType::KwWcharT, "KwWcharT", "wchar_t"},
        {TokenType::KwWhile, "KwWhile", "while"},
        {TokenType::ContextualFinal, "ContextualFinal", "final"},
        {TokenType::ContextualOverride, "ContextualOverride", "override"},
        {TokenType::ContextualImport, "ContextualImport", "import"},
        {TokenType::ContextualModule, "ContextualModule", "module"},
        {TokenType::ContextualPre, "ContextualPre", "pre"},
        {TokenType::ContextualPost, "ContextualPost", "post"},
        {TokenType::LeftBrace, "LeftBrace", "{"},
        {TokenType::RightBrace, "RightBrace", "}"},
        {TokenType::LeftBracket, "LeftBracket", "["},
        {TokenType::RightBracket, "RightBracket", "]"},
        {TokenType::LeftParen, "LeftParen", "("},
        {TokenType::RightParen, "RightParen", ")"},
        {TokenType::Semicolon, "Semicolon", ";"},
        {TokenType::Colon, "Colon", ":"},
        {TokenType::ScopeResolution, "ScopeResolution", "::"},
        {TokenType::Comma, "Comma", ","},
        {TokenType::Dot, "Dot", "."},
        {TokenType::Ellipsis, "Ellipsis", "..."},
        {TokenType::Question, "Question", "?"},
        {TokenType::Plus, "Plus", "+"},
        {TokenType::Minus, "Minus", "-"},
        {TokenType::Star, "Star", "*"},
        {TokenType::Slash, "Slash", "/"},
        {TokenType::Percent, "Percent", "%"},
        {TokenType::Increment, "Increment", "++"},
        {TokenType::Decrement, "Decrement", "--"},
        {TokenType::BitwiseAnd, "BitwiseAnd", "&"},
        {TokenType::BitwiseOr, "BitwiseOr", "|"},
        {TokenType::BitwiseXor, "BitwiseXor", "^"},
        {TokenType::BitwiseNot, "BitwiseNot", "~"},
        {TokenType::ShiftLeft, "ShiftLeft", "<<"},
        {TokenType::ShiftRight, "ShiftRight", ">>"},
        {TokenType::LogicalAnd, "LogicalAnd", "&&"},
        {TokenType::LogicalOr, "LogicalOr", "||"},
        {TokenType::LogicalNot, "LogicalNot", "!"},
        {TokenType::Equal, "Equal", "=="},
        {TokenType::NotEqual, "NotEqual", "!="},
        {TokenType::Less, "Less", "<"},
        {TokenType::Greater, "Greater", ">"},
        {TokenType::LessEqual, "LessEqual", "<="},
        {TokenType::GreaterEqual, "GreaterEqual", ">="},
        {TokenType::Spaceship, "Spaceship", "<=>"},
        {TokenType::Assign, "Assign", "="},
        {TokenType::PlusAssign, "PlusAssign", "+="},
        {TokenType::MinusAssign, "MinusAssign", "-="},
        {TokenType::StarAssign, "StarAssign", "*="},
        {TokenType::SlashAssign, "SlashAssign", "/="},
        {TokenType::PercentAssign, "PercentAssign", "%="},
        {TokenType::BitwiseAndAssign, "BitwiseAndAssign", "&="},
        {TokenType::BitwiseOrAssign, "BitwiseOrAssign", "|="},
        {TokenType::BitwiseXorAssign, "BitwiseXorAssign", "^="},
        {TokenType::ShiftLeftAssign, "ShiftLeftAssign", "<<="},
        {TokenType::ShiftRightAssign, "ShiftRightAssign", ">>="},
        {TokenType::Arrow, "Arrow", "->"},
        {TokenType::DotStar, "DotStar", ".*"},
        {TokenType::ArrowStar, "ArrowStar", "->*"},
        {TokenType::Reflect, "Reflect", "^^"},
        {TokenType::SpliceBegin, "SpliceBegin", "[:"},
        {TokenType::SpliceEnd, "SpliceEnd", ":]"},
        {TokenType::IntegerLiteralOctalExplicit,
         "IntegerLiteralOctalExplicit",
         ""},
        {TokenType::ExperimentalContextualMatch,
         "ExperimentalContextualMatch",
         "match"},
        {TokenType::ExperimentalFatArrow, "ExperimentalFatArrow", "=>"},
        {TokenType::ExperimentalUnicodeOperator,
         "ExperimentalUnicodeOperator",
         ""},
        {TokenType::ExperimentalBacktick, "ExperimentalBacktick", "`"},
        {TokenType::ExperimentalTemplateStringBegin,
         "ExperimentalTemplateStringBegin",
         ""},
        {TokenType::ExperimentalTemplateStringEnd,
         "ExperimentalTemplateStringEnd",
         ""},
        {TokenType::ExperimentalTemplateStringInterpolationBegin,
         "ExperimentalTemplateStringInterpolationBegin",
         ""},
        {TokenType::ExperimentalTemplateStringInterpolationEnd,
         "ExperimentalTemplateStringInterpolationEnd",
         ""},
        {TokenType::ExperimentalTemplateStringExpressionBegin,
         "ExperimentalTemplateStringExpressionBegin",
         ""},
        {TokenType::ExperimentalTemplateStringExpressionEnd,
         "ExperimentalTemplateStringExpressionEnd",
         ""},
    });

    struct TokenSpellingAlias
    {
        std::string_view spelling;
        TokenType        type;
    };

    inline constexpr auto kTokenSpellingAliases =
        std::to_array<TokenSpellingAlias>({
            {"<%", TokenType::LeftBrace},
            {"%>", TokenType::RightBrace},
            {"<:", TokenType::LeftBracket},
            {":>", TokenType::RightBracket},
            {"bitand", TokenType::BitwiseAnd},
            {"bitor", TokenType::BitwiseOr},
            {"xor", TokenType::BitwiseXor},
            {"compl", TokenType::BitwiseNot},
            {"and", TokenType::LogicalAnd},
            {"or", TokenType::LogicalOr},
            {"not", TokenType::LogicalNot},
            {"not_eq", TokenType::NotEqual},
            {"and_eq", TokenType::BitwiseAndAssign},
            {"or_eq", TokenType::BitwiseOrAssign},
            {"xor_eq", TokenType::BitwiseXorAssign},
            {"__asm__", TokenType::KwAsm},
            {"__asm", TokenType::KwAsm},
        });

    // Stable hashes: std::hash is not required to be constexpr (P3372R3).
    // Keys are string_views into the catalog's static string literals.
    struct TokenTextHash
    {
        constexpr std::size_t operator()(std::string_view text) const noexcept
        {
            std::uint64_t hash = 14'695'981'039'346'656'037ull;
            for (unsigned char const byte : text)
            {
                hash ^= byte;
                hash *= 1'099'511'628'211ull;
            }
            if constexpr (sizeof(std::size_t) < sizeof(std::uint64_t))
            {
                hash ^= hash >> 32;
            }
            return static_cast<std::size_t>(hash);
        }
    };

    struct TokenTypeHash
    {
        constexpr std::size_t operator()(TokenType type) const noexcept
        {
            return static_cast<std::size_t>(type);
        }
    };

    using TokenTextToTypeMap =
        std::unordered_map<std::string_view, TokenType, TokenTextHash>;
    using TokenTypeToTextMap =
        std::unordered_map<TokenType, std::string_view, TokenTypeHash>;

    namespace detail
    {
        enum class TokenMappingKind
        {
            TypeBySpelling,
            SpellingByType,
            TypeByName,
            NameByType
        };

        template <TokenMappingKind Kind>
        using TokenMap = std::conditional_t<
            Kind == TokenMappingKind::TypeBySpelling
                || Kind == TokenMappingKind::TypeByName,
            TokenTextToTypeMap,
            TokenTypeToTextMap>;

        template <TokenMappingKind Kind, class Visitor>
        constexpr void VisitTokenMapping(Visitor&& visit)
        {
            for (auto const& entry : kTokenCatalog)
            {
                if constexpr (Kind == TokenMappingKind::TypeByName)
                {
                    visit(entry.name, entry.type);
                }
                else if constexpr (Kind == TokenMappingKind::NameByType)
                {
                    visit(entry.type, entry.name);
                }
                else if constexpr (Kind == TokenMappingKind::TypeBySpelling)
                {
                    if (!entry.spelling.empty())
                    {
                        visit(entry.spelling, entry.type);
                    }
                }
                else
                {
                    if (!entry.spelling.empty())
                    {
                        visit(entry.type, entry.spelling);
                    }
                }
            }
            if constexpr (Kind == TokenMappingKind::TypeBySpelling)
            {
                for (auto const& alias : kTokenSpellingAliases)
                {
                    visit(alias.spelling, alias.type);
                }
            }
        }

        // C++26: constexpr construction is legal when the container is
        // destroyed before constant evaluation ends. A populated
        // namespace-scope constexpr unordered_map with std::allocator is not
        // portable.
        template <TokenMappingKind Kind, class Map = TokenMap<Kind>>
        constexpr Map MakeTokenMap()
        {
            Map         map;
            std::size_t count = 0;
            VisitTokenMapping<Kind>(
                [&](auto, auto)
                {
                    ++count;
                }
            );
            map.reserve(count);
            VisitTokenMapping<Kind>(
                [&](auto key, auto value)
                {
                    if (!map.emplace(key, value).second)
                    {
                        throw std::logic_error(
                            "Light: duplicate token mapping key"
                        );
                    }
                }
            );
            return map;
        }

        // No feature-test macros: probe the actual standard library capability.
        // A legacy STL uses the same constexpr catalog for constant evaluation.
        template <class Map>
        concept HasConstexprTokenMap = requires {
            typename std::bool_constant<[]() constexpr
                                        {
                                            Map map;
                                            map.reserve(1);
                                            map.emplace(
                                                typename Map::key_type{},
                                                typename Map::mapped_type{}
                                            );
                                            return map.find(
                                                       typename Map::key_type{}
                                                   )
                                                   != map.end();
                                        }()>;
        };

        template <TokenMappingKind Kind>
        TokenMap<Kind> const& GetTokenMap()
        {
            // Lazy, thread-safe initialization; no per-token allocation or
            // rebuild.
            static auto const map = MakeTokenMap<Kind>();
            return map;
        }

        template <TokenMappingKind Kind, class Map = TokenMap<Kind>>
        constexpr std::optional<typename Map::mapped_type> FindTokenMapping(
            typename Map::key_type key
        )
        {
            if consteval
            {
                if constexpr (HasConstexprTokenMap<Map>)
                {
                    auto const map = MakeTokenMap<Kind, Map>();
                    auto const it  = map.find(key);
                    if (it != map.end())
                    {
                        return it->second;
                    }
                    return std::nullopt;
                }
                else
                {
                    std::optional<typename Map::mapped_type> result;
                    VisitTokenMapping<Kind>(
                        [&](auto candidate, auto value)
                        {
                            if (candidate == key)
                            {
                                result = value;
                            }
                        }
                    );
                    return result;
                }
            }
            else
            {
                auto const& map = GetTokenMap<Kind>();
                auto const  it  = map.find(key);
                if (it != map.end())
                {
                    return it->second;
                }
                return std::nullopt;
            }
        }

        consteval bool ValidateTokenCatalog()
        {
            for (std::size_t i = 0; i < kTokenCatalog.size(); ++i)
            {
                auto const& a = kTokenCatalog[i];
                if (a.name.empty())
                {
                    return false;
                }
                for (std::size_t j = i + 1; j < kTokenCatalog.size(); ++j)
                {
                    auto const& b = kTokenCatalog[j];
                    if (a.type == b.type || a.name == b.name)
                    {
                        return false;
                    }
                    if (!a.spelling.empty() && a.spelling == b.spelling)
                    {
                        return false;
                    }
                }
            }
            for (std::size_t i = 0; i < kTokenSpellingAliases.size(); ++i)
            {
                auto const& alias = kTokenSpellingAliases[i];
                if (alias.spelling.empty())
                {
                    return false;
                }
                bool has_canonical = false;
                for (auto const& entry : kTokenCatalog)
                {
                    if (alias.spelling == entry.spelling)
                    {
                        return false;
                    }
                    if (alias.type == entry.type && !entry.spelling.empty())
                    {
                        has_canonical = true;
                    }
                }
                if (!has_canonical)
                {
                    return false;
                }
                for (std::size_t j = i + 1; j < kTokenSpellingAliases.size();
                     ++j)
                {
                    if (alias.spelling == kTokenSpellingAliases[j].spelling)
                    {
                        return false;
                    }
                }
            }
            return true;
        }
    }  // namespace detail

    static_assert(
        detail::ValidateTokenCatalog(),
        "Light: invalid token catalog"
    );

    // True with a standard library implementing constexpr unordered_map.
    inline constexpr bool kHasConstexprTokenMaps =
        detail::HasConstexprTokenMap<TokenTextToTypeMap>
        && detail::HasConstexprTokenMap<TokenTypeToTextMap>;

    // Raw maps include every registered fixed spelling, even contextual and
    // experimental ones. Use LookupTokenType for mode-aware classification.
    inline TokenTextToTypeMap const& GetTokenTypeLookup()
    {
        return detail::GetTokenMap<detail::TokenMappingKind::TypeBySpelling>();
    }

    inline TokenTypeToTextMap const& GetTokenSpellingLookup()
    {
        return detail::GetTokenMap<detail::TokenMappingKind::SpellingByType>();
    }

    inline TokenTextToTypeMap const& GetTokenTypeByNameLookup()
    {
        return detail::GetTokenMap<detail::TokenMappingKind::TypeByName>();
    }

    inline TokenTypeToTextMap const& GetTokenNameLookup()
    {
        return detail::GetTokenMap<detail::TokenMappingKind::NameByType>();
    }

    struct TokenLookupOptions
    {
        bool contextual_keywords =
            false;  // Enable only at a grammatical keyword site.
        bool pattern_matching     = false;  // P2688: match and =>.
        bool implication_operator = false;  // P2971: => only.
        bool backtick_operator    = false;  // P4307R1
        bool remove_digraphs      = false;  // P4235R1, experimental
    };

    constexpr bool IsTokenSpellingEnabled(
        TokenType          type,
        TokenLookupOptions options = {}
    ) noexcept
    {
        switch (type)
        {
            case TokenType::ContextualFinal:
            case TokenType::ContextualOverride:
            case TokenType::ContextualImport:
            case TokenType::ContextualModule:
            case TokenType::ContextualPre:
            case TokenType::ContextualPost:
                return options.contextual_keywords;
            case TokenType::ExperimentalContextualMatch:
                return options.contextual_keywords && options.pattern_matching;
            case TokenType::ExperimentalFatArrow:
                return options.pattern_matching || options.implication_operator;
            case TokenType::ExperimentalBacktick:
                return options.backtick_operator;
            default:
                return true;
        }
    }

    // Exact match of an already scanned lexeme, not a tokenizer. For example,
    // "int" is KwInt, "int32" is not a keyword, and "123" is handled by
    // a numeric literal rule. Maximal munch remains the lexer's responsibility.
    constexpr std::optional<TokenType> LookupTokenType(
        std::string_view   spelling,
        TokenLookupOptions options = {}
    )
    {
        if (options.remove_digraphs
            && (spelling == "<%" || spelling == "%>" || spelling == "<:"
                || spelling == ":>"))
        {
            return std::nullopt;
        }
        auto const type =
            detail::FindTokenMapping<detail::TokenMappingKind::TypeBySpelling>(
                spelling
            );
        if (type && IsTokenSpellingEnabled(*type, options))
        {
            return type;
        }
        return std::nullopt;
    }

    // Reverse mapping gives the canonical spelling, not necessarily the source
    // spelling: and -> LogicalAnd -> &&. Token::lexeme retains the original.
    // Identifiers, literals, comments and synthetic boundaries have no single
    // canonical source spelling: return nullopt for them and unknown enum
    // values.
    constexpr std::optional<std::string_view> TokenSpelling(TokenType type)
    {
        return detail::FindTokenMapping<
            detail::TokenMappingKind::SpellingByType>(type);
    }

    // Stable symbolic name, useful for diagnostics, IDE, serialization and
    // logs. Empty string means an unknown numeric TokenType value.
    constexpr std::string_view TokenTypeName(TokenType type)
    {
        return detail::FindTokenMapping<detail::TokenMappingKind::NameByType>(
                   type
        )
            .value_or(std::string_view{});
    }

    constexpr std::optional<TokenType> LookupTokenTypeByName(
        std::string_view name
    )
    {
        return detail::FindTokenMapping<detail::TokenMappingKind::TypeByName>(
            name
        );
    }

    // Call only after a lexer rule has validated an identifier-shaped lexeme.
    // Alternative operator keywords (and, or, not_eq, ...) are recognized too.
    constexpr TokenType ClassifyIdentifier(
        std::string_view   identifier,
        TokenLookupOptions options = {}
    )
    {
        return LookupTokenType(identifier, options)
            .value_or(TokenType::Identifier);
    }

    namespace detail
    {
        inline constexpr auto kKnownTokenTypes = []
        {
            std::bitset<65'536> bits;
            for (auto const& entry : kTokenCatalog)
            {
                bits.set(static_cast<std::size_t>(entry.type));
            }
            return bits;
        }();
    }  // namespace detail

    // O(1), без аллокаций: принадлежит ли значение каталогу токенов.
    [[nodiscard]] inline bool IsKnownTokenType(TokenType type) noexcept
    {
        return detail::kKnownTokenTypes.test(static_cast<std::size_t>(type));
    }

    static_assert(LookupTokenType("constexpr") == TokenType::KwConstexpr);
    static_assert(LookupTokenType("and") == TokenType::LogicalAnd);
    static_assert(TokenSpelling(TokenType::LogicalAnd) == "&&");
    static_assert(
        TokenTypeName(TokenType::IntegerLiteralOctalExplicit)
        == "IntegerLiteralOctalExplicit"
    );
    static_assert(
        LookupTokenTypeByName("IntegerLiteralOctalExplicit")
        == TokenType::IntegerLiteralOctalExplicit
    );
    static_assert(!TokenSpelling(TokenType::Identifier));
    static_assert(ClassifyIdentifier("final") == TokenType::Identifier);
    static_assert(
        LookupTokenType("final", {.contextual_keywords = true})
        == TokenType::ContextualFinal
    );
    static_assert(!LookupTokenType("=>"));
    static_assert(
        LookupTokenType("=>", {.implication_operator = true})
        == TokenType::ExperimentalFatArrow
    );

    using TokenValue =
        std::variant<std::monostate, std::int64_t, double, bool, std::string>;

    struct Token
    {
        TokenType     type;
        std::string   lexeme;
        TokenValue    val;
        std::uint64_t pos;  // row | (col << 32)
    };

    struct LightLexerContext
    {
        std::string_view source;  // live until dispatcher destroy
        std::uint64_t    current_pos;
        std::uint64_t    pos_rc;
        diagnostics::DiagnosticEngineMessageProps msg;
    };

    template <class T>
    concept LightLexerRule =
        requires(T llr, T const& cllr, LightLexerContext& ctx) {
            requires std::constructible_from<T>;
            {
                cllr.handle(ctx)
            } -> std::same_as<bool>;
            {
                llr.process(ctx)
            } -> std::same_as<std::optional<Token>>;
        };

}  // namespace light::lexer
