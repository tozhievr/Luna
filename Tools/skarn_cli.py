"""Command line transport for the Luna-built Skarn driver."""
import argparse
import os
import re
from pathlib import Path
import subprocess
import sys
from .config import skarn_tool
from . import skarn_profiles as profiles, skarn_models as models
from hashlib import sha256


def invoke(mode, source, tier=0, args=(), memory=(), cpu="generic", isa=2, profile=None,
           snapshot=None, replay=0, record=False):
    header = f'{mode}{tier}\n'
    if profile is not None:
        if mode not in ('s', 'g', 'o', 'e', 'a', 'v', 'w', 'd', 'h', 'i', 'u', 'j', 'l'):
            raise ValueError('unsupported profile consumer')
        header = '~' + header + ' '.join(map(str, profiles.checked(profile))) + '\n'
    if snapshot is not None or replay:
        sample, *weights = models.validate(snapshot) if snapshot is not None else (0, 0, 0, 0, 0)
        params = [replay, sample, *(w + 4096 for w in weights)]
        command, _, rest = header.partition('\n')
        header = '@' + command + '\n' + ' '.join(map(str, params)) + '\n' + rest
    if record:
        header = '+' + header
    if cpu != 'generic' or isa != 2:
        if mode.lower() not in ('s', 'e', 'w', 'd', 'o', 'g', 'l', 'j') or isa not in (2, 3, 4):
            raise ValueError('CPU and ISA options require x86_64 opt or explain')
        if not re.fullmatch('[A-Za-z0-9+-]{1,16}', cpu):
            raise ValueError('Invalid CPU identifier')
        name = cpu.upper() if cpu.lower() != 'generic' else 'generic'
        header = f'!{isa}{name}\n' + header
    if mode in ('r', 'f', 'k') or mode.isupper():
        header += ' '.join(map(str, (len(args), *args, len(memory), *memory))) + '\n'
    result = subprocess.run([skarn_tool('skarn/skarn')], input=header.encode() + source,
                            capture_output=True, timeout=15)
    if result.returncode == 66:
        raise ValueError(f'Unknown uops.info CPU: {cpu}')
    if result.returncode:
        raise RuntimeError(f'Skarn exit {result.returncode}: {(result.stdout + result.stderr)[:300].decode(errors="replace")}')
    return result.stdout


def expression(source, params, signed=True):
    if (len(params) > 16 or len(set(params)) != len(params)
            or any(not re.fullmatch('[a-zA-Z_][a-zA-Z_0-9]*', p) for p in params)):
        raise ValueError('Expected up to sixteen distinct parameter names')
    header = ('s' if signed else 'u') + ''.join(p + ',' for p in params) + '\n'
    result = subprocess.run([skarn_tool('bridge/lower')], input=header.encode() + source,
                            capture_output=True, timeout=15)
    if result.returncode:
        errors = {1: 'Invalid input or expression too large', 2: 'Could not resolve syntax',
                  3: 'Unknown parameter or unsupported expression', 4: 'Invalid TIR', 5: 'Output too large'}
        raise RuntimeError(errors.get(result.returncode, f'Bridge exit {result.returncode}'))
    return result.stdout


def assemble(target, assembly):
    if target == 'x86_64':
        command = ['as', '--64', '-o']
        # GNU as requires a seekable destination on some systems.
        from tempfile import TemporaryDirectory
        with TemporaryDirectory() as tmp:
            path = Path(tmp) / 'code.o'
            subprocess.run([*command, path], input=assembly, check=True, timeout=15)
            return path.read_bytes()
    triples = {'aarch64': 'aarch64-linux', 'riscv64': 'riscv64-linux',
               'x86_64-windows': 'x86_64-pc-windows-msvc'}
    flags = ['-mattr=+m'] if target == 'riscv64' else []
    return subprocess.check_output([os.environ.get('LLVM_MC', '/usr/bin/llvm-mc'),
                                    '-triple=' + triples[target], *flags, '-filetype=obj', '-o', '-'],
                                   input=assembly, timeout=15)


def main():
    cli = argparse.ArgumentParser()
    cli.add_argument('command', choices=('run', 'opt', 'print', 'profile', 'explain', 'witness'))
    cli.add_argument('source', type=Path)
    cli.add_argument('--target', choices=('x86_64', 'x86_64-windows', 'aarch64', 'riscv64'), default='x86_64')
    cli.add_argument('--cpu', default='generic', help='uops.info tuning ID, e.g. SKL, ADL-P, ZEN4')
    cli.add_argument('--march', choices=('x86-64-v2', 'x86-64-v3', 'x86-64-v4'), default='x86-64-v2')
    output = cli.add_mutually_exclusive_group()
    output.add_argument('-c', action='store_true', help='assemble an ELF or COFF object')
    output.add_argument('-S', action='store_true', help='emit assembly for opt')
    cli.add_argument('--system-as', action='store_true', help='use the system assembler for -c')
    cli.add_argument('-O', type=int, choices=range(4), default=0)
    cli.add_argument('--snapshot', type=Path, help='authenticated frozen cost model')
    journal = cli.add_mutually_exclusive_group()
    journal.add_argument('--record', type=Path, help='save reproducible allocation decision')
    journal.add_argument('--replay', type=Path, help='replay decision without the cost model')
    cli.add_argument('--instrument', action='store_true', help='emit native x86-64 edge counters')
    cli.add_argument('--profile-key', type=Path, help='32-byte authentication key')
    cli.add_argument('--profile-out', type=Path, help='save a frozen profile')
    cli.add_argument('--profile-use', action='append', type=Path, default=[], help='merge a frozen profile')
    cli.add_argument('--counters', type=Path, help='import a trusted native counter dump')
    cli.add_argument('--train', action='store_true', help='collect a local interpreter profile before lowering')
    cli.add_argument('--params', nargs='*', help='parse C++ expression with these i64 parameters')
    cli.add_argument('--unsigned', action='store_true', help='use unsigned arithmetic for expressions')
    cli.add_argument('--args', nargs='*', type=int, default=[])
    cli.add_argument('--memory', nargs='*', type=int, default=[])
    cli.add_argument('-o', type=Path)
    options = cli.parse_args()
    modes = dict(witness='q', run='r', print='p', profile='f',
                 opt={'x86_64':'s', 'aarch64':'a', 'riscv64':'v', 'x86_64-windows':'w'}[options.target],
                 explain={'x86_64':'e', 'aarch64':'h', 'riscv64':'i', 'x86_64-windows':'d'}[options.target])
    if options.c and (options.command != 'opt' or not options.o):
        cli.error('-c requires opt and an output path (-o)')
    if options.S and options.command != 'opt':
        cli.error('-S requires opt')
    mode = modes[options.command]
    if options.system_as and not options.c:
        cli.error('--system-as requires -c')
    if options.c and mode == 's' and options.march == 'x86-64-v2' and not options.system_as:
        mode = 'o'
    if options.instrument:
        if mode != 'o':
            cli.error('--instrument requires opt -c for x86_64 with x86-64-v2 and the native encoder')
        mode = 'g'
    if options.profile_out or options.counters:
        if mode != 'f' or not options.profile_out or options.o:
            cli.error('use profile --profile-out FILE to collect counters')
        if options.counters and (options.args or options.memory):
            cli.error('--counters does not take interpreter inputs')
    if options.profile_use:
        if options.train or options.command not in ('opt', 'explain') or options.O < 2:
            cli.error('--profile-use requires opt or explain at -O2 or -O3 without --train')
    policy = options.snapshot or options.record or options.replay
    if policy and (options.command not in ('opt', 'explain') or options.O < 2 or options.train):
        cli.error('policy options require opt or explain with -O2 or -O3 and no --train')
    if (options.record or options.replay) and options.command != 'opt':
        cli.error('decision logs apply to opt')
    if options.replay and (options.snapshot or options.profile_use):
        cli.error('--replay uses the recorded decision and counters')
    if options.profile_key and not (options.profile_out or options.profile_use or policy):
        cli.error('--profile-key requires a profile, snapshot or decision log')
    inputs = [options.source, options.profile_key, options.snapshot, options.replay, *options.profile_use]
    outputs = [p.resolve() for p in (options.o, options.record) if p]
    if len(set(outputs)) != len(outputs) or set(outputs).intersection(p.resolve() for p in inputs if p):
        cli.error('outputs must be distinct from each other and from inputs')
    if options.train:
        if options.command not in ('opt', 'explain') or options.O < 2:
            cli.error('--train requires opt or explain with -O2 or -O3')
        mode = mode.upper()
    try:
        source = options.source.read_bytes()
        if options.params is not None:
            source = expression(source, options.params, not options.unsigned)
        frozen = None
        snapshot = None
        choice = 0
        if options.profile_out or options.profile_use or policy:
            key = profiles.profile_key(options.profile_key)
            canonical = invoke('p', source)
            if options.profile_out:
                path = options.profile_out.resolve()
                if any(p and path == p.resolve() for p in (options.profile_key, options.counters, options.source)):
                    raise ValueError('profile output must be distinct from inputs')
                if options.counters:
                    words = profiles.decode(profiles.bounded(options.counters, profiles.MAX_BYTES))
                else:
                    sample = invoke('k', source, args=options.args, memory=options.memory)
                    words = profiles.checked(tuple(map(int, sample.split())))
                invoke('u', source, profile=words)
                profiles.save(path, key, canonical, words)
                return
            if options.profile_use:
                frozen = profiles.merge(profiles.load(p, key, canonical) for p in options.profile_use)
            if policy:
                context = models.context(options, canonical, mode)
            if options.snapshot:
                model = models.load(options.snapshot, key, 'ridge')
                if model.get('target') != models.target(options):
                    raise ValueError('snapshot target mismatch')
                snapshot = models.validate(model.get('snapshot'))
            if options.replay:
                choice, frozen, expected = models.replay(options.replay, key, context)
        data = invoke(mode, source, options.O, options.args, options.memory, options.cpu, int(options.march[-1]),
                      frozen, snapshot, choice, bool(options.record or options.replay))
        if options.record or options.replay:
            decision, data = data[0], data[1:]
        if options.c and mode.lower() not in ('o', 'g'):
            data = assemble(options.target, data)
        if options.record:
            model_id = sha256(models.encode(snapshot)).hexdigest() if snapshot else None
            models.save(options.record, key, 'allocation',
                        dict(context=context, choice=decision, counters=frozen, model=model_id,
                             digest=sha256(data).hexdigest()))
        if options.replay and (choice != decision or sha256(data).hexdigest() != expected):
            raise ValueError('replay diverged from recorded output')
        if options.o:
            options.o.write_bytes(data)
        else:
            sys.stdout.buffer.write(data)
    except (ValueError, OSError, RuntimeError, subprocess.SubprocessError) as error:
        cli.error(str(error))


if __name__ == '__main__':
    main()
