export module light.driver.i18n;

import std;
import light.cg;
import light.lexer.rules;

export namespace light::driver::i18n
{

    namespace cg          = light::codegen;
    namespace diagnostics = light::diagnostics;

    [[nodiscard]] constexpr bool is_ru(cg::DiagLanguage lang) noexcept
    {
        return lang == cg::DiagLanguage::Russian;
    }

    [[nodiscard]] constexpr std::string_view tr(
        cg::DiagLanguage lang,
        std::string_view en,
        std::string_view ru
    ) noexcept
    {
        return is_ru(lang) ? ru : en;
    }

    [[nodiscard]] constexpr char const* severity_label(
        diagnostics::Severity sev,
        cg::DiagLanguage      lang
    ) noexcept
    {
        if (is_ru(lang))
        {
            switch (sev)
            {
                case diagnostics::Severity::Warning:
                    return "предупреждение";
                case diagnostics::Severity::Note:
                    return "примечание";
                default:
                    return "ошибка";
            }
        }
        switch (sev)
        {
            case diagnostics::Severity::Warning:
                return "warning";
            case diagnostics::Severity::Note:
                return "note";
            default:
                return "error";
        }
    }

    [[nodiscard]] inline std::string_view plural_ru(
        std::size_t      n,
        std::string_view one,
        std::string_view few,
        std::string_view many
    ) noexcept
    {
        std::size_t const mod100 = n % 100;
        std::size_t const mod10  = n % 10;
        if (mod100 >= 11 && mod100 <= 14)
        {
            return many;
        }
        if (mod10 == 1)
        {
            return one;
        }
        if (mod10 >= 2 && mod10 <= 4)
        {
            return few;
        }
        return many;
    }

    namespace detail
    {

        struct PhraseEntry
        {
            std::string_view en;
            std::string_view ru;
        };

        // Ordered from longest/most-specific phrases to shorter reusable
        // fragments.
        inline constexpr PhraseEntry kPhraseTable[] = {
            // Module system
            {"module import requires cross-unit visibility: analyze "
             "interface first",
             "импорт модуля требует межмодульной видимости: сначала "
             "проанализируйте интерфейс модуля"},
            {"module import requires cross-unit visibility: partition "
             "outside named module",
             "импорт модуля требует межмодульной видимости: раздел модуля "
             "вне именованного модуля"},
            {"module import requires cross-unit visibility",
             "импорт модуля требует межмодульной видимости"},
            {"analyze interface first",
             "сначала проанализируйте интерфейс модуля"},
            {"partition outside named module",
             "раздел модуля вне именованного модуля"},
            {"module import name missing",
             "отсутствует имя импортируемого модуля"},
            {"export declaration outside module",
             "объявление export вне модуля"},
            {"duplicate module declaration", "повторное объявление модуля"},
            {"module partition not found", "раздел модуля не найден"},
            {"cyclic module import", "циклический импорт модулей"},

            // Sema: names, types, expressions, overload resolution
            {"semantic issue budget", "превышен лимит семантических ошибок"},
            {"semantic analysis", "семантический анализ"},
            {"unknown identifier", "неизвестный идентификатор"},
            {"undeclared qualified name",
             "необъявленное квалифицированное имя"},
            {"undeclared identifier", "необъявленный идентификатор"},
            {"redefinition of", "повторное определение"},
            {"duplicate declaration", "повторное объявление"},
            {"type mismatch", "несовпадение типов"},
            {"unsupported type", "неподдерживаемый тип"},
            {"cannot convert", "невозможно преобразовать"},
            {"no viable function", "нет подходящей функции"},
            {"ambiguous call", "неоднозначный вызов"},
            {"deleted function", "вызов удалённой функции"},
            {"not a constant expression", "выражение не является константным"},
            {"division by zero", "деление на ноль"},
            {"integer overflow", "переполнение целого числа"},
            {"out of bounds", "выход за пределы диапазона"},
            {"lifetime violation", "нарушение времени жизни объекта"},
            {"use after free", "использование памяти после освобождения"},
            {"null pointer dereference", "разыменование нулевого указателя"},
            {"missing return statement", "отсутствует оператор return"},
            {"invalid operand", "недопустимый операнд"},
            {"expected expression", "ожидалось выражение"},
            {"expected type", "ожидался тип"},

            // Templates, concepts, coroutines, reflection
            {"template instantiation cycle",
             "циклическая инстанциация шаблона"},
            {"template substitution failure",
             "ошибка подстановки аргументов шаблона"},
            {"constraint not satisfied", "ограничение концепта не выполнено"},
            {"deduction failed", "не удалось вывести аргументы шаблона"},
            {"coroutine promise_type missing",
             "отсутствует promise_type для корутины"},
            {"reflection splice failed",
             "ошибка подстановки отражения (splice)"},

            // Driver / Backend / Linker
            {"no input files specified", "не указаны входные файлы"},
            {"cannot read source file", "не удалось прочитать исходный файл"},
            {"cannot read bitcode file", "не удалось прочитать файл байткода"},
            {"cannot write output file", "не удалось записать выходной файл"},
            {"cannot write bitcode/bmi file",
             "не удалось записать файл байткода/BMI"},
            {"cannot write asm file", "не удалось записать ассемблерный файл"},
            {"cannot write dep-scan file",
             "не удалось записать файл зависимостей"},
            {"IR optimization failed",
             "ошибка оптимизации промежуточного представления (IR)"},
            {"IR optimizer failed",
             "ошибка оптимизатора промежуточного представления (IR)"},
            {"code generation failed", "ошибка генерации машинного кода"},
            {"cannot allocate executable memory",
             "не удалось выделить исполняемую память"},
            {"entry symbol", "точка входа"},
            {"not found", "не найдена"},
            {"frame too large", "слишком большой кадр стека"},
            {"link: no input", "линковка: отсутствуют входные данные"},
            {"failed to build CFG in verifier",
             "не удалось построить граф потока управления (CFG) в "
             "верификаторе"},
            {"failed to build CFG",
             "не удалось построить граф потока управления (CFG)"},
            {"interpreter: function has no body",
             "интерпретатор: у функции отсутствует тело"},
            {"compilation diagnostic", "диагностика компиляции"},
        };

        inline void replace_all(
            std::string&     s,
            std::string_view from,
            std::string_view to
        )
        {
            if (from.empty())
            {
                return;
            }
            std::size_t pos = 0;
            while ((pos = s.find(from, pos)) != std::string::npos)
            {
                s.replace(pos, from.size(), to);
                pos += to.size();
            }
        }

    }  // namespace detail

    // Localizes a diagnostic message into Russian when lang == Russian,
    // including raw English arguments embedded inside broker templates.
    [[nodiscard]] inline std::string localize_diagnostic_message(
        std::string_view msg,
        cg::DiagLanguage lang
    )
    {
        std::string out(msg);
        if (!is_ru(lang) || out.empty())
        {
            return out;
        }

        for (auto const& entry : detail::kPhraseTable)
        {
            detail::replace_all(out, entry.en, entry.ru);
        }

        // If Sema routed a module/semantic error through
        // ConstantEvaluationNotConstantExpression, replace the misleading
        // "Выражение не является константным:" prefix with a clear one.
        constexpr std::string_view kConstPrefix =
            "Выражение не является константным: ";
        if (out.starts_with(kConstPrefix))
        {
            std::string_view rest =
                std::string_view(out).substr(kConstPrefix.size());
            if (rest.starts_with("импорт модуля")
                || rest.starts_with("раздел модуля")
                || rest.starts_with("объявление export")
                || rest.starts_with("повторное объявление модуля"))
            {
                out = std::string("Ошибка модуля: ") + std::string(rest);
            }
        }

        return out;
    }

}  // namespace light::driver::i18n
