/*
    NextOS - Nami single producer ring layout
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Nami.Wire;
import NextOS.ABI.Types;

export namespace next::nami
{
    struct alignas(64) Cursor
    {
        u64 Position{};
        u8 Padding[56]{};

        u64 Read() const
        {
            return __atomic_load_n(&Position, __ATOMIC_ACQUIRE);
        }

        void Publish(u64 Value)
        {
            __atomic_store_n(&Position, Value, __ATOMIC_RELEASE);
        }
    };

    struct RingHeader
    {
        Cursor SubmittedHead;
        Cursor SubmittedTail;
        Cursor CompletedHead;
        Cursor CompletedTail;
    };

    static_assert(sizeof(Cursor) == 64 && sizeof(RingHeader) == 256);

    constexpr u64 SubmissionOffset(u64 Capacity, u64 Index)
    {
        return sizeof(RingHeader) + (Index & (Capacity - 1)) * sizeof(Sqe);
    }

    constexpr u64 CompletionOffset(u64 Capacity, u64 Index)
    {
        return sizeof(RingHeader) + Capacity * sizeof(Sqe) +
               (Index & (Capacity - 1)) * sizeof(Cqe);
    }

    constexpr u64 RingBytes(u64 Capacity)
    {
        return sizeof(RingHeader) + Capacity * (sizeof(Sqe) + sizeof(Cqe));
    }
}
