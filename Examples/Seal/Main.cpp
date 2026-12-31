/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

import Abi;

int start(void* block)
{
    const auto* call = static_cast<const seal::CallFrame*>(block);
    if (!call || call->Version != 1) return 3;
    return 0;
}
