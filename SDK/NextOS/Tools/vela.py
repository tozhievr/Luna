#!/usr/bin/env python3
"""Independent Python 3 stdlib-only reference CLI & dual validator for NextOS RFC-0004 (Vela).

Zero third-party dependencies. Never executes inspected image code.
Implements:
  - FIPS 180-4 SHA-256 / SHA-512 (via stdlib hashlib)
  - RFC 8032 Ed25519 sign/verify (pure Python)
  - RFC 8785 JCS serializer & strict schema validator (Manifest, Index, Contract, CapLink)
  - Vela/Ray binary parser, binder & window calculator
  - Luma companion parser & bounded compact UNWIND walker
  - Sail stream packer, signature verifier & inspector
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import struct
import sys
import unicodedata
from pathlib import Path
from typing import Any

# ============================================================================
# Constants & Error Codes (RFC-0004 §§3, 4, 5, 6, 8, 9, 10, 11.1)
# ============================================================================

VELA_MAGIC = b"VELA\r\n\x1a\n"
LUMA_MAGIC = b"LUMA\r\n\x1a\n"
SAIL_MAGIC = b"SAIL\r\n\x1a\n"

DOMAIN_SAIL = b"NextOS.Sail.1\0"
DOMAIN_MODULE = b"NextOS.Module.1\0"
DOMAIN_CONTRACT = b"NextOS.Contract.1\0"

VEC_10_1_MODULE_ID = "a6927ccbf282fde805ec97bfab7f53a972903cf02e021d34b2a89dfbdd13f645"
VEC_10_1_BUILD_ID = "7de79cdb643d822cfd81c2106f9fc3b832f6204fee4bbfd30d4e31776ee999da"
VEC_10_1_SHA256 = "650855c104291e10c31945d8b659ca026930828639f3428838e0e9b10e028208"

E_OK = 0
E_FORMAT_VERSION = 1
E_BOUNDS = 2
E_REQUIRED = 3
E_LAYOUT = 4
E_IDENTITY = 5
E_TARGET = 6
E_IMPORT = 7
E_CONTRACT = 8
E_GRAPH = 9
E_DOMAIN_UNAVAILABLE = 10
E_QUOTA = 11
E_PRIVATE_OFFLINE = 12
E_REVOKED_BUILD = 13
E_NOSPACE = 14
E_POLICY = 15
E_IO = 16

ERR_NAMES = {
    0: "OK",
    1: "E_FORMAT_VERSION",
    2: "E_BOUNDS",
    3: "E_REQUIRED",
    4: "E_LAYOUT",
    5: "E_IDENTITY",
    6: "E_TARGET",
    7: "E_IMPORT",
    8: "E_CONTRACT",
    9: "E_GRAPH",
    10: "E_DOMAIN_UNAVAILABLE",
    11: "E_QUOTA",
    12: "E_PRIVATE_OFFLINE",
    13: "E_REVOKED_BUILD",
    14: "E_NOSPACE",
    15: "E_POLICY",
    16: "E_IO",
}

KNOWN_TABLES = {
    1: ("MAP", 40, 64),
    2: ("NEED", 80, 256),
    3: ("TAKE", 48, 65536),
    4: ("GIVE", 80, 65536),
    5: ("NAMES", 1, 4 << 20),
    6: ("ASK", 40, 256),
    7: ("WARM", 16, 128),
    8: ("DEBUG", 1, 1 << 30),
}

LUMA_KNOWN_KINDS = {
    1: ("STR", 1),
    2: ("FUNC", 24),
    3: ("LINE", 24),
    4: ("UNWIND", 24),
    5: ("SOURCEMAP", 1),
    **{16 + i: (f"DWARF_{i}", 1) for i in range(10)},
}

CAP_RIGHTS = {
    "fs.file": {"stat", "read", "write", "truncate"},
    "fs.tree": {"stat", "read", "write", "truncate", "list", "traverse", "create", "delete", "rename"},
    "net.origin": {"connect"},
    "device.audio": {"capture", "play"},
    "device.camera": {"capture"},
    "clipboard": {"read", "write"},
    "service": {"call"},
}

CONTRACT_TYPES = {"u8", "u16", "u32", "u64", "i8", "i16", "i32", "i64", "f32", "f64", "tail"}

RE_APP_ID = re.compile(r"^[a-z][a-z0-9-]{0,30}(?:\.[a-z][a-z0-9-]{0,30})+$")
RE_REQ_KEY = re.compile(r"^[a-z][a-z0-9_]{0,30}$")
RE_SYMBOL = re.compile(r"^[A-Za-z_][A-Za-z0-9_.]{0,126}$")
RE_SAIL_COMP = re.compile(r"^[A-Za-z0-9._-]{1,120}$")
RE_HEX32 = re.compile(r"^[0-9a-f]{64}$")
RE_HEX16 = re.compile(r"^[0-9a-f]{32}$")
RE_DEC_U64 = re.compile(r"^(?:0|[1-9][0-9]{0,19})$")
RE_RFC3339 = re.compile(r"^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}Z$")

INT32_MIN = -2147483648
MAX_IMAGE_BYTES = 8 << 30
MAX_SPAN_BYTES = 64 << 30
MAX_HOT_END_BYTES = 16 << 20
MAX_UNWIND_FRAMES = 256
MAX_SAIL_ENTRIES = 65536
MAX_SAIL_INDEX_BYTES = 16 << 20
MAX_SAIL_FILE_BYTES = 8 << 30
MAX_SAIL_TOTAL_BYTES = 64 << 30
MAX_SAIL_PATH_BYTES = 768
MAX_MANIFEST_BYTES = 256 << 10
MAX_CAPLINK_BYTES = 4096
MAX_GRAPH_RAYS = 256
MAX_GRAPH_DEPTH = 16
MAX_GRAPH_IMPORTS = 262144


class VelaError(Exception):
    def __init__(self, code: int, msg: str) -> None:
        super().__init__(f"{ERR_NAMES.get(code, code)}: {msg}")
        self.code = code
        self.msg = msg


# ============================================================================
# Pure-Python RFC 8032 Ed25519
# ============================================================================

_P = 2**255 - 19
_L = 2**252 + 27742317777372353535851937790883648493
_D = -121665 * pow(121666, -1, _P) % _P
_I = pow(2, (_P - 1) // 4, _P)


def _ed_recover_x(y: int, sign: int) -> int | None:
    if y >= _P:
        return None
    x2 = (y * y - 1) * pow(_D * y * y + 1, -1, _P) % _P
    if x2 == 0:
        return 0 if sign == 0 else None
    x = pow(x2, (_P + 3) // 8, _P)
    if (x * x - x2) % _P != 0:
        x = x * _I % _P
    if (x * x - x2) % _P != 0:
        return None
    if (x & 1) != sign:
        x = _P - x
    return x


_BY = 4 * pow(5, -1, _P) % _P
_BX = _ed_recover_x(_BY, 0)
assert _BX is not None
_BASE_PT = (_BX, _BY, 1, _BX * _BY % _P)
_ZERO_PT = (0, 1, 1, 0)


def _ed_add(p: tuple[int, int, int, int], q: tuple[int, int, int, int]) -> tuple[int, int, int, int]:
    x1, y1, z1, t1 = p
    x2, y2, z2, t2 = q
    a = (y1 - x1) * (y2 - x2) % _P
    b = (y1 + x1) * (y2 + x2) % _P
    c = 2 * _D * t1 * t2 % _P
    d = 2 * z1 * z2 % _P
    e = (b - a) % _P
    f = (d - c) % _P
    g = (d + c) % _P
    h = (b + a) % _P
    return (e * f % _P, g * h % _P, f * g % _P, e * h % _P)


def _ed_mul(pt: tuple[int, int, int, int], s: int) -> tuple[int, int, int, int]:
    r = _ZERO_PT
    cur = pt
    while s > 0:
        if s & 1:
            r = _ed_add(r, cur)
        cur = _ed_add(cur, cur)
        s >>= 1
    return r


def _ed_equal(p: tuple[int, int, int, int], q: tuple[int, int, int, int]) -> bool:
    if (p[0] * q[2] - q[0] * p[2]) % _P != 0:
        return False
    if (p[1] * q[2] - q[1] * p[2]) % _P != 0:
        return False
    return True


def _ed_encode(pt: tuple[int, int, int, int]) -> bytes:
    zinv = pow(pt[2], -1, _P)
    x = pt[0] * zinv % _P
    y = pt[1] * zinv % _P
    out = bytearray(y.to_bytes(32, "little"))
    out[31] |= (x & 1) << 7
    return bytes(out)


def _ed_decode(enc: bytes) -> tuple[int, int, int, int] | None:
    if len(enc) != 32:
        return None
    y = int.from_bytes(enc, "little")
    sign = y >> 255
    y &= (1 << 255) - 1
    x = _ed_recover_x(y, sign)
    if x is None:
        return None
    return (x, y, 1, x * y % _P)


def _ed_secret_expand(seed: bytes) -> tuple[int, bytes]:
    if len(seed) != 32:
        raise ValueError("Ed25519 seed must be 32 bytes")
    h = hashlib.sha512(seed).digest()
    a = bytearray(h[:32])
    a[0] &= 248
    a[31] &= 127
    a[31] |= 64
    return int.from_bytes(a, "little"), h[32:]


def ed25519_pubkey(seed: bytes) -> bytes:
    a, _ = _ed_secret_expand(seed)
    return _ed_encode(_ed_mul(_BASE_PT, a))


def ed25519_sign(msg: bytes, seed: bytes) -> bytes:
    a, prefix = _ed_secret_expand(seed)
    pub = _ed_encode(_ed_mul(_BASE_PT, a))
    r = int.from_bytes(hashlib.sha512(prefix + msg).digest(), "little") % _L
    r_enc = _ed_encode(_ed_mul(_BASE_PT, r))
    k = int.from_bytes(hashlib.sha512(r_enc + pub + msg).digest(), "little") % _L
    s = (r + k * a) % _L
    return r_enc + s.to_bytes(32, "little")


def ed25519_verify(msg: bytes, sig: bytes, pub: bytes) -> bool:
    if len(sig) != 64 or len(pub) != 32:
        return False
    r_enc = sig[:32]
    s = int.from_bytes(sig[32:], "little")
    if s >= _L:
        return False
    a_pt = _ed_decode(pub)
    r_pt = _ed_decode(r_enc)
    if a_pt is None or r_pt is None:
        return False
    k = int.from_bytes(hashlib.sha512(r_enc + pub + msg).digest(), "little") % _L
    lhs = _ed_mul(_BASE_PT, s)
    rhs = _ed_add(r_pt, _ed_mul(a_pt, k))
    return _ed_equal(lhs, rhs)


# ============================================================================
# RFC 8785 JCS Serialization & Strict Validation
# ============================================================================

def _utf16_sort_key(s: str) -> bytes:
    return s.encode("utf-16-be")


def _jcs_escape_str(s: str) -> str:
    out = ['"']
    for ch in s:
        cp = ord(ch)
        if ch == '"':
            out.append('\\"')
        elif ch == "\\":
            out.append("\\\\")
        elif cp == 0x08:
            out.append("\\b")
        elif cp == 0x0C:
            out.append("\\f")
        elif cp == 0x0A:
            out.append("\\n")
        elif cp == 0x0D:
            out.append("\\r")
        elif cp == 0x09:
            out.append("\\t")
        elif cp < 0x20:
            out.append(f"\\u{cp:04x}")
        else:
            out.append(ch)
    out.append('"')
    return "".join(out)


def jcs_dumps(obj: Any, depth: int = 0) -> bytes:
    if depth > 16:
        raise VelaError(E_LAYOUT, "JSON depth > 16")
    if obj is None or isinstance(obj, float):
        raise VelaError(E_LAYOUT, "null and float values are forbidden in RFC-0004 JSON")
    if isinstance(obj, bool):
        return b"true" if obj else b"false"
    if isinstance(obj, int):
        if obj < 0 or obj > 0xFFFFFFFF:
            raise VelaError(E_LAYOUT, f"integer out of u32 range: {obj}")
        return str(obj).encode("ascii")
    if isinstance(obj, str):
        return _jcs_escape_str(obj).encode("utf-8")
    if isinstance(obj, list):
        inner = b",".join(jcs_dumps(v, depth + 1) for v in obj)
        return b"[" + inner + b"]"
    if isinstance(obj, dict):
        items = sorted(obj.items(), key=lambda kv: _utf16_sort_key(kv[0]))
        parts = []
        for k, v in items:
            if not isinstance(k, str):
                raise VelaError(E_LAYOUT, "object keys must be strings")
            parts.append(_jcs_escape_str(k).encode("utf-8") + b":" + jcs_dumps(v, depth + 1))
        return b"{" + b",".join(parts) + b"}"
    raise VelaError(E_LAYOUT, f"unsupported JSON type: {type(obj).__name__}")


def _no_dup_pairs(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    d: dict[str, Any] = {}
    for k, v in pairs:
        if k in d:
            raise VelaError(E_LAYOUT, f"duplicate JSON key: {k!r}")
        d[k] = v
    return d


def jcs_loads_strict(raw: bytes, err_code: int = E_LAYOUT) -> Any:
    if not raw or raw.startswith(b"\xef\xbb\xbf"):
        raise VelaError(err_code, "empty JSON or UTF-8 BOM")
    try:
        text = raw.decode("utf-8", errors="strict")
    except UnicodeDecodeError as exc:
        raise VelaError(err_code, f"invalid UTF-8: {exc}") from exc
    if any(0xD800 <= ord(c) <= 0xDFFF for c in text):
        raise VelaError(err_code, "UTF-16 surrogate in JSON")
    try:
        def _reject_const(x: str) -> Any:
            raise VelaError(err_code, f"forbidden JSON constant: {x}")

        def _reject_float(x: str) -> Any:
            raise VelaError(err_code, f"floats are forbidden: {x}")

        obj = json.loads(
            text,
            object_pairs_hook=_no_dup_pairs,
            parse_float=_reject_float,
            parse_constant=_reject_const,
        )
    except VelaError:
        raise
    except Exception as exc:
        raise VelaError(err_code, f"JSON parse error: {exc}") from exc
    canon = jcs_dumps(obj)
    if canon != raw:
        raise VelaError(err_code, "JSON bytes are not canonical RFC 8785 JCS")
    return obj


def _is_forbidden_text_cp(cp: int) -> bool:
    return (
        cp <= 0x1F
        or 0x7F <= cp <= 0x9F
        or cp in (0x061C, 0x200E, 0x200F)
        or 0x202A <= cp <= 0x202E
        or 0x2066 <= cp <= 0x2069
    )


def _check_display_text(s: Any, min_len: int, max_len: int, field: str) -> None:
    if not isinstance(s, str):
        raise VelaError(E_LAYOUT, f"{field} must be string")
    if not (min_len <= len(s) <= max_len):
        raise VelaError(E_LAYOUT, f"{field} scalar length out of range")
    if not unicodedata.is_normalized("NFC", s):
        raise VelaError(E_LAYOUT, f"{field} is not NFC normalized")
    if any(_is_forbidden_text_cp(ord(c)) for c in s):
        raise VelaError(E_LAYOUT, f"{field} contains forbidden control or bidi code point")


def is_valid_app_id(s: Any) -> bool:
    return isinstance(s, str) and 3 <= len(s) <= 127 and bool(RE_APP_ID.match(s))


def is_valid_sail_path(s: Any) -> bool:
    if not isinstance(s, str):
        return False
    b = s.encode("utf-8")
    if not (1 <= len(b) <= MAX_SAIL_PATH_BYTES):
        return False
    if s.startswith("/") or s.endswith("/"):
        return False
    for comp in s.split("/"):
        if comp in ("", ".", "..") or not RE_SAIL_COMP.match(comp):
            return False
    return True


def _check_rights(cap_type: Any, rights: Any) -> None:
    if not isinstance(cap_type, str) or cap_type not in CAP_RIGHTS:
        raise VelaError(E_LAYOUT, f"unknown capability type: {cap_type!r}")
    if not isinstance(rights, list) or not rights:
        raise VelaError(E_LAYOUT, "rights must be non-empty list")
    allowed = CAP_RIGHTS[cap_type]
    prev = None
    for r in rights:
        if not isinstance(r, str) or r not in allowed:
            raise VelaError(E_LAYOUT, f"invalid right {r!r} for {cap_type}")
        if prev is not None and r <= prev:
            raise VelaError(E_LAYOUT, "rights must be strictly sorted and unique")
        prev = r


def validate_contract_json(raw: bytes) -> dict[str, Any]:
    if len(raw) == 0 or len(raw) > MAX_MANIFEST_BYTES:
        raise VelaError(E_BOUNDS, "contract size out of bounds")
    obj = jcs_loads_strict(raw, E_CONTRACT)
    if not isinstance(obj, dict) or set(obj.keys()) != {"abi", "input", "output", "state_schema", "semantics"}:
        raise VelaError(E_CONTRACT, "contract must have exact 5 keys")
    if type(obj["abi"]) is not int or obj["abi"] != 1:
        raise VelaError(E_CONTRACT, "contract abi must be 1")
    for lst_name in ("input", "output"):
        lst = obj[lst_name]
        if not isinstance(lst, list) or len(lst) > 64:
            raise VelaError(E_CONTRACT, f"{lst_name} must be list <= 64")
        seen: set[str] = set()
        saw_tail = False
        for entry in lst:
            if saw_tail or not isinstance(entry, list) or len(entry) != 2:
                raise VelaError(E_CONTRACT, f"bad {lst_name} entry")
            name, typ = entry
            if not isinstance(name, str) or not RE_REQ_KEY.match(name) or name in seen:
                raise VelaError(E_CONTRACT, f"invalid or duplicate field name: {name!r}")
            seen.add(name)
            if not isinstance(typ, str) or typ not in CONTRACT_TYPES:
                raise VelaError(E_CONTRACT, f"invalid field type: {typ!r}")
            if typ == "tail":
                saw_tail = True
    if not is_valid_app_id(obj["state_schema"]) or not is_valid_app_id(obj["semantics"]):
        raise VelaError(E_CONTRACT, "invalid state_schema or semantics id")
    return obj


def derive_contract_hash(raw_canonical_json: bytes) -> bytes:
    validate_contract_json(raw_canonical_json)
    return hashlib.sha256(DOMAIN_CONTRACT + raw_canonical_json).digest()


def derive_module_id(publisher32: bytes, app_id: str, local_name: str) -> bytes:
    if len(publisher32) != 32:
        raise ValueError("publisher must be 32 bytes")
    return hashlib.sha256(DOMAIN_MODULE + publisher32 + app_id.encode("ascii") + b"\0" + local_name.encode("ascii")).digest()


def validate_manifest_json(raw: bytes) -> dict[str, Any]:
    if len(raw) == 0 or len(raw) > MAX_MANIFEST_BYTES:
        raise VelaError(E_BOUNDS, "Manifest.json size out of bounds")
    obj = jcs_loads_strict(raw, E_LAYOUT)
    req_keys = {"schema", "id", "name", "release", "min_os", "data_schema", "publisher", "targets", "requests", "limits"}
    opt_keys = {"icon"}
    if not isinstance(obj, dict) or not req_keys.issubset(obj.keys()) or not set(obj.keys()).issubset(req_keys | opt_keys):
        raise VelaError(E_LAYOUT, "Manifest.json key mismatch")
    if type(obj["schema"]) is not int or obj["schema"] != 1:
        raise VelaError(E_FORMAT_VERSION, f"unsupported manifest schema {obj['schema']}")
    for int_f in ("release", "min_os", "data_schema"):
        if type(obj[int_f]) is not int:
            raise VelaError(E_LAYOUT, f"{int_f} must be u32 integer")
    if not is_valid_app_id(obj["id"]):
        raise VelaError(E_LAYOUT, "invalid manifest id")
    _check_display_text(obj["name"], 1, 80, "name")
    if "icon" in obj:
        ic = obj["icon"]
        if not is_valid_sail_path(ic) or not ic.startswith("Resources/") or not ic.endswith(".png"):
            raise VelaError(E_LAYOUT, "invalid manifest icon path")
    if not isinstance(obj["publisher"], str) or not RE_HEX32.match(obj["publisher"]):
        raise VelaError(E_LAYOUT, "invalid manifest publisher")
    limits = obj["limits"]
    if not isinstance(limits, dict) or set(limits.keys()) != {"private_mib", "cache_mib", "call_mib"}:
        raise VelaError(E_LAYOUT, "invalid limits object")
    if any(type(limits[k]) is not int for k in ("private_mib", "cache_mib", "call_mib")):
        raise VelaError(E_LAYOUT, "limits must be integers")
    if limits["private_mib"] == 0 or limits["cache_mib"] == 0 or limits["call_mib"] == 0:
        raise VelaError(E_LAYOUT, "limits must be positive")
    if limits["cache_mib"] > limits["private_mib"]:
        raise VelaError(E_QUOTA, "cache_mib > private_mib")
    targets = obj["targets"]
    if not isinstance(targets, dict) or not (1 <= len(targets) <= 2) or not set(targets.keys()).issubset({"x86_64", "arm64"}):
        raise VelaError(E_LAYOUT, "invalid targets")
    for isa, t in targets.items():
        if not isinstance(t, dict) or set(t.keys()) != {"main", "rays"}:
            raise VelaError(E_LAYOUT, f"invalid target {isa}")
        prefix = f"Code/{isa}/"
        if not is_valid_sail_path(t["main"]) or not t["main"].startswith(prefix) or not t["main"].endswith(".vela"):
            raise VelaError(E_LAYOUT, f"invalid main path for {isa}")
        rays = t["rays"]
        if not isinstance(rays, list) or len(rays) > MAX_GRAPH_RAYS:
            raise VelaError(E_LAYOUT, f"invalid rays list for {isa}")
        for r in rays:
            if not isinstance(r, dict):
                raise VelaError(E_LAYOUT, "ray entry must be object")
            if set(r.keys()) == {"path", "mode"}:
                if not is_valid_sail_path(r["path"]) or not r["path"].startswith(prefix) or not r["path"].endswith(".ray"):
                    raise VelaError(E_LAYOUT, f"invalid ray path: {r['path']!r}")
            elif set(r.keys()) == {"system", "digest", "mode"}:
                if not is_valid_app_id(r["system"]) or not isinstance(r["digest"], str) or not RE_HEX32.match(r["digest"]):
                    raise VelaError(E_LAYOUT, "invalid system ray entry")
            else:
                raise VelaError(E_LAYOUT, "invalid ray entry keys")
            if r["mode"] not in ("isolated", "direct"):
                raise VelaError(E_LAYOUT, f"invalid ray mode: {r['mode']!r}")
    reqs = obj["requests"]
    if not isinstance(reqs, list) or len(reqs) > 256:
        raise VelaError(E_BOUNDS, "requests count out of bounds")
    prev_key = None
    for req in reqs:
        if not isinstance(req, dict) or set(req.keys()) != {"key", "type", "rights", "lifetime", "reason"}:
            raise VelaError(E_LAYOUT, "invalid request entry")
        k = req["key"]
        if not isinstance(k, str) or not RE_REQ_KEY.match(k):
            raise VelaError(E_LAYOUT, f"invalid request key: {k!r}")
        if prev_key is not None and k <= prev_key:
            raise VelaError(E_LAYOUT, "requests must be strictly sorted by key")
        prev_key = k
        if req["lifetime"] not in ("once", "session", "persistent"):
            raise VelaError(E_LAYOUT, f"invalid lifetime: {req['lifetime']!r}")
        _check_display_text(req["reason"], 1, 320, "reason")
        _check_rights(req["type"], req["rights"])
    return obj


def validate_index_json(raw: bytes) -> dict[str, Any]:
    if len(raw) == 0 or len(raw) > MAX_SAIL_INDEX_BYTES:
        raise VelaError(E_BOUNDS, "Index.json size out of bounds")
    obj = jcs_loads_strict(raw, E_LAYOUT)
    if not isinstance(obj, dict) or set(obj.keys()) != {"files", "schema"}:
        raise VelaError(E_LAYOUT, "Index.json key mismatch")
    if type(obj["schema"]) is not int or obj["schema"] != 1:
        raise VelaError(E_FORMAT_VERSION, f"unsupported index schema {obj['schema']}")
    files = obj["files"]
    if not isinstance(files, list) or len(files) == 0 or len(files) > MAX_SAIL_ENTRIES:
        raise VelaError(E_BOUNDS if isinstance(files, list) and len(files) > MAX_SAIL_ENTRIES else E_LAYOUT, "invalid files count")
    prev_path = None
    total = 0
    for f in files:
        if not isinstance(f, dict) or set(f.keys()) != {"path", "sha256", "size"}:
            raise VelaError(E_LAYOUT, "invalid index file entry")
        p = f["path"]
        if not is_valid_sail_path(p):
            raise VelaError(E_LAYOUT, f"invalid sail path: {p!r}")
        pb = p.encode("utf-8")
        if prev_path is not None and pb <= prev_path:
            raise VelaError(E_LAYOUT, "Index.json paths not strictly sorted by bytes")
        prev_path = pb
        if not isinstance(f["sha256"], str) or not RE_HEX32.match(f["sha256"]):
            raise VelaError(E_LAYOUT, "invalid index sha256")
        sz_s = f["size"]
        if not isinstance(sz_s, str) or not RE_DEC_U64.match(sz_s):
            raise VelaError(E_BOUNDS, "invalid index size string")
        sz = int(sz_s)
        if sz > MAX_SAIL_FILE_BYTES:
            raise VelaError(E_BOUNDS, "file exceeds 8 GiB")
        total += sz
        if total > MAX_SAIL_TOTAL_BYTES:
            raise VelaError(E_BOUNDS, "delivery exceeds 64 GiB")
    return obj


def _is_valid_dec_u64(s: Any) -> bool:
    return isinstance(s, str) and bool(RE_DEC_U64.match(s)) and int(s) <= 0xFFFFFFFFFFFFFFFF


def validate_caplink_json(raw: bytes) -> dict[str, Any]:
    if len(raw) == 0 or len(raw) > MAX_CAPLINK_BYTES:
        raise VelaError(E_BOUNDS, "CapLink size out of bounds")
    obj = jcs_loads_strict(raw, E_LAYOUT)
    keys = {
        "schema", "grant_id", "epoch", "install_id", "user_id", "request",
        "type", "resource", "rights", "lifetime", "issued_at", "expires_at",
        "issued_by", "broker", "state",
    }
    if not isinstance(obj, dict) or set(obj.keys()) != keys:
        raise VelaError(E_LAYOUT, "CapLink key mismatch")
    if type(obj["schema"]) is not int or obj["schema"] != 1:
        raise VelaError(E_FORMAT_VERSION, "unsupported CapLink schema")
    for k in ("grant_id", "install_id", "user_id"):
        if not isinstance(obj[k], str) or not RE_HEX16.match(obj[k]):
            raise VelaError(E_LAYOUT, f"invalid {k}")
    if not _is_valid_dec_u64(obj["epoch"]):
        raise VelaError(E_LAYOUT, "invalid epoch")
    if not isinstance(obj["request"], str) or not RE_REQ_KEY.match(obj["request"]):
        raise VelaError(E_LAYOUT, "invalid request")
    if not isinstance(obj["issued_at"], str) or not RE_RFC3339.match(obj["issued_at"]):
        raise VelaError(E_LAYOUT, "invalid issued_at")
    if obj["expires_at"] != "never" and (not isinstance(obj["expires_at"], str) or not RE_RFC3339.match(obj["expires_at"])):
        raise VelaError(E_LAYOUT, "invalid expires_at")
    res = obj["resource"]
    if not isinstance(res, dict) or set(res.keys()) != {"volume", "object", "generation", "label"}:
        raise VelaError(E_LAYOUT, "invalid resource")
    if not isinstance(res["volume"], str) or not RE_HEX16.match(res["volume"]):
        raise VelaError(E_LAYOUT, "invalid resource.volume")
    if not _is_valid_dec_u64(res["object"]) or not _is_valid_dec_u64(res["generation"]):
        raise VelaError(E_LAYOUT, "invalid resource object/generation")
    _check_display_text(res["label"], 1, 128, "resource.label")
    ib = obj["issued_by"]
    if not isinstance(ib, dict) or set(ib.keys()) != {"kind", "id", "label"}:
        raise VelaError(E_LAYOUT, "invalid issued_by")
    if ib["kind"] in ("user", "admin"):
        if not isinstance(ib["id"], str) or not RE_HEX16.match(ib["id"]):
            raise VelaError(E_LAYOUT, "invalid issued_by.id")
    elif ib["kind"] == "policy":
        if not is_valid_app_id(ib["id"]):
            raise VelaError(E_LAYOUT, "invalid policy id")
    else:
        raise VelaError(E_LAYOUT, "invalid issued_by.kind")
    _check_display_text(ib["label"], 1, 128, "issued_by.label")
    if not is_valid_app_id(obj["broker"]):
        raise VelaError(E_LAYOUT, "invalid broker")
    if obj["state"] not in ("active", "offline", "expired", "revoked", "stale"):
        raise VelaError(E_LAYOUT, "invalid state")
    if obj["lifetime"] not in ("once", "session", "persistent"):
        raise VelaError(E_LAYOUT, "invalid lifetime")
    _check_rights(obj["type"], obj["rights"])
    return obj


# ============================================================================
# Binary Helpers & Vector §10.1
# ============================================================================

def round_up(x: int, p: int) -> int:
    if x == 0:
        return 0
    return ((x + p - 1) // p) * p


def check_array_bounds(L: int, off: int, stride: int, count: int) -> int:
    if off < 0 or off > L or stride <= 0 or count < 0:
        raise VelaError(E_BOUNDS, "invalid array offset/stride/count")
    if count > (L - off) // stride:
        raise VelaError(E_BOUNDS, f"array overflow: off={off} stride={stride} count={count} L={L}")
    return count * stride


def ranges_overlap(a0: int, a1: int, b0: int, b1: int) -> bool:
    return a0 < a1 and b0 < b1 and a0 < b1 and b0 < a1


def compute_export_window(p: int, state: int, scratch: int, stack: int, child_max: int) -> int:
    return p + round_up(state, p) + round_up(scratch, p) + stack + child_max


def compute_call_quota(window: int, input_len: int, output_cap: int, p: int) -> int:
    return window + round_up(input_len, p) + round_up(output_cap, p)


def build_vector_10_1() -> tuple[bytes, str, str, str]:
    p = 4096
    b = bytearray(2 * p)
    b[:8] = VELA_MAGIC
    struct.pack_into("<HHHBBBBHI", b, 8, 1, 0, 160, 1, 1, 12, 1, 1, 0)
    struct.pack_into("<5Q", b, 24, len(b), 2 * p, p, 160, 0)
    b[64:96] = hashlib.sha256(
        DOMAIN_MODULE + bytes.fromhex("aa" * 32) + b"dev.next.hello\0main"
    ).digest()
    struct.pack_into("<IIQQQ", b, 128, 1, 0, 65536, p, 0)
    struct.pack_into("<HHIQQQ", b, 160, 1, 1, 40, 192, 1, 40)
    struct.pack_into("<QQQQB7x", b, 192, p, p, p, p, 1)
    b[p:] = b"\x31\xc0\xc3" + b"\xcc" * (p - 3)
    b[96:128] = hashlib.sha256(b).digest()
    mod_id = b[64:96].hex()
    bid = b[96:128].hex()
    sha = hashlib.sha256(b).hexdigest()
    assert mod_id == VEC_10_1_MODULE_ID, f"module_id mismatch: {mod_id}"
    assert bid == VEC_10_1_BUILD_ID, f"build_id mismatch: {bid}"
    assert sha == VEC_10_1_SHA256, f"sha256 mismatch: {sha}"
    return bytes(b), mod_id, bid, sha


# ============================================================================
# Vela / Ray Binary Parser & Validator (Independent from C++)
# ============================================================================

def _check_zero_gap(buf: bytes, start: int, end: int, err: int = E_LAYOUT) -> None:
    if end > start and any(buf[start:end]):
        raise VelaError(err, f"non-zero gap in [{start},{end})")


def parse_vela(
    buf: bytes,
    *,
    expect_isa: int | None = None,
    expect_page_shift: int | None = None,
    supported_cpu: int = 0x3,
    verify_build_id: bool = True,
) -> dict[str, Any]:
    L = len(buf)
    if L < 160 or L > MAX_IMAGE_BYTES:
        raise VelaError(E_BOUNDS, f"image size {L} out of bounds")
    if buf[:8] != VELA_MAGIC:
        raise VelaError(E_FORMAT_VERSION, "bad VELA magic")
    major, minor, hdr_bytes, kind, isa, page_shift, abi, dir_count, flags = struct.unpack_from("<HHHBBBBHI", buf, 8)
    if major != 1 or minor != 0 or hdr_bytes != 160:
        raise VelaError(E_FORMAT_VERSION, f"unsupported version {major}.{minor} hdr={hdr_bytes}")
    file_bytes, span, entry, dir_fo, cpu = struct.unpack_from("<5Q", buf, 24)
    module_id = buf[64:96]
    build_id = buf[96:128]
    api_major, api_minor, stack_bytes, hot_end, zero = struct.unpack_from("<IIQQQ", buf, 128)
    if zero != 0:
        raise VelaError(E_LAYOUT, "header zero field non-zero")
    if kind not in (1, 2) or isa not in (1, 2) or page_shift not in (12, 14):
        raise VelaError(E_LAYOUT, "invalid kind/isa/page_shift")
    if abi != 1 or (cpu & ~0x3) != 0:
        raise VelaError(E_TARGET, "unsupported abi or unknown cpu bits")
    if expect_isa is not None and isa != expect_isa:
        raise VelaError(E_TARGET, f"ISA mismatch: got {isa} want {expect_isa}")
    if expect_page_shift is not None and page_shift != expect_page_shift:
        raise VelaError(E_TARGET, f"page_shift mismatch: got {page_shift} want {expect_page_shift}")
    if (cpu & ~supported_cpu) != 0:
        raise VelaError(E_TARGET, "unsupported CPU feature required")
    P = 1 << page_shift
    is_vela = kind == 1
    if not (1 <= dir_count <= 64) or dir_fo != 160:
        raise VelaError(E_LAYOUT, "invalid dir_count/dir_fo")
    if file_bytes != L:
        raise VelaError(E_BOUNDS, f"file_bytes {file_bytes} != actual {L}")
    if span == 0 or span > MAX_SPAN_BYTES or span % P != 0:
        raise VelaError(E_LAYOUT, "invalid span")
    if api_major == 0:
        raise VelaError(E_LAYOUT, "api_major must be >= 1")
    if is_vela:
        if flags != 0 or stack_bytes < 65536 or stack_bytes > (64 << 20) or stack_bytes % P != 0:
            raise VelaError(E_LAYOUT, "invalid Vela flags or stack_bytes")
    else:
        if (flags & ~1) != 0 or entry != 0 or stack_bytes != 0:
            raise VelaError(E_LAYOUT, "invalid Ray flags/entry/stack_bytes")
    if hot_end == 0 or hot_end > MAX_HOT_END_BYTES or hot_end % P != 0:
        raise VelaError(E_LAYOUT, "invalid hot_end")
    if hot_end > L:
        raise VelaError(E_BOUNDS, "hot_end > file_bytes")

    zeroed = bytearray(buf)
    zeroed[96:128] = b"\x00" * 32
    computed_bid = hashlib.sha256(zeroed).digest()
    if verify_build_id and computed_bid != build_id:
        raise VelaError(E_IDENTITY, "build_id mismatch")

    dir_bytes = check_array_bounds(L, dir_fo, 32, dir_count)
    dir_end = dir_fo + dir_bytes
    if dir_end > hot_end:
        raise VelaError(E_BOUNDS, "directory exceeds hot_end")

    hot_ranges = [(0, 160), (160, dir_end)]
    tables: dict[int, tuple[int, int, int]] = {}
    skipped_optional = 0
    prev_type = -1
    max_hot_end = dir_end

    for i in range(dir_count):
        t_type, t_flags, t_stride, t_fo, t_count, t_bytes = struct.unpack_from("<HHIQQQ", buf, dir_fo + i * 32)
        if t_type <= prev_type:
            raise VelaError(E_LAYOUT, "directory not strictly sorted")
        prev_type = t_type
        if (t_flags & ~1) != 0:
            raise VelaError(E_LAYOUT, "invalid dir flags")
        if t_type not in KNOWN_TABLES:
            if t_flags & 1:
                raise VelaError(E_REQUIRED, f"unknown required table type {t_type}")
            if t_count == 0 or t_stride == 0 or t_fo % 8 != 0:
                raise VelaError(E_LAYOUT, "invalid optional unknown table")
            calc = check_array_bounds(L, t_fo, t_stride, t_count)
            if calc != t_bytes:
                raise VelaError(E_BOUNDS, "optional table bytes mismatch")
            end = t_fo + t_bytes
            if end > hot_end:
                raise VelaError(E_BOUNDS, "optional table outside hot_end")
            for r0, r1 in hot_ranges:
                if ranges_overlap(t_fo, end, r0, r1):
                    raise VelaError(E_BOUNDS, "optional table overlap")
            hot_ranges.append((t_fo, end))
            max_hot_end = max(max_hot_end, end)
            skipped_optional += 1
            continue
        _, exp_stride, max_cnt = KNOWN_TABLES[t_type]
        want_flag = 0 if t_type == 8 else 1
        if t_flags != want_flag:
            raise VelaError(E_LAYOUT, f"wrong flags for table {t_type}")
        if t_stride != exp_stride or t_count == 0 or t_fo % 8 != 0:
            raise VelaError(E_LAYOUT, f"bad stride/count/align for table {t_type}")
        calc = check_array_bounds(L, t_fo, t_stride, t_count)
        if calc != t_bytes or t_count > max_cnt:
            raise VelaError(E_BOUNDS, f"table {t_type} out of bounds")
        end = t_fo + t_bytes
        if t_type != 8:
            if end > hot_end:
                raise VelaError(E_BOUNDS, f"table {t_type} exceeds hot_end")
            for r0, r1 in hot_ranges:
                if ranges_overlap(t_fo, end, r0, r1):
                    raise VelaError(E_BOUNDS, f"table {t_type} overlaps")
            hot_ranges.append((t_fo, end))
            max_hot_end = max(max_hot_end, end)
        else:
            if t_fo < hot_end:
                raise VelaError(E_BOUNDS, "DEBUG inside hot")
        tables[t_type] = (t_fo, t_count, t_bytes)

    if hot_end != round_up(max_hot_end, P):
        raise VelaError(E_LAYOUT, "hot_end != R(max metadata end)")
    hot_ranges.sort()
    cur = 0
    for r0, r1 in hot_ranges:
        _check_zero_gap(buf, cur, r0)
        cur = r1
    _check_zero_gap(buf, cur, hot_end)

    if 1 not in tables:
        raise VelaError(E_LAYOUT, "missing MAP")
    if is_vela and 4 in tables:
        raise VelaError(E_LAYOUT, "Vela cannot have GIVE")
    if not is_vela and 4 not in tables:
        raise VelaError(E_LAYOUT, "Ray requires GIVE")
    if not is_vela and 6 in tables:
        raise VelaError(E_LAYOUT, "Ray cannot have ASK")
    if (2 in tables) != (3 in tables):
        raise VelaError(E_LAYOUT, "NEED and TAKE must appear together")
    if (3 in tables or 4 in tables) and 5 not in tables:
        raise VelaError(E_LAYOUT, "NAMES required for TAKE/GIVE")

    # MAP
    maps: list[dict[str, int]] = []
    map_fo, map_cnt, _ = tables[1]
    debug_range = (tables[8][0], tables[8][0] + tables[8][2]) if 8 in tables else None
    file_ranges: list[tuple[int, int]] = []
    prev_va_end = P
    rx_ranges: list[tuple[int, int]] = []
    for i in range(map_cnt):
        rva, fo, flen, mlen, mcls, z = struct.unpack_from("<QQQQB7s", buf, map_fo + i * 40)
        if any(z) or mcls not in (1, 2, 3, 4):
            raise VelaError(E_LAYOUT, "bad MAP entry")
        if not is_vela and mcls not in (1, 2):
            raise VelaError(E_LAYOUT, f"Ray MAP class {mcls} forbidden")
        if mlen == 0 or rva % P or fo % P or flen % P or mlen % P:
            raise VelaError(E_LAYOUT, "unaligned or empty MAP")
        if rva < prev_va_end:
            raise VelaError(E_LAYOUT if i == 0 else E_BOUNDS, "MAP VA ordering/overlap")
        va_end = rva + mlen
        if va_end > span:
            raise VelaError(E_BOUNDS, "MAP exceeds span")
        prev_va_end = va_end
        if mcls == 4:
            if fo != 0 or flen != 0:
                raise VelaError(E_LAYOUT, "class 4 MAP must have fo=file_len=0")
        else:
            if flen != mlen:
                raise VelaError(E_LAYOUT, "file_len != mem_len")
            if fo < hot_end or fo > L or flen > L - fo:
                raise VelaError(E_BOUNDS, "MAP file range out of bounds")
            fend = fo + flen
            for r0, r1 in file_ranges:
                if ranges_overlap(fo, fend, r0, r1):
                    raise VelaError(E_BOUNDS, "MAP overlaps another MAP")
            if debug_range and ranges_overlap(fo, fend, debug_range[0], debug_range[1]):
                raise VelaError(E_BOUNDS, "MAP overlaps DEBUG")
            file_ranges.append((fo, fend))
            if mcls == 1:
                rx_ranges.append((rva, va_end))
        maps.append({"rva": rva, "fo": fo, "file_len": flen, "mem_len": mlen, "class": mcls})
    if prev_va_end != span or not rx_ranges:
        raise VelaError(E_LAYOUT, "MAP must end at span and include >=1 RX")

    file_ranges.sort()
    cur = hot_end
    for r0, r1 in file_ranges:
        _check_zero_gap(buf, cur, r0)
        cur = r1
    if debug_range:
        if debug_range[0] < cur or debug_range[1] != L:
            raise VelaError(E_BOUNDS, "DEBUG must follow all MAPs and end at EOF")
        _check_zero_gap(buf, cur, debug_range[0])
    else:
        if L != cur:
            raise VelaError(E_LAYOUT, "unexpected trailing bytes without DEBUG")

    def in_rx(rva: int) -> bool:
        if isa == 2 and (rva & 3) != 0:
            return False
        return any(r0 <= rva < r1 for r0, r1 in rx_ranges)

    if is_vela and not in_rx(entry):
        raise VelaError(E_LAYOUT, "Vela entry not inside RX")

    # NAMES
    names_map: dict[int, str] = {}
    if 5 in tables:
        nfo, _, nbytes = tables[5]
        nb = buf[nfo : nfo + nbytes]
        if not nb or nb[-1] != 0:
            raise VelaError(E_LAYOUT, "NAMES missing trailing NUL")
        pos = 0
        prev_n = None
        while pos < nbytes:
            end = nb.find(0, pos)
            if end < 0 or end == pos:
                raise VelaError(E_LAYOUT, "invalid NAMES entry")
            s_bytes = nb[pos:end]
            try:
                s = s_bytes.decode("ascii")
            except UnicodeDecodeError as exc:
                raise VelaError(E_LAYOUT, "non-ASCII symbol") from exc
            if not RE_SYMBOL.match(s):
                raise VelaError(E_LAYOUT, f"invalid symbol name: {s!r}")
            if prev_n is not None and s_bytes <= prev_n:
                raise VelaError(E_LAYOUT, "NAMES not strictly sorted")
            names_map[pos] = s
            prev_n = s_bytes
            pos = end + 1

    # NEED
    needs: list[dict[str, Any]] = []
    if 2 in tables:
        fo, cnt, _ = tables[2]
        prev_key = None
        for i in range(cnt):
            mid = buf[fo + i * 80 : fo + i * 80 + 32]
            bid = buf[fo + i * 80 + 32 : fo + i * 80 + 64]
            nmaj, nmin, nmax, nz = struct.unpack_from("<4I", buf, fo + i * 80 + 64)
            if nz != 0 or nmaj == 0 or nmin > nmax:
                raise VelaError(E_LAYOUT, "invalid NEED")
            key = (mid, nmaj)
            if prev_key is not None and key <= prev_key:
                raise VelaError(E_LAYOUT, "NEED not strictly sorted")
            prev_key = key
            needs.append({"module_id": mid, "build_id": bid, "major": nmaj, "min_minor": nmin, "max_minor": nmax})

    # TAKE
    takes: list[dict[str, Any]] = []
    if 3 in tables:
        fo, cnt, _ = tables[3]
        used_needs: set[int] = set()
        prev_t = None
        for i in range(cnt):
            nd, nm_off = struct.unpack_from("<II", buf, fo + i * 48)
            con = buf[fo + i * 48 + 8 : fo + i * 48 + 40]
            mrev, tz = struct.unpack_from("<II", buf, fo + i * 48 + 40)
            if tz != 0 or nd >= len(needs) or mrev < 1 or nm_off not in names_map:
                raise VelaError(E_LAYOUT, "invalid TAKE")
            nm = names_map[nm_off]
            key = (nd, nm.encode("ascii"))
            if prev_t is not None and key <= prev_t:
                raise VelaError(E_LAYOUT, "TAKE not strictly sorted")
            prev_t = key
            used_needs.add(nd)
            takes.append({"need": nd, "name": nm, "contract": con, "min_revision": mrev})
        if len(used_needs) != len(needs):
            raise VelaError(E_LAYOUT, "every NEED must have at least one TAKE")

    # GIVE
    gives: list[dict[str, Any]] = []
    if 4 in tables:
        fo, cnt, _ = tables[4]
        prev_g = None
        for i in range(cnt):
            nm_off, rev = struct.unpack_from("<II", buf, fo + i * 80)
            con = buf[fo + i * 80 + 8 : fo + i * 80 + 40]
            trva, state, scratch, stack, alog2, gz = struct.unpack_from("<QQQQB7s", buf, fo + i * 80 + 40)
            if any(gz) or rev < 1 or nm_off not in names_map:
                raise VelaError(E_LAYOUT, "invalid GIVE")
            nm = names_map[nm_off]
            nb = nm.encode("ascii")
            if prev_g is not None and nb <= prev_g:
                raise VelaError(E_LAYOUT, "GIVE not strictly sorted")
            prev_g = nb
            if not in_rx(trva):
                raise VelaError(E_LAYOUT, "GIVE target_rva not in RX")
            if not (4 <= alog2 <= page_shift):
                raise VelaError(E_LAYOUT, "GIVE align_log2 out of range")
            if stack < 16384 or stack > (64 << 20) or stack % P != 0:
                raise VelaError(E_LAYOUT, "GIVE stack invalid")
            gives.append({
                "name": nm, "revision": rev, "contract": con,
                "target_rva": trva, "state": state, "scratch": scratch,
                "stack": stack, "align_log2": alog2,
            })

    # ASK
    asks: list[dict[str, Any]] = []
    if 6 in tables:
        fo, cnt, _ = tables[6]
        for i in range(cnt):
            req_idx, az = struct.unpack_from("<II", buf, fo + i * 40)
            dig = buf[fo + i * 40 + 8 : fo + i * 40 + 40]
            if az != 0 or req_idx != i:
                raise VelaError(E_LAYOUT, "invalid ASK")
            asks.append({"request": req_idx, "digest": dig})

    # WARM
    warms: list[dict[str, Any]] = []
    if 7 in tables:
        fo, cnt, _ = tables[7]
        prev_w = None
        seen_w: list[tuple[int, int, int]] = []
        for i in range(cnt):
            mi, fp, pg, prio, wz = struct.unpack_from("<IIIB3s", buf, fo + i * 16)
            if any(wz) or pg == 0 or prio > 2 or mi >= len(maps) or maps[mi]["class"] == 4:
                raise VelaError(E_LAYOUT, "invalid WARM")
            mpages = maps[mi]["file_len"] // P
            if fp + pg > mpages:
                raise VelaError(E_BOUNDS, "WARM exceeds MAP")
            key = (prio, mi, fp)
            if prev_w is not None and key <= prev_w:
                raise VelaError(E_LAYOUT, "WARM not sorted")
            prev_w = key
            for omi, o0, o1 in seen_w:
                if omi == mi and ranges_overlap(fp, fp + pg, o0, o1):
                    raise VelaError(E_BOUNDS, "WARM overlap")
            seen_w.append((mi, fp, fp + pg))
            warms.append({"map_index": mi, "first_page": fp, "pages": pg, "priority": prio})

    return {
        "kind": "vela" if is_vela else "ray",
        "kind_num": kind,
        "isa": "x86_64" if isa == 1 else "arm64",
        "isa_num": isa,
        "page_shift": page_shift,
        "page_bytes": P,
        "abi": abi,
        "flags": flags,
        "file_bytes": file_bytes,
        "span": span,
        "entry": entry,
        "cpu": cpu,
        "module_id": module_id.hex(),
        "build_id": build_id.hex(),
        "computed_build_id": computed_bid.hex(),
        "api_major": api_major,
        "api_minor": api_minor,
        "stack_bytes": stack_bytes,
        "hot_end": hot_end,
        "rx_count": len(rx_ranges),
        "skipped_optional_tables": skipped_optional,
        "maps": maps,
        "needs": needs,
        "takes": takes,
        "gives": gives,
        "asks": asks,
        "warms": warms,
    }


def bind_graph(
    nodes: list[dict[str, Any]],
    root_index: int = 0,
    *,
    root_requests: list[bytes] | None = None,
    revoked_builds: set[str] | None = None,
) -> dict[str, Any]:
    revoked = revoked_builds or set()
    if not nodes or root_index < 0 or root_index >= len(nodes):
        raise VelaError(E_GRAPH, "invalid graph")
    rays = [n for n in nodes if n["kind"] == "ray"]
    if len(rays) > MAX_GRAPH_RAYS:
        raise VelaError(E_GRAPH, "too many rays")
    seen_keys: set[tuple[str, int]] = set()
    total_imports = 0
    for idx, n in enumerate(nodes):
        if n["build_id"] in revoked:
            raise VelaError(E_REVOKED_BUILD, f"revoked build {n['build_id']}")
        total_imports += len(n["takes"])
        if total_imports > MAX_GRAPH_IMPORTS:
            raise VelaError(E_QUOTA, "too many imports")
        if n["kind"] == "ray":
            k = (n["module_id"], n["api_major"])
            if k in seen_keys:
                raise VelaError(E_GRAPH, "duplicate (module_id, major)")
            seen_keys.add(k)
        elif idx != root_index:
            raise VelaError(E_GRAPH, "multiple Vela nodes")

    root = nodes[root_index]
    if root["kind"] == "vela" and (root_requests is not None or root["asks"]):
        reqs = root_requests or []
        if len(root["asks"]) != len(reqs):
            raise VelaError(E_CONTRACT, "ASK count mismatch")
        for i, req_bytes in enumerate(reqs):
            if root["asks"][i]["digest"] != hashlib.sha256(req_bytes).digest():
                raise VelaError(E_CONTRACT, f"ASK[{i}] digest mismatch")

    def resolve_need(u: int, ni: int) -> int:
        nd = nodes[u]["needs"][ni]
        nbid = nd["build_id"].hex()
        if nbid in revoked:
            raise VelaError(E_REVOKED_BUILD, f"revoked NEED build {nbid}")
        nmid = nd["module_id"].hex()
        for j, cand in enumerate(nodes):
            if cand["module_id"] == nmid and cand["api_major"] == nd["major"]:
                if cand["kind"] != "ray":
                    raise VelaError(E_GRAPH, "NEED points to Vela")
                if cand["build_id"] != nbid or not (nd["min_minor"] <= cand["api_minor"] <= nd["max_minor"]):
                    raise VelaError(E_IMPORT, "NEED build_id/minor mismatch")
                if (cand["isa_num"], cand["page_shift"], cand["abi"]) != (
                    nodes[u]["isa_num"], nodes[u]["page_shift"], nodes[u]["abi"]
                ):
                    raise VelaError(E_TARGET, "NEED target mismatch")
                return j
        raise VelaError(E_IMPORT, f"missing provider for {nmid}")

    color = [0] * len(nodes)
    topo: list[int] = []

    def dfs(u: int) -> None:
        color[u] = 1
        for ni in range(len(nodes[u]["needs"])):
            v = resolve_need(u, ni)
            if color[v] == 1:
                raise VelaError(E_GRAPH, "dependency cycle detected")
            if color[v] == 0:
                dfs(v)
        color[u] = 2
        topo.append(u)

    dfs(root_index)
    if any(c == 0 for c in color):
        raise VelaError(E_GRAPH, "unused Ray module in slice")

    child_max = [0] * len(nodes)
    depth = [0] * len(nodes)
    root_slots: list[dict[str, Any]] = []
    for u in topo:
        n = nodes[u]
        cm = 0
        md = 0
        for tk in n["takes"]:
            prov_i = resolve_need(u, tk["need"])
            prov = nodes[prov_i]
            give_idx = None
            give = None
            for gi, gv in enumerate(prov["gives"]):
                if gv["name"] == tk["name"]:
                    give_idx, give = gi, gv
                    break
            if give is None or give_idx is None:
                raise VelaError(E_IMPORT, f"missing GIVE {tk['name']!r}")
            if give["contract"] != tk["contract"] or give["revision"] < tk["min_revision"]:
                raise VelaError(E_CONTRACT, f"contract mismatch for {tk['name']!r}")
            w = compute_export_window(prov["page_bytes"], give["state"], give["scratch"], give["stack"], child_max[prov_i])
            cm = max(cm, w)
            md = max(md, depth[prov_i])
            if u == root_index:
                root_slots.append({"provider": prov_i, "give_index": give_idx, "window_bytes": w})
        child_max[u] = cm
        if n["kind"] == "ray":
            depth[u] = md + 1
        else:
            depth[u] = md
        if depth[u] > MAX_GRAPH_DEPTH:
            raise VelaError(E_GRAPH, "graph depth > 16")

    return {"total_imports": total_imports, "max_depth": depth[root_index], "root_child_max": child_max[root_index], "root_slots": root_slots}


# ============================================================================
# Luma Parser & Bounded UNWIND Walker
# ============================================================================

def parse_luma(buf: bytes, *, is_embedded: bool = False, expected_build_id: str | None = None) -> dict[str, Any]:
    L = len(buf)
    if L < 80 or L > (1 << 30):
        raise VelaError(E_BOUNDS, "Luma size out of bounds")
    if buf[:8] != LUMA_MAGIC:
        raise VelaError(E_FORMAT_VERSION, "bad LUMA magic")
    major, minor, count = struct.unpack_from("<HHI", buf, 8)
    if major != 1 or minor != 0:
        raise VelaError(E_FORMAT_VERSION, "unsupported Luma version")
    image_id = buf[16:48]
    total, dir_fo = struct.unpack_from("<QQ", buf, 48)
    isa, abi = struct.unpack_from("<BB", buf, 64)
    zero = buf[66:80]
    if not (1 <= count <= 64) or dir_fo != 80 or isa not in (1, 2) or abi != 1 or any(zero):
        raise VelaError(E_LAYOUT, "bad Luma header fields")
    if total != L:
        raise VelaError(E_BOUNDS, "Luma total mismatch")
    if is_embedded:
        if any(image_id):
            raise VelaError(E_IDENTITY, "embedded DEBUG must have zero image_id")
    elif expected_build_id is not None and image_id.hex() != expected_build_id:
        raise VelaError(E_IDENTITY, f"Luma image_id {image_id.hex()} != {expected_build_id}")

    dir_bytes = check_array_bounds(L, 80, 32, count)
    ranges = [(0, 80), (80, 80 + dir_bytes)]
    streams: dict[int, tuple[int, int, int]] = {}
    prev_k = -1
    for i in range(count):
        kind, flags, fo, bts, stride, z = struct.unpack_from("<IIQQII", buf, 80 + i * 32)
        if kind <= prev_k:
            raise VelaError(E_LAYOUT, "Luma dir not sorted")
        prev_k = kind
        if flags != 0 or z != 0 or fo % 8 != 0 or bts == 0 or stride == 0 or bts % stride != 0:
            raise VelaError(E_LAYOUT, "bad Luma dir entry")
        if fo > L or bts > L - fo:
            raise VelaError(E_BOUNDS, "Luma stream OOB")
        for r0, r1 in ranges:
            if ranges_overlap(fo, fo + bts, r0, r1):
                raise VelaError(E_BOUNDS, "Luma stream overlap")
        ranges.append((fo, fo + bts))
        if kind in LUMA_KNOWN_KINDS:
            if stride != LUMA_KNOWN_KINDS[kind][1]:
                raise VelaError(E_LAYOUT, "Luma stream bad stride")
            streams[kind] = (fo, bts, stride)
    ranges.sort()
    cur = 0
    for r0, r1 in ranges:
        _check_zero_gap(buf, cur, r0)
        cur = r1
    _check_zero_gap(buf, cur, L)

    strings: dict[int, str] = {}
    if 1 in streams:
        sfo, sbts, _ = streams[1]
        sb = buf[sfo : sfo + sbts]
        if sb[-1] != 0:
            raise VelaError(E_LAYOUT, "Luma STR missing NUL")
        pos = 0
        while pos < sbts:
            end = sb.find(0, pos)
            if end <= pos or end - pos > 4096:
                raise VelaError(E_LAYOUT, "invalid Luma STR entry")
            strings[pos] = sb[pos:end].decode("utf-8", errors="strict")
            pos = end + 1

    funcs = []
    if 2 in streams:
        if 1 not in streams:
            raise VelaError(E_LAYOUT, "FUNC requires STR")
        fo, bts, _ = streams[2]
        prev_end = 0
        for i in range(bts // 24):
            rva, flen, nm, fl = struct.unpack_from("<QQII", buf, fo + i * 24)
            if flen == 0 or (i > 0 and rva < prev_end) or nm not in strings or fl not in strings:
                raise VelaError(E_LAYOUT, "invalid FUNC")
            prev_end = rva + flen
            funcs.append({"rva": rva, "len": flen, "name": strings[nm], "file": strings[fl]})

    unwinds = []
    if 4 in streams:
        fo, bts, _ = streams[4]
        prev_end = 0
        for i in range(bts // 24):
            rva, ulen, cfa_d, ra_d, fp_d = struct.unpack_from("<QIiii", buf, fo + i * 24)
            if ulen == 0 or (i > 0 and rva < prev_end):
                raise VelaError(E_LAYOUT, "invalid UNWIND")
            if ra_d == INT32_MIN and isa != 2:
                raise VelaError(E_LAYOUT, "INT32_MIN ra_delta only valid on arm64")
            prev_end = rva + ulen
            unwinds.append({"rva": rva, "len": ulen, "cfa_delta": cfa_d, "ra_delta": ra_d, "fp_delta": fp_d})

    return {
        "image_id": image_id.hex(),
        "isa": "x86_64" if isa == 1 else "arm64",
        "isa_num": isa,
        "total": total,
        "stream_count": count,
        "streams": list(streams.keys()),
        "funcs": funcs,
        "unwinds": unwinds,
    }


def unwind_walk(
    luma: dict[str, Any],
    base: int,
    pc: int,
    sp: int,
    fp: int,
    ra: int,
    stack_low: int,
    stack_high: int,
    read_u64,
    max_frames: int = MAX_UNWIND_FRAMES,
) -> list[tuple[int, int]]:
    limit = min(max_frames, MAX_UNWIND_FRAMES)
    seen: set[tuple[int, int]] = set()
    frames: list[tuple[int, int]] = []
    isa = luma["isa_num"]
    while len(frames) < limit:
        if pc < base:
            break
        rva = pc - base
        if len(frames) > 0:
            adj = 4 if isa == 2 else 1
            if rva < adj:
                break
            rva -= adj
        if (pc, sp) in seen:
            break
        seen.add((pc, sp))
        frames.append((pc, sp))
        rule = next((u for u in luma["unwinds"] if u["rva"] <= rva < u["rva"] + u["len"]), None)
        if rule is None:
            break
        cfa = sp + rule["cfa_delta"]
        if cfa < stack_low or cfa > stack_high:
            break
        if rule["ra_delta"] == INT32_MIN:
            if isa != 2 or len(frames) != 1:
                break
            next_ra = ra
        else:
            ra_addr = cfa + rule["ra_delta"]
            if ra_addr < stack_low or stack_high - ra_addr < 8:
                break
            next_ra = read_u64(ra_addr)
            if next_ra is None:
                break
        if rule["fp_delta"] == INT32_MIN:
            next_fp = fp
        else:
            fp_addr = cfa + rule["fp_delta"]
            if fp_addr < stack_low or stack_high - fp_addr < 8:
                break
            next_fp = read_u64(fp_addr)
            if next_fp is None:
                break
        if next_ra == 0:
            break
        pc, sp, fp = next_ra, cfa, next_fp
    return frames


# ============================================================================
# Sail Packer & Verifier
# ============================================================================

def _check_sail_tree_collisions(paths: list[str]) -> None:
    seen: dict[str, tuple[str, str]] = {}
    for p in paths:
        parts = p.split("/")
        for i in range(1, len(parts) + 1):
            kind = "file" if i == len(parts) else "dir"
            exact = "/".join(parts[:i])
            low = exact.lower()
            if low in seen:
                prev_exact, prev_kind = seen[low]
                if prev_exact != exact:
                    raise VelaError(E_LAYOUT, f"ASCII case-fold collision: {prev_exact} vs {exact}")
                if prev_kind != kind or kind == "file":
                    raise VelaError(E_LAYOUT, f"file/dir conflict or duplicate: {exact}")
            else:
                seen[low] = (exact, kind)


def pack_sail(src_dir: Path, seed: bytes) -> bytes:
    entries: list[tuple[str, bytes]] = []
    for p in sorted(src_dir.rglob("*")):
        if p.is_symlink():
            raise VelaError(E_LAYOUT, f"symlinks forbidden: {p}")
        if not p.is_file():
            continue
        rel = p.relative_to(src_dir).as_posix()
        if rel in ("Seal/Index.json", "Seal/Signature"):
            continue
        if rel.startswith("Private/") or rel.startswith("Seal/"):
            raise VelaError(E_LAYOUT, f"forbidden path in Sail: {rel}")
        if not is_valid_sail_path(rel):
            raise VelaError(E_LAYOUT, f"invalid path: {rel}")
        entries.append((rel, p.read_bytes()))
    entries.sort(key=lambda kv: kv[0].encode("utf-8"))
    _check_sail_tree_collisions([k for k, _ in entries])

    manifest_map = {k: v for k, v in entries}
    if "Manifest.json" not in manifest_map:
        raise VelaError(E_LAYOUT, "Manifest.json required")
    manifest = validate_manifest_json(manifest_map["Manifest.json"])
    pub = ed25519_pubkey(seed)
    pub_id = hashlib.sha256(pub).hexdigest()
    if manifest["publisher"] != pub_id:
        raise VelaError(E_IDENTITY, f"manifest publisher {manifest['publisher']} != sha256(pubkey) {pub_id}")

    files_json = [
        {"path": k, "sha256": hashlib.sha256(v).hexdigest(), "size": str(len(v))}
        for k, v in entries
    ]
    index_json = jcs_dumps({"files": files_json, "schema": 1})
    sig = ed25519_sign(DOMAIN_SAIL + index_json, seed)
    payload_len = sum(len(v) for _, v in entries)
    total = 128 + len(index_json) + payload_len
    hdr = SAIL_MAGIC + struct.pack("<HHIQQ", 1, 0, len(index_json), total, 0)
    return hdr + pub + sig + index_json + b"".join(v for _, v in entries)


def parse_sail(buf: bytes, *, expect_pubkey: bytes | None = None) -> dict[str, Any]:
    if len(buf) < 32:
        raise VelaError(E_BOUNDS, "Sail truncated")
    if buf[:8] != SAIL_MAGIC:
        raise VelaError(E_FORMAT_VERSION, "bad SAIL magic")
    major, minor, idx_bytes, total_bytes, zero = struct.unpack_from("<HHIQQ", buf, 8)
    if major != 1 or minor != 0:
        raise VelaError(E_FORMAT_VERSION, "unsupported Sail version")
    if zero != 0:
        raise VelaError(E_LAYOUT, "Sail header zero non-zero")
    if idx_bytes == 0 or idx_bytes > MAX_SAIL_INDEX_BYTES or total_bytes < 128 + idx_bytes or total_bytes > MAX_SAIL_TOTAL_BYTES:
        raise VelaError(E_BOUNDS, "Sail header sizes invalid")
    if len(buf) != total_bytes:
        raise VelaError(E_BOUNDS, f"Sail length {len(buf)} != total_bytes {total_bytes}")
    pub = buf[32:64]
    sig = buf[64:128]
    if expect_pubkey is not None and pub != expect_pubkey:
        raise VelaError(E_IDENTITY, "Sail pubkey mismatch")
    index_json = buf[128 : 128 + idx_bytes]
    if not ed25519_verify(DOMAIN_SAIL + index_json, sig, pub):
        raise VelaError(E_IDENTITY, "Sail Ed25519 signature invalid")
    idx = validate_index_json(index_json)
    paths = [f["path"] for f in idx["files"]]
    _check_sail_tree_collisions(paths)
    cur = 128 + idx_bytes
    file_bodies: dict[str, bytes] = {}
    for f in idx["files"]:
        p = f["path"]
        if p.startswith("Private/") or p.startswith("Seal/"):
            raise VelaError(E_LAYOUT, f"forbidden path: {p}")
        if not (p == "Manifest.json" or p.startswith("Code/") or p.startswith("Resources/") or p.startswith("Debug/")):
            raise VelaError(E_LAYOUT, f"unexpected top-level path: {p}")
        if p.startswith("Debug/") and not p.endswith(".luma"):
            raise VelaError(E_LAYOUT, f"Debug only allows .luma: {p}")
        sz = int(f["size"])
        if cur + sz > total_bytes:
            raise VelaError(E_BOUNDS, "Sail body truncated")
        body = buf[cur : cur + sz]
        if hashlib.sha256(body).hexdigest() != f["sha256"]:
            raise VelaError(E_IDENTITY, f"file SHA-256 mismatch: {p}")
        file_bodies[p] = body
        cur += sz
    if cur != total_bytes:
        raise VelaError(E_BOUNDS, "Sail trailing bytes")
    if "Manifest.json" not in file_bodies:
        raise VelaError(E_LAYOUT, "Manifest.json missing")
    manifest = validate_manifest_json(file_bodies["Manifest.json"])
    pub_id = hashlib.sha256(pub).hexdigest()
    if manifest["publisher"] != pub_id:
        raise VelaError(E_IDENTITY, "Manifest publisher != Sail pubkey hash")
    declared: set[str] = set()
    for t in manifest["targets"].values():
        declared.add(t["main"])
        for r in t["rays"]:
            if "path" in r:
                declared.add(r["path"])
    actual_code = {p for p in paths if p.startswith("Code/")}
    if actual_code != declared:
        raise VelaError(E_LAYOUT, f"Code/ mismatch: actual={sorted(actual_code)} declared={sorted(declared)}")
    return {
        "publisher": pub_id,
        "pubkey": pub.hex(),
        "file_count": len(paths),
        "total_bytes": total_bytes,
        "index_bytes": idx_bytes,
        "manifest_id": manifest["id"],
        "files": paths,
    }


# ============================================================================
# Helpers to Build Synthetic Images for Self-Tests
# ============================================================================

def _finalize_build_id(b: bytearray) -> bytes:
    b[96:128] = b"\x00" * 32
    b[96:128] = hashlib.sha256(b).digest()
    return bytes(b)


def _make_simple_vela(*, isa: int = 1, page_shift: int = 12, entry_rva: int | None = None, extra_dir: tuple[int, int, bytes] | None = None) -> bytes:
    P = 1 << page_shift
    b = bytearray(2 * P)
    b[:8] = VELA_MAGIC
    dir_entries = [(1, 1, 40, 192, 1, 40)]
    if extra_dir is not None:
        t_type, t_flags, payload = extra_dir
        dir_entries.append((t_type, t_flags, 1, 240, len(payload), len(payload)))
        b[240 : 240 + len(payload)] = payload
    dir_entries.sort()
    dir_fo = 160
    map_fo = dir_fo + 32 * len(dir_entries)
    if map_fo % 8 != 0:
        raise ValueError("unaligned")
    # Update MAP fo to map_fo
    fixed_entries = []
    for e in dir_entries:
        if e[0] == 1:
            fixed_entries.append((1, 1, 40, map_fo, 1, 40))
        elif extra_dir is not None and e[0] == extra_dir[0]:
            extra_fo = (map_fo + 40 + 7) & ~7
            fixed_entries.append((e[0], e[1], e[2], extra_fo, e[4], e[5]))
            b[extra_fo : extra_fo + e[5]] = extra_dir[2]
    entry = P if entry_rva is None else entry_rva
    struct.pack_into("<HHHBBBBHI", b, 8, 1, 0, 160, 1, isa, page_shift, 1, len(fixed_entries), 0)
    struct.pack_into("<5Q", b, 24, len(b), 2 * P, entry, dir_fo, 0)
    b[64:96] = hashlib.sha256(DOMAIN_MODULE + b"\xaa" * 32 + b"dev.next.test\0main").digest()
    struct.pack_into("<IIQQQ", b, 128, 1, 0, 65536, P, 0)
    for i, e in enumerate(fixed_entries):
        struct.pack_into("<HHIQQQ", b, dir_fo + i * 32, *e)
    struct.pack_into("<QQQQB7x", b, map_fo, P, P, P, P, 1)
    b[P:] = b"\x31\xc0\xc3" + b"\xcc" * (P - 3)
    return _finalize_build_id(b)


def _make_simple_ray(module_id: bytes, api_major: int, api_minor: int, gives: list[tuple[str, int, bytes, int, int, int]], needs: list[tuple[bytes, bytes, int, int, int]] = (), takes: list[tuple[int, str, bytes, int]] = (), map_class: int = 1) -> bytes:
    P = 4096
    sym_set = {g[0] for g in gives} | {t[1] for t in takes}
    sym_list = sorted(sym_set, key=lambda s: s.encode("ascii"))
    names_buf = bytearray()
    sym_off: dict[str, int] = {}
    for s in sym_list:
        sym_off[s] = len(names_buf)
        names_buf += s.encode("ascii") + b"\0"

    entries: list[tuple[int, int, int, bytes]] = []
    entries.append((1, 40, 1, struct.pack("<QQQQB7x", P, P, P, P, map_class)))
    if needs:
        nb = b"".join(struct.pack("<32s32s4I", m, b, maj, mn, mx, 0) for m, b, maj, mn, mx in needs)
        entries.append((2, 80, len(needs), nb))
    if takes:
        tk_sorted = sorted(takes, key=lambda t: (t[0], t[1].encode("ascii")))
        tb = b"".join(struct.pack("<II32sII", nd, sym_off[nm], con, mrev, 0) for nd, nm, con, mrev in tk_sorted)
        entries.append((3, 48, len(takes), tb))
    gv_sorted = sorted(gives, key=lambda g: g[0].encode("ascii"))
    gb = b"".join(struct.pack("<II32sQQQQB7x", sym_off[nm], rev, con, P, st, sc, stk, 4) for nm, rev, con, st, sc, stk in gv_sorted)
    entries.append((4, 80, len(gives), gb))
    entries.append((5, 1, len(names_buf), bytes(names_buf)))
    entries.sort()

    b = bytearray(2 * P)
    b[:8] = VELA_MAGIC
    struct.pack_into("<HHHBBBBHI", b, 8, 1, 0, 160, 2, 1, 12, 1, len(entries), 1)
    struct.pack_into("<5Q", b, 24, len(b), 2 * P, 0, 160, 0)
    b[64:96] = module_id
    struct.pack_into("<IIQQQ", b, 128, api_major, api_minor, 0, P, 0)
    cur_fo = 160 + 32 * len(entries)
    for i, (t_type, stride, cnt, payload) in enumerate(entries):
        cur_fo = (cur_fo + 7) & ~7
        struct.pack_into("<HHIQQQ", b, 160 + i * 32, t_type, 1, stride, cur_fo, cnt, len(payload))
        b[cur_fo : cur_fo + len(payload)] = payload
        cur_fo += len(payload)
    b[P:] = b"\x31\xc0\xc3" + b"\xcc" * (P - 3)
    return _finalize_build_id(b)


def _run_self_test() -> int:
    # RFC 8032 §7.1 TEST 1, TEST 2, TEST 3
    rfc8032_vectors = [
        (
            "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60",
            "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a",
            "",
            "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
            "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b",
        ),
        (
            "4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb",
            "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c",
            "72",
            "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
            "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00",
        ),
        (
            "c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7",
            "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025",
            "af82",
            "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac"
            "18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a",
        ),
    ]
    for i, (sk_h, pk_h, msg_h, sig_h) in enumerate(rfc8032_vectors, 1):
        sk = bytes.fromhex(sk_h)
        pk = bytes.fromhex(pk_h)
        msg = bytes.fromhex(msg_h)
        sig = bytes.fromhex(sig_h)
        assert ed25519_pubkey(sk) == pk, f"RFC8032 pubkey {i}"
        assert ed25519_sign(msg, sk) == sig, f"RFC8032 sign {i}"
        assert ed25519_verify(msg, sig, pk), f"RFC8032 verify {i}"
        bad = bytearray(sig)
        bad[0] ^= 1
        assert not ed25519_verify(msg, bytes(bad), pk), f"RFC8032 reject bad {i}"

    def expect_err(fn, code: int, label: str) -> None:
        try:
            fn()
        except VelaError as exc:
            assert exc.code == code, f"{label}: got {ERR_NAMES[exc.code]}, want {ERR_NAMES[code]} ({exc.msg})"
            return
        raise AssertionError(f"{label}: expected {ERR_NAMES[code]} but succeeded")

    # V01: §10.1 vector
    vec, mid, bid, sha = build_vector_10_1()
    parsed = parse_vela(vec)
    assert parsed["rx_count"] == 1 and mid == VEC_10_1_MODULE_ID and bid == VEC_10_1_BUILD_ID and sha == VEC_10_1_SHA256

    # V02: count = 2^64-1 in MAP directory -> E_BOUNDS with 0 allocation
    v2 = bytearray(vec)
    struct.pack_into("<Q", v2, 160 + 16, 0xFFFFFFFFFFFFFFFF)
    _finalize_build_id(v2)
    expect_err(lambda: parse_vela(bytes(v2)), E_BOUNDS, "V02")

    # V03: MAP overlapping hot
    v3 = bytearray(vec)
    struct.pack_into("<Q", v3, 192 + 8, 0)
    _finalize_build_id(v3)
    expect_err(lambda: parse_vela(bytes(v3)), E_BOUNDS, "V03")

    # V04: Ray class 3 forbidden
    c_bytes = jcs_dumps({"abi": 1, "input": [], "output": [], "state_schema": "none.v1", "semantics": "dev.next.op.v1"})
    c_hash = derive_contract_hash(c_bytes)
    ray_id = derive_module_id(b"\xaa" * 32, "dev.next.test", "Lib")
    ray_bad = _make_simple_ray(ray_id, 1, 0, [("fn", 1, c_hash, 0, 0, 16384)], map_class=3)
    expect_err(lambda: parse_vela(ray_bad), E_LAYOUT, "V04")

    # V05: Entry in hole (rva = 0)
    v5 = _make_simple_vela(entry_rva=0)
    expect_err(lambda: parse_vela(v5), E_LAYOUT, "V05")

    # V06: arm64 P=4096 vs P=16384
    a4k = _make_simple_vela(isa=2, page_shift=12)
    a16k = _make_simple_vela(isa=2, page_shift=14)
    assert parse_vela(a4k, expect_isa=2, expect_page_shift=12)["page_bytes"] == 4096
    assert parse_vela(a16k, expect_isa=2, expect_page_shift=14)["page_bytes"] == 16384
    expect_err(lambda: parse_vela(a4k, expect_isa=2, expect_page_shift=14), E_TARGET, "V06-4k-on-16k")
    expect_err(lambda: parse_vela(a16k, expect_isa=2, expect_page_shift=12), E_TARGET, "V06-16k-on-4k")

    # V07: unknown table flags=1 -> E_REQUIRED, flags=0 -> skipped after bounds check
    v7_req = _make_simple_vela(extra_dir=(99, 1, b"hello123"))
    v7_opt = _make_simple_vela(extra_dir=(99, 0, b"hello123"))
    expect_err(lambda: parse_vela(v7_req), E_REQUIRED, "V07-req")
    p7 = parse_vela(v7_opt)
    assert p7["skipped_optional_tables"] == 1

    # B01: same name, different contract -> E_CONTRACT
    c2_hash = derive_contract_hash(jcs_dumps({"abi": 1, "input": [["x", "u32"]], "output": [], "state_schema": "none.v1", "semantics": "dev.next.op.v2"}))
    ray_prov = parse_vela(_make_simple_ray(ray_id, 1, 0, [("fn", 1, c_hash, 128, 12288, 32768)]))
    id_caller = derive_module_id(b"\xaa" * 32, "dev.next.test", "Caller")
    ray_caller_bad = parse_vela(_make_simple_ray(
        id_caller, 1, 0, [("run", 1, c_hash, 0, 0, 16384)],
        needs=[(ray_id, bytes.fromhex(ray_prov["build_id"]), 1, 0, 0)],
        takes=[(0, "fn", c2_hash, 1)],
    ))
    expect_err(lambda: bind_graph([ray_caller_bad, ray_prov], 0), E_CONTRACT, "B01")

    # B02: 2-node cycle -> E_GRAPH
    id_a = derive_module_id(b"\xaa" * 32, "dev.next.cyc", "A")
    id_b = derive_module_id(b"\xaa" * 32, "dev.next.cyc", "B")
    stub_b = _make_simple_ray(id_b, 1, 0, [("fb", 1, c_hash, 0, 0, 16384)])
    p_stub_b = parse_vela(stub_b)
    ray_a = parse_vela(_make_simple_ray(id_a, 1, 0, [("fa", 1, c_hash, 0, 0, 16384)], needs=[(id_b, bytes.fromhex(p_stub_b["build_id"]), 1, 0, 0)], takes=[(0, "fb", c_hash, 1)]))
    # To form a true cycle with valid build_id, construct A->B with real build_ids? Impossible with SHA-256!
    # So verify cycle with verify_build_id=False (synthetic cycle graph per B02).
    raw_a = bytearray(_make_simple_ray(id_a, 1, 0, [("fa", 1, c_hash, 0, 0, 16384)], needs=[(id_b, b"\x22" * 32, 1, 0, 0)], takes=[(0, "fb", c_hash, 1)]))
    raw_b = bytearray(_make_simple_ray(id_b, 1, 0, [("fb", 1, c_hash, 0, 0, 16384)], needs=[(id_a, b"\x11" * 32, 1, 0, 0)], takes=[(0, "fa", c_hash, 1)]))
    raw_a[96:128] = b"\x11" * 32
    raw_b[96:128] = b"\x22" * 32
    pa = parse_vela(bytes(raw_a), verify_build_id=False)
    pb = parse_vela(bytes(raw_b), verify_build_id=False)
    expect_err(lambda: bind_graph([pa, pb], 0), E_GRAPH, "B02")

    # B03: swapped system build_id -> E_IMPORT or E_REVOKED_BUILD
    ray_prov_v2 = parse_vela(_make_simple_ray(ray_id, 1, 1, [("fn", 1, c_hash, 128, 12288, 32768)]))
    ray_caller_ok = parse_vela(_make_simple_ray(
        id_caller, 1, 0, [("run", 1, c_hash, 0, 0, 16384)],
        needs=[(ray_id, bytes.fromhex(ray_prov["build_id"]), 1, 0, 1)],
        takes=[(0, "fn", c_hash, 1)],
    ))
    expect_err(lambda: bind_graph([ray_caller_ok, ray_prov_v2], 0), E_IMPORT, "B03-swapped")
    expect_err(lambda: bind_graph([ray_caller_ok, ray_prov], 0, revoked_builds={ray_prov["build_id"]}), E_REVOKED_BUILD, "B03-revoked")

    # B04: ASK digest mismatch -> E_CONTRACT
    req0 = jcs_dumps({"key": "pictures", "lifetime": "persistent", "reason": "Show photos", "rights": ["list", "read", "stat", "traverse"], "type": "fs.tree"})
    v_ask = bytearray(2 * 4096)
    v_ask[:8] = VELA_MAGIC
    struct.pack_into("<HHHBBBBHI", v_ask, 8, 1, 0, 160, 1, 1, 12, 1, 2, 0)
    struct.pack_into("<5Q", v_ask, 24, len(v_ask), 2 * 4096, 4096, 160, 0)
    v_ask[64:96] = derive_module_id(b"\xaa" * 32, "dev.next.test", "main")
    struct.pack_into("<IIQQQ", v_ask, 128, 1, 0, 65536, 4096, 0)
    struct.pack_into("<HHIQQQ", v_ask, 160, 1, 1, 40, 224, 1, 40)
    struct.pack_into("<HHIQQQ", v_ask, 192, 6, 1, 40, 264, 1, 40)
    struct.pack_into("<QQQQB7x", v_ask, 224, 4096, 4096, 4096, 4096, 1)
    struct.pack_into("<II32s", v_ask, 264, 0, 0, b"\x00" * 32)
    v_ask[4096:] = b"\x31\xc0\xc3" + b"\xcc" * 4093
    _finalize_build_id(v_ask)
    p_ask = parse_vela(bytes(v_ask))
    expect_err(lambda: bind_graph([p_ask], 0, root_requests=[req0]), E_CONTRACT, "B04")

    # D01 & D02: Luma mismatched image_id & cyclic UNWIND termination
    luma_b = bytearray(80 + 32 + 24)
    luma_b[:8] = LUMA_MAGIC
    struct.pack_into("<HHI", luma_b, 8, 1, 0, 1)
    luma_b[16:48] = b"\x55" * 32
    struct.pack_into("<QQBB14x", luma_b, 48, len(luma_b), 80, 1, 1)
    struct.pack_into("<IIQQII", luma_b, 80, 4, 0, 112, 24, 24, 0)
    struct.pack_into("<QIiii", luma_b, 112, 4096, 16, 0, -8, INT32_MIN)
    expect_err(lambda: parse_luma(bytes(luma_b), expected_build_id=bid), E_IDENTITY, "D01")
    pl = parse_luma(bytes(luma_b))
    frames = unwind_walk(pl, 0, 4096, 0x10000, 0, 0, 0xF000, 0x11000, lambda a: 4096)
    assert len(frames) == 1, f"D02 expected immediate stop on (PC,SP) repeat, got {len(frames)}"

    # §6.3 80 KiB nested window & §10.2 53,248 B PixelPerch window
    dec_w = compute_export_window(4096, 0, 6000, 16384, 0)
    prev_nested = compute_export_window(4096, 128, 12288, 32768, dec_w)
    prev_flat = compute_export_window(4096, 128, 12288, 32768, 0)
    assert dec_w == 28672 and prev_nested == 81920 and prev_flat == 53248
    assert compute_call_quota(prev_flat, 16392, 4096, 4096) == 77824

    print("PASS: vela.py self-test (RFC8032, §10.1, §6.3, §10.2, V01-V07, B01-B04, D01-D02)")
    return 0


def _read_seed(seed_arg: str) -> bytes:
    p = Path(seed_arg)
    if p.exists():
        raw = p.read_bytes()
        if len(raw) == 32:
            return raw
        return bytes.fromhex(raw.decode("ascii").strip())
    return bytes.fromhex(seed_arg)


def _cmd_vector_10_1(args: argparse.Namespace) -> int:
    data, mod_id, bid, sha = build_vector_10_1()
    if args.out:
        Path(args.out).write_bytes(data)
    print(mod_id)
    print(bid)
    print(sha)
    return 0


def _cmd_inspect(args: argparse.Namespace) -> int:
    data = Path(args.file).read_bytes()
    if data[:8] == VELA_MAGIC:
        info = parse_vela(data)
        out = {k: v for k, v in info.items() if k not in ("needs", "takes", "gives", "asks", "warms")}
        out["need_count"] = len(info["needs"])
        out["take_count"] = len(info["takes"])
        out["give_count"] = len(info["gives"])
        out["ask_count"] = len(info["asks"])
        out["warm_count"] = len(info["warms"])
        print(json.dumps(out, indent=2, sort_keys=True))
    elif data[:8] == LUMA_MAGIC:
        print(json.dumps(parse_luma(data), indent=2, sort_keys=True))
    elif data[:8] == SAIL_MAGIC:
        print(json.dumps(parse_sail(data), indent=2, sort_keys=True))
    else:
        raise VelaError(E_FORMAT_VERSION, "unrecognized magic")
    return 0


def _cmd_verify(args: argparse.Namespace) -> int:
    data = Path(args.file).read_bytes()
    if data[:8] == VELA_MAGIC:
        isa_map = {"x86_64": 1, "arm64": 2}
        parse_vela(
            data,
            expect_isa=isa_map[args.isa] if args.isa else None,
            expect_page_shift=args.page_shift,
        )
        print("OK: valid Vela/Ray image")
    elif data[:8] == LUMA_MAGIC:
        parse_luma(data, expected_build_id=args.expected_build_id)
        print("OK: valid Luma companion")
    elif data[:8] == SAIL_MAGIC:
        pub = bytes.fromhex(args.pubkey) if args.pubkey else None
        parse_sail(data, expect_pubkey=pub)
        print("OK: valid Sail stream")
    else:
        raise VelaError(E_FORMAT_VERSION, "unrecognized magic")
    return 0


def _cmd_contract_hash(args: argparse.Namespace) -> int:
    p = Path(args.json)
    raw = p.read_bytes() if p.exists() else args.json.encode("utf-8")
    obj = json.loads(raw.decode("utf-8"), object_pairs_hook=_no_dup_pairs)
    canon = jcs_dumps(obj)
    digest = derive_contract_hash(canon)
    print(digest.hex())
    return 0


def _cmd_pack_sail(args: argparse.Namespace) -> int:
    seed = _read_seed(args.seed)
    sail = pack_sail(Path(args.dir), seed)
    Path(args.out).write_bytes(sail)
    print(f"OK: wrote {len(sail)} bytes to {args.out}")
    return 0


def _cmd_sign(args: argparse.Namespace) -> int:
    seed = _read_seed(args.seed)
    data = Path(args.file).read_bytes()
    msg = (DOMAIN_SAIL + data) if args.sail else data
    pub = ed25519_pubkey(seed)
    sig = ed25519_sign(msg, seed)
    blob = pub + sig
    if args.out:
        Path(args.out).write_bytes(blob)
    else:
        print(blob.hex())
    return 0


def _cmd_luma_inspect(args: argparse.Namespace) -> int:
    data = Path(args.file).read_bytes()
    info = parse_luma(data, is_embedded=args.embedded, expected_build_id=args.expected_build_id)
    print(json.dumps(info, indent=2, sort_keys=True))
    return 0


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="NextOS RFC-0004 (Vela) reference CLI")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_vec = sub.add_parser("vector-10-1", help="Emit and assert §10.1 minimal Vela vector hashes")
    p_vec.add_argument("--out", help="Optional path to write the 8192-byte .vela file")
    p_vec.set_defaults(func=_cmd_vector_10_1)

    p_ins = sub.add_parser("inspect", help="Inspect .vela/.ray/.luma/.sail without executing code")
    p_ins.add_argument("file")
    p_ins.set_defaults(func=_cmd_inspect)

    p_ver = sub.add_parser("verify", help="Validate .vela/.ray/.luma/.sail")
    p_ver.add_argument("file")
    p_ver.add_argument("--isa", choices=["x86_64", "arm64"])
    p_ver.add_argument("--page-shift", type=int, choices=[12, 14])
    p_ver.add_argument("--expected-build-id")
    p_ver.add_argument("--pubkey")
    p_ver.set_defaults(func=_cmd_verify)

    p_ch = sub.add_parser("contract-hash", help="Compute NextOS.Contract.1 SHA-256 hash")
    p_ch.add_argument("json", help="Path to JSON file or inline JSON string")
    p_ch.set_defaults(func=_cmd_contract_hash)

    p_ps = sub.add_parser("pack-sail", help="Pack and Ed25519-sign a package directory into .sail")
    p_ps.add_argument("dir")
    p_ps.add_argument("--seed", required=True, help="32-byte Ed25519 seed (hex or file path)")
    p_ps.add_argument("--out", required=True)
    p_ps.set_defaults(func=_cmd_pack_sail)

    p_sg = sub.add_parser("sign", help="Ed25519-sign a file (outputs 96B pubkey||sig)")
    p_sg.add_argument("file")
    p_sg.add_argument("--seed", required=True)
    p_sg.add_argument("--sail", action="store_true", help="Prefix with NextOS.Sail.1\\0 domain")
    p_sg.add_argument("--out")
    p_sg.set_defaults(func=_cmd_sign)

    p_lu = sub.add_parser("luma-inspect", help="Inspect and validate a .luma companion file")
    p_lu.add_argument("file")
    p_lu.add_argument("--expected-build-id")
    p_lu.add_argument("--embedded", action="store_true")
    p_lu.set_defaults(func=_cmd_luma_inspect)

    p_st = sub.add_parser("self-test", help="Run built-in RFC 8032 & RFC-0004 acceptance tests")
    p_st.set_defaults(func=lambda _: _run_self_test())

    args = ap.parse_args(argv)
    try:
        return args.func(args)
    except VelaError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return exc.code


if __name__ == "__main__":
    raise SystemExit(main())
