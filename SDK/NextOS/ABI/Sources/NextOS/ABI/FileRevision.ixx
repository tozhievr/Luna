/*
    NextOS - NextOS · version of a file on the mounted volume
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::abi
{
    // The inode changes across replacement. The volume assigns a new
    // monotonic modification time to in-place writes, including truncation.
    // An all-zero expected revision requests creation without replacement.
    struct FileRevision
    {
        u64 Inode{}, Modified{};

        auto Matches(const FileRevision& Other) const noexcept -> bool
        {
            return Inode == Other.Inode && Modified == Other.Modified;
        }
    };
    static_assert(sizeof(FileRevision) == 16);

    // A commit publishes the first file together with its dependent data.
    // Each entry is create-only or requires a matching file revision.
    // Removal requires an explicit revision and is never the leading entry.
    constexpr u32 FilesPerCommit = 64;
    constexpr u32 CommitBytes = 1u << 20;
    constexpr u32 RemoveRevision = 1;

    // An editor advertises identities, never the content of its drafts.
    // The table belongs to the process and dies with that process.
    struct DraftList
    {
        u64 Inodes[FilesPerCommit]{};
        u32 Count{};

        auto Contains(u64 Inode) const noexcept -> bool
        {
            if (!Inode) return false;
            for (u32 I{}; I < Count; ++I)
                if (Inodes[I] == Inode) return true;
            return false;
        }

        auto Add(u64 Inode) noexcept -> bool
        {
            if (!Inode || Contains(Inode)) return true;
            if (Count >= FilesPerCommit) return false;
            Inodes[Count++] = Inode;
            return true;
        }
    };

    struct FileChange
    {
        FileRevision Expected{};
        u64 Path{}, Content{};
        u32 Length{}, Size{}, Flags{}, Reserved{};
    };
    static_assert(sizeof(FileChange) == 48);

    // Success data0 and data1 identify the newly published first file.
    constexpr i64 Published = 0;
    constexpr i64 InMemory = 1;
    constexpr i64 Unconfirmed = 2;
}
