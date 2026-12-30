<h1 align="center">esp-hal</h1>
<p align="center"><strong>Bare-metal Blood for ESP32-S3</strong></p>
<p align="center">
  <a href="docs/standalone.md">QEMU guide</a> ·
  <a href="docs/hal.md">Peripheral APIs</a> ·
  <a href="docs/architecture.md">Architecture</a> ·
  <a href="RELEASE_NOTES.md">Release notes</a> ·
  <a href="README.zh_CN.md">简体中文</a>
</p>

**esp-blood/esp-hal** is an experimental hardware abstraction layer and
runtime for the [Blood programming language](https://github.com/anomalyco/blood).
The ESP32-S3 ROM loads your program into internal RAM. The runtime initializes
CPU0 and calls `blood_main`. The standalone build needs no ESP-IDF installation.

> **Private source candidate · v0.1.0-alpha**
> The current target is ESP32-S3 CPU0 (Xtensa). The compiler bootstrap runs
> on Apple Silicon macOS. APIs may change. Keep the candidate private under
> the [current terms](LICENSE.md).

## Boot a console program in QEMU

Start at the repository root on an Apple Silicon Mac with Bash, Xcode
Command Line Tools, Homebrew and Python 3.12. The [installer](tools/ci/install.sh)
downloads and checks the toolchain, then builds the Xtensa compiler.
Allow several GB of free space. Run this step once with a new cache path outside a Git checkout.

```bash
brew install pixman libgcrypt sdl2-compat glib gettext
export ESP_BLOOD_CACHE="$HOME/Library/Caches/esp-hal-alpha"
bash tools/ci/install.sh
```

In the same shell, build the [console example](tests/rt/hello/main.blood)
and boot it from virtual flash. To reuse the cache in another shell, set
`ESP_BLOOD_CACHE` to the same path and repeat only this block.

```bash
tools="$ESP_BLOOD_CACHE/standalone"
export PATH="$tools/xtensa-esp-elf/bin:$tools/qemu/bin:$tools/esptool/bin:$PATH"
out=$(mktemp -d)
python3 tools/build_rt.py esp32s3 hello tests/rt/hello "$out"
python3 tools/verify_rt.py "$out/image.elf" "$out/image.bin"
python3 tests/rt/qemu.py "$out/image.elf" "$out/image.bin"
```

The last command checks for a single ROM flash boot, one `ESP-BLOOD S3 OK`
line on UART0 and CPU0 stopped at `__returned`. Checking the program counter
catches a failure that happens after the last byte leaves the UART.

**Keep `image.bin` in QEMU.** It starts at virtual flash offset zero. Writing
it to physical flash would replace the bootloader.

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
`@c_symbol` reference in the full source. Change the expected UART marker
in the [QEMU test](tests/rt/qemu.py) if you change the greeting.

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

The installer above includes the host compiler. For host checks alone,
follow the [host setup](docs/build.md#prepare-a-clean-cache). Run at the
repository root with `cc` and Python 3.12 on `PATH`.

```bash
./tests/check-sdk.sh host
python3 tests/check-pac.py --blood
./tests/check-hal.sh host
python3 tests/check-packages.py host
```

These checks cover the C callback ABI, [register constants](docs/pac.md),
simulated peripherals and service behavior. See [CI](docs/ci.md) for test
coverage and [the target suites](docs/standalone.md#run-the-regression-suite)
for Xtensa and QEMU. Measure electrical behavior and timing separately on hardware.

## Related repositories

[esp-pacs](https://github.com/esp-blood/esp-pacs) generates the register
snapshot included here. [esp-idf](https://github.com/esp-blood/esp-idf)
integrates a [Blood static library](docs/build.md) into an ESP-IDF component.
Neither checkout is required to boot the console example.

Read the [contribution guide](CONTRIBUTING.md) and [license inventory](docs/licensing.md)
before submitting changes.
