#!/bin/bash
# Exercise the CPU0 linker contract with a tiny windowed function and bad inputs.
set -euo pipefail
rt=$(cd "$(dirname "$0")/../esp-rt/esp32s3" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
cc=xtensa-esp32s3-elf-gcc
"$cc" -c "$rt/start.S" -o start.o
cat > fixture.S <<'ASM'
.section .text.blood_main,"ax",@progbits
.balign 4
.global blood_main
blood_main:
    entry a1, 32
    movi a2, 0
    retw.n
.section .bss.fixture,"aw",@nobits
.global scratch
scratch:
    .space 7
.section .note.GNU-stack,"",@progbits
ASM
"$cc" -c fixture.S -o fixture.o
link() {
    "$cc" -nostdlib -static -Wl,--gc-sections,-u,scratch -T "$rt/ram.ld" start.o fixture.o "$@" -o test.elf
}
link
xtensa-esp-elf-nm -n test.elf > symbols
xtensa-esp32s3-elf-objdump -d test.elf > disassembly
python3 - <<'PY'
from pathlib import Path
import re

symbols = {name: int(value, 16) for value, _, name in
           (line.split() for line in Path("symbols").read_text().splitlines())}
base = symbols["__vectors"]
if base % 1024 or symbols["_start"] < base + 1024:
    raise SystemExit("Vector table alignment or size")
asm = Path("disassembly").read_text()
for index in range(16):
    if index == 14:  # No S3 vector at 0x380.
        continue
    address = base + index * 64
    instruction = "s32e" if index % 2 == 0 else "l32e"
    if index >= 6:
        instruction = "movi"
    if not re.search(rf"^\s*{address:x}:\s+\w+\s+{instruction}\b", asm, re.M):
        raise SystemExit(f"Missing vector at {address:#x}")
if not re.search(r"\bcall[48]\s+\w+ <blood_main>", asm):
    raise SystemExit("Missing Blood entry call")
if not (symbols["__bss_start"] <= symbols["scratch"] and
        symbols["scratch"] + 7 <= symbols["__bss_end"] <= symbols["__stack_bottom"] and
        symbols["__bss_end"] % 4 == 0 and symbols["__stack_top"] % 16 == 0):
    raise SystemExit("Invalid BSS or stack")
PY

reject() {
    printf '%s\n' "$1" | "$cc" -x assembler -c -o bad.o -
    if link -Wl,-u,bad bad.o >log 2>&1; then
        echo "Accepted $2" >&2
        exit 1
    fi
    grep -Fq "$2" log || { cat log >&2; exit 1; }
}
reject '.section .tbss.bad,"awT",@nobits
.global bad
bad: .space 4' 'TLS'
reject '.section .bss.bad,"aw",@nobits
.global bad
bad: .space 131072' 'stack'
reject '.section .alien,"a",@progbits
.global bad
bad: .long 1' 'unexpected loadable section'
reject '.section .init_array,"aw",@init_array
.global bad
bad: .long 0' 'constructors'
echo 'ESP32-S3 vectors, windowed call, BSS and linker rejection checks passed'
