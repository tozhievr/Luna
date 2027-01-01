/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

import Executable;
import Native.CommandLine;

namespace luna::native
{
    Workspace workspace;

    auto Driver(int argc, char** argv) noexcept -> int
    {
        auto& w = workspace;
        Invocation job{};
        int result = PrepareCommand(w, job, 2, argc, argv);
        if (result >= 0) return result;
        bool ready = job.Object ? Program(w) : DarwinProgram(w);
        Id bytes = !ready ? 0 : job.Object ? MachObject(w) : DarwinImage(w);
        return FinishCommand(w, job, ready, bytes);
    }
}

int main(int argc, char** argv)
{
    return luna::native::Driver(argc, argv);
}
