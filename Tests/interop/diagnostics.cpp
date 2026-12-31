/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Diagnostics.Queue;
import std.collections.string;

using namespace luna;
using namespace luna::diag;

struct Log
{
    std::string text;

    auto operator()(Text line) -> bool
    {
        for (unsigned i = 0; i < line.size(); ++i) text.push_back(line[i]);
        return true;
    }
};

auto main() -> int
{
    Log log{};
    char storage[512];
    TextQueue queue(luna::buffer(storage), 256);
    Broker broker{};
    char message[128];
    Request request{};
    request.code = ErrorCode::LexerUnterminatedComment;
    if (broker.Deliver(request, luna::buffer(message), queue) != Delivery::Emitted)
        return 1;
    if (!queue.flush(log)) return 2;
    return log.text.size() > 16 && log.text[0] == 'e' && log.text[6] == 'L' ? 0 : 3;
}
