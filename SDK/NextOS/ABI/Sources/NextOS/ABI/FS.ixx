/*
    NextOS - Abi
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::abi {

// FsStat with this flag still resolves the path under ordinary file
// rights. Distinguish its result from a legacy size/type pair.
inline constexpr u16 FileSpaceRequest = 0x20u;
inline constexpr u32 FileSpaceResult = 0x46530000u;
inline constexpr u32 SpacePersistent = 1u;
inline constexpr u32 SpaceWritable = 2u;

// FsStat can read one bounded range and its revision under the same lock.
// The marker distinguishes the low 48 size bits from a legacy stat reply.
inline constexpr u16 FileWindowRequest = 0x40u;
inline constexpr u64 FileWindowResult = 0x4657000000000000ull;
inline constexpr u64 FileWindowSizeMask = 0x0000ffffffffffffull;
inline constexpr u32 FileWindowLimit = 128u << 10;

struct FileWindow
{
    u64 Output{}, Offset{}, Capacity{};
};

// FsReaddir pages use visible ordinals, exactly like single-entry reads.
// Kind is a hint (0 unknown, 1 regular, 2 directory), never a file handle.
inline constexpr u16 DirectoryPageRequest = 0x80u;
inline constexpr u32 DirectoryPageResult = 0x44520000u;
inline constexpr u32 DirectoryPageLimit = 32u;

struct DirectoryName
{
    char Name[64]{};
    u8 Length{}, Kind{};
};

static_assert(sizeof(FileWindow) == 24 && sizeof(DirectoryName) == 66);

struct FileSpace
{
    u64 Total{}, Free{};
    bool Persistent{}, Writable{};
};

enum class FsKind : u8 {
    Unknown = 0u,
    NextObj = 1u,
    Ntfs    = 2u,
    ExFat   = 3u,
    Fat32   = 4u,
};

enum class ObjTier : u8 {
    System = 0u,
    User   = 1u,
};

enum class ObjKind : u32 {
    Unknown = 0u,
    Code    = 1u,
    Doc     = 2u,
    AppVela  = 3u,
    Media   = 4u,
    Web     = 5u,
    Data    = 6u,
    Config  = 7u,
};

namespace ObjFlags {
inline constexpr u32 None    = 0u;
inline constexpr u32 Starred = 1u << 0;
inline constexpr u32 Lazy    = 1u << 1;
inline constexpr u32 FromUsb = 1u << 2;
} // namespace ObjFlags

namespace ObjMatchKind {
inline constexpr u8 None       = 0u;
inline constexpr u8 TitleExact = 1u;
inline constexpr u8 Tag        = 2u;
inline constexpr u8 Lexical    = 3u;
inline constexpr u8 Semantic   = 4u;
inline constexpr u8 Fuzzy      = 5u;
} // namespace ObjMatchKind

enum class CatalogOp : u16
{
    Query          = 1u,
    Snapshot = 2u,
    GetMeta        = 3u,
    ReadRange      = 4u,
    CreateOrUpdate = 5u,
    SetTags        = 6u,
    SetStar        = 7u,
    Delete         = 8u,
    PendingIndex   = 17u,
    PublishIndex   = 18u,
};

enum class VolumeOp : u16
{
    ListVolumes    = 9u,
    ReadVolDir     = 10u,
    ReadVolFile    = 11u,
    ImportFromVol  = 12u,
    ExportToVol    = 13u,
    VolWriteFile   = 14u,
    VolMkdir       = 15u,
    VolDelete      = 16u,
    // A process owns one cursor. Offset zero pins the removable volume.
    ReadStream     = 17u,
};

inline constexpr u32 kObjMaxTags     = 8u;
inline constexpr u32 kObjEmbedDims   = 64u;
inline constexpr u32 kMaxExtVolumes  = 8u;

struct ObjMetaRec {
    u64  obj_id{};
    u64  size{};
    u64  modified_ts{};
    u32  kind{};
    u32  flags{};
    u32  origin_vol{};
    u32  crc32c{};
    char title[96]{};
    char mime[32]{};
    char lens[24]{};
    char tags[8][24]{};
    u8   tag_count{};
    u8   tier{};
    u8   indexed{};
    u8   reserved[5]{};
    u8   embedding[64]{};
};

static_assert(sizeof(ObjMetaRec) == 456);
static_assert(alignof(ObjMetaRec) == 8);

inline constexpr u32 kCatalogLimit = 384u;

struct FileRecord
{
    ObjMetaRec meta{};
    char snippet[384]{};
};
static_assert(sizeof(FileRecord) == 840);

struct ObjSearchHit {
    ObjMetaRec meta{};
    u16        score_permille{};
    u8         match_kind{};
    u8         reserved[5]{};
};

static_assert(sizeof(ObjSearchHit) == 464);
static_assert(alignof(ObjSearchHit) == 8);

struct ExtVolInfo {
    u32  vol_id{};
    u8   fs_kind{};
    u8   readonly{};
    u8   removable_usb{};
    u8   mounted{};
    u64  dev_id{};
    u64  total_bytes{};
    u64  used_bytes{};
    u32  sector_size{};
    u32  cluster_size{};
    u64  part_lba{};
    u64  part_sectors{};
    char label[48]{};
    char fs_name[16]{};
    char serial_str[24]{};
};

static_assert(sizeof(ExtVolInfo) == 144);
static_assert(alignof(ExtVolInfo) == 8);

struct ExtDirEntry {
    u64  size{};
    u64  modified_ts{};
    u32  cluster_or_mft{};
    u8   is_dir{};
    u8   attrs{};
    u8   reserved[2]{};
    char name[128]{};
    char full_path[256]{};
};

static_assert(sizeof(ExtDirEntry) == 408);
static_assert(alignof(ExtDirEntry) == 8);

// Request POD payloads for file catalog and volume calls
struct ObjQueryReq {
    u32  kind_filter{};
    u32  flags_mask{};
    char tag[24]{};
    char lens[24]{};
};

static_assert(sizeof(ObjQueryReq) == 56);
static_assert(alignof(ObjQueryReq) == 4);

struct ObjReadRangeReq {
    u64 obj_id{};
    u64 offset{};
    u64 out_buf{};
    u64 cap{};
};

static_assert(sizeof(ObjReadRangeReq) == 32);
static_assert(alignof(ObjReadRangeReq) == 8);

struct ObjCreateReq {
    u64  obj_id{};
    u64  data_ptr{};
    u64  data_len{};
    u32  kind{};
    u32  flags{};
    char title[96]{};
    char lens[24]{};
    char tags_csv[128]{};
};

static_assert(sizeof(ObjCreateReq) == 280);
static_assert(alignof(ObjCreateReq) == 8);

struct ObjSetTagsReq {
    u64  obj_id{};
    char tags_csv[192]{};
};

static_assert(sizeof(ObjSetTagsReq) == 200);
static_assert(alignof(ObjSetTagsReq) == 8);

struct ObjVolDirReq {
    u32  vol_id{};
    u32  max_count{};
    u64  out_ptr{};
    char path[256]{};
    u64  reserved{};
};

static_assert(sizeof(ObjVolDirReq) == 280);
static_assert(alignof(ObjVolDirReq) == 8);

struct ObjVolFileReq {
    u32  vol_id{};
    u32  reserved{};
    u64  offset{};
    u64  out_ptr{};
    u64  cap{};
    char path[256]{};
};

static_assert(sizeof(ObjVolFileReq) == 288);
static_assert(alignof(ObjVolFileReq) == 8);

struct ObjVolImportReq {
    u32  vol_id{};
    u32  reserved{};
    char path[256]{};
    char tags_csv[128]{};
};

static_assert(sizeof(ObjVolImportReq) == 392);
static_assert(alignof(ObjVolImportReq) == 4);

struct ObjVolExportReq {
    u64  obj_id{};
    u32  vol_id{};
    u32  reserved{};
    char dest_path[256]{};
};

static_assert(sizeof(ObjVolExportReq) == 272);
static_assert(alignof(ObjVolExportReq) == 8);

struct ObjVolWriteReq {
    u32  vol_id{};
    u32  reserved{};
    u64  data_ptr{};
    u64  data_len{};
    char path[256]{};
};

static_assert(sizeof(ObjVolWriteReq) == 280);
static_assert(alignof(ObjVolWriteReq) == 8);

struct ObjVolPathReq {
    u32  vol_id{};
    u32  reserved{};
    char path[256]{};
};

static_assert(sizeof(ObjVolPathReq) == 264);
static_assert(alignof(ObjVolPathReq) == 4);

} // namespace next::abi
