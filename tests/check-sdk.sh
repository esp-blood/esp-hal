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
    grep -Fxq 'extern int32_t roundtrip_echo(int32_t value);' "$lib/roundtrip.h"
    compiler=${ESP_BLOOD_CACHE:-$HOME/Library/Caches/esp-blood-dev}/blood-host/blood
    export BLOOD_OFFLINE=1 BLOOD_CACHE_DIR="$tmp/cache" BLOOD_STD_STORE="${compiler%/*}/std-store"
    unset BLOOD_CC BLOOD_LLVM_BIN BLOOD_CPU BLOOD_DB
    # Use a separate runtime for the caller so it reads the library's trap code.
    cp -R "$root/tests/abi/host" "$tmp/caller"
    cd "$tmp/caller"
    "$compiler" build --db "$tmp/db" --emit staticlib --rt-prefix caller \
        --emit-header caller.h -o caller.a sdk_probe
    # macOS ld: enter the Blood export directly. A trapped export returns zero,
    # so require every argument and caller completion marker in order.
    cc -Wl,-e,_probe_main,-u,_probe_main caller.a "$lib/libroundtrip.a" -o "$tmp/host"
    "$tmp/host" > "$tmp/events"
    diff -u - "$tmp/events" <<'EXPECTED'
INT32_MIN
ok
-1
ok
0
ok
1
ok
INT32_MAX
ok
EXPECTED
    echo "Host C ABI round trip and callback passed"
else
    xtensa-esp-elf-readelf -h "$lib/libroundtrip.a" > "$tmp/headers"
    grep -q 'Machine:.*Xtensa' "$tmp/headers"
    xtensa-esp-elf-nm -g "$lib/libroundtrip.a" > "$tmp/symbols"
    grep -E ' T roundtrip_echo$' "$tmp/symbols"
    grep -E ' U sdk_echo$' "$tmp/symbols"
    echo "ESP32-S3 archive and callback symbols passed"
fi
