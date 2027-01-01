import argparse
import subprocess
import sys
from .config import COMPILER, WORKROOT, build_library, build_dir, compile_cached, library_inputs


def prepare_stack():
    if sys.platform.startswith('linux'):
        # Deep template instantiations can exceed the usual 8 MiB stack.
        import resource
        soft, hard = resource.getrlimit(resource.RLIMIT_STACK)
        stack = 64 * 1024 * 1024
        if soft != resource.RLIM_INFINITY and soft < stack:
            resource.setrlimit(resource.RLIMIT_STACK,
                               (stack if hard == resource.RLIM_INFINITY else min(stack, hard), hard))


def build():
    parser = argparse.ArgumentParser()
    parser.add_argument('--test', action='store_true', help='run Linux x86-64 examples')
    parser.add_argument('--std', type=int, choices=[26, 29])
    parser.add_argument('--target', choices=['nextos', 'stdlib', 'diag', 'lex', 'parse', 'ast', 'sema', 'cg', 'link', 'skarn', 'bridge', 'all'], default='all')
    args = parser.parse_args()
    prepare_stack()
    if args.std is None:
        args.std = 29
    if args.target == 'nextos':
        if args.std != 29:
            parser.error('The NextOS driver requires C++29')
        from .nextos import build_nextos
        build_nextos(args.test)
        return
    if args.std == 26 and args.target == "all":
        args.target = "stdlib"
    if args.target in ('diag', 'lex', 'parse', 'ast', 'sema', 'cg', 'link', 'skarn', 'bridge') and args.std != 29:
        parser.error('Compiler modules require --std 29')
    if args.std == 29 and args.target != 'stdlib':
        from . import modules
        modules.build(args.test, target=args.target, interop=args.target == 'all')
        if args.test and args.target in ('bridge', 'all'):
            from .check_driver import check
            check()
    if args.target in ('diag', 'lex', 'parse', 'ast', 'sema', 'cg', 'link', 'skarn', 'bridge'):
        return
    root = build_dir(args.std)
    root.mkdir(parents=True, exist_ok=True)
    library = build_library(args.std)

    if not args.test:
        return
    revision = f'--std={args.std}'
    mapping = f'-fmodule-file=std={library}'
    print('Checking import std from BMI', flush=True)
    subprocess.run([
        COMPILER, '--target=linux', '--stdlib=none', revision, mapping, '--check',
        '-e', 'import std; static_assert(sizeof(std::uint32_t) == 4);',
    ], check=True)
    for source in sorted((WORKROOT / 'Tests/Stdlib').glob('*.cpp')):
        print(f'Testing {source.name}', flush=True)
        output = root / source.stem
        compile_cached(source.name, source, output, [revision, mapping, '--emit=exe'],
                       [library, *library_inputs(source)])
        subprocess.run([output], check=True)


if __name__ == '__main__':
    try:
        build()
    except (OSError, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
