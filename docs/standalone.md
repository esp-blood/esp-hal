# Boot an ESP32-S3 Blood program in QEMU

The [startup profile](rt.md) loads a small CPU0 application through the chip
ROM. Host Blood 0.0.27 runs the build, image and emulation commands in
[esp-tools](build.md#select-esp-tools). The pinned Blood 0.0.25 fork
compiles for Xtensa. The build requires no ESP-IDF checkout or libraries.

**Use the emulator only.** The image starts at virtual flash offset zero.
Writing it to a device would replace the bootloader. Its DIO, 40 MHz,
4 MiB profile belongs to the emulator. A physical target requires its own
flash layout, revision checks, recovery procedure and image verification.

## Prepare the tools

Use Bash on Apple Silicon macOS. For a fresh install, follow the
[quick start](../README.md#boot-a-console-program-in-qemu). If you used
that installer, skip the manual downloads below.

For manual setup, prepare the [compiler cache](build.md#prepare-a-clean-cache)
through the Espressif LLVM step. Return to the SDK root. This one-time
setup creates a new `standalone` directory in the same cache.
The archives and digests come from Espressif's
[tool manifest](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/tools/tools.json).
The QEMU download includes the S3 ROM. Its macOS executable loads
libraries from Homebrew under `/opt/homebrew`. The first command installs
those libraries, including [SDL2 compatibility](https://formulae.brew.sh/formula/sdl2-compat).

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
)
```

From the SDK root in each new shell, set `ESP_BLOOD_CACHE` to your
chosen path, [select esp-tools](build.md#select-esp-tools) and run the
following commands. The [bootstrap](../tools/bootstrap-compiler.sh)
checks the compiler pin and reuses an existing installation.

```bash
cache="${ESP_BLOOD_CACHE:-$HOME/Library/Caches/esp-blood-dev}"
tools="$cache/standalone"
export PATH="$tools/xtensa-esp-elf/bin:$tools/qemu/bin:$PATH"
./tools/bootstrap-compiler.sh
xtensa-esp32s3-elf-gcc -dumpfullversion
qemu-system-xtensa -machine help | grep esp32s3
```

## Build and boot

```bash
out=$(mktemp -d)
esp build esp32s3 hello tests/rt/hello "$out"
esp verify "$out/image.elf" "$out/image.bin"
esp qemu "$out/image.elf" "$out/image.bin"
```

Run `esp build` from the SDK root with a target, package name, source
directory and empty output directory. From another directory, use
`esp build --sdk "$sdk"` with an absolute SDK path before the four
arguments. The builder checks the [PAC](pac.md), builds the application
and [native HAL](native-hal.md), assembles startup and links with
`-nostdlib`. It runs `esp pack` to turn live ELF segments into a ROM
image and `esp verify` to check the pair. Use both files from the same build.

The verifier checks the ELF entry, SRAM aliases, BSS, stack, imports and
TLS. It matches the ROM header and segment contents to the ELF and checks
padding, checksum and SHA-256. The default image profile targets QEMU.
For another DIO profile, supply the same `--profile SIZE_FREQ MIN MAX MAXBYTES`
to the build and verification commands. Use decimal values for the combined
size and frequency byte, minimum and maximum chip revisions and maximum
image length in bytes. This enables stricter layout checks. A matching
image alone cannot establish that a target can safely boot it.

`esp qemu` pads a disposable flash file with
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
Pass the expected UART line to `esp qemu` with `--expect`. The command
adds the final CRLF. An ordinary `@export` entry may require runtime
services unavailable in this profile.

## Run the regression suite

```bash
esp run tests/runtime
```

The [suite](../tests/runtime) checks the layout and links both the
console program and a second image that exercises 20 nested calls for
each of `call4`, `call8` and `call12` before entering Blood. It runs
`esp verify --self-test` on each pair to check rejection of malformed
ELFs and images, then tests the three [failure paths](rt.md#checks).
The packaged image contains no window test wrapper. The tests make no
physical boot or timing claim.

## Native packages

All optional target packages use the same two-pass scalar ABI check as the
[native HAL](native-hal.md). Run the following from the SDK root. The
first command needs only the [host tools](build.md#select-esp-tools).
The other two also use the Xtensa toolchain and QEMU.

```bash
esp run tests/packages host
esp run tests/packages esp32s3
esp run tests/esp-backtrace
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
esp build esp32s3 services tests/rt/services "$runtime" \
    --with esp-alloc --with esp-rtos --with esp-println
esp qemu "$runtime/image.elf" "$runtime/image.bin" --expect "TASK 2 WAKE 00000001 OK"
```

The [services fixture](../tests/rt/services/main.blood) allocates two
blocks from [esp-alloc](esp-alloc.md). One holds the [esp-rtos](esp-rtos.md)
table. A task sleeps across the 32-bit tick wrap while the other runs.
Both exit, both blocks are released and [esp-println](esp-println.md)
emits `TASK 2 WAKE 00000001 OK`. The application supplies ticks and task
steps.
