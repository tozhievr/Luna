"""Assemble a reproducible, independently rebuildable Luna Linux and SEAL kit."""
import gzip
from hashlib import sha256
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
FILES = ('LICENSE', 'VERSION', 'Tools/version.sh', 'Sources/Native', 'Sources/Driver/Linux', 'SDK/Linux', 'Examples/Linux',
         'Sources/Lexer/Names.ixx', 'Sources/Lexer/UnicodeData.ixx', 'Sources/Lexer/UnicodeCore.ixx',
         'SDK/Luna/std/scalar.ixx', 'SDK/NextOS/LICENSE', 'SDK/NextOS/ABI/Sources/NextOS/ABI/Types.ixx', 'SDK/NextOS/Contracts/Sources/Vela/Wire.ixx',
         'SDK/NextOS/Contracts/Sources/Vela/Crypto.ixx',
         'Examples/Seal', 'Tests/Seal', 'Tests/Integration/Darwin.cpp', 'SDK/Luna/pal/config.ixx', 'SDK/Luna/pal/types.ixx',
         'Documentations/Linux.md', 'Documentations/SEAL.md', 'Tools/selfhost.sh',
         'Tools/seal.sh', 'Tools/seal_reference.sh', 'Tools/check_linux.py', 'Tools/check_seal.py',
         'Tools/package_linux.py', 'build/luna', 'build/luna-seal')


def copy_release(release):
    for item in FILES:
        source = ROOT / item
        dest = release / item
        dest.parent.mkdir(parents=True, exist_ok=True)
        if source.is_dir():
            shutil.copytree(source, dest, ignore=shutil.ignore_patterns('Seed.cpp', '__pycache__'))
        else:
            shutil.copy2(source, dest)
    base = ROOT / 'SDK/Frameworks'
    if not (base / 'SEAL/Sources').is_dir():
        base = Path.home() / 'interception/Projects/Frameworks'
    seal = Path(os.environ.get('SEAL_SOURCES', base / 'SEAL/Sources')).resolve()
    crypto = Path(os.environ.get('CRYPTOGRAPHY_SOURCES', seal.parents[1] / 'Cryptography/Sources')).resolve()
    for name, source in (('SEAL', seal), ('Cryptography', crypto)):
        target = release / 'SDK/Frameworks' / name / 'Sources'
        for module in source.rglob('*.ixx'):
            dest = target / module.relative_to(source)
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(module, dest)
    (release / 'README.md').write_text("""# Luna Native для Linux x86-64

[Самосборка и команды](Documentations/Linux.md) · [SEAL/X и SEAL/L](Documentations/SEAL.md)

```sh
sha256sum --check --quiet SHA256SUMS
sh Tools/selfhost.sh
sh Tools/seal.sh
sh Tools/seal_reference.sh
python3 -B -m Tools.check_linux
python3 -B -m Tools.check_seal
```

В SDK/Frameworks находятся исходные модули Interception для пересборки драйвера SEAL.
Проверочные ключи общедоступны. Их нельзя использовать для выпуска программ.
""")
    files = sorted(p for p in release.rglob('*') if p.is_file())
    for path in files:
        if path.suffix.lower() in ('.h', '.hh', '.hxx', '.hpp', '.inc'):
            raise ValueError(path)
        if path.suffix in ('.cpp', '.ixx') and any(
                line.lstrip().startswith('#') for line in path.read_text().splitlines()):
            raise ValueError(path)
    manifest = ''.join(f'{sha256(p.read_bytes()).hexdigest()}  {p.relative_to(release)}\n' for p in files)
    (release / 'SHA256SUMS').write_text(manifest)


def normalized(entry):
    entry.uid = entry.gid = entry.mtime = 0
    entry.uname = entry.gname = ''
    entry.mode = 0o755 if entry.isdir() or entry.mode & 0o111 else 0o644
    return entry


def package(directory):
    release = directory / 'Luna'
    copy_release(release)
    archive = directory / 'Luna-Linux-x86_64.tar.gz'
    with gzip.GzipFile(archive, 'wb', mtime=0) as target:
        with tarfile.open(mode='w', fileobj=target) as stream:
            stream.add(release, arcname='Luna', filter=normalized)
    with tarfile.open(archive) as stream:
        stream.extractall(directory / 'check', filter='data')
    checkout = directory / 'check/Luna'
    env = {'PATH': '/usr/bin:/bin', 'HOME': str(directory / 'home'), 'LC_ALL': 'C'}
    for args in (['sha256sum', '--check', '--quiet', 'SHA256SUMS'],
                 ['sh', 'Tools/selfhost.sh'], ['sh', 'Tools/seal.sh'],
                 ['sha256sum', '--check', '--quiet', 'SHA256SUMS'],
                 ['sh', 'Tools/seal_reference.sh'],
                 [sys.executable, '-B', '-m', 'Tools.check_linux'],
                 [sys.executable, '-B', '-m', 'Tools.check_seal']):
        subprocess.run(args, cwd=checkout, env=env, check=True, timeout=120)
    final = ROOT / 'build' / archive.name
    os.replace(archive, final)
    print(final, final.stat().st_size, sha256(final.read_bytes()).hexdigest())


if __name__ == '__main__':
    with TemporaryDirectory(dir=ROOT / 'build') as temp:
        package(Path(temp))
