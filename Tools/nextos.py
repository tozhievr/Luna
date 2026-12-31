"""Build the two native Luna entry points for NextOS."""
from hashlib import sha256
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory

from .config import COMPILER, STDLIB, WORKROOT, build_dir


COMPILER_STACK = 1024 * 1024


def compact_workspace(path):
    """Bootstrap emits static scratch arrays as file-backed zero pages."""
    from .check_vela import parse_vela
    data = path.read_bytes()
    meta = parse_vela(data, expect_isa=1, expect_page_shift=12)
    # Restrict rewriting to the bootstrap's single MAP table. The final
    # segment must be entirely zero, with nothing following it on disk.
    maps = meta['maps']
    last = maps[-1]
    end = last['fo']
    if (struct.unpack_from('<H', data, 18)[0] != 1
            or struct.unpack_from('<HHIQQQ', data, 160) !=
            (1, 1, 40, 192, len(maps), 40 * len(maps))
            or last['class'] != 3 or end + last['file_len'] != len(data)
            or data.count(b'\0', end) != last['file_len']):
        raise ValueError('Unexpected bootstrap layout for the Luna workspace')
    image = bytearray(data[:end])
    struct.pack_into('<QQQQB7x', image, 192 + 40 * (len(maps) - 1),
                     last['rva'], 0, 0, last['mem_len'], 4)
    struct.pack_into('<Q', image, 24, end)
    # The kernel maps exactly stack_bytes. Parsing nested declarations and
    # instantiating templates can recurse beyond the bootstrap's 64 KiB.
    struct.pack_into('<Q', image, 136, max(meta['stack_bytes'], COMPILER_STACK))
    image[96:128] = bytes(32)
    image[96:128] = sha256(image).digest()
    parse_vela(bytes(image), expect_isa=1, expect_page_shift=12)
    path.write_bytes(image)


def build_nextos(test):
    sources = WORKROOT / 'Sources'
    system = WORKROOT / 'SDK/NextOS'
    directory = build_dir(29) / 'NextOS'
    directory.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=directory) as stage:
        checker = Path(stage) / 'LunaCheck.vela'
        compiler = Path(stage) / 'Luna.vela'
        flags = [COMPILER, '--std=29', '--target=nextos', '--emit=exe',
                 f'--stdlib-dir={STDLIB}', f'-fmodule-path={sources}']
        subprocess.run([*flags, sources / 'Driver/CheckVela.cpp', '-o', checker], check=True)
        compact_workspace(checker)
        subprocess.run([*flags, f'-fmodule-path={system}/Contracts/Sources',
                        f'-fmodule-path={system}/ABI/Sources', '--entry=start',
                        '--vela-package=dev.nextos.luna',
                        sources / 'Driver/NextOS.cpp', '-o', compiler], check=True)
        compact_workspace(compiler)
        if test:
            from .check_vela import check
            from .check_nextos import check as check_process
            check(checker)
            check_process(compiler)
        for candidate in (checker, compiler):
            print(candidate.replace(directory / candidate.name))
