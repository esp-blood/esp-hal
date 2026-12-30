<h1 align="center">esp-hal</h1>
<p align="center"><strong>Bare-metal Blood for ESP32-S3</strong></p>
<p align="center">
  <a href="docs/standalone.md">QEMU guide</a> ·
  <a href="docs/hal.md">Peripheral APIs</a> ·
  <a href="docs/architecture.md">Architecture</a> ·
  <a href="RELEASE_NOTES.md">Release notes</a> ·
  <a href="README.zh_CN.md">简体中文</a>
</p>

**esp-blood/esp-hal** is a bare-metal ESP32-S3 hardware abstraction layer
(HAL) and runtime for the [Blood programming language](https://github.com/anomalyco/blood).
Build a console program and boot it in QEMU without a board or ESP-IDF.
The emulated ROM loads the program into internal RAM. The runtime then
initializes CPU0 and calls `blood_main`.

> **Source preview · v0.1.0-alpha**
>
> This release targets ESP32-S3 CPU0 (Xtensa). The compiler bootstrap
> requires Apple Silicon macOS. APIs may change. [MIT OR Apache-2.0](LICENSE.md).

## Boot a console program in QEMU

Start in the repository root on an Apple Silicon Mac. You need Bash, Git,
Xcode Command Line Tools and Homebrew. Place a clean, trusted checkout of
[esp-tools](https://github.com/esp-blood/esp-tools) in `../esp-tools` at the
commit in [tools.rev](tools.rev). The build commands check this revision
before running `esp`.

The first installation needs network access and several GB of free space.
Choose an absolute path outside Git for `ESP_BLOOD_CACHE`. The directory
must not exist yet. The [installer](tools/ci/install.sh) verifies the host
Blood 0.0.27 and Espressif downloads, then builds the pinned Blood 0.0.25
fork for Xtensa. Run this block once.

```bash
brew install pixman libgcrypt sdl2-compat glib gettext
export ESP_BLOOD_CACHE="$HOME/Library/Caches/esp-hal-alpha"
bash tools/ci/install.sh
```

In the same shell, build the [console example](tests/rt/hello/main.blood)
and boot it from virtual flash. To reuse the cache in another shell, set
`ESP_BLOOD_CACHE` to the same path and repeat only this block.

```bash
set -eo pipefail
test -x ../esp-tools/bin/esp
test "$(git -C ../esp-tools rev-parse HEAD)" = "$(cat tools.rev)"
export ESP="$PWD/../esp-tools/bin/esp"
export BLOOD="$ESP_BLOOD_CACHE/blood-host/blood"
tools="$ESP_BLOOD_CACHE/standalone"
export PATH="$PWD/../esp-tools/bin:$tools/xtensa-esp-elf/bin:$tools/qemu/bin:$PATH"
out=$(mktemp -d)
esp build esp32s3 hello tests/rt/hello "$out"
esp verify "$out/image.elf" "$out/image.bin"
esp qemu "$out/image.elf" "$out/image.bin"
```

`esp verify` compares the ELF with the ROM image. `esp qemu` checks for
one flash boot, the ELF entry address, one `ESP-BLOOD S3 OK` line on UART0
and CPU0 stopped at `__returned`. Checking the program counter catches
failures after the last byte leaves the UART.

**Use this `image.bin` only in QEMU.** It starts at virtual flash offset
zero. Writing it at that offset on a board would replace the bootloader.

### How the greeting reaches UART0

The [hello package](tests/rt/hello/main.blood) binds `Console` to the
[UART driver](docs/uart.md). Its entry function reuses the ROM console,
checks each write and waits for transmission to finish.

```blood
@c_fn("blood_main", signal_safe: true)
pub fn boot() -> i32 needs { Console } {
    let greeting = b"ESP-BLOOD S3 OK\r\n"
    for i in 0u64..greeting.len() {
        if Console.write(greeting[i].to_i32(), 65535) != 0 { return -1 }
    }
    Console.flush(65535)
}
```

To adapt the example, keep the service declarations and the typed
`@c_symbol` reference in the full source. If you change the greeting, pass the new
line without the final CRLF to [`esp qemu`](docs/standalone.md#build-and-boot)
with `--expect`.

## Find a driver or service

| Task | Start here |
| --- | --- |
| Configure pins and timing | [GPIO](docs/gpio-init.md) · [Signal matrix](docs/matrix.md) · [Timer](docs/timer.md) · [PWM](docs/pwm.md) · [RMT](docs/rmt.md) |
| Move data | [I²C](docs/i2c.md) · [SPI](docs/spi.md) · [QSPI](docs/qspi.md) · [DMA](docs/dma.md) · [SPI DMA](docs/spi-dma.md) |
| Sample signals and use memory | [ADC](docs/adc.md) · [I²S](docs/i2s.md) · [Octal PSRAM](docs/psram.md) |
| Link and debug | [CPU0 startup](docs/rt.md) · [Native HAL](docs/native-hal.md) · [Offline backtrace](docs/esp-backtrace.md) |
| Add optional services | [UART formatting](docs/esp-println.md) · [Arena allocator](docs/esp-alloc.md) · [Cooperative scheduler](docs/esp-rtos.md) |

The [HAL](docs/hal.md) exposes 76 scalar functions. Callers reserve peripherals,
serialize access and retain DMA buffers until ownership returns. The runtime
uses one CPU and has no interrupt dispatch. [Coverage](docs/parity.md) tracks
the esp-rs references and the [roadmap](docs/roadmap.md) lists planned work.

## Run the host checks

Run these commands at the repository root in the same shell.
For host checks alone, follow the [host setup](docs/build.md#prepare-a-clean-cache)
and [select esp-tools](docs/build.md#select-esp-tools). You can skip
the Xtensa compiler and QEMU.

```bash
esp run tools/ci/check
./tests/check-sdk.sh host
esp run tests/pac --blood
./tests/check-hal.sh host
esp run tests/packages host
```

The host tests check callbacks and [register constants](docs/pac.md).
They simulate peripherals and services with Blood mocks. See [CI](docs/ci.md)
for coverage and [the target suites](docs/standalone.md#run-the-regression-suite)
for Xtensa and QEMU. Measure electrical behavior and timing separately on
hardware.

## Related repositories

- [esp-pacs](https://github.com/esp-blood/esp-pacs) generates the register snapshot included here.
- [esp-idf](https://github.com/esp-blood/esp-idf) links a [Blood static library](docs/build.md) into an ESP-IDF component.
- [demos](https://github.com/esp-blood/demos) includes a Watcher application built with this SDK.

The console example only needs this SDK and the pinned tools.
See the [esp-blood project index](https://github.com/esp-blood/esp-blood) for related repositories.

Read the [contribution guide](CONTRIBUTING.md) and [license inventory](docs/licensing.md)
before submitting changes.
