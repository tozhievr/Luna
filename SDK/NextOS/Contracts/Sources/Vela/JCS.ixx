/*
    NextOS - Contracts
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Vela.Wire;
import Vela.Crypto;

// Freestanding RFC 8785 JCS validator/serializer & RFC-0004 schema validators
// for Manifest.json, Index.json, Contract JSON, and .CapLink JSON.
// Zero preprocessor directives, zero heap, zero floats.

export namespace next::vela::jcs {

// ============================================================================
// UTF-8, Control/Bidi, and Identifier Validators
// ============================================================================

[[nodiscard]] constexpr auto utf8_decode_next(u8 const* data, usize size, usize& pos, u32& cp) noexcept -> bool {
    if (pos >= size) return false;
    u8 const b0 = data[pos];
    if (b0 < 0x80u) {
        cp = b0;
        pos += 1u;
        return true;
    }
    if (b0 >= 0xc2u && b0 <= 0xdfu) {
        if (pos + 2u > size) return false;
        u8 const b1 = data[pos + 1u];
        if ((b1 & 0xc0u) != 0x80u) return false;
        cp = ((static_cast<u32>(b0) & 0x1fu) << 6) | (static_cast<u32>(b1) & 0x3fu);
        pos += 2u;
        return true;
    }
    if (b0 >= 0xe0u && b0 <= 0xefu) {
        if (pos + 3u > size) return false;
        u8 const b1 = data[pos + 1u];
        u8 const b2 = data[pos + 2u];
        if ((b1 & 0xc0u) != 0x80u || (b2 & 0xc0u) != 0x80u) return false;
        if (b0 == 0xe0u && b1 < 0xa0u) return false;
        if (b0 == 0xedu && b1 >= 0xa0u) return false; // UTF-16 surrogates forbidden
        cp = ((static_cast<u32>(b0) & 0x0fu) << 12)
           | ((static_cast<u32>(b1) & 0x3fu) << 6)
           | (static_cast<u32>(b2) & 0x3fu);
        pos += 3u;
        return true;
    }
    if (b0 >= 0xf0u && b0 <= 0xf4u) {
        if (pos + 4u > size) return false;
        u8 const b1 = data[pos + 1u];
        u8 const b2 = data[pos + 2u];
        u8 const b3 = data[pos + 3u];
        if ((b1 & 0xc0u) != 0x80u || (b2 & 0xc0u) != 0x80u || (b3 & 0xc0u) != 0x80u) return false;
        if (b0 == 0xf0u && b1 < 0x90u) return false;
        if (b0 == 0xf4u && b1 > 0x8fu) return false;
        cp = ((static_cast<u32>(b0) & 0x07u) << 18)
           | ((static_cast<u32>(b1) & 0x3fu) << 12)
           | ((static_cast<u32>(b2) & 0x3fu) << 6)
           | (static_cast<u32>(b3) & 0x3fu);
        pos += 4u;
        return true;
    }
    return false;
}

[[nodiscard]] constexpr auto is_valid_utf8(ByteSlice s) noexcept -> bool {
    usize pos = 0u;
    u32 cp = 0u;
    while (pos < s.size) {
        if (!utf8_decode_next(s.data, s.size, pos, cp)) return false;
    }
    return true;
}

[[nodiscard]] constexpr auto is_forbidden_text_cp(u32 cp) noexcept -> bool {
    if (cp <= 0x1fu) return true;                          // C0 controls
    if (cp >= 0x7fu && cp <= 0x9fu) return true;           // DEL + C1 controls
    if (cp == 0x061cu) return true;                        // Arabic Letter Mark
    if (cp == 0x200eu || cp == 0x200fu) return true;       // LRM, RLM
    if (cp >= 0x202au && cp <= 0x202eu) return true;       // Bidi overrides/embeddings
    if (cp >= 0x2066u && cp <= 0x2069u) return true;       // Bidi isolates
    return false;
}

// Validates RFC-0004 human-visible text (name, reason, label):
// valid UTF-8, scalar count in [min_scalars, max_scalars], no controls or bidi overrides.
[[nodiscard]] constexpr auto is_valid_display_text(StrView s, u32 min_scalars, u32 max_scalars) noexcept -> bool {
    u8 const* p = reinterpret_cast<u8 const*>(s.data);
    usize pos = 0u;
    u32 count = 0u;
    u32 cp = 0u;
    while (pos < s.size) {
        if (!utf8_decode_next(p, s.size, pos, cp)) return false;
        if (is_forbidden_text_cp(cp)) return false;
        ++count;
        if (count > max_scalars) return false;
    }
    return count >= min_scalars;
}

[[nodiscard]] constexpr auto is_lower_alnum_dash(char c) noexcept -> bool {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
}

[[nodiscard]] constexpr auto is_lower_alnum_us(char c) noexcept -> bool {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
}

// id: 3..127 ASCII bytes, >= 2 dot-separated labels [a-z][a-z0-9-]{0,30}.
[[nodiscard]] constexpr auto is_valid_app_id(StrView s) noexcept -> bool {
    if (s.size < 3u || s.size > 127u) return false;
    u32 labels = 0u;
    usize i = 0u;
    while (i < s.size) {
        char const first = s.data[i];
        if (first < 'a' || first > 'z') return false;
        usize len = 1u;
        ++i;
        while (i < s.size && s.data[i] != '.') {
            if (!is_lower_alnum_dash(s.data[i])) return false;
            ++len;
            if (len > 31u) return false;
            ++i;
        }
        ++labels;
        if (i < s.size) {
            ++i; // skip '.'
            if (i == s.size) return false; // trailing dot forbidden
        }
    }
    return labels >= 2u;
}

// request.key / contract field name: [a-z][a-z0-9_]{0,30}.
[[nodiscard]] constexpr auto is_valid_request_key(StrView s) noexcept -> bool {
    if (s.size < 1u || s.size > 31u) return false;
    if (s.data[0] < 'a' || s.data[0] > 'z') return false;
    for (usize i = 1u; i < s.size; ++i) {
        if (!is_lower_alnum_us(s.data[i])) return false;
    }
    return true;
}

// local Ray name: [A-Za-z][A-Za-z0-9_]{0,62}.
[[nodiscard]] constexpr auto is_valid_local_ray_name(StrView s) noexcept -> bool {
    if (s.size < 1u || s.size > 63u) return false;
    char const f = s.data[0];
    if (!((f >= 'A' && f <= 'Z') || (f >= 'a' && f <= 'z'))) return false;
    for (usize i = 1u; i < s.size; ++i) {
        char const c = s.data[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) {
            return false;
        }
    }
    return true;
}

// NAMES symbol: 1..127 ASCII bytes, [A-Za-z_][A-Za-z0-9_.]*.
[[nodiscard]] constexpr auto is_valid_symbol_name(StrView s) noexcept -> bool {
    if (s.size < 1u || s.size > kMaxSymbolNameBytes) return false;
    char const f = s.data[0];
    if (!((f >= 'A' && f <= 'Z') || (f >= 'a' && f <= 'z') || f == '_')) return false;
    for (usize i = 1u; i < s.size; ++i) {
        char const c = s.data[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '.')) {
            return false;
        }
    }
    return true;
}

// RFC-0004 §3.2 relative delivery path.
[[nodiscard]] constexpr auto is_valid_sail_path(StrView s) noexcept -> bool {
    if (s.size == 0u || s.size > kMaxSailPathBytes) return false;
    if (s.data[0] == '/' || s.data[s.size - 1u] == '/') return false;
    usize i = 0u;
    while (i < s.size) {
        usize start = i;
        while (i < s.size && s.data[i] != '/') {
            char const c = s.data[i];
            bool const ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                            (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
            if (!ok) return false;
            ++i;
        }
        usize const clen = i - start;
        if (clen == 0u || clen > kMaxSailComponentBytes) return false;
        if (clen == 1u && s.data[start] == '.') return false;
        if (clen == 2u && s.data[start] == '.' && s.data[start + 1u] == '.') return false;
        if (i < s.size) ++i; // skip '/'
    }
    return true;
}

[[nodiscard]] constexpr auto is_leap_year(u32 y) noexcept -> bool {
    return (y % 4u == 0u && y % 100u != 0u) || (y % 400u == 0u);
}

[[nodiscard]] constexpr auto parse_digits(StrView s, usize off, usize len, u32& out) noexcept -> bool {
    if (off + len > s.size) return false;
    u32 v = 0u;
    for (usize i = 0u; i < len; ++i) {
        char const c = s.data[off + i];
        if (c < '0' || c > '9') return false;
        v = v * 10u + static_cast<u32>(c - '0');
    }
    out = v;
    return true;
}

// Strict RFC 3339 UTC timestamp with second precision: YYYY-MM-DDTHH:MM:SSZ.
[[nodiscard]] constexpr auto is_valid_rfc3339_utc(StrView s) noexcept -> bool {
    if (s.size != 20u) return false;
    if (s.data[4] != '-' || s.data[7] != '-' || s.data[10] != 'T' ||
        s.data[13] != ':' || s.data[16] != ':' || s.data[19] != 'Z') {
        return false;
    }
    u32 y = 0u, mo = 0u, d = 0u, h = 0u, mi = 0u, se = 0u;
    if (!parse_digits(s, 0u, 4u, y) || !parse_digits(s, 5u, 2u, mo) ||
        !parse_digits(s, 8u, 2u, d) || !parse_digits(s, 11u, 2u, h) ||
        !parse_digits(s, 14u, 2u, mi) || !parse_digits(s, 17u, 2u, se)) {
        return false;
    }
    if (mo < 1u || mo > 12u || h > 23u || mi > 59u || se > 60u) return false;
    static constexpr u32 kDays[12] = { 31u, 28u, 31u, 30u, 31u, 30u, 31u, 31u, 30u, 31u, 30u, 31u };
    u32 max_d = kDays[mo - 1u];
    if (mo == 2u && is_leap_year(y)) max_d = 29u;
    return d >= 1u && d <= max_d;
}

// ============================================================================
// Capability Type / Rights Helpers (RFC-0004 §8.1)
// ============================================================================

[[nodiscard]] constexpr auto right_name_to_bit(StrView name, u64& out_bit) noexcept -> bool {
    if (str_eq(name, "stat"))     { out_bit = right_mask(RightBit::Stat); return true; }
    if (str_eq(name, "read"))     { out_bit = right_mask(RightBit::Read); return true; }
    if (str_eq(name, "write"))    { out_bit = right_mask(RightBit::Write); return true; }
    if (str_eq(name, "truncate")) { out_bit = right_mask(RightBit::Truncate); return true; }
    if (str_eq(name, "list"))     { out_bit = right_mask(RightBit::List); return true; }
    if (str_eq(name, "traverse")) { out_bit = right_mask(RightBit::Traverse); return true; }
    if (str_eq(name, "create"))   { out_bit = right_mask(RightBit::Create); return true; }
    if (str_eq(name, "delete"))   { out_bit = right_mask(RightBit::Delete); return true; }
    if (str_eq(name, "rename"))   { out_bit = right_mask(RightBit::Rename); return true; }
    if (str_eq(name, "connect"))  { out_bit = right_mask(RightBit::Connect); return true; }
    if (str_eq(name, "capture"))  { out_bit = right_mask(RightBit::Capture); return true; }
    if (str_eq(name, "play"))     { out_bit = right_mask(RightBit::Play); return true; }
    if (str_eq(name, "call"))     { out_bit = right_mask(RightBit::Call); return true; }
    return false;
}

[[nodiscard]] constexpr auto allowed_rights_for_type(StrView type, u64& out_mask) noexcept -> bool {
    if (str_eq(type, "fs.file")) {
        out_mask = right_mask(RightBit::Stat) | right_mask(RightBit::Read)
                 | right_mask(RightBit::Write) | right_mask(RightBit::Truncate);
        return true;
    }
    if (str_eq(type, "fs.tree")) {
        out_mask = right_mask(RightBit::Stat) | right_mask(RightBit::Read)
                 | right_mask(RightBit::Write) | right_mask(RightBit::Truncate)
                 | right_mask(RightBit::List) | right_mask(RightBit::Traverse)
                 | right_mask(RightBit::Create) | right_mask(RightBit::Delete)
                 | right_mask(RightBit::Rename);
        return true;
    }
    if (str_eq(type, "net.origin")) {
        out_mask = right_mask(RightBit::Connect);
        return true;
    }
    if (str_eq(type, "device.audio")) {
        out_mask = right_mask(RightBit::Capture) | right_mask(RightBit::Play);
        return true;
    }
    if (str_eq(type, "device.camera")) {
        out_mask = right_mask(RightBit::Capture);
        return true;
    }
    if (str_eq(type, "clipboard")) {
        out_mask = right_mask(RightBit::Read) | right_mask(RightBit::Write);
        return true;
    }
    if (str_eq(type, "service")) {
        out_mask = right_mask(RightBit::Call);
        return true;
    }
    return false;
}

[[nodiscard]] constexpr auto is_valid_lifetime(StrView s) noexcept -> bool {
    return str_eq(s, "once") || str_eq(s, "session") || str_eq(s, "persistent");
}

// ============================================================================
// RFC 8785 Canonical JSON Scanner & Validator (UTF-16 key order, no floats)
// ============================================================================

struct JsonString {
    ByteSlice raw_content{}; // inside quotes, still escaped as canonical JCS
    ByteSlice raw_quoted{};  // including surrounding quotes
};

// Compare two already-validated canonical JCS strings (raw_content) by UTF-16 code units per RFC 8785 §3.2.3.
[[nodiscard]] constexpr auto decode_jcs_escape(ByteSlice s, usize& pos, u32& cp) noexcept -> bool {
    if (pos >= s.size) return false;
    u8 const b = s.data[pos];
    if (b != '\\') {
        return utf8_decode_next(s.data, s.size, pos, cp);
    }
    if (pos + 2u > s.size) return false;
    u8 const esc = s.data[pos + 1u];
    switch (esc) {
        case '"':  cp = 0x22u; pos += 2u; return true;
        case '\\': cp = 0x5cu; pos += 2u; return true;
        case 'b':  cp = 0x08u; pos += 2u; return true;
        case 'f':  cp = 0x0cu; pos += 2u; return true;
        case 'n':  cp = 0x0au; pos += 2u; return true;
        case 'r':  cp = 0x0du; pos += 2u; return true;
        case 't':  cp = 0x09u; pos += 2u; return true;
        case 'u': {
            if (pos + 6u > s.size) return false;
            int const h0 = hex_nibble_lower(static_cast<char>(s.data[pos + 2u]));
            int const h1 = hex_nibble_lower(static_cast<char>(s.data[pos + 3u]));
            int const h2 = hex_nibble_lower(static_cast<char>(s.data[pos + 4u]));
            int const h3 = hex_nibble_lower(static_cast<char>(s.data[pos + 5u]));
            if (h0 < 0 || h1 < 0 || h2 < 0 || h3 < 0) return false;
            cp = static_cast<u32>((h0 << 12) | (h1 << 8) | (h2 << 4) | h3);
            pos += 6u;
            return true;
        }
        default:
            return false;
    }
}

[[nodiscard]] constexpr auto next_utf16_unit(ByteSlice s, usize& pos, u16& pending_low, bool& has_pending, u16& out) noexcept -> int {
    if (has_pending) {
        out = pending_low;
        has_pending = false;
        return 1;
    }
    if (pos >= s.size) return 0;
    u32 cp = 0u;
    if (!decode_jcs_escape(s, pos, cp)) return -1;
    if (cp <= 0xffffu) {
        out = static_cast<u16>(cp);
        return 1;
    }
    u32 const v = cp - 0x10000u;
    out = static_cast<u16>(0xd800u | (v >> 10));
    pending_low = static_cast<u16>(0xdc00u | (v & 0x3ffu));
    has_pending = true;
    return 1;
}

[[nodiscard]] constexpr auto jcs_key_cmp(ByteSlice a, ByteSlice b) noexcept -> int {
    usize pa = 0u, pb = 0u;
    u16 la = 0u, lb = 0u;
    bool ha = false, hb = false;
    for (;;) {
        u16 ua = 0u, ub = 0u;
        int const ra = next_utf16_unit(a, pa, la, ha, ua);
        int const rb = next_utf16_unit(b, pb, lb, hb, ub);
        if (ra < 0 || rb < 0) return 0;
        if (ra == 0 && rb == 0) return 0;
        if (ra == 0) return -1;
        if (rb == 0) return 1;
        if (ua < ub) return -1;
        if (ua > ub) return 1;
    }
}

[[nodiscard]] inline auto jcs_unescaped_ascii_view(JsonString const& s, StrView& out) noexcept -> bool {
    for (usize i = 0u; i < s.raw_content.size; ++i) {
        if (s.raw_content.data[i] == '\\') return false;
    }
    out = { reinterpret_cast<char const*>(s.raw_content.data), s.raw_content.size };
    return true;
}

// Strict RFC 8785 parser cursor (rejects whitespace, BOM, null, floats, negatives,
// duplicate/unsorted keys, non-canonical escapes, depth > 16).
struct Cursor {
    ByteSlice buf{};
    usize     pos{0u};
    u32       depth{0u};

    [[nodiscard]] constexpr auto eof() const noexcept -> bool { return pos >= buf.size; }
    [[nodiscard]] constexpr auto peek() const noexcept -> u8 { return buf.data[pos]; }

    constexpr auto expect_byte(u8 b) noexcept -> bool {
        if (eof() || buf.data[pos] != b) return false;
        ++pos;
        return true;
    }

    constexpr auto parse_string(JsonString& out) noexcept -> bool {
        if (eof() || buf.data[pos] != '"') return false;
        usize const qstart = pos;
        ++pos;
        usize const cstart = pos;
        while (!eof()) {
            u8 const b = buf.data[pos];
            if (b == '"') {
                out.raw_content = buf.sub(cstart, pos - cstart);
                ++pos;
                out.raw_quoted = buf.sub(qstart, pos - qstart);
                return true;
            }
            if (b < 0x20u) return false; // unescaped control char forbidden
            if (b == '\\') {
                if (pos + 2u > buf.size) return false;
                u8 const esc = buf.data[pos + 1u];
                switch (esc) {
                    case '"':
                    case '\\':
                    case 'b':
                    case 'f':
                    case 'n':
                    case 'r':
                    case 't':
                        pos += 2u;
                        break;
                    case 'u': {
                        // In RFC 8785, \uXXXX is only canonical for remaining controls U+0000..U+001F
                        // excluding \b(08),\t(09),\n(0a),\f(0c),\r(0d), with lowercase hex.
                        if (pos + 6u > buf.size) return false;
                        int const h0 = hex_nibble_lower(static_cast<char>(buf.data[pos + 2u]));
                        int const h1 = hex_nibble_lower(static_cast<char>(buf.data[pos + 3u]));
                        int const h2 = hex_nibble_lower(static_cast<char>(buf.data[pos + 4u]));
                        int const h3 = hex_nibble_lower(static_cast<char>(buf.data[pos + 5u]));
                        if (h0 < 0 || h1 < 0 || h2 < 0 || h3 < 0) return false;
                        u32 const cp = static_cast<u32>((h0 << 12) | (h1 << 8) | (h2 << 4) | h3);
                        if (cp >= 0x20u || cp == 0x08u || cp == 0x09u || cp == 0x0au || cp == 0x0cu || cp == 0x0du) {
                            return false;
                        }
                        pos += 6u;
                        break;
                    }
                    default:
                        return false; // rejects \/ and unknown escapes
                }
            } else {
                u32 cp = 0u;
                if (!utf8_decode_next(buf.data, buf.size, pos, cp)) return false;
            }
        }
        return false;
    }

    constexpr auto parse_u32(u32& out) noexcept -> bool {
        if (eof()) return false;
        u8 const b0 = buf.data[pos];
        if (b0 == '0') {
            ++pos;
            if (!eof()) {
                u8 const nx = buf.data[pos];
                if ((nx >= '0' && nx <= '9') || nx == '.' || nx == 'e' || nx == 'E') return false;
            }
            out = 0u;
            return true;
        }
        if (b0 < '1' || b0 > '9') return false; // rejects '-', floats, etc.
        u64 v = 0ull;
        while (!eof()) {
            u8 const b = buf.data[pos];
            if (b >= '0' && b <= '9') {
                v = v * 10ull + static_cast<u64>(b - '0');
                if (v > 0xffffffffull) return false;
                ++pos;
            } else if (b == '.' || b == 'e' || b == 'E') {
                return false; // floats/exponents forbidden
            } else {
                break;
            }
        }
        out = static_cast<u32>(v);
        return true;
    }

    constexpr auto enter_container(u8 open_byte) noexcept -> bool {
        if (depth >= kMaxJsonDepth) return false;
        if (!expect_byte(open_byte)) return false;
        ++depth;
        return true;
    }

    constexpr void leave_container() noexcept {
        if (depth > 0u) --depth;
    }

    constexpr auto skip_value() noexcept -> bool {
        if (eof()) return false;
        u8 const b = peek();
        if (b == '"') {
            JsonString s{};
            return parse_string(s);
        }
        if (b >= '0' && b <= '9') {
            u32 dummy = 0u;
            return parse_u32(dummy);
        }
        if (b == 't') {
            if (pos + 4u > buf.size) return false;
            if (buf.data[pos + 1u] != 'r' || buf.data[pos + 2u] != 'u' || buf.data[pos + 3u] != 'e') return false;
            pos += 4u;
            return true;
        }
        if (b == 'f') {
            if (pos + 5u > buf.size) return false;
            if (buf.data[pos + 1u] != 'a' || buf.data[pos + 2u] != 'l' ||
                buf.data[pos + 3u] != 's' || buf.data[pos + 4u] != 'e') return false;
            pos += 5u;
            return true;
        }
        if (b == '[') {
            if (!enter_container('[')) return false;
            if (!eof() && peek() == ']') {
                ++pos;
                leave_container();
                return true;
            }
            for (;;) {
                if (!skip_value()) return false;
                if (eof()) return false;
                if (peek() == ']') {
                    ++pos;
                    leave_container();
                    return true;
                }
                if (!expect_byte(',')) return false;
            }
        }
        if (b == '{') {
            if (!enter_container('{')) return false;
            if (!eof() && peek() == '}') {
                ++pos;
                leave_container();
                return true;
            }
            JsonString prev_key{};
            bool has_prev = false;
            for (;;) {
                JsonString key{};
                if (!parse_string(key)) return false;
                if (has_prev && jcs_key_cmp(prev_key.raw_content, key.raw_content) >= 0) return false;
                prev_key = key;
                has_prev = true;
                if (!expect_byte(':')) return false;
                if (!skip_value()) return false;
                if (eof()) return false;
                if (peek() == '}') {
                    ++pos;
                    leave_container();
                    return true;
                }
                if (!expect_byte(',')) return false;
            }
        }
        return false; // rejects null, '-', whitespace, etc.
    }
};

// Reject UTF-8 BOM and verify canonical RFC 8785 JSON generically.
[[nodiscard]] constexpr auto validate_jcs_bytes(ByteSlice buf) noexcept -> bool {
    if (buf.size == 0u) return false;
    if (buf.size >= 3u && buf.data[0] == 0xefu && buf.data[1] == 0xbbu && buf.data[2] == 0xbfu) {
        return false;
    }
    Cursor cur{ buf, 0u, 0u };
    if (!cur.skip_value()) return false;
    return cur.eof();
}

// Helper: parse a sorted JCS string array representing rights for a capability type.
[[nodiscard]] inline auto parse_rights_array(Cursor& cur, StrView cap_type, u64& out_mask) noexcept -> bool {
    u64 allowed = 0ull;
    if (!allowed_rights_for_type(cap_type, allowed)) return false;
    if (!cur.enter_container('[')) return false;
    if (!cur.eof() && cur.peek() == ']') return false; // non-empty required
    StrView prev{};
    bool has_prev = false;
    u64 mask = 0ull;
    for (;;) {
        JsonString rs{};
        if (!cur.parse_string(rs)) return false;
        StrView rv{};
        if (!jcs_unescaped_ascii_view(rs, rv)) return false;
        if (has_prev && str_cmp(prev, rv) >= 0) return false; // strictly ascending, unique
        u64 bit = 0ull;
        if (!right_name_to_bit(rv, bit)) return false;
        if ((bit & allowed) == 0ull) return false;
        mask |= bit;
        prev = rv;
        has_prev = true;
        if (cur.eof()) return false;
        if (cur.peek() == ']') {
            ++cur.pos;
            cur.leave_container();
            out_mask = mask;
            return true;
        }
        if (!cur.expect_byte(',')) return false;
    }
}

[[nodiscard]] inline auto parse_hex32_string(Cursor& cur, Digest32& out) noexcept -> bool {
    JsonString s{};
    if (!cur.parse_string(s)) return false;
    StrView sv{};
    if (!jcs_unescaped_ascii_view(s, sv)) return false;
    return parse_lower_hex(sv, out.bytes, 32u);
}

[[nodiscard]] inline auto parse_hex16_string(Cursor& cur, Id16& out) noexcept -> bool {
    JsonString s{};
    if (!cur.parse_string(s)) return false;
    StrView sv{};
    if (!jcs_unescaped_ascii_view(s, sv)) return false;
    return parse_lower_hex(sv, out.bytes, 16u);
}

// ============================================================================
// RFC-0004 §5.1 Contract JSON Validator
// Exact JCS key order: abi, input, output, semantics, state_schema.
// ============================================================================

[[nodiscard]] inline auto is_valid_contract_type(StrView t) noexcept -> bool {
    return str_eq(t, "u8") || str_eq(t, "u16") || str_eq(t, "u32") || str_eq(t, "u64")
        || str_eq(t, "i8") || str_eq(t, "i16") || str_eq(t, "i32") || str_eq(t, "i64")
        || str_eq(t, "f32") || str_eq(t, "f64") || str_eq(t, "tail");
}

[[nodiscard]] inline auto parse_contract_field_list(Cursor& cur) noexcept -> bool {
    if (!cur.enter_container('[')) return false;
    if (!cur.eof() && cur.peek() == ']') {
        ++cur.pos;
        cur.leave_container();
        return true;
    }
    StrView names[kMaxContractFields]{};
    u32 count = 0u;
    bool saw_tail = false;
    for (;;) {
        if (count >= kMaxContractFields || saw_tail) return false;
        if (!cur.enter_container('[')) return false;
        JsonString js_name{};
        if (!cur.parse_string(js_name)) return false;
        StrView name{};
        if (!jcs_unescaped_ascii_view(js_name, name) || !is_valid_request_key(name)) return false;
        for (u32 i = 0u; i < count; ++i) {
            if (str_eq(names[i], name)) return false; // unique within list
        }
        names[count++] = name;
        if (!cur.expect_byte(',')) return false;
        JsonString js_type{};
        if (!cur.parse_string(js_type)) return false;
        StrView type{};
        if (!jcs_unescaped_ascii_view(js_type, type) || !is_valid_contract_type(type)) return false;
        if (str_eq(type, "tail")) saw_tail = true;
        if (!cur.expect_byte(']')) return false;
        cur.leave_container();
        if (cur.eof()) return false;
        if (cur.peek() == ']') {
            ++cur.pos;
            cur.leave_container();
            return true;
        }
        if (!cur.expect_byte(',')) return false;
    }
}

[[nodiscard]] inline auto validate_contract_json(ByteSlice buf) noexcept -> LoadError {
    if (buf.size == 0u || buf.size > kMaxManifestBytes) return LoadError::E_BOUNDS;
    if (buf.size >= 3u && buf.data[0] == 0xefu && buf.data[1] == 0xbbu && buf.data[2] == 0xbfu) {
        return LoadError::E_CONTRACT;
    }
    Cursor cur{ buf, 0u, 0u };
    if (!cur.enter_container('{')) return LoadError::E_CONTRACT;

    u32 abi = 0u;
    JsonString k{}, semantics{}, state_schema{};
    StrView kv{};

    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "abi")) return LoadError::E_CONTRACT;
    if (!cur.expect_byte(':') || !cur.parse_u32(abi) || abi != 1u || !cur.expect_byte(',')) return LoadError::E_CONTRACT;

    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "input")) return LoadError::E_CONTRACT;
    if (!cur.expect_byte(':') || !parse_contract_field_list(cur) || !cur.expect_byte(',')) return LoadError::E_CONTRACT;

    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "output")) return LoadError::E_CONTRACT;
    if (!cur.expect_byte(':') || !parse_contract_field_list(cur) || !cur.expect_byte(',')) return LoadError::E_CONTRACT;

    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "semantics")) return LoadError::E_CONTRACT;
    if (!cur.expect_byte(':') || !cur.parse_string(semantics) || !cur.expect_byte(',')) return LoadError::E_CONTRACT;
    StrView sem_v{};
    if (!jcs_unescaped_ascii_view(semantics, sem_v) || !is_valid_app_id(sem_v)) return LoadError::E_CONTRACT;

    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "state_schema")) return LoadError::E_CONTRACT;
    if (!cur.expect_byte(':') || !cur.parse_string(state_schema) || !cur.expect_byte('}')) return LoadError::E_CONTRACT;
    StrView st_v{};
    if (!jcs_unescaped_ascii_view(state_schema, st_v) || !is_valid_app_id(st_v)) return LoadError::E_CONTRACT;

    cur.leave_container();
    return cur.eof() ? LoadError::Ok : LoadError::E_CONTRACT;
}

// ============================================================================
// RFC-0004 §3.1 Manifest.json Validator
// JCS order: data_schema, [icon], id, limits, min_os, name, publisher,
//            release, requests, schema, targets.
// ============================================================================

struct ManifestRayRef {
    StrView  path{};
    StrView  system{};
    Digest32 digest{};
    bool     is_system{false};
    CallMode mode{CallMode::Isolated};
};

struct ManifestTargetInfo {
    bool    present{false};
    StrView main_path{};
    u32     ray_count{0u};
};

struct ManifestSummary {
    u32                schema{0u};
    u32                data_schema{0u};
    u32                min_os{0u};
    u32                release{0u};
    StrView            app_id{};
    StrView            icon_path{};
    bool               has_icon{false};
    Digest32           publisher{};
    u32                private_mib{0u};
    u32                cache_mib{0u};
    u32                call_mib{0u};
    ManifestTargetInfo x86_64{};
    ManifestTargetInfo arm64{};
    u32                request_count{0u};
    ByteSlice          request_slices[kMaxRequests]{};
};

struct ManifestTargetVisitor {
    void* ctx{nullptr};
    bool (*on_ray)(void* ctx, Isa isa, ManifestRayRef const& ray) noexcept {nullptr};
};

[[nodiscard]] inline auto parse_manifest_target(Cursor& cur, Isa isa, ManifestTargetInfo& info,
                                                ManifestTargetVisitor const* visitor) noexcept -> bool {
    if (!cur.enter_container('{')) return false;
    JsonString k{}, main_js{};
    StrView kv{}, main_v{};

    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "main")) return false;
    if (!cur.expect_byte(':') || !cur.parse_string(main_js)) return false;
    if (!jcs_unescaped_ascii_view(main_js, main_v) || !is_valid_sail_path(main_v)) return false;
    StrView const expected_prefix = (isa == Isa::X86_64) ? str_from_cstr("Code/x86_64/") : str_from_cstr("Code/arm64/");
    if (!str_starts_with(main_v, expected_prefix) || !str_ends_with(main_v, str_from_cstr(".vela"))) return false;
    if (!cur.expect_byte(',')) return false;

    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "rays")) return false;
    if (!cur.expect_byte(':') || !cur.enter_container('[')) return false;

    u32 rcount = 0u;
    if (!cur.eof() && cur.peek() == ']') {
        ++cur.pos;
        cur.leave_container();
    } else {
        for (;;) {
            if (rcount >= kMaxGraphRays) return false;
            if (!cur.enter_container('{')) return false;
            JsonString rk{};
            StrView rkv{};
            ManifestRayRef ref{};
            if (!cur.parse_string(rk) || !jcs_unescaped_ascii_view(rk, rkv)) return false;
            if (str_eq(rkv, "mode")) {
                // Local ray: {"mode":"...","path":"..."}
                ref.is_system = false;
                if (!cur.expect_byte(':')) return false;
                JsonString mv{};
                StrView mode_s{};
                if (!cur.parse_string(mv) || !jcs_unescaped_ascii_view(mv, mode_s)) return false;
                if (str_eq(mode_s, "isolated")) ref.mode = CallMode::Isolated;
                else if (str_eq(mode_s, "direct")) ref.mode = CallMode::Direct;
                else return false;
                if (!cur.expect_byte(',')) return false;
                if (!cur.parse_string(rk) || !jcs_unescaped_ascii_view(rk, rkv) || !str_eq(rkv, "path")) return false;
                if (!cur.expect_byte(':')) return false;
                JsonString pv{};
                if (!cur.parse_string(pv) || !jcs_unescaped_ascii_view(pv, ref.path)) return false;
                if (!is_valid_sail_path(ref.path)) return false;
                if (!str_starts_with(ref.path, expected_prefix) || !str_ends_with(ref.path, str_from_cstr(".ray"))) return false;
            } else if (str_eq(rkv, "digest")) {
                // System ray: {"digest":"...","mode":"...","system":"..."}
                ref.is_system = true;
                if (!cur.expect_byte(':') || !parse_hex32_string(cur, ref.digest)) return false;
                if (!cur.expect_byte(',')) return false;
                if (!cur.parse_string(rk) || !jcs_unescaped_ascii_view(rk, rkv) || !str_eq(rkv, "mode")) return false;
                if (!cur.expect_byte(':')) return false;
                JsonString mv{};
                StrView mode_s{};
                if (!cur.parse_string(mv) || !jcs_unescaped_ascii_view(mv, mode_s)) return false;
                if (str_eq(mode_s, "isolated")) ref.mode = CallMode::Isolated;
                else if (str_eq(mode_s, "direct")) ref.mode = CallMode::Direct;
                else return false;
                if (!cur.expect_byte(',')) return false;
                if (!cur.parse_string(rk) || !jcs_unescaped_ascii_view(rk, rkv) || !str_eq(rkv, "system")) return false;
                if (!cur.expect_byte(':')) return false;
                JsonString sv{};
                if (!cur.parse_string(sv) || !jcs_unescaped_ascii_view(sv, ref.system)) return false;
                if (!is_valid_app_id(ref.system)) return false;
            } else {
                return false;
            }
            if (!cur.expect_byte('}')) return false;
            cur.leave_container();
            if (visitor && visitor->on_ray && !visitor->on_ray(visitor->ctx, isa, ref)) return false;
            ++rcount;
            if (cur.eof()) return false;
            if (cur.peek() == ']') {
                ++cur.pos;
                cur.leave_container();
                break;
            }
            if (!cur.expect_byte(',')) return false;
        }
    }

    if (!cur.expect_byte('}')) return false;
    cur.leave_container();
    info.present   = true;
    info.main_path = main_v;
    info.ray_count = rcount;
    return true;
}

[[nodiscard]] inline auto validate_manifest_json(ByteSlice buf, ManifestSummary& out,
                                                 ManifestTargetVisitor const* visitor = nullptr) noexcept -> LoadError {
    out = {};
    if (buf.size == 0u || buf.size > kMaxManifestBytes) return LoadError::E_BOUNDS;
    if (buf.size >= 3u && buf.data[0] == 0xefu && buf.data[1] == 0xbbu && buf.data[2] == 0xbfu) {
        return LoadError::E_LAYOUT;
    }
    Cursor cur{ buf, 0u, 0u };
    if (!cur.enter_container('{')) return LoadError::E_LAYOUT;

    JsonString k{};
    StrView kv{};

    // data_schema
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "data_schema")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_u32(out.data_schema) || !cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // optional icon
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv)) return LoadError::E_LAYOUT;
    if (str_eq(kv, "icon")) {
        if (!cur.expect_byte(':')) return LoadError::E_LAYOUT;
        JsonString ic{};
        if (!cur.parse_string(ic) || !jcs_unescaped_ascii_view(ic, out.icon_path)) return LoadError::E_LAYOUT;
        if (!is_valid_sail_path(out.icon_path) ||
            !str_starts_with(out.icon_path, str_from_cstr("Resources/")) ||
            !str_ends_with(out.icon_path, str_from_cstr(".png"))) {
            return LoadError::E_LAYOUT;
        }
        out.has_icon = true;
        if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;
        if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv)) return LoadError::E_LAYOUT;
    }

    // id
    if (!str_eq(kv, "id")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':')) return LoadError::E_LAYOUT;
    JsonString id_js{};
    if (!cur.parse_string(id_js) || !jcs_unescaped_ascii_view(id_js, out.app_id) || !is_valid_app_id(out.app_id)) {
        return LoadError::E_LAYOUT;
    }
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // limits: {"cache_mib":u32,"call_mib":u32,"private_mib":u32}
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "limits")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.enter_container('{')) return LoadError::E_LAYOUT;
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "cache_mib")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_u32(out.cache_mib) || out.cache_mib == 0u || !cur.expect_byte(',')) return LoadError::E_LAYOUT;
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "call_mib")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_u32(out.call_mib) || out.call_mib == 0u || !cur.expect_byte(',')) return LoadError::E_LAYOUT;
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "private_mib")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_u32(out.private_mib) || out.private_mib == 0u || !cur.expect_byte('}')) return LoadError::E_LAYOUT;
    cur.leave_container();
    if (out.cache_mib > out.private_mib) return LoadError::E_QUOTA;
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // min_os
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "min_os")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_u32(out.min_os) || !cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // name
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "name")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':')) return LoadError::E_LAYOUT;
    JsonString name_js{};
    if (!cur.parse_string(name_js)) return LoadError::E_LAYOUT;
    {
        usize p = 0u;
        u32 count = 0u;
        u32 cp = 0u;
        while (p < name_js.raw_content.size) {
            if (!decode_jcs_escape(name_js.raw_content, p, cp) || is_forbidden_text_cp(cp)) return LoadError::E_LAYOUT;
            if (++count > kMaxNameScalars) return LoadError::E_LAYOUT;
        }
        if (count < 1u) return LoadError::E_LAYOUT;
    }
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // publisher
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "publisher")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !parse_hex32_string(cur, out.publisher) || !cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // release
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "release")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_u32(out.release) || !cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // requests: sorted by unique key, <= 256
    // Element JCS order: key, lifetime, reason, rights, type.
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "requests")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.enter_container('[')) return LoadError::E_LAYOUT;
    if (!cur.eof() && cur.peek() == ']') {
        ++cur.pos;
        cur.leave_container();
    } else {
        StrView prev_key{};
        bool has_prev = false;
        for (;;) {
            if (out.request_count >= kMaxRequests) return LoadError::E_BOUNDS;
            usize const req_start = cur.pos;
            if (!cur.enter_container('{')) return LoadError::E_LAYOUT;
            JsonString rk{}, rkey_js{}, rlife_js{}, rreason_js{}, rtype_js{};
            StrView rkv{}, rkey_v{}, rlife_v{}, rtype_v{};

            if (!cur.parse_string(rk) || !jcs_unescaped_ascii_view(rk, rkv) || !str_eq(rkv, "key")) return LoadError::E_LAYOUT;
            if (!cur.expect_byte(':') || !cur.parse_string(rkey_js) || !jcs_unescaped_ascii_view(rkey_js, rkey_v)) return LoadError::E_LAYOUT;
            if (!is_valid_request_key(rkey_v)) return LoadError::E_LAYOUT;
            if (has_prev && str_cmp(prev_key, rkey_v) >= 0) return LoadError::E_LAYOUT;
            prev_key = rkey_v;
            has_prev = true;
            if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

            if (!cur.parse_string(rk) || !jcs_unescaped_ascii_view(rk, rkv) || !str_eq(rkv, "lifetime")) return LoadError::E_LAYOUT;
            if (!cur.expect_byte(':') || !cur.parse_string(rlife_js) || !jcs_unescaped_ascii_view(rlife_js, rlife_v)) return LoadError::E_LAYOUT;
            if (!is_valid_lifetime(rlife_v) || !cur.expect_byte(',')) return LoadError::E_LAYOUT;

            if (!cur.parse_string(rk) || !jcs_unescaped_ascii_view(rk, rkv) || !str_eq(rkv, "reason")) return LoadError::E_LAYOUT;
            if (!cur.expect_byte(':') || !cur.parse_string(rreason_js)) return LoadError::E_LAYOUT;
            {
                usize p = 0u;
                u32 count = 0u;
                u32 cp = 0u;
                while (p < rreason_js.raw_content.size) {
                    if (!decode_jcs_escape(rreason_js.raw_content, p, cp) || is_forbidden_text_cp(cp)) return LoadError::E_LAYOUT;
                    if (++count > kMaxReasonScalars) return LoadError::E_LAYOUT;
                }
                if (count < 1u) return LoadError::E_LAYOUT;
            }
            if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

            // Validate rights array after reading type — scan rights slice first, then check against type.
            if (!cur.parse_string(rk) || !jcs_unescaped_ascii_view(rk, rkv) || !str_eq(rkv, "rights")) return LoadError::E_LAYOUT;
            if (!cur.expect_byte(':')) return LoadError::E_LAYOUT;
            usize const rights_start = cur.pos;
            if (!cur.skip_value()) return LoadError::E_LAYOUT;
            usize const rights_end = cur.pos;
            if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

            if (!cur.parse_string(rk) || !jcs_unescaped_ascii_view(rk, rkv) || !str_eq(rkv, "type")) return LoadError::E_LAYOUT;
            if (!cur.expect_byte(':') || !cur.parse_string(rtype_js) || !jcs_unescaped_ascii_view(rtype_js, rtype_v)) return LoadError::E_LAYOUT;
            {
                Cursor rcur{ buf.sub(rights_start, rights_end - rights_start), 0u, cur.depth };
                u64 mask = 0ull;
                if (!parse_rights_array(rcur, rtype_v, mask) || !rcur.eof()) return LoadError::E_LAYOUT;
            }
            if (!cur.expect_byte('}')) return LoadError::E_LAYOUT;
            cur.leave_container();
            out.request_slices[out.request_count++] = buf.sub(req_start, cur.pos - req_start);

            if (cur.eof()) return LoadError::E_LAYOUT;
            if (cur.peek() == ']') {
                ++cur.pos;
                cur.leave_container();
                break;
            }
            if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;
        }
    }
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // schema
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "schema")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_u32(out.schema)) return LoadError::E_LAYOUT;
    if (out.schema != 1u) return LoadError::E_FORMAT_VERSION;
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // targets: 1..2 keys from {"arm64", "x86_64"} in JCS order
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "targets")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.enter_container('{')) return LoadError::E_LAYOUT;
    if (!cur.eof() && cur.peek() == '}') return LoadError::E_LAYOUT;
    bool has_arm64 = false;
    bool has_x86   = false;
    for (;;) {
        if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv)) return LoadError::E_LAYOUT;
        if (str_eq(kv, "arm64")) {
            if (has_arm64 || has_x86) return LoadError::E_LAYOUT; // arm64 < x86_64
            has_arm64 = true;
            if (!cur.expect_byte(':') || !parse_manifest_target(cur, Isa::Arm64, out.arm64, visitor)) {
                return LoadError::E_LAYOUT;
            }
        } else if (str_eq(kv, "x86_64")) {
            if (has_x86) return LoadError::E_LAYOUT;
            has_x86 = true;
            if (!cur.expect_byte(':') || !parse_manifest_target(cur, Isa::X86_64, out.x86_64, visitor)) {
                return LoadError::E_LAYOUT;
            }
        } else {
            return LoadError::E_LAYOUT;
        }
        if (cur.eof()) return LoadError::E_LAYOUT;
        if (cur.peek() == '}') {
            ++cur.pos;
            cur.leave_container();
            break;
        }
        if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;
    }

    if (!cur.expect_byte('}')) return LoadError::E_LAYOUT;
    cur.leave_container();
    return cur.eof() ? LoadError::Ok : LoadError::E_LAYOUT;
}

// ============================================================================
// RFC-0004 §3.2 Index.json Streaming Validator
// Exact JCS: {"files":[{"path":"...","sha256":"...","size":"..."},...],"schema":1}
// ============================================================================

struct IndexEntry {
    StrView  path{};
    Digest32 sha256{};
    u64      size{0ull};
};

struct IndexVisitor {
    void* ctx{nullptr};
    using OnEntry = LoadError (*)(void*, u32, IndexEntry const&) noexcept;
    OnEntry on_entry{nullptr};
};

[[nodiscard]] inline auto validate_index_json(ByteSlice buf, u32& out_count, u64& out_total_bytes,
                                              IndexVisitor const* visitor = nullptr) noexcept -> LoadError {
    out_count = 0u;
    out_total_bytes = 0ull;
    if (buf.size == 0u || buf.size > kMaxSailIndexBytes) return LoadError::E_BOUNDS;
    if (buf.size >= 3u && buf.data[0] == 0xefu && buf.data[1] == 0xbbu && buf.data[2] == 0xbfu) {
        return LoadError::E_LAYOUT;
    }
    Cursor cur{ buf, 0u, 0u };
    if (!cur.enter_container('{')) return LoadError::E_LAYOUT;

    JsonString k{};
    StrView kv{};
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "files")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.enter_container('[')) return LoadError::E_LAYOUT;

    u32 count = 0u;
    u64 total = 0ull;
    StrView prev_path{};
    bool has_prev = false;

    if (!cur.eof() && cur.peek() == ']') {
        return LoadError::E_LAYOUT; // Manifest.json must be included
    }
    for (;;) {
        if (count >= kMaxSailEntries) return LoadError::E_BOUNDS;
        if (!cur.enter_container('{')) return LoadError::E_LAYOUT;
        IndexEntry ent{};
        JsonString ps{}, ss{};
        StrView size_s{};

        if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "path")) return LoadError::E_LAYOUT;
        if (!cur.expect_byte(':') || !cur.parse_string(ps) || !jcs_unescaped_ascii_view(ps, ent.path)) return LoadError::E_LAYOUT;
        if (!is_valid_sail_path(ent.path)) return LoadError::E_LAYOUT;
        if (has_prev && str_cmp(prev_path, ent.path) >= 0) return LoadError::E_LAYOUT; // strictly sorted by bytes
        prev_path = ent.path;
        has_prev = true;
        if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

        if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "sha256")) return LoadError::E_LAYOUT;
        if (!cur.expect_byte(':') || !parse_hex32_string(cur, ent.sha256) || !cur.expect_byte(',')) return LoadError::E_LAYOUT;

        if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "size")) return LoadError::E_LAYOUT;
        if (!cur.expect_byte(':') || !cur.parse_string(ss) || !jcs_unescaped_ascii_view(ss, size_s)) return LoadError::E_LAYOUT;
        if (!parse_dec_u64_strict(size_s, ent.size) || ent.size > kMaxSailFileBytes) return LoadError::E_BOUNDS;
        if (!cur.expect_byte('}')) return LoadError::E_LAYOUT;
        cur.leave_container();

        if (!checked_add(total, ent.size, total) || total > kMaxSailTotalBytes) return LoadError::E_BOUNDS;
        if (visitor && visitor->on_entry) {
            LoadError const err = visitor->on_entry(visitor->ctx, count, ent);
            if (err != LoadError::Ok) return err;
        }
        ++count;
        if (cur.eof()) return LoadError::E_LAYOUT;
        if (cur.peek() == ']') {
            ++cur.pos;
            cur.leave_container();
            break;
        }
        if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;
    }

    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "schema")) return LoadError::E_LAYOUT;
    u32 schema = 0u;
    if (!cur.expect_byte(':') || !cur.parse_u32(schema)) return LoadError::E_LAYOUT;
    if (schema != 1u) return LoadError::E_FORMAT_VERSION;
    if (!cur.expect_byte('}')) return LoadError::E_LAYOUT;
    cur.leave_container();
    if (!cur.eof()) return LoadError::E_LAYOUT;
    out_count = count;
    out_total_bytes = total;
    return LoadError::Ok;
}

// ============================================================================
// RFC-0004 §8.3 .CapLink JSON Validator
// Exact JCS key order: broker, epoch, expires_at, grant_id, install_id,
//   issued_at, issued_by, lifetime, request, resource, rights, schema, state,
//   type, user_id.
// ============================================================================

[[nodiscard]] inline auto validate_caplink_json(ByteSlice buf) noexcept -> LoadError {
    if (buf.size == 0u || buf.size > kMaxCapLinkBytes) return LoadError::E_BOUNDS;
    if (buf.size >= 3u && buf.data[0] == 0xefu && buf.data[1] == 0xbbu && buf.data[2] == 0xbfu) {
        return LoadError::E_LAYOUT;
    }
    Cursor cur{ buf, 0u, 0u };
    if (!cur.enter_container('{')) return LoadError::E_LAYOUT;

    JsonString k{}, s{};
    StrView kv{}, sv{};
    u64 tmp64 = 0ull;
    Id16 tmp16{};

    // broker
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "broker")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_string(s) || !jcs_unescaped_ascii_view(s, sv) || !is_valid_app_id(sv)) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // epoch (dec u64 string)
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "epoch")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_string(s) || !jcs_unescaped_ascii_view(s, sv) || !parse_dec_u64_strict(sv, tmp64)) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // expires_at (RFC3339 UTC or "never")
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "expires_at")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_string(s) || !jcs_unescaped_ascii_view(s, sv)) return LoadError::E_LAYOUT;
    if (!str_eq(sv, "never") && !is_valid_rfc3339_utc(sv)) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // grant_id (128-bit lower hex)
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "grant_id")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !parse_hex16_string(cur, tmp16) || !cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // install_id (128-bit lower hex)
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "install_id")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !parse_hex16_string(cur, tmp16) || !cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // issued_at (RFC3339 UTC)
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "issued_at")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_string(s) || !jcs_unescaped_ascii_view(s, sv) || !is_valid_rfc3339_utc(sv)) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // issued_by: {"id":"...","kind":"user|admin|policy","label":"..."}
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "issued_by")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.enter_container('{')) return LoadError::E_LAYOUT;
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "id")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':')) return LoadError::E_LAYOUT;
    JsonString ib_id{};
    StrView ib_id_v{};
    if (!cur.parse_string(ib_id) || !jcs_unescaped_ascii_view(ib_id, ib_id_v) || !cur.expect_byte(',')) return LoadError::E_LAYOUT;
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "kind")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_string(s) || !jcs_unescaped_ascii_view(s, sv)) return LoadError::E_LAYOUT;
    if (str_eq(sv, "user") || str_eq(sv, "admin")) {
        if (!parse_lower_hex(ib_id_v, tmp16.bytes, 16u)) return LoadError::E_LAYOUT;
    } else if (str_eq(sv, "policy")) {
        if (!is_valid_app_id(ib_id_v)) return LoadError::E_LAYOUT;
    } else {
        return LoadError::E_LAYOUT;
    }
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "label")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_string(s)) return LoadError::E_LAYOUT;
    {
        usize p = 0u;
        u32 count = 0u;
        u32 cp = 0u;
        while (p < s.raw_content.size) {
            if (!decode_jcs_escape(s.raw_content, p, cp) || is_forbidden_text_cp(cp)) return LoadError::E_LAYOUT;
            if (++count > kMaxLabelScalars) return LoadError::E_LAYOUT;
        }
        if (count < 1u) return LoadError::E_LAYOUT;
    }
    if (!cur.expect_byte('}')) return LoadError::E_LAYOUT;
    cur.leave_container();
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // lifetime
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "lifetime")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_string(s) || !jcs_unescaped_ascii_view(s, sv) || !is_valid_lifetime(sv)) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // request
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "request")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_string(s) || !jcs_unescaped_ascii_view(s, sv) || !is_valid_request_key(sv)) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // resource: {"generation":"...","label":"...","object":"...","volume":"..."}
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "resource")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.enter_container('{')) return LoadError::E_LAYOUT;
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "generation")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_string(s) || !jcs_unescaped_ascii_view(s, sv) || !parse_dec_u64_strict(sv, tmp64)) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "label")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_string(s)) return LoadError::E_LAYOUT;
    {
        usize p = 0u;
        u32 count = 0u;
        u32 cp = 0u;
        while (p < s.raw_content.size) {
            if (!decode_jcs_escape(s.raw_content, p, cp) || is_forbidden_text_cp(cp)) return LoadError::E_LAYOUT;
            if (++count > kMaxLabelScalars) return LoadError::E_LAYOUT;
        }
        if (count < 1u) return LoadError::E_LAYOUT;
    }
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "object")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_string(s) || !jcs_unescaped_ascii_view(s, sv) || !parse_dec_u64_strict(sv, tmp64)) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "volume")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !parse_hex16_string(cur, tmp16) || !cur.expect_byte('}')) return LoadError::E_LAYOUT;
    cur.leave_container();
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // rights (defer checking against type until type is read)
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "rights")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':')) return LoadError::E_LAYOUT;
    usize const rights_start = cur.pos;
    if (!cur.skip_value()) return LoadError::E_LAYOUT;
    usize const rights_end = cur.pos;
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // schema
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "schema")) return LoadError::E_LAYOUT;
    u32 schema = 0u;
    if (!cur.expect_byte(':') || !cur.parse_u32(schema)) return LoadError::E_LAYOUT;
    if (schema != 1u) return LoadError::E_FORMAT_VERSION;
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // state
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "state")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_string(s) || !jcs_unescaped_ascii_view(s, sv)) return LoadError::E_LAYOUT;
    if (!(str_eq(sv, "active") || str_eq(sv, "offline") || str_eq(sv, "expired") ||
          str_eq(sv, "revoked") || str_eq(sv, "stale"))) {
        return LoadError::E_LAYOUT;
    }
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // type
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "type")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !cur.parse_string(s) || !jcs_unescaped_ascii_view(s, sv)) return LoadError::E_LAYOUT;
    {
        Cursor rcur{ buf.sub(rights_start, rights_end - rights_start), 0u, cur.depth };
        u64 mask = 0ull;
        if (!parse_rights_array(rcur, sv, mask) || !rcur.eof()) return LoadError::E_LAYOUT;
    }
    if (!cur.expect_byte(',')) return LoadError::E_LAYOUT;

    // user_id
    if (!cur.parse_string(k) || !jcs_unescaped_ascii_view(k, kv) || !str_eq(kv, "user_id")) return LoadError::E_LAYOUT;
    if (!cur.expect_byte(':') || !parse_hex16_string(cur, tmp16) || !cur.expect_byte('}')) return LoadError::E_LAYOUT;
    cur.leave_container();

    return cur.eof() ? LoadError::Ok : LoadError::E_LAYOUT;
}

} // namespace next::vela::jcs
