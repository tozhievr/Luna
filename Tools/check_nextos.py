"""Run the locally compiled NextOS driver under a simulated process queue."""
import ctypes as c
from pathlib import Path
import struct
import sys

from .check_vela import check_cache, run_program, check_modules, check_helpers, check_bindings, parse_vela, derive_module_id

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'SDK/NextOS/Tools'))
from vela_queue import run

Word = c.c_uint64


def check(path):
    data = path.read_bytes()
    meta = parse_vela(data, expect_isa=1, expect_page_shift=12)
    protect = c.CDLL(None).mprotect
    protect.argtypes = [c.c_void_p, c.c_size_t, c.c_int]

    def compile_source(source, expected, fault='', args=b'dev.luna.test /Projects/My File.cpp',
                       modules=None, diagnostic=b'', cache=None):
        page = c.create_string_buffer(4096)
        struct.pack_into('<QII', page, 0, 0x50555453584E534F, 1, 1 if fault == 'no-fs' else 2)
        struct.pack_into('<QII', page, 144, 76, 1, 2)
        struct.pack_into('<QII', page, 160, 77, 6, 3)
        page[464:464 + len(args)] = args
        pending, exits, errors = [], [], []
        ids, handles = set(), set()
        image, messages = bytearray(), bytearray()
        offset = 0
        inputs = {b'/Projects/My File.cpp': source}
        inputs.update({b'/Projects/' + name.encode(): content for name, content in (modules or {}).items()})
        inputs.update(cache or {})
        opened = set()
        current = None

        def dispatch(op):
            nonlocal offset, current
            code = op[0] & 65535
            a, b, size = op[5], op[6], op[7]
            if code == 3 and op[2] == 76:
                messages.extend(c.string_at(a, b))
                return b
            if op[2] != 77:
                raise ValueError('wrong capability')
            if code == 12:
                name = c.string_at(a, b)
                if size == 22 and cache is not None and name.startswith(b'/Cache/') and name.endswith(b'.lbmi.tmp'):
                    if name in cache:
                        return -17
                    current = bytearray()
                    cache[name] = current
                    handles.add(9)
                    return 9
                if size == 1:
                    if handles or name in opened:
                        raise ValueError('duplicate or overlapping module read')
                    opened.add(name)
                    if name not in inputs:
                        return -2
                    current = inputs[name]
                    offset = 0
                    if fault in ('wrong-id', 'short-reply'):
                        return -5
                    handles.add(7)
                    return 7
                if size == 22 and name == b'/Projects/My File.vela':
                    if fault == 'exists':
                        return -17
                    if expected not in (0, 6) or handles:
                        raise ValueError('premature output open')
                    handles.add(8)
                    return 8
            if code == 19 and a == 9 and a in handles:
                if fault == 'cache-write':
                    return -5
                n = min(size, 83)
                current.extend(c.string_at(b, n))
                return n
            if code == 16 and cache is not None:
                del cache[c.string_at(a, b)]
                return 0
            if code == 17 and cache is not None and not handles:
                old, new = c.string_at(a, b), c.string_at(size, op[8])
                if old != new + b'.tmp' or (op[0] >> 16) & 65535 != 1:
                    raise ValueError('bad cache rename')
                cache[new] = bytes(cache.pop(old))
                return 0
            if code == 13:
                handles.remove(a)
                return 0
            if code == 18 and a == 7 and a in handles:
                if fault == 'read':
                    return -5
                chunk = current[offset:offset + min(size, 4096 if len(current) > 100 else 7)]
                c.memmove(b, chunk, len(chunk))
                offset += len(chunk)
                return len(chunk)
            if code == 19 and a == 8 and a in handles:
                if fault == 'write':
                    return 0
                n = min(size, 512)
                image.extend(c.string_at(b, n))
                return n
            raise ValueError((code, a, b, size))

        @c.CFUNCTYPE(Word, Word, Word, Word, Word)
        def gate(number, addr, count, flags):
            try:
                if number == 0 and count == 1 and not pending:
                    op = (Word * 9).from_address(addr)
                    if op[0] >> 32 != 72 or not op[1] or op[1] in ids:
                        raise ValueError('bad operation')
                    ids.add(op[1])
                    if len(ids) > 1 and fault in ('wrong-id', 'short-reply'):
                        raise ValueError('continued using a failed queue')
                    ident = op[1] + (fault == 'wrong-id')
                    length = 16 if fault == 'short-reply' else 40
                    pending.append((ident, dispatch(op), length << 48, 0, 0))
                    return 1
                if number == 1 and count and pending:
                    (Word * 5).from_address(addr)[:] = pending.pop()
                    return 1
                if number == 2 and not pending:
                    exits.append(addr)
                    return 0
                raise ValueError((number, addr, count, flags))
            except Exception as error:
                errors.append(error)
                return 2**64 - 1

        status = run(data, meta, gate, page, protect, Word)
        if status != expected or exits != [expected] or pending or handles or errors:
            raise AssertionError((status, exits, handles, errors[:2], messages[:150]))
        if expected and (image or (not messages and fault not in ('wrong-id', 'short-reply'))):
            raise AssertionError((fault, len(image), messages))
        if diagnostic not in messages:
            raise AssertionError((diagnostic, messages[:256]))
        return bytes(image)

    sample = b'int main(){return (4 + 3) * 6;}'
    check_modules(lambda src, files, status, message=b'':
                  compile_source(src, status, modules=files, diagnostic=message))
    cache = {}
    args = b'--cache-dir /Cache dev.luna.test /Projects/My File.cpp'

    def build(source, files, expected, diagnostic=b'', cached=True):
        if not cached:
            return compile_source(source, expected, modules=files, diagnostic=diagnostic), 0
        old = cache.copy()
        result = compile_source(source, expected, args=args, modules=files, cache=cache, diagnostic=diagnostic)
        return result, sum(old.get(k) is not value for k, value in cache.items())

    def corrupt():
        for i, key in enumerate(cache):
            cache[key] = cache[key][:12] if i else cache[key][:-1] + bytes([cache[key][-1] ^ 1])

    check_cache(build, corrupt)
    cache.clear()
    image = compile_source(b'import A; int main(){return F();}', 0, 'cache-write', args,
                           {'A.ixx': b'export int F(){return 42;}'}, cache=cache)
    if cache or run_program(image) != 42:
        raise AssertionError('partial cache write')
    check_bindings(compile_source)
    check_helpers(lambda source: compile_source(source, 0))
    image = compile_source(sample, 0)
    if image[64:96] != derive_module_id(bytes(32), 'dev.luna.test', 'main') or run_program(image) != 42:
        raise AssertionError('invalid generated program')
    compile_source(b'int main(){return unknown;}', 1)
    compile_source(b'int Other(){return 42;}', 2)
    if compile_source(sample.ljust(65536), 0) != image:
        raise AssertionError("boundary-sized source changed output")
    compile_source(sample.ljust(65537), 3)
    compile_source(sample, 64, args=b'bad /Projects/My File.cpp')
    for fault in ['no-fs', 'read', 'exists', 'write', 'wrong-id', 'short-reply']:
        compile_source(sample, 6, fault)
    print('NextOS process, partial I/O, Vela execution and failure checks passed')
