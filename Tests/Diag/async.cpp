/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Diagnostics.Async;

using namespace luna;
using namespace luna::diag;

struct Writer
{
    int count = 1;
    auto operator()(Text line) noexcept -> bool
    {
        if (!count || line.empty()) return false;
        --count;
        return true;
    }
};

auto main() -> int
{
    char storage[256];
    TextQueue queue(luna::buffer(storage), 128);
    Writer writer{};
    AsyncDrain<Writer> job(queue, writer);
    if (job.start()) return 1;
    Broker broker{};
    Request request{};
    request.code = ErrorCode::LexerUnterminatedComment;
    char message[128];
    for (int i = 0; i < 2; ++i)
    {
        if (broker.Deliver(request, luna::buffer(message), queue) != Delivery::Emitted) return 2;
    }
    if (!job.start()) return 3;
    if (job.join() || queue.size() != 1 || writer.count != 0) return 4;
    writer.count = 1;
    if (!job.start()) return 5;
    if (!job.join()) return 6;
    return !queue.size() && !writer.count ? 0 : 7;
}
