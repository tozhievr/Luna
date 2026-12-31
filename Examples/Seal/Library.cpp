/*
    Luna - C++ Compiler
    MIT Licensed Component
    A single synchronous service on the SEAL/L wire.
*/

import Abi;
import Types;
import Bytes;

struct Operands
{
    unsigned Left;
    unsigned Right;
};

enum class OperandsTags : unsigned { Left = 1, Right = 2 };
enum class SealSlots : unsigned { Sum = 0 };
using SumInput = Operands;
using SumOutput = unsigned;

int Sum(void* address)
{
    auto* call = static_cast<seal::CallFrame*>(address);
    if (!call || call->Version != 1 || call->Phase || call->FramePtr || call->Reserved ||
        call->WaitId || call->Written || !call->InputPtr || call->InputLen != 8 ||
        !call->OutputPtr || call->OutputCap != 4) return 3;
    const auto* data = reinterpret_cast<const seal::u8*>(call->InputPtr);
    unsigned value = seal::LoadU32(data) + seal::LoadU32(data + 4);
    seal::StoreU32(reinterpret_cast<seal::u8*>(call->OutputPtr), value);
    call->Written = 4;
    return 0;
}
