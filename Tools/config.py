from functools import cache
from hashlib import sha256
import os
from pathlib import Path
import re
import shutil
import subprocess
from tempfile import NamedTemporaryFile

WORKROOT = Path(__file__).resolve().parent.parent
BUILDROOT = WORKROOT / 'build'


def compiler():
    selected = os.environ.get('LUNA_NATIVE')
    if selected:
        return Path(shutil.which(selected) or selected).resolve()
    local = BUILDROOT / 'luna'
    return local if local.is_file() else Path(shutil.which('luna') or local)


COMPILER = compiler()
STDLIB = WORKROOT / 'SDK/Luna'
CURRENTTARGET = 'linux'


def compile_source(*args):
    subprocess.run([COMPILER, f'--target={CURRENTTARGET}', '-I', WORKROOT / 'SDK/Linux',
                    '-I', WORKROOT / 'SDK/NextOS/ABI/Sources',
                    '-I', WORKROOT / 'SDK/NextOS/Contracts/Sources', f'--stdlib-dir={STDLIB}',
                    *args], check=True)


def fingerprint(path):
    return sha256(path.read_bytes()).hexdigest()


@cache
def compiler_key():
    return fingerprint(COMPILER), CURRENTTARGET, fingerprint(Path(__file__))


def library_inputs(source):
    """Follow recode's named imports, including implicit PAL interfaces."""
    pending = [source]
    seen = set()
    while pending:
        path = pending.pop()
        if path in seen:
            continue
        seen.add(path)
        for name in re.findall(r'^\s*(?:export\s+)?import\s+([\w.]+)\s*;', path.read_text(), re.M):
            if not name.startswith(('pal.', 'std.')) and name not in ('pal', 'std'):
                continue
            rel = Path(*name.split('.')).with_suffix('.ixx')
            candidates = [STDLIB / rel, WORKROOT / 'SDK/Linux' / rel]
            if name.startswith('pal.'):
                candidates.append(STDLIB / 'pal' / CURRENTTARGET / rel.relative_to('pal'))
            pending.extend(p for p in candidates if p.exists())
    return sorted(seen)


def compile_cached(name, source, output, flags, dependencies=(), units=()):
    inputs = [(str(p), fingerprint(p)) for p in [source, *units, *dependencies]]
    stamp = output.with_name(output.name + '.stamp')
    key = sha256(repr((compiler_key(), flags, inputs)).encode()).hexdigest()
    if output.exists() and stamp.exists() and stamp.read_text() == key + fingerprint(output):
        return
    print(f'Building {name}', flush=True)
    # LBMI only records digest references when both files share a directory.
    # Reserve a unique sibling so a failed compile preserves the previous BMI.
    with NamedTemporaryFile(dir=output.parent, suffix=output.suffix, delete=False) as tmp:
        product = Path(tmp.name)
    try:
        compile_source(*flags, source, *units, '-o', product)
        if '--emit=exe' in flags:
            product.chmod(0o755)
        product.replace(output)
    finally:
        product.unlink(missing_ok=True)
    stamp.write_text(key + fingerprint(output))


def build_dir(revision):
    return BUILDROOT if revision == 26 else BUILDROOT / f'cpp{revision}'


def skarn_tool(path):
    if os.environ.get('LUNA_SKARN_NATIVE') == '1':
        return BUILDROOT / 'native' / Path(path).name
    return build_dir(29) / path


def build_library(revision):
    directory = build_dir(revision) / 'SDK'
    directory.mkdir(parents=True, exist_ok=True)
    compiled = {}
    visiting = set()

    def visit(name):
        if name in compiled:
            return compiled[name]
        if name in visiting:
            raise ValueError(f'Cyclic SDK import of {name}')
        visiting.add(name)
        source = STDLIB.joinpath(*name.split('.')).with_suffix('.ixx')
        flags = [f'--std={revision}', '--emit=bmi', '--bmi-thin']
        inputs = library_inputs(source)
        for dep in re.findall(r'^(?:export )?import ([\w.]+);', source.read_text(), re.M):
            # Let Luna bind platform overrides to logical pal.* names.
            if dep.startswith('pal.'):
                continue
            bmi = visit(dep)
            flags.append(f'-fmodule-file={dep}={bmi}')
            inputs.append(bmi)
        output = directory / (name + '.bmi')
        compile_cached(name, source, output, flags, inputs)
        visiting.remove(name)
        compiled[name] = output
        return output

    visit('std.core')
    return visit('std')
