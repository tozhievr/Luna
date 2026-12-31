/*
    NextOS - Contracts · UTF-8 scalar values
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::text::utf8
{
    using next::abi::u8;
    using next::abi::u32;
    using next::abi::usize;

    struct Scalar
    {
        u32 Value{};
        usize Next{};
        bool Valid{};
    };

    // Reject overlong sequences, surrogate halves and out-of-range values.
    // In a display-only buffer a malformed byte still advances the iterator.
    inline auto Decode(const char* Text, usize Size, usize Start) noexcept -> Scalar
    {
        if (Start >= Size) return {0, Size, false};
        u32 Head = static_cast<u8>(Text[Start]);
        if (Head < 0x80) return {Head, Start + 1, true};
        Scalar Invalid{0xfffd, Start + 1, false};
        if (Head < 0xc2 || Head > 0xf4) return Invalid;
        u32 Count = Head < 0xe0 ? 2 : Head < 0xf0 ? 3 : 4;
        if (Size - Start < Count) return Invalid;
        u32 Value = Head & (0x7fu >> Count);
        for (u32 Index = 1; Index < Count; ++Index)
        {
            u32 Byte = static_cast<u8>(Text[Start + Index]);
            if ((Byte & 0xc0) != 0x80) return Invalid;
            Value = (Value << 6) | (Byte & 63);
        }
        if ((Count == 3 && Value < 0x800) || (Count == 4 && Value < 0x10000) ||
            (Value >= 0xd800 && Value <= 0xdfff) || Value > 0x10ffff) return Invalid;
        return {Value, Start + Count, true};
    }

    inline auto Encode(u32 Value, char* Bytes) noexcept -> u32
    {
        if (Value > 0x10ffff || (Value >= 0xd800 && Value <= 0xdfff)) return 0;
        if (Value < 0x80)
        {
            Bytes[0] = static_cast<char>(Value);
            return 1;
        }
        u32 Length = Value < 0x800 ? 2 : Value < 0x10000 ? 3 : 4;
        for (u32 Index = Length; Index > 1; --Index)
        {
            Bytes[Index - 1] = static_cast<char>(0x80 | (Value & 63));
            Value >>= 6;
        }
        u32 Lead = Length == 2 ? 0xc0 : Length == 3 ? 0xe0 : 0xf0;
        Bytes[0] = static_cast<char>(Lead | Value);
        return Length;
    }

    inline auto Valid(const char* Text, usize Size) noexcept -> bool
    {
        for (usize Offset = 0; Offset < Size;)
        {
            auto Unit = Decode(Text, Size, Offset);
            if (!Unit.Valid) return false;
            Offset = Unit.Next;
        }
        return true;
    }
}
