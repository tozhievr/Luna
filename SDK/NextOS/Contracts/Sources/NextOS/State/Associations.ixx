/*
    NextOS - System file associations
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::state::handlers
{
    using abi::u32;

    struct Application
    {
        char const* Name;
        char const* Identity;
        char const* Types;
        char const* Executable;
    };

    // The order of the first four entries and the first 17 types is part
    // of the original preference record. New types are appended only.
    inline constexpr Application Apps[]{
        {"NextVault", "org.nextos.files", "/Applications/NextVault.app/Contents/FileTypes",
         "/Applications/NextVault.app/Contents/Executables/NextVault.vela"},
        {"NextNotes", "org.nextos.notes", "/Applications/NextNotes.app/Contents/FileTypes",
         "/Applications/NextNotes.app/Contents/Executables/NextNotes.vela"},
        {"NextStudio", "org.nextos.studio", "/Applications/NextStudio.app/Contents/FileTypes",
         "/Applications/NextStudio.app/Contents/Executables/NextStudio.vela"},
        {"NextWeb", "org.nextos.browser", "/Applications/NextWeb.app/Contents/FileTypes",
         "/Applications/NextWeb.app/Contents/Executables/NextWeb.vela"}
    };

    struct Format
    {
        char const* Suffix;
        char const* Description;
        u32 Mask;
    };

    inline constexpr u32 Plain = 7, Code = 5;
    inline constexpr Format Formats[]{
        {"txt", "Plain text", Plain}, {"md", "Markdown", Plain}, {"json", "JSON", Code},
        {"log", "Log", Plain}, {"cpp", "C++", Code}, {"conf", "Config", Code},
        {"html", "HTML", Code | 8}, {"css", "CSS", Code}, {"js", "JavaScript", Code},
        {"csv", "CSV", Plain}, {"xml", "XML", Code}, {"h", "C/C++", Code},
        {"png", "PNG", 1}, {"jpg", "JPEG", 1}, {"jpeg", "JPEG", 1},
        {"bmp", "Bitmap", 1}, {"zip", "ZIP", 1}, {"ts", "TypeScript", Code},
        {"tsx", "TypeScript JSX", Code}, {"ixx", "C++ module", Code},
        {"nextbuild", "NextBuild", Code}, {"jsonl", "JSON Lines", Code}
    };
    constexpr u32 Count = sizeof(Apps) / sizeof(Application);
    constexpr u32 Total = sizeof(Formats) / sizeof(Format);
    static_assert(Total <= 32 && Count <= 32);
}
