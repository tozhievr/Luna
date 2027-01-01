/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.FoldCode;

export namespace luna::native
{
    struct ArrayInput
    {
        Id Slot;
        bool Array;
        Word Bits;
    };

    struct ArrayLoop
    {
        Id TypeId;
        Id Output;
        Id Op;
        Id Count;
        Id Used;
        bool ProductFirst;
        bool Fused;
        ArrayInput Inputs[3];
    };

    auto InputRegister(Id index) noexcept -> Id
    {
        return index == 0 ? 8 : index == 1 ? 9 : 11;
    }

    auto VectorRegister(Id reg, Id source) noexcept -> Byte
    {
        return static_cast<Byte>(0xc0 | (reg << 3) | source);
    }

    auto ArrayAddress(Workspace& w, Id type, Id width, Id reg, Id base, Id group) noexcept -> void
    {
        One(w, static_cast<Byte>((group ? 0x44 : 0x04) | (reg << 3)));
        One(w, static_cast<Byte>((w.Shapes[type].Size == 8 ? 0xc8 : 0x88) | (base & 7)));
        if (!group) return;
        Id displacement = width ? width / 8 : w.Shapes[type].Size;
        One(w, static_cast<Byte>(width == 512 ? group : group * displacement));
    }

    // A forward traversal can reuse the input buffer or overwrite elements
    // already read. Only a destination starting inside the unread suffix
    // requires the original scalar load/store order.
    auto CheckOverlap(Workspace& w, Id reg, Id type, Id scalar, Id output = 0) noexcept -> void
    {
        Emit(w, output >= 8 ? 0x894d : 0x8949, 2);
        One(w, VectorRegister(output & 7, 2)); // mov r10,output
        Emit(w, 0x294d, 2);
        One(w, VectorRegister(reg & 7, 2)); // sub r10,source
        Id safe = LabelId(w);
        Emit(w, 0x860f, 2); // jbe safe
        Relative(w, safe);
        Emit(w, 0xeac149, 3);
        One(w, w.Shapes[type].Size == 8 ? 3 : 2);
        Emit(w, 0xd23949, 3); // cmp r10,rdx
        Emit(w, 0x820f, 2);
        Relative(w, scalar);
        Here(w, safe);
    }
}
