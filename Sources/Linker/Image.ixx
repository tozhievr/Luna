/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Linker.Elf;

export namespace luna::link
{
    // Code and mutable storage never share a page.
    struct Image
    {
        char bytes[512];
        unsigned size = 0;

        auto Put(Word x, unsigned width = 4) noexcept -> void
        {
            for (unsigned i = 0; i < width; ++i)
            {
                bytes[size++] = static_cast<char>(x & 255);
                x >>= 8;
            }
        }

        auto Build(const Plan& plan, Index machine) noexcept -> void
        {
            Word base = 0x400000;
            size = 0;
            Put(0x464c457f); Put(0x010102); Put(0, 8);
            Put(2, 2); Put(machine, 2); Put(1);
            Put(base + plan.entry, 8); Put(64, 8); Put(0, 8);
            Put(0); Put(64, 2); Put(56, 2); Put(plan.data_start ? 3 : 2, 2);
            Put(0, 2); Put(0, 2); Put(0, 2);
            Put(1); Put(5); Put(0, 8); Put(base, 8); Put(base, 8);
            Put(plan.text_end, 8); Put(plan.text_end, 8); Put(65536, 8);
            if (plan.data_start)
            {
                Word start = plan.data_start;
                Word length = plan.length - start;
                Put(1); Put(6); Put(start, 8); Put(base + start, 8); Put(base + start, 8);
                Put(length, 8); Put(length, 8); Put(4096, 8);
            }
            Put(0x6474e551); Put(6);
            for (Index i = 0; i < 5; ++i) Put(0, 8);
            Put(16, 8);
        }
    };
}
