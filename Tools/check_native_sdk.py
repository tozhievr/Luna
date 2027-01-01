"""Exercise standalone Native compilation, runtime and cross-target layout."""
from argparse import ArgumentParser
from pathlib import Path
from struct import unpack_from
from tempfile import TemporaryDirectory

from .check_linux import ROOT, execute


MEMORY = """import pal.heap;
import pal.memory;
import pal.stdlib;
int main()
{
    auto* p = static_cast<unsigned char*>(luna::pal::heap_alloc(47, 8192));
    if (!p || reinterpret_cast<unsigned long long>(p) % 8192) return 1;
    for (unsigned i=0; i<47; ++i) p[i]=i;
    auto* next = static_cast<unsigned char*>(luna::pal::heap_realloc(p, 9000, 64));
    if (!next || reinterpret_cast<unsigned long long>(next) % 64) return 2;
    for (unsigned i=0; i<47; ++i) if (next[i]!=i) return 3;
    auto* shrunk = static_cast<unsigned char*>(std::realloc(next, 12));
    if (!shrunk || shrunk[11]!=11) return 4;
    if (std::realloc(shrunk, ~0ull) || shrunk[7]!=7) return 5;
    std::free(shrunk);
    if (luna::pal::heap_alloc(3,7) || std::calloc(~0ull,3)) return 6;
    auto* zero = static_cast<unsigned*>(std::calloc(4,sizeof(unsigned)));
    if (!zero || zero[0] || zero[1] || zero[2] || zero[3]) return 7;
    std::free(zero);
    auto pages = luna::pal::alloc_pages(4097);
    if (!pages.valid() || pages.size!=8192) return 8;
    if (!luna::pal::pal_ok(luna::pal::protect_pages(pages.base, pages.size, luna::pal::page_prot::read_only))) return 9;
    if (!luna::pal::pal_ok(luna::pal::free_pages(pages.base,pages.size))) return 10;
    return 0;
}"""

TYPES = """
import std.meta;
import std.identity;
template<class T> struct Box { using type = T; };
template<template<class> class F, class T> struct Apply { using type = typename F<T>::type; };
template<class T, template<class> class F = Box> struct Wrap { using type = typename F<T>::type; };
static_assert(__is_same(Apply<Box, int>::type, int));
static_assert(__is_same(Wrap<int>::type, int));
template<class T> struct Table { static int value; };
template<> int Table<int>::value = 42;
struct Info
{
    unsigned char code;
    int sign;
    constexpr Info() { this->code = __luna_platform_type(); this->sign = -42; }
    static [[luna_comptime]] Info current() { return Info(); }
};
__luna_consteval_context
{
    unsigned count(unsigned n)
    {
        unsigned total = 0;
        while (n) { total += n; --n; }
        return total;
    }
}
template<class T> struct Count;
template<class R, class... Args> struct Count<R(Args...)>
{
    static constexpr int size = sizeof...(Args);
};
template<class T> concept Missing = requires(T x) { x.missing(x); };
static_assert(!Missing<Info>);
static_assert(std::is_same_v<decltype(^^::), std::meta::info>);
static_assert(!std::is_same_v<decltype(^^::), unsigned long long>);
static_assert(Count<int(char, int)>::size == 2);
static_assert(count(6) == 21);
static_assert(Info::current().sign == -42);
static_assert(__luna_architecture_type() == 2);
static_assert(!std::is_same_v<long, long long>);
typedef int (*Operation)(int);
extern "C" long Select(long);
extern "C" int Apply(Operation, int);
int (*callbacks[3])(int);
int Print(const char*, ...);
struct Access
{
    int get() { return 42; }
    int get() const { return 1; }
};
int main()
{
    constexpr auto info = Info::current();
    static_assert(info.sign == -42);
    Access a;
    return a.get() == Table<int>::value ? Table<int>::value : 0;
}
"""

LETTERS = """template<int N>
struct Letters
{
    char data[N];
};

template<unsigned long N>
consteval auto prefix(const char (&word)[N])
{
    Letters<N - 1> result{};
    for (unsigned i = 0; i < N - 1; ++i) result.data[i] = word[i];
    return result;
}

int main()
{
    constexpr auto four = prefix("Luna");
    constexpr auto eight = prefix("compiler");
    constexpr auto nine = prefix("interface");
    return four.data[3] == 'a' && eight.data[7] == 'r' && nine.data[8] == 'e' ? 42 : 1;
}
"""

WORKERS = """import pal.thread;
import pal.io;

void update(void* context) noexcept
{
    auto* count = static_cast<unsigned*>(context);
    for (unsigned i = 0; i < 10000; ++i) ++*count;
}

int main()
{
    unsigned counts[8]{};
    luna::pal::thread_handle workers[8]{};
    for (int i = 0; i < 8; ++i)
    {
        workers[i] = luna::pal::thread_spawn(&update, &counts[i]);
        if (!workers[i].valid()) return 1;
    }
    for (int i = 0; i < 8; ++i)
    {
        if (!luna::pal::pal_ok(luna::pal::thread_join(workers[i]))) return 2;
        if (workers[i].valid() || counts[i] != 10000) return 3;
    }
    luna::pal::open_flags flags{};
    flags.write = true;
    flags.create = true;
    flags.read = true;
    flags.truncate = true;
    luna::pal::file_handle file{};
    if (!luna::pal::pal_ok(luna::pal::open_file("sample.bin", flags, file))) return 4;
    unsigned long long n = 0;
    if (!luna::pal::pal_ok(luna::pal::write_file_at(file, 8192, counts, 32, n)) || n != 32) return 5;
    if (!luna::pal::pal_ok(luna::pal::file_size(file, n)) || n != 8224) return 6;
    unsigned result = 0;
    if (!luna::pal::pal_ok(luna::pal::read_file_at(file, 8196, &result, 4, n)) || n != 4 || result != 10000) return 7;
    if (!luna::pal::pal_ok(luna::pal::close_file(file))) return 8;
    return 0;
}
"""

EXCEPTIONS = """import std;
int first()
{
    std::vector<int> empty;
    return empty.at(42);
}
int main()
{
    try { return first(); }
    catch (const std::out_of_range& e) { if (!e.what()) return 1; }
    catch (...) { return 2; }
    try { throw std::length_error("limit"); }
    catch (const std::exception& e) { return e.what()[0] == 'l' ? 42 : 3; }
    catch (...) { return 4; }
}"""


TERMINATE = """import std;
extern "C" long luna_exit(long code);
int n = 1;
void handler(){ luna_exit(n); }
int fail(){n=42;return 1;}
int main(){std::set_terminate(handler);throw fail();}"""


def check_pe(image):
    """Check loader fixups for a table that covers two different pages."""
    pe, = unpack_from('<I', image, 0x3C)
    assert image[pe:pe + 4] == b'PE\0\0'
    sections, = unpack_from('<H', image, pe + 6)
    optional = pe + 24
    base, = unpack_from('<Q', image, optional + 24)
    rva, length = unpack_from('<II', image, optional + 112 + 5 * 8)
    section = optional + 240 + (sections - 1) * 40
    assert image[section:section + 6] == b'.reloc'
    size, address, raw, offset = unpack_from('<4I', image, section + 8)
    assert (address, size) == (rva, length) and rva > offset and offset + raw == len(image)
    end = offset + length
    locations = []
    while offset < end:
        page, block = unpack_from('<II', image, offset)
        assert page % 4096 == 0 and block >= 12 and block % 4 == 0
        for i in range(offset + 8, offset + block, 2):
            entry, = unpack_from('<H', image, i)
            if not entry:
                assert i + 2 == offset + block
                continue
            assert entry >> 12 == 10
            site = page + (entry & 4095)
            pointer, = unpack_from('<Q', image, site)
            assert base + 4096 <= pointer < base + site
            locations.append(site)
        offset += block
    assert offset == end and len(locations) == 521
    assert locations == list(range(locations[0], locations[0] + 521 * 8, 8))


def check_macho(image):
    """Decode the rebase bytecode independently of the compiler."""
    commands, = unpack_from('<I', image, 16)
    header = 32
    segments = []
    rebase = b''
    for _ in range(commands):
        cmd, size = unpack_from('<II', image, header)
        if cmd == 0x19:
            segments.append(unpack_from('<16s4Q', image, header + 8))
        elif cmd == 0x80000022:
            start, length = unpack_from('<II', image, header + 8)
            rebase = image[start:start + length]
        header += size
    text, data, link = segments[1:]
    assert data[0].rstrip(b'\0') == b'__DATA' and link[3:] == (start, len(rebase))
    assert rebase[0] == 0x11 and rebase[-1] == 0
    i = 1
    sites = []
    while rebase[i]:
        assert rebase[i] == 0x22
        i += 1
        offset = shift = 0
        while True:
            byte = rebase[i]
            i += 1
            offset |= (byte & 127) << shift
            if not byte & 128:
                break
            shift += 7
        assert 0x51 <= rebase[i] <= 0x5F
        for _ in range(rebase[i] & 15):
            assert offset + 8 <= data[4]
            address, = unpack_from('<Q', image, data[3] + offset)
            assert text[1] <= address < text[1] + text[2]
            sites.append(offset)
            offset += 8
        i += 1
    assert sites == list(range(16, 16 + 521 * 8, 8))


def check(folder, driver, all_modules):
    def run(*args):
        return execute(folder, driver, '-I', ROOT / 'SDK/Linux', '-I', ROOT / 'SDK/Luna',
                       '-I', ROOT / 'SDK/NextOS/ABI/Sources',
                       '-I', ROOT / 'SDK/NextOS/Contracts/Sources', *args)

    def program(path, status=0):
        run('--check', path)
        run(path, '-o', 'sample')
        execute(folder, folder / 'sample', status=status)

    execute(folder, driver, '--stdlib-dir=' + str(ROOT / 'SDK/Luna'), '--check', '-e',
            'import std.identity; static_assert(std::is_same_v<int, int>);')
    execute(folder, driver, '--stdlib=none', '--check', '-e', 'import std.identity;', status=1)
    execute(folder, driver, '--emit=exe', '-e', 'int main(){return 42;}', '-o', 'small')
    execute(folder, folder / 'small', status=42)
    for target, code, width in [('linux', 2, 8), ('windows', 1, 4), ('macos', 3, 8), ('nextos', 6, 8)]:
        (folder / 'Types.cpp').write_text(
            TYPES + f'static_assert(Info::current().code == {code});\n'
            + f'static_assert(sizeof(long) == {width});\n'
            + 'struct bits { unsigned a:3; int b:5; char tail; };\n'
            + f'static_assert(sizeof(bits)=={8 if target == "windows" else 4});\n')
        run('--target=' + target, '--check', 'Types.cpp')
        if target == 'linux':
            program('Types.cpp', 42)
    for level, bits in [(['-march=x86-64'], 128), (['-march=x86-64-v3'], 256), (['-march=x86-64-v4'], 512)]:
        (folder / 'Vector.cpp').write_text(f'static_assert(__luna_vector_bits() == {bits});')
        run(*level, '--check', 'Vector.cpp')
    methods = ''.join(f'virtual int f{i}(){{return {i};}}' for i in range(521))
    (folder / 'Methods.cpp').write_text(
        'char zero[7137]; struct A {' + methods + '};'
        'int main(){A x; A* p=&x; zero[7136]=1; return p->f520()==520?0:1;}')
    run('--target=windows', 'Methods.cpp', '-o', 'Methods.exe')
    check_pe((folder / 'Methods.exe').read_bytes())
    run('--target=macos', 'Methods.cpp', '-o', 'Methods.darwin')
    check_macho((folder / 'Methods.darwin').read_bytes())
    (folder / 'Memory.cpp').write_text(MEMORY)
    program('Memory.cpp')
    (folder / 'Letters.cpp').write_text(LETTERS)
    program('Letters.cpp', 42)
    (folder / 'Workers.cpp').write_text(WORKERS)
    program('Workers.cpp')
    if not all_modules:
        return
    modules = sorted((ROOT / 'SDK/Luna').rglob('*.ixx'))
    for source in modules:
        run('--std=29', '--emit=bmi', source, '-o', 'module.bmi')
        archive = folder / 'module.bmi'
        assert archive.read_bytes()[:8] == b'LBMI\x03\x00\x00\x00'
        archive.unlink()
    (folder / 'Terminate.cpp').write_text(TERMINATE)
    program('Terminate.cpp', 42)
    (folder / 'Exceptions.cpp').write_text(EXCEPTIONS)
    program('Exceptions.cpp', 42)
    samples = ROOT / 'Tests/Stdlib'
    if not samples.exists():
        samples = ROOT / 'Tests/stdlib'
    tests = sorted(samples.glob('*.cpp'))
    assert tests and modules
    for path in tests:
        program(path)
    print(f'{len(modules)} SDK interfaces and {len(tests)} standard library programs passed')


if __name__ == '__main__':
    cli = ArgumentParser(description=__doc__)
    cli.add_argument('--driver', type=Path, default=ROOT / 'build/luna')
    cli.add_argument('--all', action='store_true', help='Build the complete SDK and run its examples')
    args = cli.parse_args()
    with TemporaryDirectory(prefix='luna-sdk-') as tmp:
        check(Path(tmp), args.driver.resolve(), args.all)
    print('Native target layout, type system and memory passed')
