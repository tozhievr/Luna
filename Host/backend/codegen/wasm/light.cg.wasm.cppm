export module light.cg.wasm;
import light.cg.ir;

export namespace light::codegen
{
    [[nodiscard]] bool compile_to_wasm(
        Module const& module,
        ByteBuffer&   out,
        Diag*         diag
    );
}  // namespace light::codegen
