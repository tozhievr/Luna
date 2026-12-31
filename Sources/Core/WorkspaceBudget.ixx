/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export namespace luna
{
    // Lowering uses the same workspace as semantic analysis. A record owns
    // a scope and a callable owns a signature. Neither needs a smaller
    // independent table in the backend.
    struct WorkspaceBudget
    {
        static constexpr unsigned scopes = 512;
        static constexpr unsigned signatures = 1024;
        static constexpr unsigned modules = 256;
        static constexpr unsigned moduleBytes = 1024 * 1024;
        static constexpr unsigned activeBytes = 2 * moduleBytes;
        static constexpr unsigned codeBytes = 2 * 1024 * 1024;
    };
}
