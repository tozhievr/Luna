"""Build a Native stream driver and an independent C++23 build of its sources."""
from argparse import ArgumentParser
import os
from pathlib import Path
import subprocess

from . import modules
from .config import WORKROOT, build_dir, compile_cached, library_inputs
from .host import assemble


def build_driver(target, driver, interface, compare):
    cli = ArgumentParser(description=__doc__)
    cli.add_argument('--reference-build', type=Path,
                     help='compare with an explicitly selected external CMake build')
    args = cli.parse_args()
    modules.build(target=target)
    root = build_dir(29) / target
    root.mkdir(exist_ok=True)
    source = WORKROOT / 'Sources/Driver' / driver / 'Stream.cpp'
    if args.reference_build:
        compare(root, args.reference_build.resolve())
    else:
        unit = root / 'reference.cpp'
        unit.write_text(assemble(source))
        subprocess.run([os.getenv('CXX', 'c++'), '-O2', '-std=c++23', unit,
                        '-o', root / 'reference'], check=True)
    bmi = root.parent / 'Modules' / (interface + '.bmi')
    flags = ['--std=29', '--emit=exe', f'-fmodule-file={interface}={bmi}']
    service = WORKROOT / 'SDK/Linux/Stdio.cpp'
    deps = [bmi, WORKROOT / 'SDK/Linux/Luna/IO.ixx', *library_inputs(source)]
    compile_cached(target + '_stream', source, root / 'stream', flags, deps, [service])
    return root
