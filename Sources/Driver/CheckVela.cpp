/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Core.Session;
import pal.nextos;

using namespace luna;

Session session;

struct Diagnostics
{
    bool failed = false;

    auto operator()(Text line) -> void
    {
        if (!line.empty() && pal::nextos::console_write_stderr(&line[0], line.size()) != line.size())
        {
            failed = true;
        }
    }
};

// The caller supplies exactly one source buffer in LaunchV1. No trailing
// null is required. Keep the borrowed launch memory out of the syntax tree.
auto main(const pal::nextos::vela::launch_v1* launch) -> int
{
    if (pal::nextos::vela_bootstrap(launch) != pal::nextos::vela::loader_error::ok
        || !launch->args || !launch->args_len || launch->args_len > Session::sourceLimit
        || launch->args + launch->args_len < launch->args)
    {
        return 64;
    }
    auto source = reinterpret_cast<const char*>(launch->args);
    for (unsigned i = 0; i < launch->args_len; ++i)
    {
        session.source[i] = source[i];
    }
    Diagnostics diagnostics{};
    auto status = session.Analyze(launch->args_len, text("<launch>"), diagnostics);
    return diagnostics.failed ? 4 : status;
}
