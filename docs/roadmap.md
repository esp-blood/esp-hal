# esp-hal roadmap

The `v0.1.0-alpha` candidate is a source preview for ESP32-S3 on Apple
Silicon macOS. Its scope is the chip SDK, the standalone CPU0 link and
the static library interface. The [coverage map](parity.md) tracks
other esp-rs capabilities as future work.

## Current scope

| Layer | Available in the candidate | Limits |
| --- | --- | --- |
| [Register access](pac.md) | Generated addresses and masks with offline consistency checks | Selected ESP32-S3 registers |
| [Native HAL](hal.md) | GPIO, routing, timer, I²C, SPI, QSPI, GDMA, UART, PWM, I²S, ADC, RMT and octal PSRAM | Polling, caller-managed peripheral ownership and explicit DMA buffer lifetimes |
| [Standalone runtime](rt.md) | CPU0 startup, exception vectors, internal RAM layout and ROM image checks | Emulator images only. No interrupt dispatch or multicore execution. |
| [Optional services](standalone.md#native-packages) | UART output, arena allocation, cooperative tasks and offline fault decoding | One shared execution stack. The application supplies scheduler ticks. |
| [Library integration](build.md) | Static archive and C header | [ESP-IDF integration](https://github.com/esp-blood/esp-idf) is separate. Applications must check the final link. |

## Source preview criteria

Before publishing a candidate, record the SDK commit, supported host,
compiler revisions, tool versions and results for each relevant check.

1. Reproduce the [host callback](build.md#test-the-sdk), [PAC](pac.md)
   and [HAL checks](hal.md#build-and-check) from a clean checkout.
   Check target symbols separately from host behavior.
2. Build the [standalone image](standalone.md#build-and-boot) without
   ESP-IDF. Compare the ELF and image and boot the test in QEMU. Run
   the startup, optional package and fault decoder suites.
3. Verify that a downstream application can consume the exact SDK
   revision. Keep that build independent of local SDK edits.
4. Review the [license inventory](licensing.md), notices, contributor
   rights, history and source archive. Exclude private files, tool caches,
   generated firmware, captures and credentials.
5. Document known limits and any skipped checks in the release notes.
   Keep the candidate private pending the owner's publication decision.

## Hardware qualification

A source preview makes no product reliability claim. Consumers own
hardware qualification and recovery procedures. Record the tested
revision, supply, wiring, flash layout, image digest and observations.
Measure timing, resource contention and stack margins on each target.
Keep the SDK's emulated images off physical hardware.

## Planned work

Each milestone needs a repeatable test before it can become a support
claim. The order below is provisional.

| Direction | Evidence to add |
| --- | --- |
| Peripheral contracts | Compare timeout, partial transfer, cancellation and recovery behavior across drivers. |
| Runtime and scheduling | Measure stack use, callback alignment and task-local state. Exercise interrupts and isolation independently. |
| More host platforms | Pin a toolchain for each host and reproduce the same archive and ROM boot checks. |
| RISC-V | Evaluate ESP32-C3 and ESP32-C6 first. Verify the ABI, register map, startup and exception handling for each chip. |
| Radio and low power | Review vendor dependencies and licenses. Verify coexistence, wake sources and power transitions on eligible hardware. |
| Family coverage | Track each processor and coprocessor separately, including its ISA, revision limits and supported features. |
