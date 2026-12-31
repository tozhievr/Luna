/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Host;

export namespace luna::native
{
    auto WindowsImage(Workspace& w) noexcept -> Id
    {
        return PeImage(w);
    }
}
