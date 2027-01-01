/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

import Executable;
import Native.CommandLine;
import Runtime;

namespace luna::native
{
    Workspace workspace;

    auto Driver(int argc, char** argv) noexcept -> int
    {
        auto& w = workspace;
        Invocation job{};
        int result = PrepareCommand(w, job, 1, argc, argv);
        if (result >= 0) return result;
        bool ready = job.Object ? Program(w) : WindowsProgram(w);
        Id bytes = !ready ? 0 : job.Object ? CoffObject(w) : WindowsImage(w);
        return FinishCommand(w, job, ready, bytes);
    }
}

int main(int argc, char** argv)
{
    luna_host_init();
    if (argc <= 1)
    {
        argc = static_cast<int>(luna_host_argc());
        argv = luna_host_argv();
    }
    return luna::native::Driver(argc, argv);
}
