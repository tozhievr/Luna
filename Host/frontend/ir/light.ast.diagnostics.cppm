// Revision-aware bridge to the existing Light diagnostics broker. No new
// diagnostic codes.
export module light.ast.diagnostics;
import std;
export import light.ast.document;
import light.diagnostics.broker;

export namespace light::ast
{
    struct AstDiagnosticContext
    {
        std::string   filename;
        std::uint64_t compilation_id = 0, translation_unit_id = 0,
                      producer_id = 0, correlation_id = 0;
        std::size_t   context_bytes = 128;
    };

    // Diagnostic context escapes control and non-ASCII bytes, including
    // malformed UTF-8. This protects textual transport without losing exact
    // source bytes in the AST itself.
    inline std::string SafeDiagnosticContext(std::string_view text)
    {
        std::string                out;
        constexpr std::string_view hex = "0123456789ABCDEF";
        for (unsigned char c : text)
        {
            if (c < 0x20 || c >= 0x7f || c == '\\')
            {
                out += "\\x";
                out += hex[c >> 4];
                out += hex[c & 15];
            }
            else
            {
                out += static_cast<char>(c);
            }
        }
        return out;
    }

    [[nodiscard]] inline light::diagnostics::DiagnosticsEngineRequest
    MakeAstDiagnostic(
        RedNode const&                                   node,
        light::diagnostics::DiagnosticEngineMessageProps msg,
        AstDiagnosticContext                             metadata  = {},
        std::vector<std::string>                         arguments = {}
    )
    {
        auto           snap   = node.snapshot();
        auto           source = snap.source();
        auto           range  = node.range();
        auto           begin  = source.position(range.begin),
                       end    = source.position(range.end());
        constexpr auto max    = std::numeric_limits<std::uint32_t>::max();
        if (begin.row > max || begin.column > max || end.row > max
            || end.column > max)
        {
            throw std::length_error(
                "Light AST: diagnostic coordinate overflow"
            );
        }
        light::diagnostics::DiagnosticsEngineRequest r;
        r.msg       = msg;
        r.filename  = metadata.filename;
        r.arguments = std::move(arguments);
        r.position  = range.begin;  // existing broker uses absolute byte offset
        r.primary_range = {
            std::move(metadata.filename),
            range.begin,
            range.end(),
            static_cast<std::uint32_t>(begin.row),
            static_cast<std::uint32_t>(begin.column),
            static_cast<std::uint32_t>(end.row),
            static_cast<std::uint32_t>(end.column),
            snap.revision()
        };
        // Limit before allocating; never read more than 4096 bytes for a
        // preview.
        auto n = std::min<ByteOffset>(
            range.length,
            std::min<std::size_t>(metadata.context_bytes, 4096)
        );
        r.context = SafeDiagnosticContext(source.copy({range.begin, n}));
        if (n < range.length)
        {
            r.context += "...";
        }
        r.compilation_id      = metadata.compilation_id;
        r.translation_unit_id = metadata.translation_unit_id;
        r.producer_id         = metadata.producer_id;
        r.correlation_id      = metadata.correlation_id;
        return r;
    }

    [[nodiscard]] inline std::future<bool> DeliverAstDiagnostic(
        light::diagnostics::DiagnosticMessageBroker const& broker,
        RedNode const&                                     node,
        light::diagnostics::DiagnosticEngineMessageProps   msg,
        AstDiagnosticContext                               metadata  = {},
        std::vector<std::string>                           arguments = {}
    )
    {
        return broker.Delivery(MakeAstDiagnostic(
            node,
            msg,
            std::move(metadata),
            std::move(arguments)
        ));
    }
}  // namespace light::ast
