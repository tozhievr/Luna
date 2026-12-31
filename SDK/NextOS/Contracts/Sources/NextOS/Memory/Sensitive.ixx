/*
    NextOS - explicit erasure of temporary private data
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::sensitive
{
    // Each store is observable even when the buffer is about to leave
    // scope, return to an allocator or go back to an IPC producer.
    inline void Erase(void* Data, abi::usize Count) noexcept
    {
        auto* Bytes = static_cast<volatile abi::u8*>(Data);
        for (abi::usize I = 0; I < Count; ++I) Bytes[I] = 0;
    }
}
