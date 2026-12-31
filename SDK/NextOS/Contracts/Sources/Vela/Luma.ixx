/*
    NextOS - Contracts
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Vela.Wire;
import Vela.Parser;

// Freestanding zero-allocation Luma (.luma / embedded DEBUG) parser,
// symbolizer, and bounded compact UNWIND walker conforming to RFC-0004 §9.1.
// Zero preprocessor directives, zero heap.

export namespace next::vela::luma {

struct LumaStream {
    bool present{false};
    u64  fo{0ull};
    u64  bytes{0ull};
    u32  stride{0u};
};

struct ParsedLuma {
    ByteSlice  raw{};
    LumaHeader header{};
    u32        skipped_unknown_streams{0u};

    LumaStream str{};
    LumaStream func{};
    LumaStream line{};
    LumaStream unwind{};
    LumaStream sourcemap{};
    LumaStream dwarf[10]{}; // kinds 16..25

    [[nodiscard]] inline auto str_at(u32 off, StrView& out) const noexcept -> bool {
        if (!str.present || static_cast<u64>(off) >= str.bytes) return false;
        u8 const* base = raw.data + str.fo;
        if (off != 0u && base[off - 1u] != 0u) return false;
        usize len = 0u;
        u64 const rem = str.bytes - static_cast<u64>(off);
        while (len < rem && base[off + len] != 0u) {
            ++len;
            if (len > kMaxLumaStrBytes) return false;
        }
        if (len == 0u || static_cast<u64>(len) >= rem || base[off + len] != 0u) return false;
        out = { reinterpret_cast<char const*>(base + off), len };
        return true;
    }

    [[nodiscard]] constexpr auto func_count() const noexcept -> u64 {
        return func.present ? func.bytes / kLumaFuncBytes : 0ull;
    }

    [[nodiscard]] constexpr auto line_count() const noexcept -> u64 {
        return line.present ? line.bytes / kLumaLineBytes : 0ull;
    }

    [[nodiscard]] constexpr auto unwind_count() const noexcept -> u64 {
        return unwind.present ? unwind.bytes / kLumaUnwindBytes : 0ull;
    }

    [[nodiscard]] constexpr auto func_entry(u64 i, LumaFuncEntry& out) const noexcept -> bool {
        if (i >= func_count()) return false;
        return decode_luma_func(raw, func.fo + i * kLumaFuncBytes, out);
    }

    [[nodiscard]] constexpr auto line_entry(u64 i, LumaLineEntry& out) const noexcept -> bool {
        if (i >= line_count()) return false;
        return decode_luma_line(raw, line.fo + i * kLumaLineBytes, out);
    }

    [[nodiscard]] constexpr auto unwind_entry(u64 i, LumaUnwindEntry& out) const noexcept -> bool {
        if (i >= unwind_count()) return false;
        return decode_luma_unwind(raw, unwind.fo + i * kLumaUnwindBytes, out);
    }
};

struct UnwindFrame {
    u64 pc{0ull};
    u64 sp{0ull};
    u64 fp{0ull};
    u64 rva{0ull};
    u64 lookup_rva{0ull};
};

struct SymbolInfo {
    bool    found_func{false};
    bool    found_line{false};
    StrView func_name{};
    StrView file_name{};
    u32     line{0u};
    u32     column{0u};
};

using StackReadU64Fn = bool (*)(void* ctx, u64 addr, u64& out) noexcept;

namespace detail {

struct Range {
    u64 start{0ull};
    u64 end{0ull};
};

constexpr void sort_ranges(Range* arr, usize n) noexcept {
    for (usize i = 1u; i < n; ++i) {
        Range const key = arr[i];
        usize j = i;
        while (j > 0u && arr[j - 1u].start > key.start) {
            arr[j] = arr[j - 1u];
            --j;
        }
        arr[j] = key;
    }
}

[[nodiscard]] constexpr auto is_valid_utf8_bytes(u8 const* data, usize size) noexcept -> bool {
    usize pos = 0u;
    while (pos < size) {
        u8 const b0 = data[pos];
        if (b0 < 0x80u) {
            pos += 1u;
        } else if (b0 >= 0xc2u && b0 <= 0xdfu) {
            if (pos + 2u > size || (data[pos + 1u] & 0xc0u) != 0x80u) return false;
            pos += 2u;
        } else if (b0 >= 0xe0u && b0 <= 0xefu) {
            if (pos + 3u > size) return false;
            u8 const b1 = data[pos + 1u];
            u8 const b2 = data[pos + 2u];
            if ((b1 & 0xc0u) != 0x80u || (b2 & 0xc0u) != 0x80u) return false;
            if (b0 == 0xe0u && b1 < 0xa0u) return false;
            if (b0 == 0xedu && b1 >= 0xa0u) return false;
            pos += 3u;
        } else if (b0 >= 0xf0u && b0 <= 0xf4u) {
            if (pos + 4u > size) return false;
            u8 const b1 = data[pos + 1u];
            u8 const b2 = data[pos + 2u];
            u8 const b3 = data[pos + 3u];
            if ((b1 & 0xc0u) != 0x80u || (b2 & 0xc0u) != 0x80u || (b3 & 0xc0u) != 0x80u) return false;
            if (b0 == 0xf0u && b1 < 0x90u) return false;
            if (b0 == 0xf4u && b1 > 0x8fu) return false;
            pos += 4u;
        } else {
            return false;
        }
    }
    return true;
}

[[nodiscard]] constexpr auto known_stride(u32 kind, u32& out_stride) noexcept -> bool {
    switch (kind) {
        case static_cast<u32>(LumaKind::Str):       out_stride = 1u;  return true;
        case static_cast<u32>(LumaKind::Func):      out_stride = 24u; return true;
        case static_cast<u32>(LumaKind::Line):      out_stride = 24u; return true;
        case static_cast<u32>(LumaKind::Unwind):    out_stride = 24u; return true;
        case static_cast<u32>(LumaKind::SourceMap): out_stride = 1u;  return true;
        default:
            if (kind >= 16u && kind <= 25u) {
                out_stride = 1u;
                return true;
            }
            return false;
    }
}

[[nodiscard]] constexpr auto add_signed_u64(u64 base, i32 delta, u64& out) noexcept -> bool {
    if (delta >= 0) {
        return checked_add(base, static_cast<u64>(delta), out);
    }
    // Avoid UB when delta == INT32_MIN.
    u64 const mag = static_cast<u64>(-(static_cast<i64>(delta)));
    return checked_sub(base, mag, out);
}

[[nodiscard]] constexpr auto find_func_for_rva(ParsedLuma const& luma, u64 rva, LumaFuncEntry& out) noexcept -> bool {
    u64 lo = 0ull;
    u64 hi = luma.func_count();
    while (lo < hi) {
        u64 const mid = lo + (hi - lo) / 2ull;
        LumaFuncEntry f{};
        if (!luma.func_entry(mid, f)) return false;
        if (rva < f.rva) {
            hi = mid;
        } else if (rva - f.rva >= f.len) {
            lo = mid + 1ull;
        } else {
            out = f;
            return true;
        }
    }
    return false;
}

[[nodiscard]] constexpr auto find_unwind_for_rva(ParsedLuma const& luma, u64 rva, LumaUnwindEntry& out) noexcept -> bool {
    u64 lo = 0ull;
    u64 hi = luma.unwind_count();
    while (lo < hi) {
        u64 const mid = lo + (hi - lo) / 2ull;
        LumaUnwindEntry u{};
        if (!luma.unwind_entry(mid, u)) return false;
        if (rva < u.rva) {
            hi = mid;
        } else if (rva - u.rva >= static_cast<u64>(u.len)) {
            lo = mid + 1ull;
        } else {
            out = u;
            return true;
        }
    }
    return false;
}

} // namespace detail

[[nodiscard]] inline auto parse_luma(ByteSlice data, bool is_embedded,
                                     Digest32 const* expected_build_id,
                                     ParsedImage const* target_image,
                                     ParsedLuma& out,
                                     LoadDiag* diag = nullptr) noexcept -> LoadError {
    out = {};
    if (diag) *diag = {};

    u64 const L = static_cast<u64>(data.size);
    if (!data.data || L < kLumaHeaderBytes || L > kMaxLumaTotalBytes) {
        set_diag(diag, LoadError::E_BOUNDS, Stage::Luma);
        return LoadError::E_BOUNDS;
    }

    LumaHeader h{};
    if (!decode_luma_header(data, h)) {
        set_diag(diag, LoadError::E_BOUNDS, Stage::Luma);
        return LoadError::E_BOUNDS;
    }
    if (!mem_eq(h.magic, kLumaMagic, 8u)) {
        set_diag(diag, LoadError::E_FORMAT_VERSION, Stage::Luma);
        return LoadError::E_FORMAT_VERSION;
    }
    if (h.major != kFormatMajor || h.minor != kFormatMinor) {
        set_diag(diag, LoadError::E_FORMAT_VERSION, Stage::Luma, 0u, 0u, &h.image_id);
        return LoadError::E_FORMAT_VERSION;
    }
    if (h.count == 0u || h.count > kMaxLumaDirCount || h.dir != kLumaHeaderBytes ||
        (h.isa != static_cast<u8>(Isa::X86_64) && h.isa != static_cast<u8>(Isa::Arm64)) ||
        h.abi != kAbiV1 || !is_all_zero(h.zero, 14u)) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 0u, 0u, &h.image_id);
        return LoadError::E_LAYOUT;
    }
    if (h.total != L) {
        set_diag(diag, LoadError::E_BOUNDS, Stage::Luma, 0u, 0u, &h.image_id);
        return LoadError::E_BOUNDS;
    }

    // RFC-0004 §9.1: embedded DEBUG has image_id == 0; split Luma MUST match build_id.
    if (is_embedded) {
        if (!h.image_id.is_zero()) {
            set_diag(diag, LoadError::E_IDENTITY, Stage::Luma, 0u, 0u, &h.image_id);
            return LoadError::E_IDENTITY;
        }
    } else if (expected_build_id && !digest_eq(h.image_id, *expected_build_id)) {
        set_diag(diag, LoadError::E_IDENTITY, Stage::Luma, 0u, 0u, &h.image_id);
        return LoadError::E_IDENTITY;
    }
    if (target_image) {
        if (h.isa != target_image->header.isa) {
            set_diag(diag, LoadError::E_TARGET, Stage::Luma, 0u, 0u, &h.image_id);
            return LoadError::E_TARGET;
        }
        if (!is_embedded && !digest_eq(h.image_id, target_image->header.build_id)) {
            set_diag(diag, LoadError::E_IDENTITY, Stage::Luma, 0u, 0u, &h.image_id);
            return LoadError::E_IDENTITY;
        }
    }

    u64 dir_bytes = 0ull;
    if (!check_array_bounds(L, h.dir, kLumaDirEntryBytes, h.count, dir_bytes)) {
        set_diag(diag, LoadError::E_BOUNDS, Stage::Luma, 0u, 0u, &h.image_id);
        return LoadError::E_BOUNDS;
    }

    detail::Range ranges[66]{};
    usize rcount = 0u;
    ranges[rcount++] = { 0ull, kLumaHeaderBytes };
    ranges[rcount++] = { h.dir, h.dir + dir_bytes };

    out.raw    = data;
    out.header = h;

    u32 prev_kind = 0u;
    bool has_prev = false;
    for (u32 i = 0u; i < h.count; ++i) {
        LumaDirEntry d{};
        if (!decode_luma_dir_entry(data, h.dir + static_cast<u64>(i) * kLumaDirEntryBytes, d)) {
            set_diag(diag, LoadError::E_BOUNDS, Stage::Luma, 0u, i, &h.image_id);
            return LoadError::E_BOUNDS;
        }
        if (has_prev && d.kind <= prev_kind) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, d.kind, i, &h.image_id);
            return LoadError::E_LAYOUT;
        }
        prev_kind = d.kind;
        has_prev = true;

        if (d.flags != 0u || d.zero != 0u || (d.fo & 7ull) != 0ull || d.bytes == 0ull || d.stride == 0u) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, d.kind, i, &h.image_id);
            return LoadError::E_LAYOUT;
        }
        if ((d.bytes % static_cast<u64>(d.stride)) != 0ull) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, d.kind, i, &h.image_id);
            return LoadError::E_LAYOUT;
        }
        if (!check_range(L, d.fo, d.bytes)) {
            set_diag(diag, LoadError::E_BOUNDS, Stage::Luma, d.kind, i, &h.image_id);
            return LoadError::E_BOUNDS;
        }
        for (usize r = 0u; r < rcount; ++r) {
            if (ranges_overlap(d.fo, d.bytes, ranges[r].start, ranges[r].end - ranges[r].start)) {
                set_diag(diag, LoadError::E_BOUNDS, Stage::Luma, d.kind, i, &h.image_id);
                return LoadError::E_BOUNDS;
            }
        }
        ranges[rcount++] = { d.fo, d.fo + d.bytes };

        u32 expect_stride = 0u;
        if (!detail::known_stride(d.kind, expect_stride)) {
            ++out.skipped_unknown_streams;
            continue;
        }
        if (d.stride != expect_stride) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, d.kind, i, &h.image_id);
            return LoadError::E_LAYOUT;
        }

        LumaStream st{ true, d.fo, d.bytes, d.stride };
        if (d.kind == static_cast<u32>(LumaKind::Str))            out.str = st;
        else if (d.kind == static_cast<u32>(LumaKind::Func))      out.func = st;
        else if (d.kind == static_cast<u32>(LumaKind::Line))      out.line = st;
        else if (d.kind == static_cast<u32>(LumaKind::Unwind))    out.unwind = st;
        else if (d.kind == static_cast<u32>(LumaKind::SourceMap)) out.sourcemap = st;
        else if (d.kind >= 16u && d.kind <= 25u)                  out.dwarf[d.kind - 16u] = st;
    }

    // Zero gaps between streams and up to total.
    detail::sort_ranges(ranges, rcount);
    u64 cursor = 0ull;
    for (usize r = 0u; r < rcount; ++r) {
        if (ranges[r].start > cursor && !is_range_zero(data, cursor, ranges[r].start - cursor)) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 0u, static_cast<u32>(r), &h.image_id);
            return LoadError::E_LAYOUT;
        }
        cursor = ranges[r].end;
    }
    if (cursor < L && !is_range_zero(data, cursor, L - cursor)) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 0u, 0u, &h.image_id);
        return LoadError::E_LAYOUT;
    }

    // Validate STR: non-empty NUL-terminated UTF-8 strings <= 4096B each.
    if (out.str.present) {
        u8 const* base = data.data + out.str.fo;
        u64 const slen = out.str.bytes;
        if (base[slen - 1u] != 0u) {
            set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 1u, 0u, &h.image_id);
            return LoadError::E_LAYOUT;
        }
        u64 pos = 0ull;
        while (pos < slen) {
            u64 start = pos;
            while (pos < slen && base[pos] != 0u) {
                ++pos;
                if (pos - start > kMaxLumaStrBytes) {
                    set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 1u, static_cast<u32>(start), &h.image_id);
                    return LoadError::E_LAYOUT;
                }
            }
            if (pos == start || pos >= slen || !detail::is_valid_utf8_bytes(base + start, static_cast<usize>(pos - start))) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 1u, static_cast<u32>(start), &h.image_id);
                return LoadError::E_LAYOUT;
            }
            ++pos;
        }
    }

    if ((out.func.present || out.line.present) && !out.str.present) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 1u, 0u, &h.image_id);
        return LoadError::E_LAYOUT;
    }
    if (out.line.present && !out.func.present) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 3u, 0u, &h.image_id);
        return LoadError::E_LAYOUT;
    }

    // Validate FUNC: non-empty sorted non-overlapping ranges inside RX.
    if (out.func.present) {
        u64 prev_end = 0ull;
        for (u64 i = 0u; i < out.func_count(); ++i) {
            LumaFuncEntry f{};
            if (!out.func_entry(i, f) || f.len == 0ull) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 2u, static_cast<u32>(i), &h.image_id);
                return LoadError::E_LAYOUT;
            }
            u64 fend = 0ull;
            if (!checked_add(f.rva, f.len, fend)) {
                set_diag(diag, LoadError::E_BOUNDS, Stage::Luma, 2u, static_cast<u32>(i), &h.image_id);
                return LoadError::E_BOUNDS;
            }
            if (i > 0u && f.rva < prev_end) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 2u, static_cast<u32>(i), &h.image_id);
                return LoadError::E_LAYOUT;
            }
            prev_end = fend;
            StrView sv{};
            if (!out.str_at(f.name, sv) || !out.str_at(f.file, sv)) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 2u, static_cast<u32>(i), &h.image_id);
                return LoadError::E_LAYOUT;
            }
            if (target_image && (!target_image->is_rva_in_rx(f.rva, false) || !target_image->is_rva_in_rx(fend - 1ull, false))) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 2u, static_cast<u32>(i), &h.image_id);
                return LoadError::E_LAYOUT;
            }
        }
    }

    // Validate LINE: strictly ascending rva, within a FUNC, line >= 1.
    if (out.line.present) {
        u64 prev_rva = 0ull;
        for (u64 i = 0u; i < out.line_count(); ++i) {
            LumaLineEntry le{};
            if (!out.line_entry(i, le) || le.zero != 0u || le.line == 0u) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 3u, static_cast<u32>(i), &h.image_id);
                return LoadError::E_LAYOUT;
            }
            if (i > 0u && le.rva <= prev_rva) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 3u, static_cast<u32>(i), &h.image_id);
                return LoadError::E_LAYOUT;
            }
            prev_rva = le.rva;
            StrView fv{};
            LumaFuncEntry fn{};
            if (!out.str_at(le.file, fv) || !detail::find_func_for_rva(out, le.rva, fn)) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 3u, static_cast<u32>(i), &h.image_id);
                return LoadError::E_LAYOUT;
            }
        }
    }

    // Validate UNWIND: non-empty sorted non-overlapping ranges inside RX.
    if (out.unwind.present) {
        u64 prev_end = 0ull;
        for (u64 i = 0u; i < out.unwind_count(); ++i) {
            LumaUnwindEntry u{};
            if (!out.unwind_entry(i, u) || u.len == 0u) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 4u, static_cast<u32>(i), &h.image_id);
                return LoadError::E_LAYOUT;
            }
            u64 uend = 0ull;
            if (!checked_add(u.rva, u.len, uend)) {
                set_diag(diag, LoadError::E_BOUNDS, Stage::Luma, 4u, static_cast<u32>(i), &h.image_id);
                return LoadError::E_BOUNDS;
            }
            if (i > 0u && u.rva < prev_end) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 4u, static_cast<u32>(i), &h.image_id);
                return LoadError::E_LAYOUT;
            }
            prev_end = uend;
            if (u.ra_delta == kUnwindPreserveOrX30 && h.isa != static_cast<u8>(Isa::Arm64)) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 4u, static_cast<u32>(i), &h.image_id);
                return LoadError::E_LAYOUT;
            }
            if (target_image && (!target_image->is_rva_in_rx(u.rva, false) || !target_image->is_rva_in_rx(uend - 1ull, false))) {
                set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 4u, static_cast<u32>(i), &h.image_id);
                return LoadError::E_LAYOUT;
            }
        }
    }

    if (out.sourcemap.present && !detail::is_valid_utf8_bytes(data.data + out.sourcemap.fo, static_cast<usize>(out.sourcemap.bytes))) {
        set_diag(diag, LoadError::E_LAYOUT, Stage::Luma, 5u, 0u, &h.image_id);
        return LoadError::E_LAYOUT;
    }

    return LoadError::Ok;
}

[[nodiscard]] inline auto normalize_return_rva(u64 rva, Isa isa, bool is_return_addr, u64& out_rva) noexcept -> bool {
    if (!is_return_addr) {
        out_rva = rva;
        return true;
    }
    u64 const adj = (isa == Isa::Arm64) ? 4ull : 1ull;
    if (rva < adj) return false;
    out_rva = rva - adj;
    return true;
}

[[nodiscard]] inline auto symbolize_rva(ParsedLuma const& luma, Isa isa, u64 rva,
                                        bool is_return_addr, SymbolInfo& out) noexcept -> bool {
    out = {};
    u64 lookup = 0ull;
    if (!normalize_return_rva(rva, isa, is_return_addr, lookup)) return false;

    LumaFuncEntry fn{};
    if (!detail::find_func_for_rva(luma, lookup, fn)) return false;
    out.found_func = luma.str_at(fn.name, out.func_name);
    (void)luma.str_at(fn.file, out.file_name);

    if (luma.line.present) {
        // Find greatest LINE entry with le.rva <= lookup inside [fn.rva, fn.rva + fn.len).
        u64 lo = 0ull;
        u64 hi = luma.line_count();
        u64 best = kAbsentIndexU32;
        while (lo < hi) {
            u64 const mid = lo + (hi - lo) / 2ull;
            LumaLineEntry le{};
            if (!luma.line_entry(mid, le)) break;
            if (le.rva <= lookup) {
                best = mid;
                lo = mid + 1ull;
            } else {
                hi = mid;
            }
        }
        if (best != kAbsentIndexU32) {
            LumaLineEntry le{};
            if (luma.line_entry(best, le) && le.rva >= fn.rva && le.rva - fn.rva < fn.len) {
                out.found_line = true;
                out.line = le.line;
                out.column = le.column;
                (void)luma.str_at(le.file, out.file_name);
            }
        }
    }
    return out.found_func;
}

// Bounded compact UNWIND walker (RFC-0004 §9.1):
// terminates on max 256 frames, repeated (PC, SP), missing rule, stack OOB,
// invalid INT32_MIN ra_delta, or read failure.
[[nodiscard]] inline auto unwind_walk(ParsedLuma const& luma, Isa isa,
                                      u64 module_base,
                                      u64 initial_pc, u64 initial_sp, u64 initial_fp, u64 initial_ra,
                                      u64 stack_low, u64 stack_high,
                                      void* read_ctx, StackReadU64Fn read_u64,
                                      UnwindFrame* out_frames, usize max_frames) noexcept -> usize {
    if (!out_frames || max_frames == 0u || !read_u64 || stack_high < stack_low) return 0u;
    usize const limit = max_frames < kMaxUnwindFrames ? max_frames : kMaxUnwindFrames;

    u64 pc = initial_pc;
    u64 sp = initial_sp;
    u64 fp = initial_fp;
    usize count = 0u;

    while (count < limit) {
        if (pc < module_base) break;
        u64 const rva = pc - module_base;
        u64 lookup_rva = rva;
        if (count > 0u) {
            if (!normalize_return_rva(rva, isa, true, lookup_rva)) break;
        }

        // Repeat (PC, SP) detection prevents cyclic unwind loops.
        bool repeat = false;
        for (usize i = 0u; i < count; ++i) {
            if (out_frames[i].pc == pc && out_frames[i].sp == sp) {
                repeat = true;
                break;
            }
        }
        if (repeat) break;

        out_frames[count++] = { pc, sp, fp, rva, lookup_rva };

        if (!luma.unwind.present) break;
        LumaUnwindEntry rule{};
        if (!detail::find_unwind_for_rva(luma, lookup_rva, rule)) break;

        u64 cfa = 0ull;
        if (!detail::add_signed_u64(sp, rule.cfa_delta, cfa)) break;
        if (cfa < stack_low || cfa > stack_high) break;

        u64 next_ra = 0ull;
        if (rule.ra_delta == kUnwindPreserveOrX30) {
            // Only permitted on arm64 and only for the top captured frame.
            if (isa != Isa::Arm64 || count != 1u) break;
            next_ra = initial_ra;
        } else {
            u64 ra_addr = 0ull;
            if (!detail::add_signed_u64(cfa, rule.ra_delta, ra_addr)) break;
            if (ra_addr < stack_low || ra_addr > stack_high || (stack_high - ra_addr) < 8ull) break;
            if (!read_u64(read_ctx, ra_addr, next_ra)) break;
        }

        u64 next_fp = fp;
        if (rule.fp_delta != kUnwindPreserveOrX30) {
            u64 fp_addr = 0ull;
            if (!detail::add_signed_u64(cfa, rule.fp_delta, fp_addr)) break;
            if (fp_addr < stack_low || fp_addr > stack_high || (stack_high - fp_addr) < 8ull) break;
            if (!read_u64(read_ctx, fp_addr, next_fp)) break;
        }

        if (next_ra == 0ull) break;
        pc = next_ra;
        sp = cfa;
        fp = next_fp;
    }

    return count;
}

} // namespace next::vela::luma
