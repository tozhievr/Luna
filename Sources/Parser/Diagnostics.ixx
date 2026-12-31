/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Parser.Parser;
export import Lexer.Diagnostics;

export namespace luna::parse
{
    auto ResourceName(Resource resource) noexcept -> Text
    {
        if (resource == Resource::Columns) return text("parser positions");
        if (resource == Resource::States) return text("parser states");
        if (resource == Resource::Alternatives) return text("parser alternatives");
        return text("parser steps");
    }

    template <class Sink>
    [[nodiscard]] auto Diagnose(const Result& result, Text source, Text file, diag::Language language,
                                diag::Broker& broker, Buffer scratch, Sink& sink) -> diag::Delivery
    {
        const auto& t = result.token;
        if (result.status == Status::Lexical)
            return lex::Diagnose(t, source, file, language, broker, scratch, sink);
        if (result.code == lex::Code::Unknown || t.begin > t.end || t.end > source.size())
            return diag::Delivery::Rejected;
        diag::Request request{};
        request.code = result.code;
        request.language = language;
        request.primary.filename = file;
        request.primary.begin = t.begin;
        request.primary.end = t.end;
        request.primary.line = static_cast<unsigned>(t.line);
        request.primary.column = static_cast<unsigned>(t.column);
        Text pair[2];
        Text limit[1];
        diag::FixGroup fixes[1];
        diag::Edit edits[1];
        if (result.code == lex::Code::ParserExpectedToken)
        {
            pair[0] = result.expected == none ? text("syntax") : Name(result.expected);
            pair[1] = t.Spelling(source);
            request.arguments.values.bind(pair);
        }
        else if (result.status == Status::Limit)
        {
            limit[0] = ResourceName(result.resource);
            request.arguments.values.bind(limit);
        }
        else if (result.code == lex::Code::ParserExpectedSemicolon && !file.empty())
        {
            auto& edit = edits[0];
            edit.range.filename = file;
            edit.range.begin = result.insertion;
            edit.range.end = result.insertion;
            edit.replacement = text(";");
            edit.applicability = diag::Applicability::MaybeIncorrect;
            fixes[0].title = language == diag::Language::Russian ? text("Вставить ;") : text("Insert ;");
            fixes[0].edits.bind(edits);
            request.fixes.bind(fixes);
        }
        return broker.Deliver(request, scratch, sink);
    }
}
