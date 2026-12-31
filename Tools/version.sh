#!/bin/sh
# Generate the shared version module for all three native drivers.
set -eu
cd "$(dirname "$0")/.."
version=$(cat VERSION)
if ! printf '%s\n' "$version" | awk '
    NR != 1 || $0 !~ /^[0-9]+[.][0-9]+[.][0-9]+$/ { exit 1 }
'
then
    echo 'VERSION must be major.minor.patch' >&2
    exit 1
fi
module=Sources/Native/Version.ixx
contents=$(cat <<EOF
/*
    Luna - C++ Compiler
    MIT Licensed Component
    Generated from VERSION by Tools/version.sh.
*/

export namespace luna::native
{
    auto CompilerVersion() noexcept -> const char*
    {
        return "Luna Native $version";
    }
}
EOF
)
if printf '%s\n' "$contents" | cmp -s - "$module"
then
    exit 0
fi
tmp=$(mktemp "$module.XXXXXXXX")
trap 'rm -f "$tmp"' EXIT
printf '%s\n' "$contents" >"$tmp"
chmod 644 "$tmp"
mv "$tmp" "$module"
