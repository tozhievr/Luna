/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

import Executable;
import Native.CommandLine;
import Native.Image;

namespace luna::native
{
    Workspace workspace;

    auto Driver(int argc, char** argv) noexcept -> int
    {
        auto& w = workspace;
        Invocation job{};
        int result = PrepareCommand(w, job, 0, argc, argv);
        if (result >= 0) return result;
        if (job.Target == 3)
        {
            bool ready = Program(w);
            Id bytes = !ready ? 0 : job.Object ? ElfObject(w) : Image(w);
            return FinishCommand(w, job, ready, bytes);
        }
        bool ready = job.Object ? LinuxObject(w, job.Runtime) : job.Target == 1 ? WindowsProgram(w)
            : job.Target == 2 ? DarwinProgram(w) : LinuxProgram(w);
        Id bytes = !ready ? 0 : job.Object ? (job.Target == 1 ? CoffObject(w)
            : job.Target == 2 ? MachObject(w) : ElfObject(w))
            : job.Target == 1 ? PeImage(w) : job.Target == 2 ? MachImage(w) : LinuxImage(w);
        return FinishCommand(w, job, ready, bytes);
    }
}

int main(int argc, char** argv)
{
    return luna::native::Driver(argc, argv);
}
