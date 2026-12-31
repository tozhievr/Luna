/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Diagnostics.Broker;
export import std.slice;

export namespace luna::diag
{
    [[nodiscard]] auto SeverityName(Severity severity, Language language) noexcept -> Text
    {
        bool ru = language == Language::Russian;
        switch (severity)
        {
            case Severity::Help: return ru ? text("помощь") : text("help");
            case Severity::Note: return ru ? text("примечание") : text("note");
            case Severity::Remark: return ru ? text("замечание") : text("remark");
            case Severity::Warning: return ru ? text("предупреждение") : text("warning");
            case Severity::Error: return ru ? text("ошибка") : text("error");
            case Severity::Fatal: return ru ? text("фатальная ошибка") : text("fatal error");
        }
        return text("?");
    }

    struct SourceFile
    {
        Text name;
        unsigned begin;
        unsigned precedingLines;
    };

    struct TokenOrigin
    {
        unsigned position;
        unsigned line;
        unsigned column;
    };

    struct TextSink
    {
        Buffer buffer;
        slice<const SourceFile> files;
        slice<const TokenOrigin> origins;
        std::size_t used = 0;
        bool overflow = false;

        auto Put(char c) noexcept -> void
        {
            if (used + 1 >= buffer.size()) overflow = true;
            else buffer[used++] = c;
        }

        auto Number(std::uint64_t n) noexcept -> void
        {
            char digits[20];
            unsigned size = 0;
            do
            {
                digits[size++] = static_cast<char>('0' + n % 10);
                n /= 10;
            } while (n);
            while (size) Put(digits[--size]);
        }

        auto Escaped(Text value) noexcept -> void
        {
            std::size_t pos = 0;
            Text hex = text("0123456789ABCDEF");
            while (pos < value.size() && !overflow)
            {
                unsigned c = static_cast<unsigned char>(value[pos++]);
                if (c == 10 || c == 13 || c == 9)
                {
                    Put('\\');
                    Put(c == 10 ? 'n' : c == 13 ? 'r' : 't');
                    continue;
                }
                unsigned next = pos < value.size() ? static_cast<unsigned char>(value[pos]) : 0u;
                bool control = c == 194 && next >= 128 && next <= 159;
                bool bidi = c == 216 && next == 156;
                if (c == 226 && next == 128)
                {
                    unsigned tail = pos + 1 < value.size() ? static_cast<unsigned char>(value[pos + 1]) : 0u;
                    bidi = tail == 142 || tail == 143 || (tail >= 170 && tail <= 174);
                }
                if (c == 226 && next == 129)
                {
                    unsigned tail = pos + 1 < value.size() ? static_cast<unsigned char>(value[pos + 1]) : 0u;
                    bidi = tail >= 166 && tail <= 169;
                }
                if (c < 32 || c == 127 || control || bidi)
                {
                    unsigned length = c == 226 ? 3u : c >= 128 ? 2u : 1u;
                    for (unsigned i = 0; i < length; ++i)
                    {
                        if (i) c = static_cast<unsigned char>(value[pos++]);
                        Put('\\');
                        Put('x');
                        Put(hex[c >> 4]);
                        Put(hex[c & 15]);
                    }
                }
                else Put(static_cast<char>(c));
            }
        }

        auto Location(const SourceRange& range) noexcept -> void
        {
            auto file = range.filename;
            auto line = range.line;
            for (unsigned i = files.size(); i && range.begin != unknown_position; --i)
            {
                const auto& part = files[i - 1];
                if (range.begin < part.begin) continue;
                file = part.name;
                if (line > part.precedingLines) line -= part.precedingLines;
                break;
            }
            auto column = range.column;
            // Imported declarations are compacted between passes. Recover
            // the original coordinates for diagnostics on those tokens.
            unsigned first = 0;
            unsigned end = origins.size();
            while (first < end)
            {
                unsigned mid = first + (end - first) / 2;
                if (origins[mid].position < range.begin) first = mid + 1;
                else end = mid;
            }
            if (first < origins.size() && origins[first].position == range.begin)
            {
                line = origins[first].line;
                column = origins[first].column;
            }
            Escaped(file);
            if (line)
            {
                Put(':');
                Number(line);
                if (column)
                {
                    Put(':');
                    Number(column);
                }
            }
            else if (range.begin != unknown_position)
            {
                Put(':');
                Number(range.begin);
            }
            if (!range.filename.empty() || range.line || range.begin != unknown_position) Escaped(text(": "));
        }

        auto Detail(Text label, Text value) noexcept -> void
        {
            if (value.empty()) return;
            Escaped(text("  "));
            Escaped(label);
            Escaped(value);
            Put('\n');
        }

        auto operator()(const Event& event, const Request& r) noexcept -> bool
        {
            if (buffer.empty()) return false;
            used = 0;
            overflow = false;
            bool ru = r.language == Language::Russian;
            Location(r.primary);
            Escaped(SeverityName(event.severity, r.language));
            Put('[');
            Escaped(event.id);
            Escaped(text("]: "));
            Escaped(event.message);
            Put('\n');
            Detail(text(""), r.context);
            Detail(ru ? text("примечание: ") : text("note: "), r.note);
            Detail(ru ? text("помощь: ") : text("help: "), r.suggestion);
            for (std::size_t i = 0; i < r.related.size(); ++i)
            {
                const auto& item = r.related[i];
                Location(item.range);
                Escaped(item.message);
                Put('\n');
            }
            for (std::size_t i = 0; i < r.trace.size(); ++i)
            {
                Location(r.trace[i].range);
                Escaped(r.trace[i].description);
                Put('\n');
            }
            for (std::size_t i = 0; i < r.fixes.size(); ++i)
            {
                const auto& group = r.fixes[i];
                Detail(ru ? text("исправление: ") : text("fix: "), group.title);
                for (std::size_t j = 0; j < group.edits.size(); ++j)
                {
                    Location(group.edits[j].range);
                    Escaped(group.edits[j].replacement);
                    Put('\n');
                }
            }
            if (overflow) used = 0;
            buffer[used] = 0;
            return !overflow;
        }
    };
} // namespace luna::diag
