/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Diagnostics.Format;
export import Diagnostics.Source;
export import std.slice;

export namespace luna::diag
{
    enum class TraceKind : std::uint8_t
    {
        TemplateInstantiation, ConstraintEvaluation, ConstantEvaluation,
        ModuleImport, Reflection, CoroutineLowering, Expansion, Inlining, Other
    };

    enum class Tag : std::uint8_t { Unnecessary, Deprecated, Security, Performance };

    struct TraceFrame
    {
        TraceKind kind = TraceKind::Other;
        SourceRange range;
        Text description;
    };

    struct RelatedLocation
    {
        SourceRange range;
        Text message;
        ErrorCode code = ErrorCode::Unknown;
        Arguments arguments;
    };

    // All borrowed data must remain valid until the last sink returns.
    struct Request
    {
        ErrorCode code = ErrorCode::Unknown;
        Language language = Language::English;
        bool require_error = false;
        Arguments arguments;
        SourceRange primary;
        Text context;
        Text suggestion;
        Text note;
        slice<const RelatedLocation> related;
        slice<const TraceFrame> trace;
        slice<const FixGroup> fixes;
        slice<const Tag> tags;
        std::uint64_t compilation_id = 0;
        std::uint64_t translation_unit_id = 0;
        std::uint64_t parent_sequence = 0;
        std::uint64_t producer_id = 0;
        std::uint64_t correlation_id = 0;

        [[nodiscard]] auto Valid(Descriptor& d) const noexcept -> bool
        {
            if (!Find(code, d) || !arguments.Valid(d.argument_count) || !primary.Valid())
                return false;
            if (static_cast<unsigned>(language) > 1u) return false;
            if (related.size() > 256) return false;
            if (trace.size() > 256) return false;
            if (fixes.size() > 64) return false;
            if (tags.size() > 16) return false;
            for (std::size_t i = 0; i < related.size(); ++i)
            {
                const auto& item = related[i];
                if (!item.range.Valid()) return false;
                if (item.code == ErrorCode::Unknown) continue;
                Descriptor other{};
                if (!Find(item.code, other) || !item.arguments.Valid(other.argument_count))
                    return false;
            }
            for (std::size_t i = 0; i < trace.size(); ++i)
            {
                if (!trace[i].range.Valid() || static_cast<unsigned>(trace[i].kind) > 8u)
                    return false;
            }
            for (std::size_t i = 0; i < fixes.size(); ++i)
            {
                if (!fixes[i].Valid()) return false;
            }
            for (std::size_t i = 0; i < tags.size(); ++i)
            {
                if (static_cast<unsigned>(tags[i]) > 3u) return false;
            }
            return true;
        }
    };
} // namespace luna::diag
