/*
    NextOS - Contracts
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Vela.Wire;
import Vela.Crypto;

// Freestanding zero-allocation structural parser & validator for Vela (.vela)
// and Ray (.ray) images conforming to RFC-0004 §§4 and 11.1.
// Zero preprocessor directives, zero heap, zero reinterpret_cast.

export namespace next::vela {

struct TableSpan {
    bool present{false};
    u64  fo{0ull};
    u64  count{0ull};
    u64  bytes{0ull};
};

struct ParsedImage {
    ByteSlice  raw{};
    VelaHeader header{};
    u64        page_bytes{0ull};
    u32        rx_count{0u};
    u32        skipped_optional_tables{0u};
    u64        meta_table_bytes{0ull};
    Digest32   computed_build_id{};

    TableSpan  map{};
    TableSpan  need{};
    TableSpan  take{};
    TableSpan  give{};
    TableSpan  names{};
    TableSpan  ask{};
    TableSpan  warm{};
    TableSpan  debug{};

    [[nodiscard]] constexpr auto kind() const noexcept -> ImageKind {
        return static_cast<ImageKind>(header.kind);
    }

    [[nodiscard]] constexpr auto isa() const noexcept -> Isa {
        return static_cast<Isa>(header.isa);
    }

    [[nodiscard]] constexpr auto map_entry(u64 i, MapEntry& out) const noexcept -> bool {
        if (!map.present || i >= map.count) return false;
        return decode_map_entry(raw, map.fo + i * kMapEntryBytes, out);
    }

    [[nodiscard]] constexpr auto need_entry(u64 i, NeedEntry& out) const noexcept -> bool {
        if (!need.present || i >= need.count) return false;
        return decode_need_entry(raw, need.fo + i * kNeedEntryBytes, out);
    }

    [[nodiscard]] constexpr auto take_entry(u64 i, TakeEntry& out) const noexcept -> bool {
        if (!take.present || i >= take.count) return false;
        return decode_take_entry(raw, take.fo + i * kTakeEntryBytes, out);
    }

    [[nodiscard]] constexpr auto give_entry(u64 i, GiveEntry& out) const noexcept -> bool {
        if (!give.present || i >= give.count) return false;
        return decode_give_entry(raw, give.fo + i * kGiveEntryBytes, out);
    }

    [[nodiscard]] constexpr auto ask_entry(u64 i, AskEntry& out) const noexcept -> bool {
        if (!ask.present || i >= ask.count) return false;
        return decode_ask_entry(raw, ask.fo + i * kAskEntryBytes, out);
    }

    [[nodiscard]] constexpr auto warm_entry(u64 i, WarmEntry& out) const noexcept -> bool {
        if (!warm.present || i >= warm.count) return false;
        return decode_warm_entry(raw, warm.fo + i * kWarmEntryBytes, out);
    }

    [[nodiscard]] constexpr auto debug_slice() const noexcept -> ByteSlice {
        if (!debug.present) return {};
        return raw.sub(static_cast<usize>(debug.fo), static_cast<usize>(debug.bytes));
    }

    [[nodiscard]] inline auto name_at(u32 off, StrView& out) const noexcept -> bool {
        if (!names.present || static_cast<u64>(off) >= names.bytes) return false;
        u8 const* base = raw.data + names.fo;
        if (off != 0u && base[off - 1u] != 0u) return false;
        usize len = 0u;
        u64 const max_rem = names.bytes - static_cast<u64>(off);
        while (len < max_rem && base[off + len] != 0u) {
            ++len;
            if (len > kMaxSymbolNameBytes) return false;
        }
        if (len == 0u || static_cast<u64>(len) >= max_rem || base[off + len] != 0u) return false;
        out = { reinterpret_cast<char const*>(base + off), len };
        return true;
    }

    [[nodiscard]] constexpr auto is_rva_in_rx(u64 rva, bool check_arm64_align = true) const noexcept -> bool {
        if (check_arm64_align && header.isa == static_cast<u8>(Isa::Arm64) && (rva & 3ull) != 0ull) {
            return false;
        }
        for (u64 i = 0u; i < map.count; ++i) {
            MapEntry m{};
            if (!map_entry(i, m)) return false;
            if (m.map_class != static_cast<u8>(MapClass::Rx)) continue;
            if (rva >= m.rva && rva - m.rva < m.mem_len) return true;
        }
        return false;
    }
};

struct ParseOptions {
    TargetProfile const* target{nullptr};
    bool                 verify_build_id{true};
    using Progress = void (*)() noexcept;
    Progress             progress{nullptr};
};

// A large image can take several scheduler quanta to verify on a slow CPU.
// Notify the loader only after consuming another bounded block. This covers
// both the whole-file digest and the Vela build ID with its own field zeroed.
[[nodiscard]] inline auto image_digest(ByteSlice image, bool build_id,
                                       ParseOptions::Progress progress) noexcept -> Digest32 {
    crypto::Sha256 state;
    usize offset = 0;
    if (build_id && image.size >= 128u) {
        state.update(image.data, 96u);
        state.update_zeros(32u);
        offset = 128u;
    }
    constexpr usize block = 128u * 1024u;
    while (image.size - offset >= block) {
        state.update(image.data + offset, block);
        offset += block;
        if (progress) progress();
    }
    if (image.size != offset) state.update(image.data + offset, image.size - offset);
    return state.finalize();
}

namespace detail::parser {

struct ByteRange {
    u64 start{0ull};
    u64 end{0ull};
};

constexpr void sort_ranges(ByteRange* arr, usize n) noexcept {
    for (usize i = 1u; i < n; ++i) {
        ByteRange const key = arr[i];
        usize j = i;
        while (j > 0u && arr[j - 1u].start > key.start) {
            arr[j] = arr[j - 1u];
            --j;
        }
        arr[j] = key;
    }
}

[[nodiscard]] constexpr auto is_symbol_start(u8 c) noexcept -> bool {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

[[nodiscard]] constexpr auto is_symbol_cont(u8 c) noexcept -> bool {
    return is_symbol_start(c) || (c >= '0' && c <= '9') || c == '.';
}

[[nodiscard]] constexpr auto known_table_stride(u16 type, u32& out_stride, u64& out_max_count) noexcept -> bool {
    switch (type) {
        case static_cast<u16>(DirType::Map):   out_stride = 40u; out_max_count = kMaxMapCount;   return true;
        case static_cast<u16>(DirType::Need):  out_stride = 80u; out_max_count = kMaxNeedCount;  return true;
        case static_cast<u16>(DirType::Take):  out_stride = 48u; out_max_count = kMaxTakeCount;  return true;
        case static_cast<u16>(DirType::Give):  out_stride = 80u; out_max_count = kMaxGiveCount;  return true;
        case static_cast<u16>(DirType::Names): out_stride = 1u;  out_max_count = kMaxNamesBytes; return true;
        case static_cast<u16>(DirType::Ask):   out_stride = 40u; out_max_count = kMaxRequests;   return true;
        case static_cast<u16>(DirType::Warm):  out_stride = 16u; out_max_count = kMaxWarmCount;  return true;
        case static_cast<u16>(DirType::Debug): out_stride = 1u;  out_max_count = kMaxDebugBytes; return true;
        default: return false;
    }
}

} // namespace detail::parser

[[nodiscard]] inline auto parse_layout(ByteSlice image, u64 packed_size, ParseOptions const& opts,
                                      ParsedImage& out, LoadDiag* diag = nullptr) noexcept -> LoadError {
    out = {};
    if (diag) *diag = {};

    // Packed streaming images have exactly one hot MAP table. No names,
    // debug payload, file gaps or out-of-buffer metadata may be consulted.
    u64 const L = packed_size ? packed_size : static_cast<u64>(image.size);
    if (!image.data || L < kVelaHeaderBytes || L > kMaxImageBytes) {
        set_diag(diag, LoadError::E_BOUNDS, Stage::Header);
        return LoadError::E_BOUNDS;
    }

    VelaHeader h{};
    if (!decode_vela_header(image, h)) {
        set_diag(diag, LoadError::E_BOUNDS, Stage::Header);
        return LoadError::E_BOUNDS;
    }

    if (!mem_eq(h.magic, kVelaMagic, 8u)) {
        set_diag(diag, LoadError::E_FORMAT_VERSION, Stage::Header);
        return LoadError::E_FORMAT_VERSION;
    }
    if (h.major != kFormatMajor || h.minor != kFormatMinor || h.header_bytes != kVelaHeaderBytes) {
        set_diag(diag, LoadError::E_FORMAT_VERSION, Stage::Header, 0u, 0u, &h.build_id);
        return LoadError::E_FORMAT_VERSION;
    }
    if (h.zero != 0ull) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Header, 0u, 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }
    if (h.kind != static_cast<u8>(ImageKind::Vela) && h.kind != static_cast<u8>(ImageKind::Ray)) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Header, 0u, 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }
    if (h.isa != static_cast<u8>(Isa::X86_64) && h.isa != static_cast<u8>(Isa::Arm64)) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Header, 0u, 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }
    if (!is_valid_page_shift(h.page_shift)) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Header, 0u, 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }
    if (h.abi != kAbiV1) {
        set_diag(diag, LoadError::E_TARGET, Stage::Target, 0u, 0u, &h.build_id);
        return LoadError::E_TARGET;
    }
    if ((h.cpu & ~kCpuKnownMask) != 0ull) {
        set_diag(diag, LoadError::E_TARGET, Stage::Target, 0u, 0u, &h.build_id);
        return LoadError::E_TARGET;
    }

    if (opts.target) {
        if (h.isa != static_cast<u8>(opts.target->isa) ||
            h.page_shift != opts.target->page_shift ||
            h.abi != opts.target->abi ||
            (h.cpu & ~opts.target->supported_cpu) != 0ull) {
            set_diag(diag, LoadError::E_TARGET, Stage::Target, 0u, 0u, &h.build_id);
            return LoadError::E_TARGET;
        }
    }

    u64 const P = page_size_for_shift(h.page_shift);
    bool const is_vela = (h.kind == static_cast<u8>(ImageKind::Vela));

    if (h.dir_count == 0u || h.dir_count > kMaxDirCount || h.dir_fo != kVelaHeaderBytes) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Header, 0u, 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }
    if (h.file_bytes != L) {
        set_diag(diag, LoadError::E_BOUNDS, Stage::Header, 0u, 0u, &h.build_id);
        return LoadError::E_BOUNDS;
    }
    if (h.span == 0ull || h.span > kMaxSpanBytes || !is_page_aligned(h.span, P)) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Header, 0u, 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }
    if (h.api_major == 0u) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Header, 0u, 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }
    if (is_vela) {
        if (h.flags != 0u) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Header, 0u, 0u, &h.build_id);
            return LoadError::E_LAYOUT;
        }
        if (h.stack_bytes < kMinVelaStackBytes || h.stack_bytes > kMaxVelaStackBytes ||
            !is_page_aligned(h.stack_bytes, P)) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Header, 0u, 0u, &h.build_id);
            return LoadError::E_LAYOUT;
        }
    } else {
        if ((h.flags & ~kHeaderFlagDirectOk) != 0u || h.entry != 0ull || h.stack_bytes != 0ull) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Header, 0u, 0u, &h.build_id);
            return LoadError::E_LAYOUT;
        }
    }
    if (h.hot_end == 0ull || h.hot_end > kMaxHotEndBytes || !is_page_aligned(h.hot_end, P)) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Header, 0u, 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }
    if (h.hot_end > L) {
        set_diag(diag, LoadError::E_BOUNDS, Stage::Header, 0u, 0u, &h.build_id);
        return LoadError::E_BOUNDS;
    }

    // Verify build_id = SHA-256 of entire image with bytes [96,128) zeroed.
    if (packed_size && (!is_vela || h.hot_end != image.size || h.dir_count != 1 || opts.verify_build_id))
        return LoadError::E_LAYOUT;
    Digest32 const computed_bid = packed_size ? Digest32{} : image_digest(image, true, opts.progress);
    if (opts.verify_build_id && !digest_eq(computed_bid, h.build_id)) {
        set_diag(diag, LoadError::E_IDENTITY, Stage::Identity, 0u, 0u, &h.build_id);
        return LoadError::E_IDENTITY;
    }

    // Validate directory array bounds before reading any entry.
    u64 dir_bytes = 0ull;
    if (!check_array_bounds(L, h.dir_fo, kDirEntryBytes, h.dir_count, dir_bytes)) {
        set_diag(diag, LoadError::E_BOUNDS, Stage::Dir, 0u, 0u, &h.build_id);
        return LoadError::E_BOUNDS;
    }
    u64 const dir_end = h.dir_fo + dir_bytes;
    if (dir_end > h.hot_end) {
        set_diag(diag, LoadError::E_BOUNDS, Stage::Dir, 0u, 0u, &h.build_id);
        return LoadError::E_BOUNDS;
    }

    out.raw               = image;
    out.header            = h;
    out.page_bytes        = P;
    out.computed_build_id = computed_bid;
    out.meta_table_bytes  = dir_bytes;

    // Header + Directory + up to 64 tables.
    detail::parser::ByteRange hot_ranges[66]{};
    usize hot_range_count = 0u;
    hot_ranges[hot_range_count++] = { 0ull, kVelaHeaderBytes };
    hot_ranges[hot_range_count++] = { kVelaHeaderBytes, dir_end };

    u64 max_hot_end = dir_end;
    u16 prev_type   = 0u;
    bool has_prev   = false;

    for (u16 i = 0u; i < h.dir_count; ++i) {
        DirEntry d{};
        if (!decode_dir_entry(image, h.dir_fo + static_cast<u64>(i) * kDirEntryBytes, d)) {
            set_diag(diag, LoadError::E_BOUNDS, Stage::Dir, 0u, i, &h.build_id);
            return LoadError::E_BOUNDS;
        }
        if (packed_size && d.type != static_cast<u16>(DirType::Map)) return LoadError::E_LAYOUT;
        if (has_prev && d.type <= prev_type) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Dir, d.type, i, &h.build_id);
            return LoadError::E_LAYOUT;
        }
        prev_type = d.type;
        has_prev  = true;

        if ((d.flags & ~kDirFlagRequired) != 0u) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Dir, d.type, i, &h.build_id);
            return LoadError::E_LAYOUT;
        }

        u32 expected_stride = 0u;
        u64 max_count = 0ull;
        bool const is_known = detail::parser::known_table_stride(d.type, expected_stride, max_count);

        if (!is_known) {
            if ((d.flags & kDirFlagRequired) != 0u) {
                set_diag(diag, LoadError::E_REQUIRED, Stage::Dir, d.type, i, &h.build_id);
                return LoadError::E_REQUIRED;
            }
            // Optional unknown table: still perform ALL structural, bounds, hot_end, and overlap checks!
            u64 calc_bytes = 0ull;
            if (d.count == 0ull || d.stride == 0u || (d.fo & 7ull) != 0ull) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Dir, d.type, i, &h.build_id);
                return LoadError::E_LAYOUT;
            }
            if (!check_array_bounds(L, d.fo, d.stride, d.count, calc_bytes) || calc_bytes != d.bytes) {
                set_diag(diag, LoadError::E_BOUNDS, Stage::Dir, d.type, i, &h.build_id);
                return LoadError::E_BOUNDS;
            }
            u64 const end = d.fo + d.bytes;
            if (end > h.hot_end) {
                set_diag(diag, LoadError::E_BOUNDS, Stage::Dir, d.type, i, &h.build_id);
                return LoadError::E_BOUNDS;
            }
            for (usize r = 0u; r < hot_range_count; ++r) {
                if (ranges_overlap(d.fo, d.bytes, hot_ranges[r].start, hot_ranges[r].end - hot_ranges[r].start)) {
                    set_diag(diag, LoadError::E_BOUNDS, Stage::Dir, d.type, i, &h.build_id);
                    return LoadError::E_BOUNDS;
                }
            }
            hot_ranges[hot_range_count++] = { d.fo, end };
            if (end > max_hot_end) max_hot_end = end;
            ++out.skipped_optional_tables;
            if (!checked_add(out.meta_table_bytes, d.bytes, out.meta_table_bytes)) {
                set_diag(diag, LoadError::E_BOUNDS, Stage::Dir, d.type, i, &h.build_id);
                return LoadError::E_BOUNDS;
            }
            continue;
        }

        // Known table flag rule: DEBUG has flags=0, all other known tables have flags=1.
        bool const is_debug = (d.type == static_cast<u16>(DirType::Debug));
        u16 const want_flag = is_debug ? 0u : kDirFlagRequired;
        if (d.flags != want_flag) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Dir, d.type, i, &h.build_id);
            return LoadError::E_LAYOUT;
        }
        if (d.stride != expected_stride || d.count == 0ull || (d.fo & 7ull) != 0ull) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Dir, d.type, i, &h.build_id);
            return LoadError::E_LAYOUT;
        }
        // Check array bounds FIRST (overflow-safe, zero allocation — catches count=2^64-1 as E_BOUNDS).
        u64 calc_bytes = 0ull;
        if (!check_array_bounds(L, d.fo, d.stride, d.count, calc_bytes) || calc_bytes != d.bytes) {
            set_diag(diag, LoadError::E_BOUNDS, Stage::Dir, d.type, i, &h.build_id);
            return LoadError::E_BOUNDS;
        }
        if (d.count > max_count) {
            set_diag(diag, LoadError::E_BOUNDS, Stage::Dir, d.type, i, &h.build_id);
            return LoadError::E_BOUNDS;
        }
        u64 const end = d.fo + d.bytes;

        if (!is_debug) {
            if (end > h.hot_end) {
                set_diag(diag, LoadError::E_BOUNDS, Stage::Dir, d.type, i, &h.build_id);
                return LoadError::E_BOUNDS;
            }
            for (usize r = 0u; r < hot_range_count; ++r) {
                if (ranges_overlap(d.fo, d.bytes, hot_ranges[r].start, hot_ranges[r].end - hot_ranges[r].start)) {
                    set_diag(diag, LoadError::E_BOUNDS, Stage::Dir, d.type, i, &h.build_id);
                    return LoadError::E_BOUNDS;
                }
            }
            hot_ranges[hot_range_count++] = { d.fo, end };
            if (end > max_hot_end) max_hot_end = end;
            if (!checked_add(out.meta_table_bytes, d.bytes, out.meta_table_bytes)) {
                set_diag(diag, LoadError::E_BOUNDS, Stage::Dir, d.type, i, &h.build_id);
                return LoadError::E_BOUNDS;
            }
        } else {
            if (d.fo < h.hot_end) {
                set_diag(diag, LoadError::E_BOUNDS, Stage::Dir, d.type, i, &h.build_id);
                return LoadError::E_BOUNDS;
            }
        }

        TableSpan span{ true, d.fo, d.count, d.bytes };
        switch (d.type) {
            case static_cast<u16>(DirType::Map):   out.map   = span; break;
            case static_cast<u16>(DirType::Need):  out.need  = span; break;
            case static_cast<u16>(DirType::Take):  out.take  = span; break;
            case static_cast<u16>(DirType::Give):  out.give  = span; break;
            case static_cast<u16>(DirType::Names): out.names = span; break;
            case static_cast<u16>(DirType::Ask):   out.ask   = span; break;
            case static_cast<u16>(DirType::Warm):  out.warm  = span; break;
            case static_cast<u16>(DirType::Debug): out.debug = span; break;
            default: break;
        }
    }

    // hot_end must equal R(max end of header/dir/non-DEBUG tables).
    u64 expected_hot_end = 0ull;
    if (!checked_round_up(max_hot_end, P, expected_hot_end) || h.hot_end != expected_hot_end) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Dir, 0u, 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }

    // Verify all unused gaps inside [0, hot_end) are zero.
    detail::parser::sort_ranges(hot_ranges, hot_range_count);
    u64 cursor = 0ull;
    for (usize r = 0u; r < hot_range_count; ++r) {
        if (hot_ranges[r].start > cursor) {
            if (!is_range_zero(image, cursor, hot_ranges[r].start - cursor)) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Dir, 0u, static_cast<u32>(r), &h.build_id);
                return LoadError::E_LAYOUT;
            }
        }
        cursor = hot_ranges[r].end;
    }
    if (cursor < h.hot_end && !is_range_zero(image, cursor, h.hot_end - cursor)) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Dir, 0u, 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }

    // Kind-specific mandatory/forbidden table checks.
    if (!out.map.present) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Map, static_cast<u32>(DirType::Map), 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }
    if (is_vela && out.give.present) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Give, static_cast<u32>(DirType::Give), 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }
    if (!is_vela && !out.give.present) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Give, static_cast<u32>(DirType::Give), 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }
    if (!is_vela && out.ask.present) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Ask, static_cast<u32>(DirType::Ask), 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }
    if (out.need.present != out.take.present) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Need, static_cast<u32>(DirType::Need), 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }
    if ((out.take.present || out.give.present) && !out.names.present) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Names, static_cast<u32>(DirType::Names), 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }

    // Validate MAP table.
    detail::parser::ByteRange file_ranges[64]{};
    usize file_range_count = 0u;
    u64 prev_va_end = P; // first rva must be >= P
    u32 rx_count = 0u;

    for (u64 i = 0u; i < out.map.count; ++i) {
        MapEntry m{};
        if (!out.map_entry(i, m)) {
            set_diag(diag, LoadError::E_BOUNDS, Stage::Map, static_cast<u32>(DirType::Map), static_cast<u32>(i), &h.build_id);
            return LoadError::E_BOUNDS;
        }
        if (!is_all_zero(m.zero, 7u)) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Map, static_cast<u32>(DirType::Map), static_cast<u32>(i), &h.build_id);
            return LoadError::E_LAYOUT;
        }
        if (m.map_class < static_cast<u8>(MapClass::Rx) || m.map_class > static_cast<u8>(MapClass::RwZero)) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Map, static_cast<u32>(DirType::Map), static_cast<u32>(i), &h.build_id);
            return LoadError::E_LAYOUT;
        }
        if (!is_vela && m.map_class > static_cast<u8>(MapClass::R)) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Map, static_cast<u32>(DirType::Map), static_cast<u32>(i), &h.build_id);
            return LoadError::E_LAYOUT;
        }
        if (m.mem_len == 0ull ||
            !is_page_aligned(m.rva, P) || !is_page_aligned(m.fo, P) ||
            !is_page_aligned(m.file_len, P) || !is_page_aligned(m.mem_len, P)) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Map, static_cast<u32>(DirType::Map), static_cast<u32>(i), &h.build_id);
            return LoadError::E_LAYOUT;
        }
        u64 va_end = 0ull;
        if (!checked_add(m.rva, m.mem_len, va_end) || va_end > h.span) {
            set_diag(diag, LoadError::E_BOUNDS, Stage::Map, static_cast<u32>(DirType::Map), static_cast<u32>(i), &h.build_id);
            return LoadError::E_BOUNDS;
        }
        if (m.rva < prev_va_end) {
            set_diag(diag, i == 0u ? LoadError::E_LAYOUT : LoadError::E_BOUNDS,
                     Stage::Map, static_cast<u32>(DirType::Map), static_cast<u32>(i), &h.build_id);
            return i == 0u ? LoadError::E_LAYOUT : LoadError::E_BOUNDS;
        }
        prev_va_end = va_end;

        if (m.map_class == static_cast<u8>(MapClass::RwZero)) {
            if (m.fo != 0ull || m.file_len != 0ull) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Map, static_cast<u32>(DirType::Map), static_cast<u32>(i), &h.build_id);
                return LoadError::E_LAYOUT;
            }
        } else {
            if (m.file_len != m.mem_len) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Map, static_cast<u32>(DirType::Map), static_cast<u32>(i), &h.build_id);
                return LoadError::E_LAYOUT;
            }
            if (m.fo < h.hot_end || !check_range(L, m.fo, m.file_len)) {
                set_diag(diag, LoadError::E_BOUNDS, Stage::Map, static_cast<u32>(DirType::Map), static_cast<u32>(i), &h.build_id);
                return LoadError::E_BOUNDS;
            }
            u64 const fend = m.fo + m.file_len;
            for (usize r = 0u; r < file_range_count; ++r) {
                if (ranges_overlap(m.fo, m.file_len, file_ranges[r].start, file_ranges[r].end - file_ranges[r].start)) {
                    set_diag(diag, LoadError::E_BOUNDS, Stage::Map, static_cast<u32>(DirType::Map), static_cast<u32>(i), &h.build_id);
                    return LoadError::E_BOUNDS;
                }
            }
            if (out.debug.present && ranges_overlap(m.fo, m.file_len, out.debug.fo, out.debug.bytes)) {
                set_diag(diag, LoadError::E_BOUNDS, Stage::Map, static_cast<u32>(DirType::Map), static_cast<u32>(i), &h.build_id);
                return LoadError::E_BOUNDS;
            }
            file_ranges[file_range_count++] = { m.fo, fend };
            if (m.map_class == static_cast<u8>(MapClass::Rx)) ++rx_count;
        }
    }

    if (prev_va_end != h.span || rx_count == 0u) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Map, static_cast<u32>(DirType::Map), 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }
    out.rx_count = rx_count;

    // Check file-backed MAP gaps are zero and DEBUG/EOF matches §4.5.
    detail::parser::sort_ranges(file_ranges, file_range_count);
    u64 max_file_map_end = h.hot_end;
    cursor = h.hot_end;
    for (usize r = 0u; r < file_range_count; ++r) {
        if (file_ranges[r].start > cursor) {
            if (!is_range_zero(image, cursor, file_ranges[r].start - cursor)) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Map, static_cast<u32>(DirType::Map), static_cast<u32>(r), &h.build_id);
                return LoadError::E_LAYOUT;
            }
        }
        cursor = file_ranges[r].end;
        max_file_map_end = cursor;
    }
    if (out.debug.present) {
        if (out.debug.fo < max_file_map_end || out.debug.fo + out.debug.bytes != L) {
            set_diag(diag, LoadError::E_BOUNDS, Stage::Map, static_cast<u32>(DirType::Debug), 0u, &h.build_id);
            return LoadError::E_BOUNDS;
        }
        if (out.debug.fo > max_file_map_end && !is_range_zero(image, max_file_map_end, out.debug.fo - max_file_map_end)) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Map, static_cast<u32>(DirType::Debug), 0u, &h.build_id);
            return LoadError::E_LAYOUT;
        }
    } else {
        if (L != max_file_map_end) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Map, static_cast<u32>(DirType::Map), 0u, &h.build_id);
            return LoadError::E_LAYOUT;
        }
    }

    // Vela entry must lie within an RX mapping (and 4-byte aligned on arm64).
    if (is_vela && !out.is_rva_in_rx(h.entry, true)) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Header, 0u, 0u, &h.build_id);
        return LoadError::E_LAYOUT;
    }

    // Validate NAMES table.
    if (out.names.present) {
        u8 const* nb = image.data + out.names.fo;
        u64 const nlen = out.names.bytes;
        if (nlen == 0ull || nb[nlen - 1u] != 0u) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Names, static_cast<u32>(DirType::Names), 0u, &h.build_id);
            return LoadError::E_LAYOUT;
        }
        u64 pos = 0ull;
        StrView prev_name{};
        bool has_prev_name = false;
        u32 idx = 0u;
        while (pos < nlen) {
            if (!detail::parser::is_symbol_start(nb[pos])) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Names, static_cast<u32>(DirType::Names), idx, &h.build_id);
                return LoadError::E_LAYOUT;
            }
            u64 start = pos;
            ++pos;
            while (pos < nlen && nb[pos] != 0u) {
                if (!detail::parser::is_symbol_cont(nb[pos]) || (pos - start) >= kMaxSymbolNameBytes) {
                    set_diag(diag, LoadError::E_LAYOUT, Stage::Names, static_cast<u32>(DirType::Names), idx, &h.build_id);
                    return LoadError::E_LAYOUT;
                }
                ++pos;
            }
            if (pos >= nlen || nb[pos] != 0u) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Names, static_cast<u32>(DirType::Names), idx, &h.build_id);
                return LoadError::E_LAYOUT;
            }
            StrView cur_name{ reinterpret_cast<char const*>(nb + start), static_cast<usize>(pos - start) };
            if (has_prev_name && str_cmp(prev_name, cur_name) >= 0) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Names, static_cast<u32>(DirType::Names), idx, &h.build_id);
                return LoadError::E_LAYOUT;
            }
            prev_name = cur_name;
            has_prev_name = true;
            ++pos; // consume NUL
            ++idx;
        }
    }

    // Validate NEED table.
    if (out.need.present) {
        NeedEntry prev{};
        for (u64 i = 0u; i < out.need.count; ++i) {
            NeedEntry n{};
            if (!out.need_entry(i, n) || n.zero != 0u || n.major == 0u || n.min_minor > n.max_minor) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Need, static_cast<u32>(DirType::Need), static_cast<u32>(i), &h.build_id);
                return LoadError::E_LAYOUT;
            }
            if (i > 0u) {
                int const cmp = digest_cmp(prev.module_id, n.module_id);
                if (cmp > 0 || (cmp == 0 && prev.major >= n.major)) {
                    set_diag(diag, LoadError::E_LAYOUT, Stage::Need, static_cast<u32>(DirType::Need), static_cast<u32>(i), &h.build_id);
                    return LoadError::E_LAYOUT;
                }
            }
            prev = n;
        }
    }

    // Validate TAKE table (and track that every NEED has >= 1 TAKE).
    if (out.take.present) {
        u8 need_used[32]{}; // 256 bits
        u32 prev_need = 0u;
        StrView prev_name{};
        for (u64 i = 0u; i < out.take.count; ++i) {
            TakeEntry t{};
            if (!out.take_entry(i, t) || t.zero != 0u || t.need >= out.need.count || t.min_revision < 1u) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Take, static_cast<u32>(DirType::Take), static_cast<u32>(i), &h.build_id);
                return LoadError::E_LAYOUT;
            }
            StrView tname{};
            if (!out.name_at(t.name, tname)) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Take, static_cast<u32>(DirType::Take), static_cast<u32>(i), &h.build_id);
                return LoadError::E_LAYOUT;
            }
            if (i > 0u) {
                if (t.need < prev_need || (t.need == prev_need && str_cmp(prev_name, tname) >= 0)) {
                    set_diag(diag, LoadError::E_LAYOUT, Stage::Take, static_cast<u32>(DirType::Take), static_cast<u32>(i), &h.build_id);
                    return LoadError::E_LAYOUT;
                }
            }
            need_used[t.need >> 3] |= static_cast<u8>(1u << (t.need & 7u));
            prev_need = t.need;
            prev_name = tname;
        }
        for (u64 ni = 0u; ni < out.need.count; ++ni) {
            if ((need_used[ni >> 3] & (1u << (ni & 7u))) == 0u) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Need, static_cast<u32>(DirType::Need), static_cast<u32>(ni), &h.build_id);
                return LoadError::E_LAYOUT;
            }
        }
    }

    // Validate GIVE table (Ray only).
    if (out.give.present) {
        StrView prev_name{};
        for (u64 i = 0u; i < out.give.count; ++i) {
            GiveEntry g{};
            if (!out.give_entry(i, g) || !is_all_zero(g.zero, 7u) || g.revision < 1u) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Give, static_cast<u32>(DirType::Give), static_cast<u32>(i), &h.build_id);
                return LoadError::E_LAYOUT;
            }
            StrView gname{};
            if (!out.name_at(g.name, gname)) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Give, static_cast<u32>(DirType::Give), static_cast<u32>(i), &h.build_id);
                return LoadError::E_LAYOUT;
            }
            if (i > 0u && str_cmp(prev_name, gname) >= 0) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Give, static_cast<u32>(DirType::Give), static_cast<u32>(i), &h.build_id);
                return LoadError::E_LAYOUT;
            }
            if (!out.is_rva_in_rx(g.target_rva, true)) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Give, static_cast<u32>(DirType::Give), static_cast<u32>(i), &h.build_id);
                return LoadError::E_LAYOUT;
            }
            if (g.align_log2 < kMinAlignLog2 || g.align_log2 > h.page_shift) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Give, static_cast<u32>(DirType::Give), static_cast<u32>(i), &h.build_id);
                return LoadError::E_LAYOUT;
            }
            if (g.stack < kMinRayStackBytes || g.stack > kMaxRayStackBytes || !is_page_aligned(g.stack, P)) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Give, static_cast<u32>(DirType::Give), static_cast<u32>(i), &h.build_id);
                return LoadError::E_LAYOUT;
            }
            u64 r_state = 0ull, r_scratch = 0ull;
            if (!checked_round_up(g.state, P, r_state) || !checked_round_up(g.scratch, P, r_scratch)) {
                set_diag(diag, LoadError::E_BOUNDS, Stage::Give, static_cast<u32>(DirType::Give), static_cast<u32>(i), &h.build_id);
                return LoadError::E_BOUNDS;
            }
            prev_name = gname;
        }
    }

    // Validate ASK table (Vela only).
    if (out.ask.present) {
        for (u64 i = 0u; i < out.ask.count; ++i) {
            AskEntry a{};
            if (!out.ask_entry(i, a) || a.zero != 0u || a.request != static_cast<u32>(i)) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Ask, static_cast<u32>(DirType::Ask), static_cast<u32>(i), &h.build_id);
                return LoadError::E_LAYOUT;
            }
        }
    }

    // Validate WARM table.
    if (out.warm.present) {
        struct WarmSpan { u32 map_idx; u64 start; u64 end; };
        WarmSpan seen[128]{};
        WarmEntry prev{};
        for (u64 i = 0u; i < out.warm.count; ++i) {
            WarmEntry w{};
            if (!out.warm_entry(i, w) || !is_all_zero(w.zero, 3u) || w.pages == 0u || w.priority > 2u) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Warm, static_cast<u32>(DirType::Warm), static_cast<u32>(i), &h.build_id);
                return LoadError::E_LAYOUT;
            }
            MapEntry m{};
            if (!out.map_entry(w.map_index, m) || m.map_class == static_cast<u8>(MapClass::RwZero)) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Warm, static_cast<u32>(DirType::Warm), static_cast<u32>(i), &h.build_id);
                return LoadError::E_LAYOUT;
            }
            u64 const map_pages = m.file_len / P;
            u64 w_end = 0ull;
            if (!checked_add(w.first_page, w.pages, w_end) || w_end > map_pages) {
                set_diag(diag, LoadError::E_BOUNDS, Stage::Warm, static_cast<u32>(DirType::Warm), static_cast<u32>(i), &h.build_id);
                return LoadError::E_BOUNDS;
            }
            if (i > 0u) {
                bool const ordered =
                    (w.priority > prev.priority) ||
                    (w.priority == prev.priority && w.map_index > prev.map_index) ||
                    (w.priority == prev.priority && w.map_index == prev.map_index && w.first_page > prev.first_page);
                if (!ordered) {
                    set_diag(diag, LoadError::E_LAYOUT, Stage::Warm, static_cast<u32>(DirType::Warm), static_cast<u32>(i), &h.build_id);
                    return LoadError::E_LAYOUT;
                }
            }
            for (u64 j = 0u; j < i; ++j) {
                if (seen[j].map_idx == w.map_index &&
                    ranges_overlap(w.first_page, w.pages, seen[j].start, seen[j].end - seen[j].start)) {
                    set_diag(diag, LoadError::E_BOUNDS, Stage::Warm, static_cast<u32>(DirType::Warm), static_cast<u32>(i), &h.build_id);
                    return LoadError::E_BOUNDS;
                }
            }
            seen[i] = { w.map_index, w.first_page, w_end };
            prev = w;
        }
    }

    return LoadError::Ok;
}

[[nodiscard]] inline auto parse_image(ByteSlice image, ParseOptions const& opts,
                                      ParsedImage& out, LoadDiag* diag = nullptr) noexcept -> LoadError {
    return parse_layout(image, 0, opts, out, diag);
}

// Structure only. The caller must verify both streamed digests before
// publishing or executing any page. out.raw only references the hot prefix.
[[nodiscard]] inline auto parse_packed_layout(ByteSlice prefix, u64 file_bytes,
                                              TargetProfile const& target, ParsedImage& out) noexcept -> LoadError {
    if (!file_bytes || file_bytes <= prefix.size) return LoadError::E_BOUNDS;
    return parse_layout(prefix, file_bytes, ParseOptions{&target, false}, out);
}

} // namespace next::vela
