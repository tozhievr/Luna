"""Build the two native Luna entry points for NextOS."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from .config import COMPILER, STDLIB, WORKROOT, build_dir


def verify_workspace(path, package):
    """Validate the native writer's file and zero-fill maps without rewriting the image."""
    from .check_vela import derive_module_id, parse_vela
    data = path.read_bytes()
    meta = parse_vela(data, expect_isa=1, expect_page_shift=12)
    last = meta['maps'][-1]
    if (last['class'] != 4 or last['file_len'] or not last['mem_len']
            or meta['stack_bytes'] < 1024 * 1024
            or data[64:96] != derive_module_id(bytes(32), package, 'main')):
        raise ValueError(f'Invalid Vela workspace or module identity in {path}')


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
        verify_workspace(checker, 'dev.local.app')
        subprocess.run([*flags, f'-fmodule-path={system}/Contracts/Sources',
                        f'-fmodule-path={system}/ABI/Sources', '--entry=start',
                        '--vela-package=dev.nextos.luna',
                        sources / 'Driver/NextOS.cpp', '-o', compiler], check=True)
        verify_workspace(compiler, 'dev.nextos.luna')
        if test:
            from .check_vela import check
            from .check_nextos import check as check_process, check_host
            check_host(Path(stage), COMPILER)
            check(checker)
            check_process(compiler)
        for candidate in (checker, compiler):
            print(candidate.replace(directory / candidate.name))
