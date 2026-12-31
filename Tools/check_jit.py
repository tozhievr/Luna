"""Exercise real tier transitions and recovery from a failed shadow check."""
from unittest.mock import patch

from . import modules
from .check_skarn import require
from .config import WORKROOT
from .skarn_cli import invoke
from .skarn_jit import Session, execute
from .skarn_profiles import merge


def check():
    modules.build(True, target='skarn')
    fixture = WORKROOT / 'Tests/skarn'
    paths = (fixture / 'paths.skn').read_bytes()
    inputs = [(0, 17), (7, 13), (1, 16), (2, 3), (1 << 63, 7)] * 280
    expected = [x if x + y == 17 else x ^ y for x, y in inputs]
    with Session(paths, validate=True) as session:
        output = session.run(inputs[:7]) + session.run(inputs[7:65]) + session.run(inputs[65:])
        require(output == expected and session.transitions == [(0, 0), (8, 1), (64, 2), (256, 3)], session.transitions)
        require(session.counts[2] == 256 and session.counts[3] == 103, session.counts)

    for base, candidate, decision, trials in [(200, 100, 1, 24), (100, 200, 2, 24), (100, 100, 2, 512)]:
        data = ('512 ' + f'{base} {candidate} ' * 512).encode()
        require(tuple(map(int, invoke('b', data).split())) == (decision, trials), 'sequential gate')
    with Session(paths, validate=True, canary=True) as session:
        output = session.run(inputs * 7)
        require(output == expected * 7 and not session.interpreting, 'paired evaluation')
        require(session.transitions[3] == (256, 'canary') and session.trial is None, session.transitions)
        require(0 < session.trials <= 512 and session.transitions[4][1] in (3, 'rollback'), session.transitions)
    with Session(paths, canary=True) as session, patch('Tools.skarn_jit.Canary.run', side_effect=RuntimeError):
        require(session.run(inputs[:300]) == expected[:300] and session.interpreting, 'failed canary')
    for decision in (1, 2):
        with Session(paths, canary=True) as session:
            session.run(inputs[:256])
            with patch('Tools.skarn_jit.Canary.run', return_value=(expected[256:640], decision, 24)):
                require(session.run(inputs[256:640]) == expected[256:640], 'forced decision')
            require(session.tier == (3 if decision == 1 else 2), 'version not installed')
            require(session.run(inputs[640:]) == expected[640:] and session.counts[2] == 256, 'after trial')

    def wrong(*args):
        values, counters = execute(*args)
        values[0] ^= 1
        return values, counters

    with Session(paths) as session, patch('Tools.skarn_jit.execute', wrong):
        require(session.run(inputs[:31]) == expected[:31], 'batch rollback')
        require(session.interpreting and session.run(inputs[31:39]) == expected[31:39], 'deopt state')
    for source, strategy in [
        ((fixture / 'beam.skn').read_bytes(), b'beam windows 1'),
        ((fixture / 'exact.skn').read_bytes(), b'exact windows 1'),
    ]:
        one = tuple(map(int, invoke('k', source, args=(2, 7)).split()))
        hot = merge([one] * 10)
        report = invoke('e', source, 3, profile=hot)
        require(b'improved 1' in report and strategy in report and strategy not in invoke('e', source, 2, profile=hot), report)
        with Session(source, validate=True) as session:
            session.run(inputs[:300])
            require(not session.interpreting and session.tier == 3, 'JIT candidate differed')
    print('JIT T0-T3, paired promotion, rollback and hot schedule search passed')


if __name__ == '__main__':
    check()
