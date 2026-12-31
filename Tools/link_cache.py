"""Private per-output index. Never deserialize records from an executable."""
from hashlib import sha256
import os
import stat
import struct
import tempfile

from .config import build_dir

LIMIT = 4 << 20
MAX_RECORD = 256 << 10
ENTRY = struct.Struct('<32sI')


def signature(key, identity):
    return sha256(key + repr(identity).encode('ascii')).digest()


def image_signature(context, versions, entry, identity):
    return sha256(context + b''.join(sorted(versions)) + signature(entry, identity)).digest()


class Index:
    def __init__(self, output, machine, worker, clean):
        self.directory = build_dir(29) / 'link' / 'indices'
        self.path = self.directory / sha256(os.fsencode(output)).hexdigest()
        self.context = signature(b'LUNAIDX1' + struct.pack('<I', machine), worker)
        self.records = {}
        self.image = None
        self.enabled = False
        try:
            self.directory.mkdir(mode=0o700, exist_ok=True)
            info = self.directory.lstat()
            if not stat.S_ISDIR(info.st_mode) or info.st_uid != os.getuid() or info.st_mode & 0o077:
                return
            self.enabled = True
            if clean:
                return
            with self.path.open('rb') as source:
                data = source.read(LIMIT + 97)
            if (not 96 <= len(data) <= LIMIT + 96 or data[32:64] != self.context
                    or sha256(data[32:]).digest() != data[:32]):
                return
            pos = 96
            records = {}
            while pos < len(data):
                key, size = ENTRY.unpack_from(data, pos)
                pos += ENTRY.size
                if not 0 < size <= MAX_RECORD or pos + size > len(data) or len(records) >= 4096:
                    return
                records[key] = data[pos:pos + size]
                pos += size
            self.image = data[64:96]
            self.records = records
        except (OSError, struct.error):
            pass

    def commit(self, image, records):
        if not self.enabled:
            return
        data = bytearray(self.context + image)
        for key, payload in records.items():
            if not payload or len(data) + ENTRY.size + len(payload) > LIMIT + 64:
                continue
            data.extend(ENTRY.pack(key, len(payload)))
            data.extend(payload)
        try:
            with tempfile.TemporaryDirectory(dir=self.directory) as root:
                name = os.path.join(root, 'index')
                with open(name, 'wb') as out:
                    out.write(sha256(data).digest())
                    out.write(data)
                os.replace(name, self.path)
        except OSError:
            pass
