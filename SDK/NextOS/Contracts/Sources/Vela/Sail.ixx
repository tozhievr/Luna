/*
    NextOS - Contracts
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Vela.Wire;
import Vela.Crypto;
import Vela.JCS;

// Freestanding Sail (.sail) container parser, Ed25519 signature verifier,
// Index.json streaming validator, path/case-fold collision checker, and
// body SHA-256 verifier conforming to RFC-0004 §§3.2 and 3.3.
// Zero preprocessor directives, zero heap.

export namespace next::vela::sail {

struct PathHashSlot {
    u64 lower_h1{0ull};
    u64 lower_h2{0ull};
    u64 exact_h1{0ull};
    u64 exact_h2{0ull};
    u8  kind{0u}; // 0=empty, 1=dir, 2=file
};

struct SailSummary {
    SailHeader header{};
    Digest32   publisher_id{};
    u32        file_count{0u};
    u64        payload_bytes{0ull};
    ByteSlice  index_json{};
    ByteSlice  manifest_json{};
};

namespace detail {

[[nodiscard]] constexpr auto ascii_lower(u8 c) noexcept -> u8 {
    return (c >= 'A' && c <= 'Z') ? static_cast<u8>(c + 32u) : c;
}

constexpr void fnv128_step(u8 b, u64& h1, u64& h2) noexcept {
    h1 ^= b;
    h1 *= 1099511628211ull;
    h2 ^= static_cast<u64>(b) + 0x9e3779b97f4a7c15ull;
    h2 *= 14695981039346656037ull;
}

struct HashTable {
    PathHashSlot* slots{nullptr};
    usize         cap{0u};

    [[nodiscard]] constexpr auto insert(u64 lh1, u64 lh2, u64 eh1, u64 eh2, u8 kind) noexcept -> LoadError {
        if (!slots || cap == 0u) return LoadError::E_NOSPACE;
        usize idx = static_cast<usize>(lh1 % cap);
        for (usize step = 0u; step < cap; ++step) {
            PathHashSlot& s = slots[idx];
            if (s.kind == 0u) {
                s = { lh1, lh2, eh1, eh2, kind };
                return LoadError::Ok;
            }
            if (s.lower_h1 == lh1 && s.lower_h2 == lh2) {
                if (s.exact_h1 != eh1 || s.exact_h2 != eh2) {
                    return LoadError::E_LAYOUT; // ASCII case-fold collision
                }
                if (s.kind != kind) {
                    return LoadError::E_LAYOUT; // file/directory conflict
                }
                if (kind == 2u) {
                    return LoadError::E_LAYOUT; // duplicate file
                }
                return LoadError::Ok; // shared directory prefix
            }
            idx = (idx + 1u) % cap;
        }
        return LoadError::E_NOSPACE;
    }

    [[nodiscard]] constexpr auto insert_path(StrView path) noexcept -> LoadError {
        u64 lh1 = 14695981039346656037ull, lh2 = 0xcbf29ce484222325ull;
        u64 eh1 = 14695981039346656037ull, eh2 = 0xcbf29ce484222325ull;
        for (usize i = 0u; i < path.size; ++i) {
            u8 const b = static_cast<u8>(path.data[i]);
            if (b == '/') {
                LoadError const err = insert(lh1, lh2, eh1, eh2, 1u);
                if (err != LoadError::Ok) return err;
            }
            fnv128_step(ascii_lower(b), lh1, lh2);
            fnv128_step(b, eh1, eh2);
        }
        return insert(lh1, lh2, eh1, eh2, 2u);
    }
};

struct StreamCtx {
    ByteSlice    stream{};
    u64          body_cursor{0ull};
    u64          body_end{0ull};
    HashTable    table{};
    bool         saw_manifest{false};
    ByteSlice    manifest_bytes{};
    Digest32     expected_publisher{};
    u32          file_count{0u};
    u64          payload_bytes{0ull};
    LoadDiag*    diag{nullptr};
};

[[nodiscard]] inline auto on_index_entry(void* raw_ctx, u32 index, jcs::IndexEntry const& ent) noexcept -> LoadError {
    auto& ctx = *static_cast<StreamCtx*>(raw_ctx);

    // Check forbidden top-level prefixes (§3.2).
    if (str_starts_with(ent.path, str_from_cstr("Private/")) || str_eq(ent.path, "Private") ||
        str_starts_with(ent.path, str_from_cstr("Seal/")) || str_eq(ent.path, "Seal")) {
        set_diag(ctx.diag, LoadError::E_LAYOUT, Stage::Sail, 0u, index);
        return LoadError::E_LAYOUT;
    }
    bool const is_manifest = str_eq(ent.path, "Manifest.json");
    bool const is_code = str_starts_with(ent.path, str_from_cstr("Code/"));
    bool const is_res  = str_starts_with(ent.path, str_from_cstr("Resources/"));
    bool const is_dbg  = str_starts_with(ent.path, str_from_cstr("Debug/"));
    if (!is_manifest && !is_code && !is_res && !is_dbg) {
        set_diag(ctx.diag, LoadError::E_LAYOUT, Stage::Sail, 0u, index);
        return LoadError::E_LAYOUT;
    }
    if (is_dbg && !str_ends_with(ent.path, str_from_cstr(".luma"))) {
        set_diag(ctx.diag, LoadError::E_LAYOUT, Stage::Sail, 0u, index);
        return LoadError::E_LAYOUT;
    }
    if (is_code && !(str_starts_with(ent.path, str_from_cstr("Code/x86_64/")) ||
                     str_starts_with(ent.path, str_from_cstr("Code/arm64/")))) {
        set_diag(ctx.diag, LoadError::E_LAYOUT, Stage::Sail, 0u, index);
        return LoadError::E_LAYOUT;
    }

    // Check file/dir conflict and ASCII case-fold collision.
    LoadError const perr = ctx.table.insert_path(ent.path);
    if (perr != LoadError::Ok) {
        set_diag(ctx.diag, perr, Stage::Sail, 0u, index);
        return perr;
    }

    // Bounds & SHA-256 check on the concatenated file body in the Sail stream.
    if (!check_range(ctx.body_end, ctx.body_cursor, ent.size)) {
        set_diag(ctx.diag, LoadError::E_BOUNDS, Stage::Sail, 0u, index);
        return LoadError::E_BOUNDS;
    }
    ByteSlice const body = ctx.stream.sub(static_cast<usize>(ctx.body_cursor), static_cast<usize>(ent.size));
    Digest32 const actual = crypto::sha256(body);
    if (!digest_eq(actual, ent.sha256)) {
        set_diag(ctx.diag, LoadError::E_IDENTITY, Stage::Sail, 0u, index, &actual);
        return LoadError::E_IDENTITY;
    }

    if (is_manifest) {
        ctx.saw_manifest = true;
        ctx.manifest_bytes = body;
    }
    ctx.body_cursor += ent.size;
    ctx.payload_bytes += ent.size;
    ++ctx.file_count;
    return LoadError::Ok;
}

struct DeclaredCodeChecker {
    u64 hashes[258]{};
    u32 count{0u};
    bool ok{true};

    constexpr void add_path(StrView p) noexcept {
        u64 h1 = 14695981039346656037ull, h2 = 0xcbf29ce484222325ull;
        for (usize i = 0u; i < p.size; ++i) fnv128_step(static_cast<u8>(p.data[i]), h1, h2);
        u64 const h = h1 ^ (h2 * 31ull);
        for (u32 i = 0u; i < count; ++i) {
            if (hashes[i] == h) { ok = false; return; } // duplicate declared code path
        }
        if (count >= 258u) { ok = false; return; }
        hashes[count++] = h;
    }

    [[nodiscard]] constexpr auto contains(StrView p) const noexcept -> bool {
        u64 h1 = 14695981039346656037ull, h2 = 0xcbf29ce484222325ull;
        for (usize i = 0u; i < p.size; ++i) fnv128_step(static_cast<u8>(p.data[i]), h1, h2);
        u64 const h = h1 ^ (h2 * 31ull);
        for (u32 i = 0u; i < count; ++i) {
            if (hashes[i] == h) return true;
        }
        return false;
    }
};

struct CodeAuditCtx {
    DeclaredCodeChecker const* declared{nullptr};
    u32                        matched{0u};
};

[[nodiscard]] inline auto on_code_audit(void* raw_ctx, u32, jcs::IndexEntry const& ent) noexcept -> LoadError {
    auto& ac = *static_cast<CodeAuditCtx*>(raw_ctx);
    if (str_starts_with(ent.path, str_from_cstr("Code/"))) {
        if (!ac.declared->contains(ent.path)) return LoadError::E_LAYOUT;
        ++ac.matched;
    }
    return LoadError::Ok;
}

} // namespace detail

[[nodiscard]] inline auto parse_sail_header(ByteSlice buf, SailHeader& out) noexcept -> LoadError {
    out = {};
    if (!buf.data || buf.size < kSailHeaderBytes) return LoadError::E_BOUNDS;
    if (!decode_sail_header(buf, out)) return LoadError::E_BOUNDS;
    if (!mem_eq(out.magic, kSailMagic, 8u)) return LoadError::E_FORMAT_VERSION;
    if (out.major != kFormatMajor || out.minor != kFormatMinor) return LoadError::E_FORMAT_VERSION;
    if (out.zero != 0ull) return LoadError::E_LAYOUT;
    if (out.index_bytes == 0u || out.index_bytes > kMaxSailIndexBytes) return LoadError::E_BOUNDS;
    u64 min_total = 0ull;
    if (!checked_add(kSailPrefixBytes, out.index_bytes, min_total)) return LoadError::E_BOUNDS;
    if (out.total_bytes < min_total || out.total_bytes > kMaxSailTotalBytes) return LoadError::E_BOUNDS;
    return LoadError::Ok;
}

// Verify Sail Signature[96] = Ed25519 pubkey[32] || sig[64] over "NextOS.Sail.1\0" || Index.json.
[[nodiscard]] inline auto verify_sail_signature(ByteSlice sig96, ByteSlice index_json) noexcept -> bool {
    return crypto::ed25519_verify_sail(sig96, index_json);
}

// Full Sail stream validation (header + Ed25519 signature + Index.json +
// path/case-fold/prefix rules + Manifest.json + publisher match + Code/ audit +
// body SHA-256 + no truncation or tail bytes).
// Pass optional caller-supplied hash_scratch for packages with > ~250 paths.
[[nodiscard]] inline auto validate_sail_stream(ByteSlice stream, SailSummary& out,
                                               PathHashSlot* hash_scratch = nullptr,
                                               usize hash_scratch_cap = 0u,
                                               LoadDiag* diag = nullptr) noexcept -> LoadError {
    out = {};
    if (diag) *diag = {};

    SailHeader h{};
    LoadError herr = parse_sail_header(stream, h);
    if (herr != LoadError::Ok) {
        set_diag(diag, herr, Stage::Sail);
        return herr;
    }
    if (static_cast<u64>(stream.size) != h.total_bytes) {
        set_diag(diag, LoadError::E_BOUNDS, Stage::Sail);
        return LoadError::E_BOUNDS;
    }

    u64 const index_off = kSailPrefixBytes;
    u64 index_end = 0ull;
    if (!checked_add(index_off, h.index_bytes, index_end) || index_end > h.total_bytes) {
        set_diag(diag, LoadError::E_BOUNDS, Stage::Sail);
        return LoadError::E_BOUNDS;
    }

    ByteSlice const sig96 = stream.sub(static_cast<usize>(kSailHeaderBytes), static_cast<usize>(kSailSigBytes));
    ByteSlice const index_json = stream.sub(static_cast<usize>(index_off), static_cast<usize>(h.index_bytes));

    if (!verify_sail_signature(sig96, index_json)) {
        set_diag(diag, LoadError::E_IDENTITY, Stage::Sail);
        return LoadError::E_IDENTITY;
    }
    Digest32 const pub_id = crypto::derive_publisher_id(sig96.data);

    PathHashSlot default_slots[512]{};
    PathHashSlot* slots = hash_scratch ? hash_scratch : default_slots;
    usize const scap = hash_scratch ? hash_scratch_cap : 512u;
    for (usize i = 0u; i < scap; ++i) slots[i] = {};

    detail::StreamCtx sctx{};
    sctx.stream             = stream;
    sctx.body_cursor        = index_end;
    sctx.body_end           = h.total_bytes;
    sctx.table              = { slots, scap };
    sctx.expected_publisher = pub_id;
    sctx.diag               = diag;

    jcs::IndexVisitor vis{ &sctx, &detail::on_index_entry };
    u32 idx_count = 0u;
    u64 idx_total = 0ull;
    LoadError ierr = jcs::validate_index_json(index_json, idx_count, idx_total, &vis);
    if (ierr != LoadError::Ok) {
        if (diag && diag->code == LoadError::Ok) set_diag(diag, ierr, Stage::Sail);
        return ierr;
    }

    // Exact length match: no trailing bytes or truncation.
    if (sctx.body_cursor != h.total_bytes || (kSailPrefixBytes + h.index_bytes + idx_total) != h.total_bytes) {
        set_diag(diag, LoadError::E_BOUNDS, Stage::Sail);
        return LoadError::E_BOUNDS;
    }
    if (!sctx.saw_manifest) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Sail);
        return LoadError::E_LAYOUT;
    }

    // Validate Manifest.json and verify publisher matches SHA-256(Ed25519 pubkey).
    detail::DeclaredCodeChecker declared{};
    struct CollectCtx {
        detail::DeclaredCodeChecker* dec;
    } collect_ctx{ &declared };

    jcs::ManifestTargetVisitor mvis{
        &collect_ctx,
        [](void* c, Isa, jcs::ManifestRayRef const& ray) noexcept -> bool {
            if (!ray.is_system) {
                static_cast<CollectCtx*>(c)->dec->add_path(ray.path);
                return static_cast<CollectCtx*>(c)->dec->ok;
            }
            return true;
        }
    };

    jcs::ManifestSummary ms{};
    LoadError merr = jcs::validate_manifest_json(sctx.manifest_bytes, ms, &mvis);
    if (merr != LoadError::Ok) {
        set_diag(diag, merr, Stage::Json);
        return merr;
    }
    if (!digest_eq(ms.publisher, pub_id)) {
        set_diag(diag, LoadError::E_IDENTITY, Stage::Sail, 0u, 0u, &ms.publisher);
        return LoadError::E_IDENTITY;
    }
    if (ms.x86_64.present) declared.add_path(ms.x86_64.main_path);
    if (ms.arm64.present) declared.add_path(ms.arm64.main_path);
    if (!declared.ok) {
        set_diag(diag, LoadError::E_BOUNDS, Stage::Sail);
        return LoadError::E_BOUNDS;
    }

    // Ensure Code/ contains only declared files and every declared local file is present.
    detail::CodeAuditCtx audit{ &declared, 0u };
    jcs::IndexVisitor avis{ &audit, &detail::on_code_audit };
    u32 tmp_cnt = 0u;
    u64 tmp_tot = 0ull;
    LoadError aerr = jcs::validate_index_json(index_json, tmp_cnt, tmp_tot, &avis);
    if (aerr != LoadError::Ok || audit.matched != declared.count) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Sail);
        return LoadError::E_LAYOUT;
    }

    out.header        = h;
    out.publisher_id  = pub_id;
    out.file_count    = idx_count;
    out.payload_bytes = idx_total;
    out.index_json    = index_json;
    out.manifest_json = sctx.manifest_bytes;
    return LoadError::Ok;
}

} // namespace next::vela::sail
