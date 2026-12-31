/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Lexer.Arguments;
export import Diagnostics.Broker;

export namespace luna::lex
{
    template <class Sink>
    [[nodiscard]] auto Diagnose(const Token& token, Text source, Text file, diag::Language language,
                                diag::Broker& broker, Buffer scratch, Sink& sink) -> diag::Delivery
    {
        diag::Descriptor descriptor{};
        if (token.begin > token.end || token.end > source.size()
            || !diag::Find(token.code, descriptor) || descriptor.argument_count > 2)
            return diag::Delivery::Rejected;

        diag::Request request{};
        request.code = token.code;
        request.language = language;
        request.require_error = !token.warning;
        request.primary.filename = file;
        request.primary.begin = token.begin;
        request.primary.end = token.end;
        request.primary.line = static_cast<unsigned>(token.line);
        request.primary.column = static_cast<unsigned>(token.column);

        Text args[2];
        Text value{};
        DiagnosticArguments(token, source, value, args[1]);
        if (value.size() > 96)
        {
            Size n = 96;
            while (n && (static_cast<unsigned>(value[n]) & 192) == 128) --n;
            value = value.sub(0, n);
        }
        args[0] = value;
        slice<const Text> all{};
        all.bind(args);
        request.arguments.values = all.sub(0, descriptor.argument_count);
        return broker.Deliver(request, scratch, sink);
    }
}
