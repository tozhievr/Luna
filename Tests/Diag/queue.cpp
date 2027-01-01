/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Diagnostics.Queue;

using namespace luna;
using namespace luna::diag;

struct Collector
{
    unsigned count = 0;

    auto operator()(Text line) -> bool
    {
        if (line.empty()) return false;
        ++count;
        return true;
    }
};

auto main() -> int
{
    char storage[256];
    TextQueue queue(luna::buffer(storage), 128);
    char buffer[128];
    Broker broker{};
    Request request{};
    request.primary.filename = text("a.cpp");
    request.primary.line = 23;
    request.primary.column = 5;
    request.code = ErrorCode::LexerUnexpectedToken;
    Text args[1];
    args[0] = text("x\n");
    request.arguments.values.bind(args);
    if (broker.Deliver(request, luna::buffer(buffer), queue) != Delivery::Emitted) return 1;
    args[0] = text("y");
    if (broker.Deliver(request, luna::buffer(buffer), queue) != Delivery::Emitted) return 2;
    if (!EqualText(queue.Front(), text("a.cpp:23:5: error[LGT-00010001]: Unexpected token x\\n.\n"))) return 3;
    if (broker.Deliver(request, luna::buffer(buffer), queue) != Delivery::Failed) return 4;
    if (!queue.Pop()) return 5;
    if (broker.Deliver(request, luna::buffer(buffer), queue) != Delivery::Emitted) return 6;
    Collector collector{};
    if (!queue.flush(collector)) return 7;
    return queue.size() == 0 && collector.count == 2 ? 0 : 8;
}
