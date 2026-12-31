"""Bounded asynchronous file transport for the Luna linker."""
import argparse
import asyncio
from collections import deque
from hashlib import sha256
import os
from pathlib import Path
import selectors
import shutil
import socket
import stat
import struct
import tempfile

from .config import build_dir
from .link_cache import Index, LIMIT, MAX_RECORD, signature, image_signature

MACHINES = {'x86_64': 62, 'aarch64': 183, 'riscv64': 243, 'x86_64-windows': 0x8664}
MAX_IMAGE = 128 << 20
MAGIC = b'LUNASLT1'
RECORD = struct.Struct('<32sII')
ERRORS = {1: 'unsupported target', 2: 'invalid stream or input limit',
          3: 'invalid object, target mismatch, unsupported section or duplicate symbol',
          4: 'unresolved entry or symbol, invalid layout or image limit',
          5: 'unsupported or out-of-range relocation', 6: 'could not open input or size exceeds ELF reader limit',
          7: 'invalid patches or slot write failed', 8: 'invalid object index'}


def identity(status):
    if not stat.S_ISREG(status.st_mode):
        raise ValueError('expected regular object file')
    return (status.st_dev, status.st_ino, status.st_size, status.st_mtime_ns, status.st_ctime_ns)


def inspect(path):
    data = os.fsencode(path)
    if len(data) >= 4096:
        raise ValueError('input path too long')
    version = identity(path.stat())
    if version[2] > 0xffffffff:
        raise ValueError('object exceeds 32-bit file offsets')
    return data, version


def previous(file, machine):
    if not file:
        return {}
    size = os.fstat(file.fileno()).st_size
    if size < 16 or size > MAX_IMAGE + 2 * 1024 * 1024 + 4096 * RECORD.size + 16:
        return {}
    file.seek(-16, 2)
    arch, count, magic = struct.unpack('<II8s', file.read(16))
    if magic != MAGIC or arch != machine or count > 4096:
        return {}
    begin = size - 16 - count * RECORD.size
    if begin < 4096:
        return {}
    file.seek(begin)
    result = {}
    end = 4096
    for key, offset, capacity in RECORD.iter_unpack(file.read(count * RECORD.size)):
        if (key in result or offset < end or offset % 64 or not capacity or capacity % 64
                or offset + capacity > begin):
            return {}
        result[key] = (offset, capacity)
        end = offset + capacity
    return result


async def batches(items, operation, jobs):
    pending = deque()
    try:
        for item in items:
            pending.append(asyncio.create_task(asyncio.to_thread(operation, item)))
            if len(pending) >= jobs:
                yield await pending.popleft()
        while pending:
            yield await pending.popleft()
    finally:
        await asyncio.gather(*pending, return_exceptions=True)


async def receive(stream, tags, cached):
    records = {}
    used = 0
    for key in tags:
        size, = struct.unpack('<I', await stream.readexactly(4))
        if size > MAX_RECORD:
            raise ValueError('oversized object index')
        value = await stream.readexactly(size) if size else cached.get(key)
        if value and used + len(value) + 36 <= LIMIT:
            records[key] = value
            used += len(value) + 36
    return await stream.read(), records


async def produce(inputs, keys, old, machine, entry, jobs, temp, tags, cached):
    process = await asyncio.create_subprocess_exec(build_dir(29) / 'link/link',
        stdin=asyncio.subprocess.PIPE, stdout=asyncio.subprocess.PIPE)
    response = asyncio.create_task(receive(process.stdout, tags, cached))
    try:
        stream = process.stdin
        stream.write(struct.pack('<II', machine, len(entry)) + entry + struct.pack('<I', len(inputs)))
        try:
            for (path, version), key, tag in zip(inputs, keys, tags, strict=True):
                slot = old.get(key, (0, 0))
                metadata = cached.get(tag, b'')
                stream.write(struct.pack('<III', *slot, len(path)) + path)
                stream.write(struct.pack('<II', version[2], len(metadata)) + metadata)
                await stream.drain()
            path = os.fsencode(temp)
            stream.write(struct.pack('<II', jobs, len(path)) + path)
            await stream.drain()
        except (BrokenPipeError, ConnectionResetError):
            pass
        stream.close()
        rc = await process.wait()
        if rc:
            if rc == 8 and cached:
                return await produce(inputs, keys, old, machine, entry, jobs, temp, tags, {})
            raise ValueError(ERRORS.get(rc, f'link worker exited with {rc}'))
        data, records = await response
    finally:
        if process.returncode is None:
            process.kill()
            await process.wait()
        await asyncio.gather(response, return_exceptions=True)
    written, length, count, head_size, tail_size = struct.unpack_from('<5I', data)
    if head_size > 512 or tail_size > 2 * 1024 * 1024:
        raise ValueError('invalid image metadata')
    tail = data[20:20 + tail_size]
    pos = 20 + tail_size + head_size
    header = data[20 + tail_size:pos]
    slots = []
    for _ in range(count):
        index, offset, capacity = struct.unpack_from('<III', data, pos)
        pos += 12
        slots.append((offset, capacity, index))
    if pos != len(data) or length > MAX_IMAGE or not count:
        raise ValueError('invalid link plan')
    return length, header, tail, sorted(slots), records, written, sum(k not in cached for k in tags)


def update(fd, offset, data):
    if os.pread(fd, len(data), offset) == data:
        return False
    view = memoryview(data)
    while view:
        n = os.pwrite(fd, view, offset)
        if n <= 0:
            raise OSError('short slot write')
        offset += n
        view = view[n:]
    return True


def clone(old, dest):
    try:
        import fcntl
        fcntl.ioctl(dest.fileno(), 0x40049409, old.fileno())  # Linux FICLONE
    except (ImportError, OSError):
        old.seek(0)
        shutil.copyfileobj(old, dest, 65536)
        dest.flush()


async def link(paths, output, target='x86_64', entry='_start', jobs=4, clean=False):
    if not 1 <= len(paths) <= 4096 or not 1 <= jobs <= 16:
        raise ValueError('expected 1..4096 objects and 1..16 workers')
    paths = [Path(p).resolve() for p in paths]
    output = Path(output).absolute()
    if output.resolve() in paths or len(set(paths)) != len(paths):
        raise ValueError('aliased input or output')
    keys = [sha256(os.fsencode(path)).digest() for path in paths]
    machine = MACHINES[target]
    inputs = [item async for item in batches(paths, inspect, jobs)]
    tags = [signature(key, version) for key, (_, version) in zip(keys, inputs, strict=True)]
    worker = identity((build_dir(29) / 'link/link').stat())
    index = Index(output, machine, worker, clean)
    old = None
    if not clean and output.is_file():
        old = output.open('rb')
    try:
        cached = previous(old, machine)
        if cached and index.image and os.access(output, os.X_OK):
            version = identity(os.fstat(old.fileno()))
            if (index.image == image_signature(index.context, tags, entry.encode(), version)
                    and version == identity(output.stat())
                    and all(identity(p.stat()) == item[1] for p, item in zip(paths, inputs, strict=True))):
                return dict(live=len(cached), removed=len(paths) - len(cached), written=0, scanned=0)
        with tempfile.TemporaryDirectory(dir=output.parent) as root:
            temp = Path(root) / 'image'
            with temp.open('w+b') as dest:
                if cached:
                    await asyncio.to_thread(clone, old, dest)
                fd = dest.fileno()
                previous_size = os.fstat(fd).st_size
                # A sparse reservation allows all pwrite lanes to proceed
                # before the final header and file size arrive.
                os.ftruncate(fd, MAX_IMAGE)
                length, header, tail, slots, records, written, scanned = await produce(
                    inputs, keys, cached, machine, entry.encode(), jobs, temp, tags, index.records)
                footer = bytearray()
                end = 4096
                for offset, capacity, i in slots:
                    if offset < end or i >= len(keys) or offset + capacity > length:
                        raise ValueError('overlapping or invalid slots')
                    footer.extend(RECORD.pack(keys[i], offset, capacity))
                    end = offset + capacity
                footer.extend(struct.pack('<II8s', machine, len(slots), MAGIC))
                total = length + len(tail) + len(footer)
                changed = previous_size != total
                os.ftruncate(fd, total)
                changed |= update(fd, 0, header.ljust(4096, b'\0'))
                end = 4096
                for offset, capacity, *_ in slots:
                    while end < offset:
                        n = min(offset - end, 65536)
                        changed |= update(fd, end, bytes(n))
                        end += n
                    end = offset + capacity
                if end < length:
                    # The optional ELF RW segment starts on its own page.
                    changed |= update(fd, end, bytes((-end) % 4096))
                changed |= update(fd, length, tail + footer)

                async for i, version in batches(enumerate(paths), lambda pair: (pair[0], identity(pair[1].stat())), jobs):
                    if inputs[i][1] != version:
                        raise ValueError(f'input changed during link: {paths[i]}')
                if changed or written or not cached or not os.access(output, os.X_OK):
                    os.fchmod(fd, 0o755)
                    await asyncio.to_thread(os.fsync, fd)
                    os.replace(temp, output)
                    version = identity(os.fstat(fd))
                else:
                    version = identity(os.fstat(old.fileno()))
                image = image_signature(index.context, tags, entry.encode(), version)
                index.commit(image, records)
                return dict(live=len(slots), removed=len(paths) - len(slots), written=written, scanned=scanned)
    finally:
        if old:
            old.close()


def run(coroutine):
    # Some restricted hosts permit socketpair creation but block send().
    # Only on these hosts, bound the wait for worker completions.
    class PollingSelector(selectors.DefaultSelector):
        def select(self, timeout=None):
            return super().select(0.025 if timeout is None else min(0.025, timeout))

    a, b = socket.socketpair()
    polling = False
    with a, b:
        try:
            a.send(b'x')
        except PermissionError:
            polling = True
    if polling:
        with asyncio.Runner(loop_factory=lambda: asyncio.SelectorEventLoop(PollingSelector())) as runner:
            return runner.run(coroutine)
    return asyncio.run(coroutine)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('objects', nargs='+', type=Path)
    cli.add_argument('-o', required=True, type=Path)
    cli.add_argument('--target', choices=MACHINES, default='x86_64')
    cli.add_argument('--entry', default='_start')
    cli.add_argument('--clean', action='store_true')
    cli.add_argument('-j', type=int, default=4)
    args = cli.parse_args()
    try:
        stats = run(link(args.objects, args.o, args.target, args.entry, args.j, args.clean))
        print(' '.join(f'{key}={value}' for key, value in stats.items()))
    except (ValueError, OSError, struct.error) as error:
        cli.error(str(error))


if __name__ == '__main__':
    main()
