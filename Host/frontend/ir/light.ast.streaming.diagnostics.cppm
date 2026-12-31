// Preserve the diagnostic broker's owning request contract for streaming nodes.
export module light.ast.streaming.diagnostics;
import std;
export import light.ast.streaming;
export import light.ast.diagnostics;
import light.diagnostics.broker;

export namespace light::ast::stream
{
    [[nodiscard]] inline light::diagnostics::DiagnosticsEngineRequest
    MakeStreamingDiagnostic(
        CompilationGraph const&                          graph,
        SourceSpan                                       span,
        light::diagnostics::DiagnosticEngineMessageProps msg,
        AstDiagnosticContext                             metadata  = {},
        std::vector<std::string>                         arguments = {}
    )
    {
        auto source = graph.source(span.file);
        auto range  = span.range;
        if (!range.fits(source.size()))
        {
            throw std::out_of_range(
                "Light streaming AST: diagnostic source range"
            );
        }
        auto           begin = source.position(range.begin),
                       end   = source.position(range.end());
        constexpr auto max   = std::numeric_limits<std::uint32_t>::max();
        if (begin.row > max || begin.column > max || end.row > max
            || end.column > max)
        {
            throw std::length_error(
                "Light streaming AST: diagnostic coordinate overflow"
            );
        }
        light::diagnostics::DiagnosticsEngineRequest r;
        r.msg           = msg;
        r.filename      = metadata.filename;
        r.arguments     = std::move(arguments);
        r.position      = range.begin;
        r.primary_range = {
            std::move(metadata.filename),
            range.begin,
            range.end(),
            static_cast<std::uint32_t>(begin.row),
            static_cast<std::uint32_t>(begin.column),
            static_cast<std::uint32_t>(end.row),
            static_cast<std::uint32_t>(end.column),
            graph.session()
        };
        auto n = std::min<ByteOffset>(
            range.length,
            std::min<std::size_t>(metadata.context_bytes, 4096)
        );
        r.context = SafeDiagnosticContext(source.copy({range.begin, n}));
        if (n < range.length)
        {
            r.context += "...";
        }
        r.compilation_id =
            metadata.compilation_id ? metadata.compilation_id : graph.session();
        r.translation_unit_id = metadata.translation_unit_id
                                    ? metadata.translation_unit_id
                                    : span.file.slot;
        r.producer_id         = metadata.producer_id;
        r.correlation_id      = metadata.correlation_id;
        return r;
    }

    [[nodiscard]] inline light::diagnostics::DiagnosticsEngineRequest
    MakeStreamingDiagnostic(
        CompilationGraph const&                          graph,
        NodeId                                           id,
        light::diagnostics::DiagnosticEngineMessageProps msg,
        AstDiagnosticContext                             metadata  = {},
        std::vector<std::string>                         arguments = {}
    )
    {
        auto range = graph.read({id, Field(Facet::Range)});
        auto span  = range.value.get<SourceSpan>();
        if (!range.final() || !span)
        {
            throw std::logic_error(
                "Light streaming AST: final diagnostic range required"
            );
        }
        return MakeStreamingDiagnostic(
            graph,
            *span,
            msg,
            std::move(metadata),
            std::move(arguments)
        );
    }

    [[nodiscard]] inline std::future<bool> DeliverStreamingDiagnostic(
        light::diagnostics::DiagnosticMessageBroker const& broker,
        CompilationGraph const&                            graph,
        NodeId                                             id,
        light::diagnostics::DiagnosticEngineMessageProps   msg,
        AstDiagnosticContext                               metadata  = {},
        std::vector<std::string>                           arguments = {}
    )
    {
        return broker.Delivery(MakeStreamingDiagnostic(
            graph,
            id,
            msg,
            std::move(metadata),
            std::move(arguments)
        ));
    }
}  // namespace light::ast::stream
