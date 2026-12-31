/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Host;

export namespace luna::native
{
    auto DarwinImage(Workspace& w) noexcept -> Id
    {
        return MachImage(w);
    }
}
