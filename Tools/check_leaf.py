"""Compare Linux ELF functions against Clang for all Native optimization levels."""
from pathlib import Path
from random import Random
import subprocess
import argparse
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]


def programs():
    rng = Random(123)
    expressions = ['(p*33+q)^p', 'q*65+p', 'p*129+p', 'p*p*5+p*19+q', 'p * 17 + q', 'q * 31 - p', '(p << 19) | (p >> 45)', 'p > q ? p : q',
                   '(p - q) * (p - q)', '(p * 13 + 27) * 5', 'p & 65535', 'p >> 61',
                   'p + (q * (p + (q ^ (p - (q * 9)))))', 'p / (q | 1)']
    expressions.extend(['((p+q)*7+13)*9-q', 'q*17+p*124+71', 'p*7-q*31+8', '(p+q)*(q+p)',
                        '((q-p)*(q-p))^((p+q)*(p+q))', 'p-(q-(p+q))', 'q-(p-(q^p))',
                        '(p&255)|(q&65280)', '(p^q)*98765', '(p&255)-(q&255)'])
    for _ in range(64):
        terms = [rng.choice(['p', 'q']) for _ in range(16)]
        while len(terms) > 1:
            terms = [f"({a} {rng.choice('+-*&|^')} {b})" for a, b in zip(terms[::2], terms[1::2])]
        expressions.append(terms[0])
    for _ in range(48):
        value = rng.choice(['p', 'q'])
        for _ in range(rng.randint(2, 9)):
            rhs = rng.choice(['p', 'q', '3', '9', '15', '65', '129', '65535', '(p+q)', '(p^q)'])
            value = f"({value} {rng.choice('+-*&|^')} {rhs})"
        expressions.append(value)
    for i, value in enumerate(expressions):
        yield f'F{i}', 'unsigned long p, unsigned long q', 'return ' + value + ';', False
    for i, update in enumerate(['v += b[j];', 'v += b[j] * b[j+1];', 'if(b[j]&1) v += b[j];',
                                'if(b[j]>v) v=b[j];', 'v=(v^b[j])*17;', 'v=(v^b[j])*29;',
                                'if(b[j]&2) v+=b[j];', 'v+=b[j]; v+=3;', 'if(b[j]) continue; v+=1;',
                                'if(b[j]&1) v+=b[j]; else v+=2;']):
        body = 'unsigned long v=0;for(long j=0;j<count;j++){' + update + '}return v;'
        yield f'A{i}', 'unsigned long* b,long count', body, True
    yield ('Access', 'const volatile unsigned long* b,long count',
           'unsigned long v=0;for(long j=0;j<count;j++){if(b[j]>v)v=b[j];}return v;', True)
    yield ('AccessSum', 'const volatile unsigned long* b,long count',
           'unsigned long v=0;for(long j=0;j<count;j++){v+=b[j];}return v;', True)


def check(tmp, flags):
    source, reference, runner, obj, exe = [tmp / n for n in ('test.cpp', 'ref.o', 'runner.cpp', 'test.o', 'test')]
    functions = list(programs())
    source.write_text(''.join(f'extern "C" unsigned long {name}({params}){{{body}}}\n'
                              for name, params, body, _ in functions))
    reference_source = source.read_text().replace('unsigned long F', 'unsigned long RefF').replace(
        'unsigned long A', 'unsigned long RefA')
    subprocess.run(['clang++', '-O0', '-c', '-x', 'c++', '-', '-o', reference],
                   input=reference_source.encode(), check=True)
    declarations = []
    checks = []
    for name, params, _, array in functions:
        declarations.append(f'extern "C" unsigned long {name}({params}), Ref{name}({params});')
        args = 'data + (i % 3), (i % 257) - 3' if array else 'p, q'
        checks.append(f'if ({name}({args}) != Ref{name}({args})) return {len(checks) + 1};')
    runner.write_text('\n'.join(declarations) + '''
int main(){
    unsigned long data[260], p=1, q=0;
    for(auto& x:data) x=(p=p*6364136223846793005ul+1);
    for(long i=0;i<4096;i++){
        p=p*6364136223846793005ul+1;
        q=(p>>7)^(p<<5);
''' + '\n'.join(checks) + '}}')
    for level in range(4):
        result = subprocess.run([ROOT / 'build/luna', f'-O{level}', *flags], input=source.read_bytes(),
                                stdout=subprocess.PIPE, check=True, timeout=15)
        obj.write_bytes(result.stdout)
        asm = subprocess.check_output(['llvm-objdump', '-d', obj], text=True)
        if flags:
            maximum = asm.split('<A3>:', 1)[1].split('\n\n', 1)[0]
            assert ('pcmpgtq' in maximum) == (level >= 2 and flags[0] != '-march=x86-64')
            assert ('vpmaxuq' in maximum) == (level >= 2 and flags[0] == '-march=x86-64-v4')
        for symbol in ('Access', 'AccessSum'):
            code = asm.split(f'<{symbol}>:', 1)[1].split('\n\n', 1)[0]
            assert 'xmm' not in code and 'ymm' not in code and 'zmm' not in code
            assert 'cmov' not in code and '(%rdi,%rcx,8)' not in code
        subprocess.run(['clang++', '-no-pie', '-Wl,-z,noexecstack', runner, obj, reference, '-o', exe], check=True)
        status = subprocess.run([exe], timeout=10).returncode
        if status:
            raise AssertionError((level, functions[status - 1] if 0 < status <= len(functions) else status))
        print(f'O{level}: {len(functions)} functions passed')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--arch', choices=['x86-64', 'x86-64-v2', 'x86-64-v3', 'x86-64-v4'])
    arch = parser.parse_args().arch
    with TemporaryDirectory() as directory:
        check(Path(directory), [f'-march={arch}'] if arch else [])
