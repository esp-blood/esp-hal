# Boot an ESP32-S3 Blood program in QEMU

The [startup profile](rt.md) loads a small CPU0 application through the chip
ROM. The build uses standalone compilers, GNU binutils and esptool. It
requires no ESP-IDF checkout, build environment, drivers, or libraries.

**Use the emulator only.** The image starts at virtual flash offset zero.
Writing it to a device would replace the bootloader. Its DIO, 40 MHz,
4 MiB profile belongs to the emulator. A physical target requires its own
flash layout, revision checks, recovery procedure and image verification.

## Prepare the tools

Use Bash on Apple Silicon macOS. Prepare the [compiler cache](build.md#prepare-a-clean-cache)
through the Espressif LLVM step. Use Python 3.12. The one-time setup
below creates a new `standalone` directory in the same cache.
The archives and digests come from Espressif's
[tool manifest](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/tools/tools.json).
The QEMU download includes the S3 ROM. Its macOS executable loads
libraries from Homebrew under `/opt/homebrew`. The first command installs
those libraries, including [SDL2 compatibility](https://formulae.brew.sh/formula/sdl2-compat).
For a fresh cache with hash-checked Python dependencies, see the
[CI setup](ci.md#host-and-xtensa-checks).

```bash
set -eo pipefail
brew install pixman libgcrypt sdl2-compat glib gettext
cache="${ESP_BLOOD_CACHE:-$HOME/Library/Caches/esp-blood-dev}"
mkdir "$cache/standalone"
(
  cd "$cache/standalone"
  curl -fL --retry 3 https://github.com/espressif/crosstool-NG/releases/download/esp-15.2.0_20251204/xtensa-esp-elf-15.2.0_20251204-aarch64-apple-darwin.tar.xz -o gcc.tar.xz
  echo '68d3fb1e75c6bb1b88c6a2c74977abd51efd09b560a99149bafdcf403cb21941  gcc.tar.xz' | shasum -a 256 -c -
  tar -xf gcc.tar.xz
  curl -fL --retry 3 https://github.com/espressif/qemu/releases/download/esp-develop-9.2.2-20250817/qemu-xtensa-softmmu-esp_develop_9.2.2_20250817-aarch64-apple-darwin.tar.xz -o qemu.tar.xz
  echo 'aa92e337461d482f5d9f31cd8efc0bd67b3de8fcfcfb567289cb43a59c184651  qemu.tar.xz' | shasum -a 256 -c -
  tar -xf qemu.tar.xz
  python_bin=$(python3.12 -c 'import os, sys; print(os.path.realpath(sys.executable))')
  "$python_bin" -m venv esptool
  esptool/bin/python -m pip install esptool==5.7.0
)
```

Return to the SDK root. In each new shell, put those tools on `PATH`.
The [bootstrap](../tools/bootstrap-compiler.sh) checks the compiler pin and
reuses an existing installation.

```bash
cache="${ESP_BLOOD_CACHE:-$HOME/Library/Caches/esp-blood-dev}"
tools="$cache/standalone"
export PATH="$tools/xtensa-esp-elf/bin:$tools/qemu/bin:$tools/esptool/bin:$PATH"
./tools/bootstrap-compiler.sh
xtensa-esp32s3-elf-gcc -dumpfullversion
qemu-system-xtensa -machine help | grep esp32s3
esptool version
```

## Build and boot

```bash
out=$(mktemp -d)
python3 tools/build_rt.py esp32s3 hello tests/rt/hello "$out"
python3 tools/verify_rt.py "$out/image.elf" "$out/image.bin"
python3 tests/rt/qemu.py "$out/image.elf" "$out/image.bin"
```

The [builder](../tools/build_rt.py) accepts a target, package name, source
directory and empty output directory. It checks the [PAC](pac.md), builds
the application and [native HAL](native-hal.md), assembles startup, links
with `-nostdlib` and packs the live segments with esptool. The independent
[verifier](../tools/verify_rt.py) checks the ELF entry, SRAM aliases, BSS,
stack, imports and TLS. It matches the ROM header and segment contents to
the ELF and checks padding, checksum and SHA-256 before writing the pair
to the output directory. Use both files from the same build.

The verifier CLI accepts only the QEMU profile. A consumer can import
`verify(elf, image, profile=...)` and pass the file bytes with an
`ImageProfile` for a different DIO header. The profile sets the size and
frequency byte, the minimum and maximum chip revisions and optional limits
on image length and memory layout. A matching image alone cannot establish
that a target can safely boot it.

The [QEMU test](../tests/rt/qemu.py) pads a disposable flash file with
`0xff`, boots it through the [emulated S3 ROM](https://github.com/espressif/esp-toolchain-docs/blob/main/qemu/esp32s3/README.md)
and reads virtual UART0. A pass requires one SPI flash boot, the ELF entry
address, one `ESP-BLOOD S3 OK` line and CPU0 stopped at `__returned`.
This test expects the [hello fixture](../tests/rt/hello/main.blood).
It never opens a host serial device.

For another allocation-free package, supply a windowed `blood_main(void)`
returning a signed 32-bit status. Keep the typed `@c_symbol` reference
shown in the fixture so the compiler emits the entry. Use individual
`extern service` declarations with the HAL's exact signatures. The linker
resolves symbol names and cannot validate argument types across packages.
Adapt the UART expectation to your application. An ordinary `@export`
entry may require runtime services unavailable in this profile.

## Run the regression suite

```bash
python3 tests/check-rt.py
```

The [suite](../tests/check-rt.py) also links a second image that checks
20 nested calls for each of `call4`, `call8` and `call12` before entering
Blood. It rejects 17 malformed ELF or image variants per build and tests
the three [failure paths](rt.md#checks). The packaged image contains no
window test wrapper. The tests make no physical boot or timing claim.

## Native packages

All optional target packages use the same two-pass scalar ABI check as the
[native HAL](native-hal.md). With the host toolchain from [build.md](build.md)
and the standalone tools above, run these from the SDK root.

```bash
python3 tests/check-packages.py host
python3 tests/check-packages.py esp32s3
python3 tests/esp-backtrace/check.py
```

The host checks the allocation model, UART bytes, task transitions and
the console service signatures against the HAL header.
The target test retains all selected exports, verifies the ELF and image
and checks the UART and CPU0 return PC in QEMU.
[esp-backtrace](esp-backtrace.md) is a separate offline tool. Its suite
exercises a Blood assertion, nested calls and malformed captures.

Pass `--with` once per package. In a normal build, the linker drops
unreachable code.

```bash
runtime=$(mktemp -d)
python3 tools/build_rt.py esp32s3 services tests/rt/services "$runtime" \
    --with esp-alloc --with esp-rtos --with esp-println
```

The [services fixture](../tests/rt/services/main.blood) allocates two
blocks from [esp-alloc](esp-alloc.md). One holds the [esp-rtos](esp-rtos.md)
table. A task sleeps across the 32-bit tick wrap while the other runs.
Both exit, both blocks are released and [esp-println](esp-println.md)
emits `TASK 2 WAKE 00000001 OK`. The application supplies ticks and task
steps.
