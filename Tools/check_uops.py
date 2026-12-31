"""Check streaming reads and the compact catalog against the optional disk index."""
import csv
import json
import re
import resource
import sqlite3
from xml.parsers import expat
from io import BytesIO

from . import uops


class Bounded:
    def __init__(self, source):
        self.source = source
        self.calls = 0
        self.largest = 0

    def open(self, mode):
        self.stream = self.source.open(mode)
        return self

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.stream.close()

    def read(self, count):
        if not 0 < count <= 32768:
            raise ValueError('Unbounded XML read')
        self.calls += 1
        self.largest = max(self.largest, count)
        return self.stream.read(count)


class Fragment:
    def __init__(self, data):
        self.data = data

    def open(self, mode):
        return BytesIO(self.data)


def check():
    soft, hard = resource.getrlimit(resource.RLIMIT_AS)
    cap = 64 * 1024 * 1024
    if soft != resource.RLIM_INFINITY:
        cap = min(cap, soft)
    resource.setrlimit(resource.RLIMIT_AS, (cap, hard))
    for invalid in (b'<root date="x"><instruction', b'<!DOCTYPE root><root date="x"/>'):
        try:
            uops.scan(Fragment(invalid), {})
        except (ValueError, expat.ExpatError):
            continue
        raise ValueError('Accepted invalid XML or DTD')
    source = Bounded(uops.SOURCE)
    with uops.FORMS.open() as stream:
        forms = {name: field for field, name in csv.reader(stream, delimiter='\t')}
    costs, count, total, date = uops.scan(source, forms)
    if uops.OUTPUT.stat().st_size > 128 * 1024:
        raise ValueError('Oversized generated module')
    module = uops.OUTPUT.read_text()
    if module != uops.render(costs, forms, date):
        raise ValueError('Stale generated module')
    rows = re.findall(r'^        "([0-9a-f]+)"', module, re.M)
    names = sorted(costs)
    if len(rows) != len(names):
        raise ValueError('Invalid row count')
    db = sqlite3.connect((uops.ROOT / 'build/uops.sqlite').as_uri() + '?mode=ro', uri=True)
    db.execute('PRAGMA cache_size=-1024')
    db.execute('PRAGMA mmap_size=0')
    checked = 0
    try:
        if (db.execute('SELECT COUNT(*) FROM instructions').fetchone()[0] != count
                or db.execute('SELECT COUNT(*) FROM measurements').fetchone()[0] != total):
            raise ValueError('Incomplete index')
        for column, name in enumerate(forms):
            for cpu, row in zip(names, rows, strict=True):
                record = db.execute('''SELECT i.id, m.attributes FROM instructions i
                                     JOIN measurements m ON m.id=i.id WHERE i.name=? AND m.cpu=?''',
                                    (name, cpu)).fetchone()
                raw = row[12*column:12*column + 12]
                if not record:
                    if int(raw, 16):
                        raise ValueError(('Missing source', cpu, name))
                    continue
                idx, data = record
                attrs = json.loads(data)
                latency = 0
                for item, in db.execute('SELECT attributes FROM latency WHERE id=? AND cpu=?', (idx, cpu)):
                    times = json.loads(item)
                    latency = max(latency, *(round(float(times.get(key, 0))) for key in
                                  ('cycles', 'max_cycles', 'cycles_addr', 'cycles_addr_index', 'cycles_mem')))
                tp = attrs.get('TP_unrolled') or attrs.get('TP_loop') or attrs.get('TP_ports') or 0
                expected = (round(float(attrs.get('uops', 0))), latency, round(float(tp)*100), uops.ports(attrs))
                actual = tuple(int(raw[i:j], 16) for i, j in ((0, 2), (2, 4), (4, 8), (8, 12)))
                if expected != actual:
                    raise ValueError((cpu, name, actual, expected))
                checked += 1
    finally:
        db.close()
    peak = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    print(f'{checked} measurements, {len(forms)*len(names)-checked} missing entries; '
          f'{source.calls} bounded reads, max {source.largest} bytes; peak RSS {peak} KiB')


if __name__ == '__main__':
    check()
