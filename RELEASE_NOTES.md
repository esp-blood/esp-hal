# esp-hal v0.1.0-alpha

**Source only · ESP32-S3**

Build a bare-metal [Blood console program](README.md#boot-a-console-program-in-qemu)
and boot it on ESP32-S3 CPU0 in QEMU. Use `esp build` to create the ELF and
ROM image, `esp verify` to check the pair and `esp qemu` to boot the image.
The [standalone build](docs/standalone.md) needs no ESP-IDF installation.
Its default image is for the emulator only. **Do not flash it to a board.**

The [HAL](docs/hal.md) exposes 76 functions for GPIO, signal routing, timers,
I²C, SPI, QSPI, DMA, UART, PWM, RMT, I²S, ADC and selected octal PSRAM
operations. [Optional packages](docs/standalone.md#native-packages) provide
UART formatting, offline backtraces, arena allocation and cooperative tasks
that share one stack.

## Migration

Set `ESP_BLOOD_ROOT` to this SDK checkout. Select [esp-tools](docs/build.md#select-esp-tools)
at the commit in [tools.rev](tools.rev). Keep these revisions together when
upgrading or rolling back. Host tools and mocks use Blood 0.0.27. Xtensa
builds use the pinned Blood 0.0.25 compiler fork on Apple Silicon macOS.

The [PAC lock](esp-hal/esp32s3/pac.lock) records the generator revision
and the digest of the bundled register snapshot. Use [esp-pacs](https://github.com/esp-blood/esp-pacs)
for regeneration and [esp-idf](https://github.com/esp-blood/esp-idf) to link a
Blood archive into an ESP-IDF component.

## Validation and limits

- [Offline CI](docs/ci.md) checks source files, package declarations and the register snapshot. The default workflow skips the optional native job.
- [Host tests](README.md#run-the-host-checks) exercise callbacks and simulated peripherals. Xtensa link checks inspect the exported symbols and image layout.
- [QEMU tests](docs/standalone.md#run-the-regression-suite) check ROM boot, UART0 output, CPU0 return state and startup failures. Pin timing and electrical behavior require separate measurements on the target board.

APIs may change. Other chips, interrupt dispatch, radio support and
multicore operation are outside this [preview](docs/roadmap.md).

## License

Original source is available under [MIT OR Apache-2.0](LICENSE.md).
See [third-party notices](THIRD_PARTY.md) for separate terms.
