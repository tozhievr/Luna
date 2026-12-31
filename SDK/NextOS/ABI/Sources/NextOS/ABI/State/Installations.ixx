/*
    NextOS - NextState · installed application objects
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;
export import NextOS.ABI.State.Objects;

export namespace next::abi::state
{
    constexpr u32 MaximumPackages = 4096;
    constexpr u32 PackageBatch = 4;
    constexpr u32 MaximumInfo = 4096;
    constexpr u32 MaximumTypes = 512;

    enum class EntryPoint : u32 { Tool, Component, Panel, Service };
    enum class Availability : u32
    {
        Unknown, Ready, MissingProgram, WrongBuild, MissingStorage, WrongInfo, WrongTypes, Unavailable
    };

    struct Package
    {
        char Name[24]{};
        u8 Build[32]{};
        char Identity[48]{};
        EntryPoint Entry{};
        u32 Offset{}, Length{}, Types{};
    };
    static_assert(sizeof(Package) == 120);

    // The storage root is an identity-derived path. A descriptor never
    // supplies a VFS path or expands the set of launch capabilities.
    struct Installation
    {
        Package Bundle{};
        Availability Status{};
        char Manifest[MaximumInfo]{};
        char Associations[MaximumTypes]{};
    };

    struct Installations
    {
        Info State{};
        u64 Generation{};
        u32 Next{}, Count{};
        Installation Items[PackageBatch]{};
    };
}
