#!/bin/bash
# Link-only probe, never a boot image. Use the standalone Xtensa tools on PATH.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
unset IDF_PATH IDF_TOOLS_PATH
cd "$tmp"

# Inject a checked entry into a disposable HAL and compile a separate Blood
# caller against the scalar signatures in the generated native header.
"${ESP:-esp}" abi probe "$root" "$tmp"
if grep -Eq 'blood_(last_trap|thread|cdylib)|entry_roots' out/esp32s3_hal.h; then
    echo "unsupported runtime API in native header" >&2
    exit 1
fi
xtensa-esp32s3-elf-gcc -x c -std=c11 -Wall -Wextra -Werror -ffreestanding \
    -include out/esp32s3_hal.h -fsyntax-only /dev/null
xtensa-esp32s3-elf-gcc -nostdlib -Wl,-e,probe,--gc-sections \
    client/checked_client.o out/libesp32s3_hal.a -o client.elf
xtensa-esp-elf-nm -u client.elf > imports
test ! -s imports
xtensa-esp-elf-objdump -d --disassemble=esp32s3_checked_test client.elf > checked
grep -E '[[:space:]]break[[:space:]]+1, *15' checked
echo "Native HAL client link and checked trap instruction passed"
