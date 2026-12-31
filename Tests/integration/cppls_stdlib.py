"""Open real modules in one server session, including an incomplete edit."""
import json
from pathlib import Path
import subprocess
import sys

server, worker, root = [Path(arg).resolve() for arg in sys.argv[1:]]
process = subprocess.Popen([server, '--worker=' + str(worker), '--stdlib-dir=' + str(root), '--lint'],
                           stdin=subprocess.PIPE, stdout=subprocess.PIPE)


def send(method, params, seq=None):
    msg = dict(jsonrpc='2.0', method=method, params=params)
    if seq is not None:
        msg['id'] = seq
    data = json.dumps(msg).encode()
    process.stdin.write(f'Content-Length: {len(data)}\r\n\r\n'.encode() + data)
    process.stdin.flush()
    if seq is None:
        return
    while True:
        line = process.stdout.readline()
        if not line:
            raise RuntimeError('server exited')
        size = int(line.split(b':')[1])
        while process.stdout.readline() not in (b'\r\n', b'\n', b''):
            pass
        response = json.loads(process.stdout.read(size))
        if response.get('id') == seq:
            assert 'result' in response, response
            return response['result']


try:
    send('initialize', dict(rootUri=root.as_uri(),
                            capabilities={'textDocument': {'diagnostic': {}}}), 1)
    send('initialized', {})
    for seq, name in enumerate(['std.ixx', 'std/collections/sequence.ixx', 'std/io.ixx',
                                'std/ranges.ixx', 'std/algorithm.ixx', 'std/types.ixx'], 2):
        path = root / name
        uri = path.as_uri()
        text = path.read_text()
        if seq == 3:
            text += '\n/*'
        send('textDocument/didOpen', dict(textDocument=dict(uri=uri, version=1,
                                                            languageId='cpp', text=text)))
        report = send('textDocument/diagnostic', dict(textDocument=dict(uri=uri)), seq)
        codes = [item.get('code') for item in report['items']]
        print(name, codes)
        assert 'bad_alloc' not in str(report) and 'out of memory' not in str(report)
        if seq == 3:
            assert 'analysis.limited' in codes and 'LGT-0001000C' in codes, report
        if name == 'std/types.ixx':
            assert not codes, report
    status = send('cpp/status', {}, 10)
    print(status)
    assert status['workers'] <= 2 and status['workerRestarts'] == status['workerKills'] == 0
    send('shutdown', None, 11)
    send('exit', None)
    assert process.wait(timeout=5) == 0
finally:
    if process.poll() is None:
        process.kill()
        process.wait()
