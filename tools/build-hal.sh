#!/bin/bash
# Package Blood peripheral drivers with their Xtensa register access primitives.
set -euo pipefail

if [[ $# == 3 && $1 == esp32s3 && $3 == --native ]]; then
    exec python3 "$(dirname "$0")/build-native-hal.py" "$2"
fi
if [[ $# != 2 || $1 != esp32s3 ]]; then
    echo "usage: $0 esp32s3 <output-directory> [--native]" >&2
    exit 2
fi
root=$(cd "$(dirname "$0")/.." && pwd)
src=$root/esp-hal/esp32s3
mkdir -p "$2"
out=$(cd "$2" && pwd)
if [[ -n $(ls -A "$out") ]]; then
    echo "build-hal: expected an empty output directory" >&2
    exit 1
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export COPYFILE_DISABLE=1
"$root/tools/build-library.sh" esp32s3 esp32s3_hal "$src" "$work"
xtensa-esp32s3-elf-gcc -c "$src/mmio.S" -o "$work/mmio.o"
xtensa-esp-elf-ar rcs "$work/libesp32s3_hal.a" "$work/mmio.o"
cp "$work/libesp32s3_hal.a" "$work/esp32s3_hal.h" "$out/"
