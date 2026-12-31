/*
    NextOS - File-based module paths in an owner checkout
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import NextOS.Update.SourceTree;

export namespace next::update::source
{
    // Only signed repository entries can introduce a workspace root.
    // The compiler and its PAL have an independent source map.
    auto ModuleRoot(Name Path) noexcept -> Name
    {
        if (Path.Compiler() || !Path.Valid(false)) return {};
        u32 Start{};
        u32 Components{};
        u32 Depth = 1;
        for (u32 I = 0; I < Path.Size; ++I)
        {
            if (Path.Data[I] != '/') continue;
            Name Part{Path.Data + Start, I - Start};
            if (Components == 0)
            {
                if (Part.Same("System") || Part.Same("Frameworks") ||
                    Part.Same("Applications")) Depth = 2;
                else if (Part.Same("Devices")) Depth = 3;
                else if (!Part.Same("Tessera") && !Part.Same("Kernel") && !Part.Same("Boot") &&
                         !Part.Same("ABI") && !Part.Same("SDK") &&
                         !Part.Same("Contracts") && !Part.Same("StandardLibrary"))
                    return {};
            }
            if (Components == Depth)
            {
                if (!Part.Same("Sources")) return {};
                return {Path.Data, I};
            }
            Start = I + 1;
            ++Components;
        }
        return {};
    }

    auto ModuleIdentifier(Name Part) noexcept -> bool
    {
        if (!Part.Data || !Part.Size || Part.Size > 64) return false;
        for (u32 I = 0; I < Part.Size; ++I)
        {
            char C = Part.Data[I];
            if ((C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z') || C == '_' ||
                (I && C >= '0' && C <= '9')) continue;
            return false;
        }
        return true;
    }

    // Reserve the recipe, entry points and compiler namespaces even on
    // case-insensitive filesystems. Only importable .ixx files participate.
    auto ModuleName(Name Relative) noexcept -> bool
    {
        if (!Relative.Valid(true) || Relative.After("Compiler/", true).Size ||
            Relative.Same(ShellModule, true) ||
            !Name{Relative.Data + Relative.Size - 4, 4}.Same(".ixx"))
            return false;
        u32 Start{};
        for (u32 I = 0; I <= Relative.Size - 4; ++I)
        {
            if (I < Relative.Size - 4 && Relative.Data[I] != '/') continue;
            if (!ModuleIdentifier({Relative.Data + Start, I - Start})) return false;
            Start = I + 1;
        }
        return true;
    }
}
