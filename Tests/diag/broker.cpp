/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Diagnostics.Broker;

using namespace luna;
using namespace luna::diag;

struct Sink
{
    auto operator()(const Event& event, const Request&) const -> bool
    {
        return event.LspSeverity() == 1
            && EqualText(event.id, text("LGT-00010001"))
            && EqualText(event.message, text("Unexpected token x."));
    }
};

auto main() -> int
{
    Broker broker{};
    Request request{};
    Sink sink{};
    char buffer[128];
    Text args[1];
    args[0] = text("x");
    request.arguments.values.bind(args);
    request.code = ErrorCode::LexerUnexpectedToken;
    if (broker.Deliver(request, luna::buffer(buffer), sink) != Delivery::Emitted) return 1;
    request.code = ErrorCode::LexerReservedIdentifier;
    broker.policy.warnings_enabled = false;
    if (broker.Deliver(request, luna::buffer(buffer), sink) != Delivery::Suppressed) return 2;
    request.arguments.values = slice<const Text>{};
    if (broker.Deliver(request, luna::buffer(buffer), sink) != Delivery::Rejected) return 3;
    return broker.stats.errors == 1 && broker.stats.accepted == 2 ? 0 : 4;
}
