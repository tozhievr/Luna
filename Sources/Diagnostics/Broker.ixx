/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Diagnostics.Request;
export import Diagnostics.Policy;
export import std.slice;

export namespace luna::diag
{
    struct Event
    {
        std::uint64_t sequence = 0;
        Severity severity = Severity::Error;
        Text id;
        Text message;

        [[nodiscard]] constexpr auto LspSeverity() const noexcept -> unsigned
        {
            if (severity == Severity::Help) return 4;
            if (severity == Severity::Note || severity == Severity::Remark) return 3;
            if (severity == Severity::Warning) return 2;
            return 1;
        }
    };

    struct Statistics
    {
        std::uint64_t accepted = 0;
        std::uint64_t emitted = 0;
        std::uint64_t suppressed = 0;
        std::uint64_t rejected = 0;
        std::uint64_t failed = 0;
        std::uint64_t warnings = 0;
        std::uint64_t errors = 0;
        std::uint64_t fatals = 0;
    };

    enum class Delivery : std::uint8_t { Emitted, Suppressed, Rejected, Failed };

    // One broker per compilation. The caller owns the scratch buffer and sink.
    struct Broker
    {
        Policy policy;
        Statistics stats;
        bool accepting = true;

        template <class Sink>
        [[nodiscard]] auto Deliver(const Request& request, Buffer output, Sink& sink) -> Delivery
        {
            Descriptor d{};
            if (!accepting || !request.Valid(d))
            {
                ++stats.rejected;
                return Delivery::Rejected;
            }
            Event event{};
            event.sequence = ++stats.accepted;
            if (request.require_error && d.severity == Severity::Warning) d.severity = Severity::Error;
            if (!policy.Resolve(d, event.severity))
            {
                ++stats.suppressed;
                return Delivery::Suppressed;
            }
            char id[13];
            if (!StableId(d.code, buffer(id))
                || !Format(d, request.language, request.arguments, output))
            {
                ++stats.failed;
                return Delivery::Failed;
            }
            event.id = text(id);
            event.message = content(output);
            if (!sink(event, request))
            {
                ++stats.failed;
                return Delivery::Failed;
            }
            ++stats.emitted;
            if (event.severity == Severity::Warning) ++stats.warnings;
            if (event.severity == Severity::Error || event.severity == Severity::Fatal)
                ++stats.errors;
            if (event.severity == Severity::Fatal) ++stats.fatals;
            return Delivery::Emitted;
        }
    };
} // namespace luna::diag
