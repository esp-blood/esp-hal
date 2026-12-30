#!/bin/bash
set -euo pipefail

if [[ $# != 1 || ( $1 != host && $1 != esp32s3 ) ]]; then
    echo "usage: $0 host|esp32s3" >&2
    exit 2
fi
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
lib=$tmp/lib
"$root/tools/build-library.sh" "$1" roundtrip "$root/tests/abi" "$lib"

if [[ $1 == host ]]; then
    cc -std=c11 -Wall -Wextra -Werror -I "$lib" "$root/tests/abi/host.c" \
        "$lib/libroundtrip.a" -o "$tmp/host"
    "$tmp/host"
else
    xtensa-esp-elf-readelf -h "$lib/libroundtrip.a" > "$tmp/headers"
    grep -q 'Machine:.*Xtensa' "$tmp/headers"
    xtensa-esp-elf-nm -g "$lib/libroundtrip.a" > "$tmp/symbols"
    grep -E ' T roundtrip_echo$' "$tmp/symbols"
    grep -E ' U sdk_echo$' "$tmp/symbols"
    echo "ESP32-S3 archive and callback symbols passed"
fi
