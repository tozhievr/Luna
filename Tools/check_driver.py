"""Exercise the native frontend, Skarn and the x86-64 object writer together."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from .config import build_dir


def check():
    compiler = build_dir(29) / 'Driver/test_core_driver'

    def run(source, status=0, mode='--emit=obj'):
        result = subprocess.run([compiler, mode], input=source, capture_output=True, timeout=10)
        if result.returncode != status or (status and (result.stdout or not result.stderr)):
            raise AssertionError((source[:80], result.returncode, result.stderr[:512]))
        return result.stdout

    with TemporaryDirectory() as tmp:
        root = Path(tmp)
        unit = root / 'Example.cpp'
        unit.write_text('long Scale(long x, long y) { return (x + 3) * y; }')
        subprocess.run([compiler, '--check', unit], check=True, timeout=10)
        code = subprocess.check_output([compiler, '--emit=obj', unit], timeout=10)
        if not code.startswith(b'\x7fELF') or code != run(unit.read_bytes()):
            raise AssertionError('file and stdin compilation disagree')
        module = root / 'Dependency.ixx'
        module.write_bytes(b'export int F(int n){return n;}'.ljust(65536))
        project = root / 'Project.cpp'
        project.write_bytes(b'import Dependency;int main(){return F(42);}'.ljust(65536))
        subprocess.run([compiler, '--check', project], check=True, timeout=10)
        project.write_text('import Dependency;int F(int n){return n;}int main(){return F(42);}')
        rejected = subprocess.run([compiler, '--check', project], capture_output=True, timeout=10)
        if rejected.returncode != 1 or b'Redefinition of F' not in rejected.stderr or rejected.stdout:
            raise AssertionError(('duplicate imported definition', rejected))
        module.write_text('export template<class T> T Twice(T x){return Missing;}')
        project.write_text('import Dependency;int main(){return 42;}')
        subprocess.run([compiler, '--check', project], check=True, timeout=10)
        project.write_text('import Dependency;int main(){return Twice(21);}')
        error = subprocess.run([compiler, '--check', project], capture_output=True, timeout=10)
        if error.returncode != 1 or b'Dependency.ixx:1:' not in error.stderr:
            raise AssertionError(('template definition site', error))
        module.write_text('export template<class T>struct Box{T value;};')
        project.write_text('import Dependency;int main(){Box<int> b{42};return b.value;}')
        subprocess.run([compiler, '--check', project], check=True, timeout=10)
        objects = []
        for name, data in [('Scale', code),
                           ('Mask', run(b'unsigned long Mask(unsigned long x){return x & 255;}')),
                           ('Zero', run(b'long Zero(){return 0;}'))]:
            path = root / (name + '.o')
            path.write_bytes(data)
            objects.append(path)
        # Run the emitted instructions with the host ABI. No C++ compiler
        # participates in the test after the recode driver has been built.
        entry = root / 'entry.o'
        subprocess.run(['as', '--64', '-o', entry], check=True, input=b"""
            .text
            .globl _start
        _start:
            mov $4, %edi
            mov $6, %esi
            call Scale
            cmp $42, %rax
            jne fail
            mov $-1, %rdi
            call Mask
            cmp $255, %rax
            jne fail
            call Zero
            test %rax, %rax
            jne fail
            xor %edi, %edi
            jmp exit
        fail:
            mov $1, %edi
        exit:
            mov $60, %eax
            syscall
            .section .note.GNU-stack,"",@progbits
        """)
        binary = root / 'example'
        from .link_cli import link, run as run_link
        run_link(link([entry, *objects], binary, clean=True))
        subprocess.run([binary], check=True, timeout=5)
        unit.write_text('long Bad(){return missing;}')
        result = subprocess.run([compiler, '--emit=obj', unit], capture_output=True, timeout=10)
        if result.returncode != 1 or result.stdout or bytes(unit) not in result.stderr:
            raise AssertionError('expected a diagnostic with source path and no object')
        run(b'long Bad(){return missing;}', 1)
        run(b'int Good(int x){return x;}', mode='--check')
        run(b'int Good(int x){return x;}', 2)
        run(b'long F(long x){return x / 3;}', 2)
        run(b'long F(long x){return x;} long G(){return 1;}', 2)
        run(b'long F(){return 1;}'.ljust(65536))
        run(b' ' * 65537, 3)
    from .check_vela import check_program
    check_program(compiler)
    print('Native compiler driver checks passed')


if __name__ == '__main__':
    check()
