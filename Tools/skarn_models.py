"""Train the Luna cost model offline and authenticate frozen decisions."""
import argparse
from hashlib import sha256
import hmac
import json
import os
from pathlib import Path
import subprocess
import tempfile

from .config import skarn_tool
from .skarn_profiles import bounded, checked, profile_key

LIMIT = 8192


def encode(value):
    return json.dumps(value, sort_keys=True, separators=(',', ':')).encode()


def save(path, key, kind, data):
    body = encode(dict(version=1, kind=kind, data=data))
    tag = hmac.digest(key, body, 'sha256').hex().encode()
    if len(body) + 65 > LIMIT:
        raise ValueError('model record too large')
    with tempfile.TemporaryDirectory(dir=path.parent) as root:
        tmp = Path(root) / 'record'
        tmp.write_bytes(tag + b'\n' + body)
        os.replace(tmp, path)


def load(path, key, kind):
    tag, _, body = bounded(path, LIMIT).partition(b'\n')
    if not hmac.compare_digest(tag, hmac.digest(key, body, 'sha256').hex().encode()):
        raise ValueError('model record authentication failed')
    record = json.loads(body)
    if not isinstance(record, dict) or record.get('version') != 1 or record.get('kind') != kind:
        raise ValueError('unexpected model record')
    data = record.get('data')
    if not isinstance(data, dict):
        raise ValueError('malformed model record')
    return data


def target(options):
    return [options.target, options.cpu.upper(), options.march]


def validate(snapshot):
    if (not isinstance(snapshot, list) or len(snapshot) != 5
            or any(type(n) is not int for n in snapshot) or not 1 <= snapshot[0] <= 1000000
            or any(not -4096 <= n <= 4096 for n in snapshot[1:])):
        raise ValueError('invalid frozen snapshot')
    return snapshot


def context(options, canonical, mode):
    return [*target(options), options.O, mode, options.c, sha256(canonical).hexdigest()]


def replay(path, key, expected):
    record = load(path, key, 'allocation')
    if record.get('context') != expected:
        raise ValueError('decision context differs from current compilation')
    choice = record.get('choice')
    if type(choice) is not int or choice not in (0, 1, 2):
        raise ValueError('invalid allocation decision')
    counters = record.get('counters')
    if counters is not None:
        if not isinstance(counters, list) or any(type(x) is not int for x in counters):
            raise ValueError('malformed recorded profile')
        counters = checked(counters)
    return choice, counters, record.get('digest')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('samples', type=Path)
    parser.add_argument('--profile-key', type=Path, required=True)
    parser.add_argument('--target', choices=('x86_64', 'aarch64', 'riscv64', 'x86_64-windows'), default='x86_64')
    parser.add_argument('--cpu', default='generic')
    parser.add_argument('--march', choices=('x86-64-v2', 'x86-64-v3', 'x86-64-v4'), default='x86-64-v2')
    parser.add_argument('-o', required=True, type=Path)
    options = parser.parse_args()
    try:
        key = profile_key(options.profile_key)
        if options.o.resolve() in (options.samples.resolve(), options.profile_key.resolve()):
            raise ValueError('output aliases a training input')
        with options.samples.open('rb') as samples:
            result = subprocess.run([skarn_tool('skarn/fit')], stdin=samples, capture_output=True, timeout=60)
        if result.returncode:
            raise ValueError('invalid training data or model outside Q8 bounds')
        count, *weights = map(int, result.stdout.split())
        values = validate([count, *(x - 4096 for x in weights)])
        save(options.o, key, 'ridge', dict(target=target(options), snapshot=values))
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
