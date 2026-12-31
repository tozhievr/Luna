"""Fit, authenticate, replay and corrupt a frozen allocation decision."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os
import subprocess
import sys

from . import modules, skarn_models as models
from .check_skarn import require
from .check_pgo import cli
from .skarn_cli import invoke


def example():
    code = 'fn @many(%x:i64,%y:i64)->i64{^entry:'
    for j in range(12):
        code += f' %a{j}=xor %x,(iconst.i64 {j+1})'
    for j in range(12):
        code += f' %b{j}=udiv %a{j},%y'
    out = '%b0'
    for j in range(1, 12):
        out = f'(add {out},%b{j})'
    return (code + ' ret ' + out + '}').encode()


def check(root):
    samples, key, model, log, src, profile = [root / n for n in ('data', 'key', 'model', 'log', 'program.skn', 'profile')]
    key.write_bytes(os.urandom(32))
    samples.write_text('0 10 0 0 45 15 1\n' * 20)
    src.write_bytes(example())
    fit = [sys.executable, '-m', 'Tools.skarn_models', samples, '--profile-key', key, '-o', model]
    subprocess.run(fit, check=True)
    snapshot = models.load(model, key.read_bytes(), 'ridge')['snapshot']
    require(snapshot[0] == 20 and 760 <= snapshot[2] <= 768, snapshot)
    options = ['--profile-key', key, '-O3']
    cli('profile', src, '--profile-key', key, '--profile-out', profile, '--args', '100', '3')
    use = [*options, '--snapshot', model, '--profile-use', profile]
    report = cli('explain', src, *use)
    require(b'profile matched' in report and b'snapshot samples 20' in report and b'allocation costs' in report, report)
    cli('opt', src, *use, '--cpu', 'SKL', reject=True)
    obj, result = root / 'ref.o', root / 'replay.o'
    cli('opt', src, *use, '-c', '-o', obj, '--record', log)
    decision = models.load(log, key.read_bytes(), 'allocation')
    require(decision['choice'] in (1, 2), decision)
    model.write_bytes(b'corrupt')
    profile.write_bytes(b'corrupt')
    cli('opt', src, *options, '--snapshot', model, reject=True)
    replay = ['opt', src, *options, '-c', '-o', result, '--replay', log]
    cli(*replay)
    require(obj.read_bytes() == result.read_bytes(), 'replay mismatch')
    cli(*replay, '--cpu', 'SKL', reject=True)
    decision['digest'] = '0' * 64
    models.save(log, key.read_bytes(), 'allocation', decision)
    cli(*replay, reject=True)
    require(obj.read_bytes() == result.read_bytes(), 'divergent replay overwrote output')
    log.write_bytes(b'corrupt')
    cli(*replay, reject=True)
    for choice in (1, 2):
        record = invoke('o', example(), 3, replay=choice, record=True)
        require(record[0] == choice and record[1:5] == b'\x7fELF', 'forced candidate')
    samples.write_text('0 1 0 0 0 0 65536\n')
    require(subprocess.run(fit, capture_output=True).returncode != 0, 'oversized training weight')
    print('Authenticated model, PGO, replay without training data and corruption checks passed')


if __name__ == '__main__':
    modules.build(target='skarn')
    with TemporaryDirectory() as tmp:
        check(Path(tmp))
