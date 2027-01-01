"""Run the modern text interface with redirected input and byte-exact output."""
from argparse import ArgumentParser
from pathlib import Path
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

CASES = (
    ('Match', MATCH, b"", b""),
    ('Read', READ,
     b'Moon-Luna-interop-is-a-long-name:42 test case\n19 23!\r\n37 bytes\n45,3\nx\ry\r\n',
     b'name? coordinates? Moon-Luna-interop-is-a-long-name:42  test case 42 37 42\n'),
)


def check(folder, driver, sdk, wine=False):
    for std in (26, 29):
        options = (driver, f'--std={std}', f'--stdlib-dir={sdk}')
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
