# esp-hal v0.1.0-alpha

**Private draft · Source only · ESP32-S3**

Boot a Blood program on ESP32-S3 CPU0 in QEMU with the
[standalone build](docs/standalone.md). This preview includes GPIO and
signal routing, timers, I²C, SPI, DMA, UART, PWM, RMT, I²S, ADC and selected
octal PSRAM operations. Optional packages add UART formatting, backtraces,
arena allocation and a cooperative scheduler.

## Migration

Use this repository as `ESP_BLOOD_ROOT`. It owns the runtime and chip-level
API. The [PAC lock](esp-hal/esp32s3/pac.lock) ties the included register
snapshot to esp-pacs. Regeneration and the optional ESP-IDF component
adapter have separate repositories. Image tools now accept an explicit
profile. The default produces an emulator fixture only.

## Validation and limits

Run the [host and target suites](docs/ci.md) on Apple Silicon macOS.
Use the pinned compiler and Espressif tools. Test linked symbols, negative
cases, ROM boot, UART and terminal CPU0 state. Emulation cannot validate
physical pin timing or electrical behavior. Tasks share a stack. APIs
are experimental. Other chips, interrupt dispatch, radio support and
multicore operation are outside this [preview](docs/roadmap.md).

## Distribution

See [current terms](LICENSE.md) and [third-party notices](THIRD_PARTY.md).
The proposed dual license for original work is `MIT OR Apache-2.0`.
This draft grants no permission to publish.
