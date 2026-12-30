#!/bin/bash
# Link-only probe, never a boot image. Use the standalone Xtensa tools on PATH.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
unset IDF_PATH IDF_TOOLS_PATH
cd "$tmp"
mkdir tools esp-hal
cp "$root"/tools/{bootstrap-compiler.sh,build-library.sh,build-native-hal.py,bare.py} tools/
cp -R "$root/esp-hal/esp32s3" esp-hal/

# Exercise a checked operation with a dynamic operand in a disposable entry.
# A normal GPIO call may have all of its overflow checks proven away.
python3 - <<'PY'
from pathlib import Path

src = Path("esp-hal/esp32s3")
manifest = src / "package.blood"
manifest.write_text(manifest.read_text().replace(
    "symbols: [", 'symbols: ["esp32s3_checked_test",', 1))
(src / "checked.blood").write_text("""namespace esp32s3_hal
@export("esp32s3_checked_test")
pub fn checked_test(value: i32) -> i32 {
    assert value != 0
    value + 1
}
""")
PY
./tools/build-native-hal.py out
if grep -Eq 'blood_(last_trap|thread|cdylib)|entry_roots' out/esp32s3_hal.h; then
    echo "unsupported runtime API in native header" >&2
    exit 1
fi
cat > client.c <<'C'
#include "esp32s3_hal.h"
int32_t probe(int32_t pin) {
    return esp32s3_checked_test(esp32s3_gpio_read(pin));
}
C
xtensa-esp32s3-elf-gcc -I out -std=c11 -Wall -Wextra -Werror -ffreestanding -Wa,--noexecstack \
    -nostdlib -Wl,-e,probe,--gc-sections client.c out/libesp32s3_hal.a -o client.elf
xtensa-esp-elf-nm -u client.elf > imports
test ! -s imports
xtensa-esp-elf-objdump -d --disassemble=esp32s3_checked_test client.elf > checked
grep -E '[[:space:]]break[[:space:]]+1, *15' checked
echo "Native HAL client link and checked trap instruction passed"
