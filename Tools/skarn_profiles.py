"""Bounded, authenticated edge profiles. Raw counters enter only on explicit import."""
import hashlib
import hmac
import os
import struct
import tempfile
from pathlib import Path

MAGIC = b'SKNPGO01'
MAX_BYTES = 16 * 65
MAX_COUNT = (1 << 32) - 1


def bounded(path, limit):
    with Path(path).open('rb') as source:
        data = source.read(limit + 1)
    if len(data) > limit:
        raise ValueError(f'file exceeds {limit} bytes: {path}')
    return data


def profile_key(path):
    if not path:
        raise ValueError('--profile-key requires a file containing 32 random bytes')
    key = bounded(path, 32)
    if len(key) != 32:
        raise ValueError('expected a 32-byte profile key')
    return key


def checked(words):
    if len(words) < 4 or not 1 <= words[1] <= 64 or len(words) != 2 + 2 * words[1]:
        raise ValueError('invalid counter record length')
    for i in range(2, len(words), 2):
        if not 0 <= words[i + 1] <= words[i] <= MAX_COUNT:
            raise ValueError('counter overflow or invalid branch totals')
    return tuple(words)


def decode(data):
    if len(data) > MAX_BYTES or len(data) % 8:
        raise ValueError('invalid counter record')
    return checked(struct.unpack(f'<{len(data)//8}Q', data))


def merge(profiles):
    result = None
    for sample in profiles:
        checked(sample)
        if result is None:
            result = list(sample)
        else:
            if tuple(result[:2]) != tuple(sample[:2]):
                raise ValueError('incompatible profile keys')
            for i in range(2, len(result)):
                result[i] += sample[i]
    return checked(result or [])


def save(path, key, canonical, words):
    checked(words)
    payload = MAGIC + hashlib.sha256(canonical).digest() + struct.pack(f'<{len(words)}Q', *words)
    with tempfile.TemporaryDirectory(dir=path.parent) as root:
        tmp = Path(root) / 'profile'
        tmp.write_bytes(payload + hmac.digest(key, payload, 'sha256'))
        os.replace(tmp, path)


def load(path, key, canonical):
    data = bounded(path, MAX_BYTES + 72)
    payload = data[:-32]
    if not hmac.compare_digest(hmac.digest(key, payload, 'sha256'), data[-32:]):
        raise ValueError('profile authentication failed')
    if payload[:8] != MAGIC or payload[8:40] != hashlib.sha256(canonical).digest():
        raise ValueError('profile version or function mismatch')
    return decode(payload[40:])
