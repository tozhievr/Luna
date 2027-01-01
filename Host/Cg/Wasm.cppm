export module Cg.Wasm;
import Cg.IR;

export namespace light::codegen
{
    [[nodiscard]] bool compile_to_wasm(
        Module const& module,
        ByteBuffer&   out,
        Diag*         diag
    );
}  // namespace light::codegen
