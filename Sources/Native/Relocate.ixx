/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Functions;

export namespace luna::native
{
    auto Link(Workspace& w, Id constants, Id data, Id zeros) noexcept -> void
    {
        for (Id i = 0; i < w.Fixups; ++i)
        {
            const auto& fixup = w.References[i];
            if (fixup.Section)
            {
                Fail(w, "image requires a relocatable address table");
                return;
            }
            const auto& label = w.Labels[fixup.Target];
            Id address = label.Offset;
            if (label.Section == ConstSection) address += constants;
            else if (label.Section == DataSection) address += data + w.DataSize - DataLimit;
            else if (label.Section == ZeroSection) address += zeros;
            else if (label.Section != TextSection)
            {
                Fail(w, "undefined relocation target");
                return;
            }
            Id delta = address + fixup.Addend - fixup.Site - 4;
            Little(w.Image + fixup.Site, delta, 4);
        }
    }
}
