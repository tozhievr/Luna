"""Run the modern text interface with redirected input and byte-exact output."""
from argparse import ArgumentParser
from pathlib import Path
import select
import subprocess
from tempfile import TemporaryDirectory

from .check_linux import ROOT, execute


READ = r"""import std.text;

auto read_token()
{
    auto result = std::input<std::string_view>("name? ");
    auto copy = result;
    return copy;
}

int main()
{
    auto token = read_token();
    auto pair = std::input<int, int>();
    auto line = std::scan<int>(std::input(), "{}");
    auto other = std::prompt<int, int>("coordinates? ", "{},{}");
    auto raw = std::input();
    auto end = std::input<int>();
    if (!token || !pair || !line || !other || end) return 1;
    if (end.error().error_code() != std::scan_error::end_of_range) return 2;
    if (raw.size() != 3 || raw[1] != '\r') return 3;
    if (pair->range() != "!" || line->range() != " bytes") return 4;
    auto [a, b] = pair->values();
    auto [x, y] = other->values();
    std::println("{} {} {} {} {}", token->value(), token->range(), a+b, line->value(), x-y);
    std::string storage = "17...";
    auto view = std::scan<int>(storage, "{}");
    if (!view || view->range().data() != storage.data() + 2) return 5;
    return 0;
}
"""

MATCH = r"""import std.text;

int main()
{
    auto swap = std::scan<int, std::string_view>("  Luna:42! ", "{1}:{0}! ");
    if (!swap || !swap->range().empty()) return 1;
    auto [n, name] = swap->values();
    if (n != 42 || name != "Luna") return 2;
    auto braces = std::scan<int>("{42}tail", "{{{}}}");
    if (!braces || braces->range() != "tail") return 3;
    auto missing = std::scan<int>("42", "{}!");
    if (missing || missing.error().error_code() != std::scan_error::end_of_range) return 4;
    auto mismatch = std::scan<int>("42?", "{}!");
    if (mismatch || mismatch.error().error_code() != std::scan_error::invalid_scanned_value) return 5;
    const char* bad[] = {"{", "{}{}", "{2}", "{0x}", "{a}", "{} }", "{18446744073709551616}"};
    for (auto fmt : bad)
    {
        auto r = std::scan<int>("42", fmt);
        if (r || r.error().error_code() != std::scan_error::invalid_format_string) return 6;
    }
    const char* two[] = {"{}", "{0}{0}", "{0}{}", "{}{1}", "{1}{2}", "{}{}{}"};
    for (auto fmt : two)
    {
        auto r = std::scan<int, int>("42 13", fmt);
        if (r || r.error().error_code() != std::scan_error::invalid_format_string) return 7;
    }
    return 0;
}
"""

NUMBERS = r"""import std.text;

int main()
{
    auto values = std::scan<int, int, unsigned, short, signed char>(
        "+42 -0X2a 0b101010 052 -128", "{} {:x} {:b} {:i} {}");
    if (!values) return 1;
    auto [a, b, c, d, e] = values->values();
    if (a != 42 || b != -42 || c != 42 || d != 42 || e != -128) return 2;

    auto extremes = std::scan<long long, unsigned long long>(
        "-9223372036854775808 18446744073709551615", "{} {}");
    if (!extremes) return 3;
    auto [lo, hi] = extremes->values();
    if (lo != -9223372036854775807LL-1LL || hi != 18446744073709551615ull) return 4;
    auto tiny = std::scan<signed char>("-129", "{}");
    auto negative = std::scan<unsigned>("-1", "{}");
    auto big = std::scan<unsigned long long>("18446744073709551616", "{}");
    if (tiny || tiny.error().error_code() != std::scan_error::value_out_of_range) return 5;
    if (negative || negative.error().error_code() != std::scan_error::invalid_scanned_value) return 6;
    if (big || big.error().error_code() != std::scan_error::value_out_of_range) return 7;

    auto floats = std::scan<double, float, double>("+4.2e1 -0x1.5p5 3.50e3", "{:e} {:a} {:f}");
    if (!floats) return 8;
    auto [x, y, z] = floats->values();
    if (int(x) != 42 || y != -42.0 || z != 3.5 || floats->range() != "e3") return 9;

    auto padded = std::scan<int, int>("__42___ 4243", "{:_^7d} {:.2d}");
    if (!padded) return 10;
    auto [left, right] = padded->values();
    if (left != 42 || right != 42 || padded->range() != "43") return 11;
    auto word = std::scan<std::string, std::string_view, char>(" abc def!*", "{:.4c} {}!{}");
    if (!word) return 12;
    auto [s, t, ch] = word->values();
    if (s != " abc" || t != "def" || ch != '*') return 13;

    auto flags = std::scan<bool, bool, bool>("false 0b1 true", "{:s} {:i} {}");
    if (!flags) return 14;
    auto [off, on, yes] = flags->values();
    if (off || !on || !yes) return 15;
    const char* bad[] = {"{:s}", "{:xyz}", "{:.}", "{:5.3}", "{:0}", "{:d0}"};
    for (auto fmt : bad)
    {
        auto result = std::scan<int>("42", fmt);
        if (result || result.error().error_code() != std::scan_error::invalid_format_string) return 16;
    }
    auto short_field = std::scan<int>("42", "{:3}");
    if (short_field || short_field.error().error_code() != std::scan_error::invalid_scanned_value) return 17;
    return 0;
}
"""

SCANRESULT = r"""import std.text;

int main()
{
    auto values = std::scan<int>("42--", "{}");
    if (!values || values->value() != 42) return 1;
    int count = 0;
    for (char ch : *values)
    {
        if (ch != '-') return 2;
        ++count;
    }
    if (count != 2) return 3;
    auto high = std::scan<int>("2147483648", "{}");
    auto low = std::scan<int>("-2147483649", "{}");
    auto small = std::scan<double>("1e-9999", "{}");
    auto tiny = std::scan<float>("-1e-90", "{}");
    auto last = std::scan<double>("5e-324", "{}");
    if (high || high.error().code() != std::scan_error::value_positive_overflow) return 4;
    if (low || low.error().code() != std::scan_error::value_negative_overflow) return 5;
    if (small || small.error().code() != std::scan_error::value_positive_underflow) return 6;
    if (tiny || tiny.error().code() != std::scan_error::value_negative_underflow) return 7;
    if (!last || last->value() <= 0.0) return 8;
    auto literal = std::scan<int>("0?", "{}!");
    auto empty = std::scan<int>("", "{}");
    auto narrow = std::scan<int>("42", "{:3}");
    if (literal || literal.error().code() != std::scan_error::invalid_literal) return 9;
    if (empty || empty.error().code() != std::scan_error::end_of_input) return 10;
    if (narrow || narrow.error().code() != std::scan_error::length_too_short) return 11;
    return 0;
}
"""

PRINT = r"""import std.text;

int main()
{
    std::print("Luna {} ", 29);
    std::println("{{{0}}} {1:04x}", "Moon", 42);
    std::println("{1} {0}", 7, 19);
    std::println("{} {} {}", true, -17, 18446744073709551615ull);
    std::println("{:>{}} {:.{}f}", 42, 5, 3.14159, 2);
    std::println("{0:.{1}f}", 3.14159, 3);
    std::println("Привет, {}", "мир");
    auto dynamic = std::input();
    std::println(std::runtime_format(dynamic), 42);
    try
    {
        std::println(std::runtime_format("{"), 1);
        return 1;
    }
    catch (std::format_error const&)
    {
        return 0;
    }
}
"""

RETHROW = r"""import std.text;

int released;
struct Countdown
{
    int x;
    ~Countdown() { released = released * 10 + x; }
};

void read(int n)
{
    Countdown first{1};
    if (n) throw std::format_error("bad argument");
}

void relay(int n)
{
    Countdown second{2};
    try { read(n); }
    catch (std::format_error const&) { throw; }
}

int main()
{
    try
    {
        relay(1);
        return 1;
    }
    catch (std::format_error const& err)
    {
        if (released != 12) return 2;
        std::println("{}", err.what());
    }
    return 0;
}
"""

TEMPORARIES = r"""import std.text;

auto sample()
{
    auto pair = std::scan<int, std::string_view>(std::string("42 word!"), "{} {}!");
    auto copied = pair;
    return copied;
}

int main()
{
    auto pair = sample();
    auto one = std::scan<std::string_view, int>(std::string("abc 4"), "{} {}");
    auto small = std::scan<int>(std::string("42 remaining"), "{}");
    auto large = std::scan<int>(std::string("1 this suffix does not fit into the short string"), "{}");
    auto whole = std::scan<int>(std::string("19"), "{}");
    auto error = std::scan<int>(std::string("bad"), "{}");
    auto text = std::scan<std::string>(std::string("hello"), "{}");
    if (!pair || std::get<1>(pair->values()) != "word" || !pair->range().empty()) return 1;
    if (!one || std::get<0>(one->values()) != "abc") return 2;
    if (!small || small->range() != " remaining") return 3;
    if (!large || large->range() != " this suffix does not fit into the short string") return 4;
    if (!whole || whole->value() != 19 || !whole->range().empty() || error) return 5;
    if (!text || text->value() != "hello") return 6;
    return 0;
}
"""

BOUNDARY = r"""import std;

int main()
{
    auto line = std::input();
    if (line.size() != 8190 || line[0] != 'x' || line.back() != 'y') return 1;
    auto blank = std::input();
    if (!blank.empty()) return 2;
    auto point = std::input<int>();
    if (!point || point->value() != 19) return 3;
    char bytes[7];
    if (std::fread(bytes, 2, 3, std::stdin) != 3) return 4;
    if (std::string_view(bytes, 6) != "abcdef") return 5;
    int ch = std::getchar();
    if (ch != '2' || std::ungetc(ch, std::stdin) != ch) return 6;
    auto next = std::input<int>();
    if (!next || next->value() != 23) return 7;
    auto large = std::input();
    if (large.size() != 24577 || large.front() != 'A' || large.back() != 'Z') return 8;
    auto last = std::input();
    if (last.size() != 3 || last[0] != 'E' || last[1] != 0 || last[2] != '\r') return 9;
    if (std::getchar() != std::EOF || !std::feof(std::stdin)) return 10;
    if (std::ungetc('7', std::stdin) != '7' || std::feof(std::stdin)) return 11;
    if (std::input() != "7") return 12;
    return 0;
}
"""

DECIMAL = r"""import std.text;

int main()
{
    char const* a = "18446744073709551615!";
    unsigned long long u = 0;
    auto ok = std::from_chars(a, a + 21, u);
    if (!ok || ok.ptr != a + 20 || u != 18446744073709551615ull) return 1;
    char const* b = "1844674407370955161600000000?";
    auto over = std::from_chars(b, b + 29, u);
    if (over.ec != std::errc::result_out_of_range || over.ptr != b + 28 || u != 18446744073709551615ull) return 2;
    int v = 42;
    char const* c = "-214748364899,";
    auto neg = std::from_chars(c, c + 14, v);
    if (neg.ec != std::errc::result_out_of_range || neg.ptr != c + 13 || v != 42) return 3;
    char const* d = "-";
    auto bad = std::from_chars(d, d + 1, v);
    if (bad.ec != std::errc::invalid_argument || bad.ptr != d || v != 42) return 4;
    char const* e = "0000000000000000000000000000000128a";
    signed char n = 19;
    auto tiny = std::from_chars(e, e + 35, n);
    if (tiny.ec != std::errc::result_out_of_range || *tiny.ptr != 'a' || n != 19) return 5;
    auto exact = std::scan<long long>("-9223372036854775808.", "{}");
    if (!exact || exact->value() != -9223372036854775807ll - 1 || exact->range() != ".") return 6;
    return 0;
}
"""

PLAIN = r"""import std.text;

int main()
{
    auto both = std::scan<int, unsigned>(" \t-09 +23 \r\nok", "{}  {}\n");
    if (!both || both->range() != "ok") return 1;
    auto [a,b] = both->values();
    if (a != -9 || b != 23u) return 2;
    auto space = std::scan<char, char>(" \tx!", "{} {}");
    if (!space || std::get<0>(space->values()) != ' ' || std::get<1>(space->values()) != 'x') return 3;
    if (space->range() != "!") return 4;
    auto mixed = std::scan<bool, double, std::string_view>("true 0.5 luna next", "{} {} {}");
    if (!mixed || std::get<1>(mixed->values()) != 0.5 || std::get<2>(mixed->values()) != "luna") return 5;
    if (mixed->range() != " next") return 6;
    if (std::scan<int>("42", "") || std::scan<int>("7", "{} {}")) return 7;
    if (std::scan<int>("-+1", "{}") || std::scan<unsigned>("-1", "{}")) return 8;
    auto overflow = std::scan<int, unsigned char, int>("22 300", "{} {} {}");
    if (overflow || overflow.error().code() != std::scan_error::value_positive_overflow) return 9;
    auto tight = std::scan<int, int>("1+2", "{} {}");
    if (!tight || std::get<1>(tight->values()) != 2) return 10;
    auto none = std::scan<int>(std::string_view(), "{}");
    if (none || none.error().code() != std::scan_error::end_of_input) return 11;
    auto typed = std::input<int, int>();
    if (!typed || typed->range() != " \t") return 12;
    return 0;
}
"""

CHARCONV = r"""import std.text;

int main()
{
    char buf[68];
    auto top = std::to_chars(buf, buf + 20, 18446744073709551615ull);
    if (!top || top.ptr != buf + 20 || std::string_view(buf, 20) != "18446744073709551615") return 1;
    auto bottom = std::to_chars(buf, buf + 20, -9223372036854775807ll - 1);
    if (!bottom || bottom.ptr != buf + 20 || std::string_view(buf, 20) != "-9223372036854775808") return 2;
    for (int base = 2; base <= 36; ++base)
    {
        for (int v = -10000; v <= 10000; v += 13)
        {
            auto pos = std::to_chars(buf, buf + sizeof(buf), v, base);
            if (!pos || pos.ptr <= buf || pos.ptr > buf + 15) return 3;
            int actual = 0;
            auto parsed = std::from_chars(buf, pos.ptr, actual, base);
            if (!parsed || parsed.ptr != pos.ptr || actual != v) return 4;
            auto tiny = std::to_chars(buf, pos.ptr - 1, v, base);
            if (tiny.ec != std::errc::value_too_large || tiny.ptr != pos.ptr - 1) return 5;
        }
    }
    auto zero = std::to_chars(buf, buf + 1, 0u);
    if (!zero || buf[0] != '0' || zero.ptr != buf + 1) return 6;
    return 0;
}
"""

MEMORY = r"""import std;

int main()
{
    char buf[211];
    char copy[211];
    if (std::memset(buf, 'X', 211) != buf) return 1;
    buf[129] = static_cast<char>(0xff);
    const char* view = buf;
    const void* mark = std::memchr(view, -1, 211);
    if (mark != buf + 129 || std::memchr(view, 'y', 211)) return 2;
    void* found = std::memchr(buf, 255, 130);
    if (found != mark || std::memchr(buf, 255, 129)) return 3;
    if (std::memcpy(copy, view, 211) != copy || std::memcmp(copy, buf, 211)) return 4;
    if (std::memmove(buf + 5, view, 206) != buf + 5) return 5;
    if (std::memcmp(buf, copy, 211) >= 0 || std::memcmp(copy, buf, 211) <= 0) return 6;
    if (std::memmove(buf, view + 5, 206) != buf || std::memcmp(copy, buf, 206)) return 7;
    if (std::memchr(buf, 'X', 0) || std::memcmp(copy, view + 5, 0)) return 8;
    std::string s(view, 211);
    if (s.find(static_cast<char>(255)) != 129) return 9;
    return 0;
}
"""

FORMAT = r"""import std.text;

int main()
{
    char dest[99];
    auto p = std::format_to(dest, "{}-{} {} = {} {}", 12, 34, 'A', true, std::string("ok"));
    if (std::string_view(dest, p - dest) != "12-34 A = true ok") return 1;
    auto value = std::format("a{{{}}} {} {} {:.2f}", -9223372036854775807ll-1, 18446744073709551615ull, false, 0.25);
    if (value != "a{-9223372036854775808} 18446744073709551615 false 0.25") return 2;
    auto null_string = static_cast<char const*>(nullptr);
    if (std::format("[{}]", null_string) != "[(null)]") return 3;
    if (std::format("{}", std::string_view("A\0B", 3)).size() != 3) return 4;
    auto a = 17;
    auto args = std::make_format_args(a);
    if (std::vformat("({})", args) != "(17)") return 5;
    try
    {
        auto unused = std::format(std::runtime_format("{} {0}"), 42);
        return 6;
    }
    catch (std::format_error const&)
    {
        return 0;
    }
}
"""

FLUSHFILE = r"""import std;

int main()
{
    auto file = std::fopen("flush.txt", "wb");
    if (!file) return 1;
    std::println(file, "value {}", 42);
    if (std::fflush(file) || std::ferror(file)) return 2;
    if (std::fclose(file)) return 3;
    auto read = std::fopen("flush.txt", "rb");
    if (!read) return 4;
    char data[9];
    if (std::fread(data, 1, sizeof(data), read) != sizeof(data)) return 5;
    if (std::string_view(data, sizeof(data)) != "value 42\n") return 6;
    return std::fclose(read);
}
"""

MIXED = r"""import std;

int main()
{
    std::println("plain");
    std::print("A");
    std::fputc('B', std::stdout);
    std::println(std::stdout, "{}", 'C');
    if (std::fflush(std::stdout)) return 1;
    std::println(std::stdout);
    std::println();
    std::print("{{{}}} ", 42);
    if (std::fflush(nullptr)) return 2;
    std::print("last");
    return 0;
}
"""

ATEXIT = r"""import std;

void first() { std::print("1"); }
void next() { std::print("3"); }
void second()
{
    std::print("2");
    std::atexit(next);
}

int main()
{
    if (std::atexit(first) || std::atexit(second)) return 1;
    std::print("0");
    return 0;
}
"""

SYNC = """import std;
int main()
{
    if (!std::ios_base::sync_with_stdio(false)) return 1;
    if (std::ios_base::sync_with_stdio(false)) return 2;
    if (std::ios_base::sync_with_stdio()) return 3;
    if (!std::ios_base::sync_with_stdio(true)) return 4;
    return 0;
}
"""

CASES = (
    ('Sync', SYNC, b'', b''),
    ('AtExit', ATEXIT, b"", b"0231"),
    ('Mixed', MIXED, b"", b"plain\nABC\n\n\n{42} last"),
    ('FlushFile', FLUSHFILE, b"", b""),
    ('Memory', MEMORY, b"", b""),
    ('Format', FORMAT, b"", b""),
    ('CharConv', CHARCONV, b"", b""),
    ('Plain', PLAIN, b"19 23 \t\n", b""),
    ('Decimal', DECIMAL, b"", b""),
    ('Boundary', BOUNDARY,
     b'x' * 8189 + b'y\r\n\n19\nabcdef23\nA' + b'm' * 24575 + b'Z\nE\0\r', b''),
    ('Temporaries', TEMPORARIES, b"", b""),
    ('Rethrow', RETHROW, b"", b"bad argument\n"),
    ('Print', PRINT, b"result={}\n", "Luna 29 {Moon} 002a\n19 7\ntrue -17 18446744073709551615\n   42 3.14\n3.142\nПривет, мир\nresult=42\n".encode()),
    ('ScanResult', SCANRESULT, b"", b""),
    ('Numbers', NUMBERS, b"", b""),
    ('Match', MATCH, b"", b""),
    ('Read', READ,
     b'Moon-Luna-interop-is-a-long-name:42 test case\n19 23!\r\n37 bytes\n45,3\nx\ry\r\n',
     b'name? coordinates? Moon-Luna-interop-is-a-long-name:42  test case 42 37 42\n'),
)


REJECTED = (
    ('"{"', "unclosed"),
    ('"}"', "unmatched"),
    ('"{} {}", 1', "argument index out of range"),
    ('"{0} {}", 1, 2', "indexing"),
    ('"{:d}", "word"', "invalid format type"),
    ('"{:>{}}", 42, "wide"', "width or precision requires an integer"),
    ('"{0:.{1}f}", 3.14, false', "width or precision requires an integer"),
    ('"{9999999999999999}", 1', "invalid argument id"),
)


def output_streams(folder, options):
    source = r'''import std;
extern "C" int write_rows()
{
    std::println("plain");
    std::print("a");
    if (std::fputc('b', std::stdout) != 'b') return 1;
    std::println(std::stdout, "{}", 'c');
    for (int i = 0; i < 1025; ++i) std::println("{:04d} XYZ", i);
    std::string large(16385, 'x');
    std::println("{}", large);
    std::print("last");
    return 42;
}
'''
    expected = (b'plain\nabc\n' + b''.join(f'{i:04d} XYZ\n'.encode() for i in range(1025))
                + b'x' * 16385 + b'\nlast')
    obj = folder / 'rows.o'
    main = folder / 'rows.c'
    exe = folder / 'rows'
    path = folder / 'rows.txt'
    main.write_text('int write_rows(void); int main(void){return write_rows();}\n')
    for link in (False, True):
        if link:
            execute(folder, *options, '-O3', '-c', '--runtime=linux', '-e', source, '-o', obj)
            subprocess.run(['cc', '-no-pie', main, obj, '-o', exe], check=True)
        else:
            execute(folder, *options, '-O3', '-e', source + 'int main(){return write_rows();}', '-o', exe)
        with path.open('wb') as out:
            result = subprocess.run([exe], stdout=out, timeout=15)
        assert result.returncode == 42 and path.read_bytes() == expected, link
        assert execute(folder, exe, status=42).stdout == expected, link
    interactive = r'''import std.text;
int main()
{
    auto value = std::input<int>("value? ");
    if (!value) return 1;
    std::println("{}", value->value() + 1);
}
'''
    execute(folder, *options, '-O3', '-e', interactive, '-o', exe)
    with subprocess.Popen([exe], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as child:
        try:
            assert select.select([child.stdout], [], [], 5)[0], 'prompt not flushed'
            assert child.stdout.read(7) == b'value? '
            out, _ = child.communicate(input=b'41\n', timeout=5)
            assert child.returncode == 0 and out == b'42\n'
        finally:
            if child.poll() is None:
                child.kill()


def shared_input(folder, options):
    parts = []
    for index in (1, 2):
        obj = folder / f'input-{index}.o'
        source = 'import std;\nextern "C" int read' + str(index) + '''()
{
    if (std::ios_base::sync_with_stdio(PART == 2) != (PART == 1)) return -2;
    auto v = std::input<int>();
    if (!v) return -1;
    return v->value();
}
'''
        source = source.replace('PART', str(index))
        execute(folder, *options, '-O3', '--runtime=linux', '-c', '-e', source, '-o', obj)
        parts.append(obj)
    main = folder / 'main.c'
    main.write_text('int read1(void), read2(void);\n'
                    'int main(void) { if (read1() != 19) return 1; return read2(); }\n')
    exe = folder / 'mixed'
    subprocess.run(['cc', '-no-pie', main, *parts, '-o', exe], check=True)
    execute(folder, exe, status=23, data=b'19\n23\n')


def platform_modules(folder, driver, sdk):
    if sdk.parts[-2:] != ('SDK', 'Luna'):
        return
    source = folder / 'text.cpp'
    source.write_text('import std.text;\nint main(){std::println("{}", 42);return 0;}')
    execute(folder, driver, '-I', sdk, source, '-o', 'text')
    assert execute(folder, folder / 'text').stdout == b'42\n'
    for target in ('linux', 'windows', 'macos', 'nextos'):
        flags = [f'--target={target}', '-c', source]
        execute(folder, driver, f'-fmodule-path={sdk}/', *flags, '-o', 'via_path.o')
        execute(folder, driver, *flags, f'--stdlib-dir={sdk}', '-o', 'via_stdlib.o')
        assert (folder / 'via_path.o').read_bytes() == (folder / 'via_stdlib.o').read_bytes(), target


def check(folder, driver, sdk, wine=False):
    platform_modules(folder, driver, sdk)
    for std in (26, 29):
        options = (driver, f'--std={std}', f'--stdlib-dir={sdk}')
        shared_input(folder, options)
        output_streams(folder, options)
        for arguments, message in REJECTED:
            source = 'import std.text;\nint main() { std::println(' + arguments + '); }'
            result = execute(folder, *options, '--check', '-e', source, status=1)
            assert b'<command-line>:2:' in result.stderr, result.stderr
            assert message.encode() in result.stderr, result.stderr
        for name, program, data, expected in CASES:
            source = folder / f'{name}.cpp'
            source.write_text(program)
            for level in range(4):
                for platform in ('linux', 'windows', 'macos', 'nextos'):
                    args = (*options, f'--target={platform}', f'-O{level}', source)
                    if platform == 'linux':
                        exe = folder / name
                        execute(folder, *args, '-o', exe)
                        result = execute(folder, exe, data=data)
                        assert not result.stderr, (args, result.stderr)
                    elif platform == 'windows' and wine:
                        exe = folder / f'{name}.exe'
                        execute(folder, *args, '-o', exe)
                        result = subprocess.run(['wine', exe], cwd=folder, check=True,
                                                input=data, stdout=subprocess.PIPE, timeout=45)
                    else:
                        execute(folder, *args, '-c', '-o', folder / f'{name}.o')
                        continue
                    assert result.stdout == expected, (args, result.stdout, expected)
        print(f'C++{std} O0..O3 text passed on Linux, objects for 4 targets, Wine={wine}')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--driver', type=Path, default=ROOT / 'build/luna')
    parser.add_argument('--sdk', type=Path, default=ROOT / 'SDK/Luna')
    parser.add_argument('--wine', action='store_true')
    args = parser.parse_args()
    with TemporaryDirectory(prefix='luna-text-') as folder:
        check(Path(folder), args.driver.resolve(), args.sdk.resolve(), args.wine)
