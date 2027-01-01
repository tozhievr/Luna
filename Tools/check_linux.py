"""End-to-end tests for the standalone Linux compiler. No toolchain in PATH."""
from hashlib import sha256
from pathlib import Path
import shutil
from struct import unpack_from
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]


def execute(cwd, *argv, status=0, data=b''):
    result = subprocess.run(argv, cwd=cwd, input=data, capture_output=True,
                            env={'PATH': '/nonexistent'}, timeout=20)
    if result.returncode != status:
        raise AssertionError((argv, result.returncode, result.stderr[:500]))
    return result


def check_image(path):
    raw = path.read_bytes()
    assert raw[:7] == b'\x7fELF\x02\x01\x01'
    assert unpack_from('<HH', raw, 16) == (2, 62)
    entry, table = unpack_from('<QQ', raw, 24)
    stride, count = unpack_from('<HH', raw, 54)
    stack = False
    executable = False
    for i in range(count):
        kind, flags, offset, address, _, size, span, alignment = unpack_from(
            '<IIQQQQQQ', raw, table + i * stride)
        assert kind not in (2, 3), 'unexpected dynamic loader'
        if kind == 1:
            assert flags in (4, 5, 6) and size <= span and offset + size <= len(raw)
            assert offset % alignment == address % alignment
            if address <= entry < address + size and flags == 5:
                executable = True
        if kind == 0x6474e551:
            stack = flags == 6
    assert stack and executable


def check_darwin(root, compiler):
    # Darwin returns positive errno with CF set. Check the entire return
    # sequence on Linux too, before distributing a cross-built compiler.
    source = ROOT / 'Tests/Integration/Darwin.cpp'
    image = root / 'darwin'
    for level in range(4):
        execute(root, compiler, '--target=macos', f'-O{level}', source, '-o', image)
        raw = image.read_bytes()
        assert raw.startswith(b'\xcf\xfa\xed\xfe')
        for number in (4, 6):
            call = b'\xb8' + (0x2000000 + number).to_bytes(4, 'little') + b'\x0f\x05'
            assert raw.count(call) == 1
            start = raw.index(call) + len(call)
            # jnc +3, neg rax, ret
            assert raw[start:start + 6] == b'\x73\x03\x48\xf7\xd8\xc3', (level, number)


def check(root):
    for name in ('Sources/Native', 'Sources/Driver/Linux', 'SDK/Linux', 'Examples/Linux'):
        shutil.copytree(ROOT / name, root / name)
    (root / 'Sources/Lexer').mkdir()
    for name in ('Names.ixx', 'UnicodeData.ixx', 'UnicodeCore.ixx'):
        shutil.copy2(ROOT / 'Sources/Lexer' / name, root / 'Sources/Lexer')
    for name in ('SDK/NextOS/ABI/Sources', 'SDK/NextOS/Contracts/Sources'):
        shutil.copytree(ROOT / name, root / name)
    compiler = root / 'luna'
    shutil.copy2(ROOT / 'build/luna', compiler)
    check_image(compiler)
    check_darwin(root, compiler)
    version = (ROOT / 'VERSION').read_text().strip()
    info = execute(root, compiler, '--version')
    assert info.stdout + info.stderr == f'Luna Native {version} / Linux x86-64 / ELF64\n'.encode()
    for stage in ('one', 'two', 'three'):
        execute(root, compiler, '-march=x86-64', '-I', 'Sources', '-I', 'SDK/NextOS/ABI/Sources',
                '-I', 'SDK/NextOS/Contracts/Sources', 'Sources/Driver/Linux/Main.cpp', '-o', stage)
        compiler = root / stage
        check_image(compiler)
        assert compiler.read_bytes() == (root / 'luna').read_bytes(), stage
    print('Self-host fixed point:', sha256(compiler.read_bytes()).hexdigest())

    def compile_source(*args, **kwargs):
        return execute(root, compiler, *args, **kwargs)

    # Disassemble isolated fixed-size assignments when a decoder is
    # available. Compilation still runs with an empty search path.
    decoder = shutil.which('objdump') or shutil.which('llvm-objdump')
    if decoder:
        for size in (1, 7, 8, 15, 16, 31, 32, 33, 64, 65):
            source = (f'struct R{{char bytes[{size}];}};'
                      'extern "C" void copy(R* to, R* from){*to=*from;}')
            for level in range(4):
                compile_source(f'-O{level}', '-march=x86-64', '-c', '-e', source, '-o', 'copy.o')
                asm = execute(root, decoder, '-d', 'copy.o').stdout
                limit = 64 if level == 3 else 32
                assert (b'rep' in asm and b'movsb' in asm) == (level == 0 or size > limit), asm
                assert (b'movdqu' in asm) == (level >= 2 and 16 <= size <= limit), asm
                assert b'mfence' not in asm

    for folder, value in [('first', 42), ('second', 11)]:
        directory = root / folder / 'Test'
        directory.mkdir(parents=True)
        (directory / 'Answer.ixx').write_text(
            f'export module Test.Answer; export int Answer(){{return {value};}}')
    (root / 'Query.cpp').write_text('import Test.Answer; int main(){return Answer();}')
    for first, second, expected in [('first', 'second', 42), ('second', 'first', 11)]:
        compile_source('-I', 'missing', '-I', first, '-I', second, 'Query.cpp', '-o', 'query')
        execute(root, './query', status=expected)
    (root / 'first/Test/Answer.ixx').write_text('export module Test.Other;')
    error = compile_source('-I', 'first', '-I', 'second', 'Query.cpp', status=1)
    assert b'module name does not match import path' in error.stderr

    # The declared name is independent of source spelling and input order.
    (root / 'first/Part.cppm').write_text(
        'export module product.math:ops; export int add(int x){return x+2;}')
    (root / 'second/API.cppm').write_text(
        'module; export module product.math; export import :ops;')
    (root / 'Details.cppm').write_text(
        'export module product.detail; export int n(); module :private; '
        'int secret(){return 40;} int n(){return secret();}')
    (root / 'User.cpp').write_text(
        'import product.detail; import product.math; int main(){return add(n());}')
    inputs = ['User.cpp', 'first/Part.cppm', 'second/API.cppm', 'Details.cppm']
    for order in (inputs, reversed(inputs)):
        compile_source(*order, '-o', 'modules')
        execute(root, './modules', status=42)
    compile_source('--emit=bmi', 'Details.cppm')
    assert (root / 'Details.bmi').is_file()
    (root / 'Other.cpp').write_text('import product.detail; int main(){return n()+2;}')
    compile_source('-fmodule-file=product.detail=Details.bmi', 'Other.cpp', '-o', 'private')
    execute(root, './private', status=42)
    (root / 'Sizes.cppm').write_text(
        'export module sizes;\nimport std.scalar;\n'
        'export std::size_t bytes(){return sizeof(int);}')
    (root / 'Other.cpp').write_text('import sizes; int main(){return bytes();}')
    sdk = f'--stdlib-dir={ROOT / "SDK/Luna"}'
    compile_source(sdk, 'Other.cpp', 'Sizes.cppm', '-o', 'sizes')
    execute(root, './sizes', status=4)
    compile_source(sdk, '--emit=bmi', 'Sizes.cppm')
    compile_source('--stdlib=none', '-fmodule-file=sizes=Sizes.bmi', 'Other.cpp', '-o', 'packed')
    execute(root, './packed', status=4)
    compile_source('--stdlib=none', '--check', 'Sizes.cppm', status=1)
    (root / 'Other.cpp').write_text('import sizes; std::size_t hidden;')
    compile_source(sdk, '--check', 'Sizes.cppm', 'Other.cpp', status=1)

    (root / 'Friend.cppm').write_text(
        'export module model; export struct Item{private: int n=42; '
        'friend int read(Item x){return x.n;}};')
    (root / 'Other.cpp').write_text('import model; int main(){return read(Item{});}')
    compile_source('Friend.cppm', 'Other.cpp', '-o', 'friend')
    execute(root, './friend', status=42)
    (root / 'Other.cpp').write_text('import product.detail; int main(){return secret();}')
    compile_source('Details.cppm', 'Other.cpp', status=1)
    compile_source('Details.cppm', 'Details.cppm', 'Other.cpp', status=1)
    compile_source('--emit=bmi', 'Details.cppm', '-o', 'Details.cppm', status=1)
    assert (root / 'Details.cppm').read_text().startswith('export module')
    for source in ['module; int main(){}', 'export module trial; module :private; export int n;',
                   'export module trial:part; module :private;', 'import :ops;',
                   'export module trial; module :private; module :private;']:
        (root / 'BadModule.cpp').write_text(source)
        compile_source('--check', 'BadModule.cpp', status=1)

    (root / 'Base.ixx').write_text('''export namespace base {
        int Sum(int x, int y){return x+y;}
        int Sum(int x){return x;}
    }''')
    (root / 'Public.ixx').write_text('import Base; export namespace api {using base::Sum;}')
    (root / 'Overload.cpp').write_text('import Public; int main(){return api::Sum(20,api::Sum(22));}')
    compile_source('Overload.cpp', '-o', 'overload')
    execute(root, './overload', status=42)

    # The inputs can arrive in either order. Default arguments remain local
    # to the declaration, whereas the storage for inline entities is shared.
    shared = '''
inline int value=6;
inline int& counter(){static int n=10;return n;}
'''
    (root / 'Caller.cpp').write_text(shared + '''
static int helper(){return 1;}
extern int offset;
namespace math { extern int sum(int value=5); extern "C++" int sum(int,int); }
int* address();
void bump();
int main(){
    bump();
    if (address()!=&value || counter()!=11) return 1;
    return helper()+math::sum()+math::sum(2,3)+offset+counter()+value;
}''')
    (root / 'Callee.cpp').write_text(shared + '''
static int helper(){return 7;}
int offset=7;
namespace math { int sum(int x){return x+helper();} int sum(int a,int b){return a+b;} }
int* address(){return &value;}
void bump(){++counter();}''')
    for pair in [('Caller.cpp', 'Callee.cpp'), ('Callee.cpp', 'Caller.cpp')]:
        compile_source(*pair, '-o', 'linked')
        execute(root, './linked', status=42)

    (root / 'TemplateUse.cpp').write_text('''
template<class T> T twice(T);
template<int I> int number();
extern template int twice<int>(int);
extern template int number<1>();
extern template int number<2>();
int main(){return twice(19)+2*number<1>()+number<2>();}''')
    (root / 'TemplateBody.cpp').write_text('''
template<class U> U twice(U x){return x+x;}
template<int N> int number(){return N;}
template int twice(int);
template int number<2>();
template int number<1>();''')
    compile_source('TemplateUse.cpp', status=1)
    compile_source('TemplateUse.cpp', 'TemplateBody.cpp', '-o', 'instantiated')
    execute(root, './instantiated', status=42)

    for first, second in [
        ('int main(){return 0;}', 'int main(int,char**){return 1;}'),
        ('int f(){return 1;} int main(){return f();}', 'int f(){return 2;}'),
        ('int f(); int main(){return f();}', 'long f(){return 2;}'),
        ('int x; int main(){return x;}', 'int x;'),
        ('extern int x; int main(){return x;}', 'static int x=1;'),
        ('int main(){return f();}', 'int f(){return 1;}'),
    ]:
        (root / 'First.cpp').write_text(first)
        (root / 'Second.cpp').write_text(second)
        compile_source('First.cpp', 'Second.cpp', status=1)

    (root / 'DefaultArrays.cpp').write_text('''
int created;
int destroyed;
struct Slot { int value = 7; };
struct Guard {
    int index;
    Guard() : index(++created) {}
    ~Guard(){ destroyed = destroyed * 10 + index; }
};
int main()
{
    Slot slots[2][3];
    if (slots[0][0].value != 7 || slots[1][2].value != 7) return 11;
    {
        Guard guards[3];
        if (created != 3 || guards[0].index != 1 || guards[2].index != 3) return 12;
    }
    return destroyed == 321 ? 42 : 13;
}
''')
    for level in range(4):
        compile_source(f'-O{level}', 'DefaultArrays.cpp', '-o', 'default-arrays')
        execute(root, './default-arrays', status=42)

    (root / 'Globals.cpp').write_text('''
int count;
int Next(){return ++count;}
int first=Next();
int second=Next();
int* address=&second;
int values[4];
const char* text="Hello";
int main(int argc,char** argv){
    values[3]=argc;
    return 30+*address+count+values[3]+(text[0]=='H')+(argv[1][0]=='a')+first+second;
}''')
    (root / 'Main.cpp').write_text('extern "C" int Twice(int x); int main(){return Twice(21);}')
    (root / 'Other.cpp').write_text('extern "C" int Twice(int x){return x*2;}')
    for level in range(4):
        flag = f'-O{level}'
        compile_source(flag, '-I', 'SDK/Linux', 'Examples/Linux/Main.cpp', '-o', 'example')
        check_image(root / 'example')
        assert execute(root, './example').stdout == b'Sum = 42\n'
        compile_source(flag, 'Globals.cpp', '-o', 'globals')
        execute(root, './globals', 'arg', 'b', status=42)
        compile_source(flag, 'Main.cpp', 'Other.cpp')
        execute(root, './a.out', status=42)
        compile_source(flag, '-c', 'Main.cpp')
        assert unpack_from('<HH', (root / 'Main.o').read_bytes(), 16) == (1, 62)
        raw = compile_source(flag, data=b'extern "C" long Twice(long x){return x+x;}').stdout
        assert unpack_from('<HH', raw, 16) == (1, 62)

    saved = (root / 'a.out').read_bytes()
    files = {'Missing.cpp': 'import NotHere; int main(){return 1;}',
             'Cycle.cpp': 'import Loop; int main(){return 0;}',
             'Bad.cpp': 'int main(){ return Broken; }',
             'Invalid.cpp': 'int main(long one){return 0;}'}
    (root / 'Loop.ixx').write_text('import Loop;')
    for path, source in files.items():
        (root / path).write_text(source)
        result = compile_source(path, status=1)
        assert result.stderr and not result.stdout
        assert (root / 'a.out').read_bytes() == saved
    compile_source('Main.cpp', status=1)
    compile_source('Main.cpp', 'Main.cpp', status=1)
    compile_source('Globals.cpp', '-o', './Globals.cpp', status=1)
    compile_source('-I', 'SDK/Linux', 'Examples/Linux/Main.cpp', '-o', 'SDK/Linux/Luna/IO.ixx', status=1)
    compile_source('-O9', status=64)
    (root / 'a.out.luna.tmp').write_bytes(b'keep')
    compile_source('Globals.cpp', status=3)
    assert (root / 'a.out.luna.tmp').read_bytes() == b'keep'
    assert (root / 'a.out').read_bytes() == saved
    print('Linux modules, startup, static ELF, objects and failure paths passed')


if __name__ == '__main__':
    with TemporaryDirectory() as temp:
        check(Path(temp))
