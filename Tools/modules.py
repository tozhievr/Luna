"""Incremental C++29 build of the frontend and Skarn modules and native tests."""
import os
from pathlib import Path
import re
import subprocess

from .config import WORKROOT, build_dir, compile_cached, library_inputs
from .diag_catalog import SOURCE, generate


def imports(path, module=None):
    # Only the prefix belongs to the module graph. Stop before any body,
    # including string literals that contain examples of import statements.
    text = path.read_text(encoding="utf-8-sig")
    trivia = re.compile(r"(?:\s+|//[^\n]*|/\*.*?\*/)*", re.S)
    part = re.compile(r"[A-Za-z_][A-Za-z_0-9]*")
    pos = 0
    names = {}
    while True:
        pos = trivia.match(text, pos).end()
        word = part.match(text, pos)
        if word and word.group() == "export":
            pos = trivia.match(text, word.end()).end()
            word = part.match(text, pos)
        if not word or word.group() not in ("module", "import"):
            return list(names)
        parts = []
        pos = word.end()
        while True:
            pos = trivia.match(text, pos).end()
            name = part.match(text, pos)
            if not name:
                raise ValueError(f"invalid import at {path}:{pos}")
            parts.append(name.group())
            pos = trivia.match(text, name.end()).end()
            if text.startswith(";", pos):
                pos += 1
                break
            if not text.startswith(".", pos):
                raise ValueError(f"expected '.' or ';' at {path}:{pos}")
            pos += 1
        if word.group() == "module":
            if ".".join(parts) != module:
                raise ValueError(f"module name does not match its path: {path}")
            continue
        if parts[0] not in ("std", "pal"):
            names[".".join(parts)] = None


def workspace(roots):
    files, bases, seen = {}, {}, {}
    for root in roots:
        for file in sorted(root.rglob("*.ixx")):
            parts = file.relative_to(root).with_suffix("").parts
            if not all(re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", p) for p in parts):
                raise ValueError(f"invalid module path: {file}")
            name = ".".join(parts)
            previous = seen.setdefault(name.casefold(), file)
            if previous != file:
                raise ValueError(f"ambiguous module {name}: {previous} and {file}")
            files[name] = file
            bases[name] = root
    return files, bases


def build(test=False, interop=False, target="diag"):
    root = build_dir(29)
    root.mkdir(parents=True, exist_ok=True)
    if target not in ('skarn', 'cg', 'link'):
        data = SOURCE / 'Data.ixx'
        generated = generate()
        if not data.exists() or data.read_text() != generated:
            data.write_text(generated)

    if target in ("parse", "ast", "sema", "bridge", "all"):
        from .parser_tables import update
        update()

    if target in ("cg", "skarn", "bridge", "all"):
        from . import skarn_catalog
        skarn_catalog.update()
        from . import uops
        if not uops.OUTPUT.exists() or (uops.SOURCE.is_file() and any(
                p.stat().st_mtime_ns > uops.OUTPUT.stat().st_mtime_ns
                for p in (uops.SOURCE, uops.FORMS, WORKROOT / 'Tools/uops.py'))):
            import sys
            subprocess.run([sys.executable, '-m', 'Tools.uops'], cwd=WORKROOT, check=True)

    groups = ('diag', 'lex', 'parse', 'ast', 'sema', 'cg', 'link', 'skarn', 'bridge')
    directories = {'ast': 'AST', 'sema': 'Semantics', 'lex': 'Lexer', 'parse': 'Parser', 'diag': 'Diagnostics', 'cg': 'Codegen', 'bridge': 'Bridge', 'link': 'Linker', 'skarn': 'Skarn'}
    sources = WORKROOT / 'Sources'
    os_root = WORKROOT / 'SDK/NextOS'
    search = [sources, os_root / 'ABI/Sources', os_root / 'Contracts/Sources', WORKROOT / 'SDK/Linux']
    if target == 'all':
        base = WORKROOT / 'SDK/Frameworks'
        if not base.is_dir():
            base = Path.home() / 'interception/Projects/Frameworks'
        if not base.is_dir():
            base = Path('/usr/lib/luna/SDK/Frameworks')
        seal = Path(os.environ.get('SEAL_SOURCES', base / 'SEAL/Sources'))
        crypto = Path(os.environ.get('CRYPTOGRAPHY_SOURCES', seal.parent.parent / 'Cryptography/Sources'))
        search.extend((seal, crypto))
    modules, roots = workspace(search)
    done = {}
    active = set()

    def compile_unit(path, name, program=False):
        if name in done:
            return done[name]
        if name in active:
            raise ValueError(f'Cyclic import of {name}')
        active.add(name)
        flags = ['--std=29', '--emit=exe' if program else '--emit=bmi']
        flags.append(f'-fmodule-path={roots.get(name, sources)}')
        if not program:
            flags.append('--bmi-thin')
        dependencies = library_inputs(path)
        units = []
        if program and name in ('sema', 'link', 'lower', 'skarn', 'fit'):
            stdio = WORKROOT / 'SDK/Linux/Stdio.cpp'
            units.append(stdio)
            dependencies.append(WORKROOT / 'SDK/Linux/Luna/IO.ixx')
        for dep in imports(path, name):
            if dep not in modules:
                raise ValueError(f"{path}: unresolved import {dep}")
            output = compile_unit(modules[dep], dep)
            flags.append(f'-fmodule-file={dep}={output}')
            dependencies.append(output)
        directory = root / 'Modules'
        if program:
            group = path.parent.name if name.startswith('test_') else name
            directory = root / {'lower': 'bridge', 'fit': 'skarn'}.get(name, group)
        directory.mkdir(parents=True, exist_ok=True)
        output = directory / (name if program else name + '.bmi')
        compile_cached(name, path, output, flags, dependencies, units)
        done[name] = output
        active.remove(name)
        return output

    for name, path in sorted(modules.items()):
        if roots[name] != sources:
            continue
        if target == 'all' or name.startswith(directories[target] + '.'):
            compile_unit(path, name)
    if target in ("sema", "all"):
        compile_unit(WORKROOT / "Sources/Driver/Semantics/Check.cpp", "sema", True)
    if target in ("bridge", "all"):
        compile_unit(WORKROOT / "Sources/Driver/Bridge/Lower.cpp", "lower", True)
        if test:
            compile_unit(WORKROOT / "Sources/Driver/Luna.cpp", "test_core_driver", True)
    if target in ("skarn", "bridge", "all"):
        compile_unit(WORKROOT / "Sources/Driver/Skarn/Driver.cpp", "skarn", True)
        compile_unit(WORKROOT / "Sources/Driver/Skarn/Fit.cpp", "fit", True)
    if target in ("link", "all") or (test and target == "bridge"):
        compile_unit(WORKROOT / "Sources/Driver/Linker/Driver.cpp", "link", True)
    if test:
        tests = []
        suites = {folder.name.casefold(): folder for folder in (WORKROOT / 'Tests').iterdir()
                  if folder.is_dir()}
        for group in groups:
            if target in (group, 'all'):
                tests.extend(sorted(suites[group].glob('*.cpp')))
        if interop:
            tests.extend(sorted((WORKROOT / 'Tests/interop').glob('*.cpp')))
        for path in tests:
            exe = compile_unit(path, f'test_{path.parent.name}_{path.stem}', True)
            print(f'Testing {path.name}', flush=True)
            subprocess.run([exe], check=True)
