# ESP32-S3 native HAL

One [Blood package](../esp-hal/esp32s3) implements 76 scalar functions.
The [PAC](pac.md) supplies checked register addresses and field masks.
The HAL uses two Xtensa assembly functions for ordered 32-bit register access.
The driver's register logic has no ESP-IDF driver dependency. The
[link profile](native-hal.md) determines which runtime services the application
must provide. All results below are host tests and static link checks.

## Peripheral guide

| Module | Functions | Scope and prerequisites |
| --- | ---: | --- |
| [GPIO setup](gpio-init.md) and [levels](gpio.md) | 6 | Configure 17 default or 9 additional opt-in pads, read or write 33 candidate pads after configuration. Check the board before assigning any pad. |
| [Timer](timer.md) | 6 | Start, stop and capture TIMG1 timer 1. The platform keeps the shared group clock active and releases reset. |
| [Controller gates](gates.md) | 2 | Enable and pulse reset for an idle I2C1 or SPI2 under exclusive clock control. |
| [Signal matrix](matrix.md) | 3 | Connect prepared pads to I2C1 or SPI2. Duplicate or unsupported pad numbers fail before register access. |
| [I²C](i2c.md) | 9 | I2C1 at 100 or 400 kHz. Read 1–32 bytes with or without an eight-bit register index, or write 1–30 bytes to a register. |
| [SPI](spi.md) | 6 | SPI2 mode 0 at 1 MHz. One CS0 assertion covers 1 to 64 bytes of full-duplex data. |
| [I2C0](i2c.md) | 5 | Gate, route, initialize and read or write a single register byte. |
| [SPI DMA](spi-dma.md) | 1 | Synchronous SPI2 full-duplex, 4–4,092 aligned bytes and two descriptors. |
| [QSPI](qspi.md) | 7 | SPI3 modes 0 and 3, single or quad output, 64-byte FIFO with hardware repeat for solid fills. |
| [I²S](i2s.md) | 4 | I2S0 master transmit, 16 kHz Philips stereo, 16-bit samples and a [bounded RX measurement](i2s.md#input-level). |
| [Octal PSRAM](psram.md) | 5 | SPI1 mode and data access followed by exclusive [CPU0 mapping](psram-map.md). |
| [ADC](adc.md) | 3 | ADC1 channels 0–9. Raw one-shot samples without calibration. |
| [RMT](rmt.md) | 5 | TX0 sends 1–47 pulse pairs followed by a terminator. Reserve RMT exclusively. |
| [UART](uart.md) | 4 | Poll UART0 for TX, RX or drain. Optional 115200 8N1 setup discards queued input. |
| [PWM](pwm.md) | 8 | Eight LEDC channels share four timers. Legacy calls use channel and timer zero. |
| [DMA](dma.md) | 2 | Internal DRAM copies using GDMA pair 0, trigger 9 and two caller-owned descriptors. |

The design follows the separation of peripheral ownership, routing and
drivers in [esp-hal](https://github.com/esp-rs/esp-hal/tree/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src).
In this version, the caller must reserve resources and serialize access
across cores, tasks and interrupt handlers. These functions cannot detect
another owner. SPI2 DMA and memory copies use both directions of GDMA
channel 0. I2S0 uses OUT0 for transmit and both directions for input level
measurement. Serialize these operations through completion and recovery.
A failed stop can leave buffers owned by the device.

For I2C1 and SPI2, first choose verified pads and configure their idle levels
under GPIO control. Then enable and reset the idle controller, initialize
it, connect its signals, and transfer only after each preceding operation
succeeds. A polling budget of 1–65,535 limits iterations per wait. Elapsed
time varies. A timeout can leave a transaction in progress. Follow the
controller's recovery instructions before another operation.

## Build and check

Use the [host setup](build.md#select-esp-tools) on Apple Silicon macOS.
Blood 0.0.27 runs the host tests and tools. Both target profiles use
the experimental Blood 0.0.25 fork, Espressif Clang 20.1.1 and Xtensa GCC
15.2.0. Follow the [standalone setup](standalone.md#prepare-the-tools)
to install the target compiler and put Xtensa binaries on `PATH`.

```bash
./tests/check-hal.sh host
./tests/check-hal.sh esp32s3
./tests/check-hal.sh native
./tests/check-native-hal.sh
standard=$(mktemp -d)
native=$(mktemp -d)
./tools/build-hal.sh esp32s3 "$standard"
./tools/build-hal.sh esp32s3 "$native" --native
```

Use `libesp32s3_hal.a` and `esp32s3_hal.h` from one output directory.
When upgrading from the GPIO-only preview, change includes from
`esp32s3_gpio.h` to `esp32s3_hal.h` and set the CMake package argument
to `esp32s3_hal`. The exported GPIO read and write names are unchanged.
Delete stale build outputs in your own project or select a new directory.
To roll back, restore the previous SDK pin and the matching include and
library names. No partition layout or board configuration changes are
required by the library.

## What the checks establish

- Each of the 19 [peripheral suites](../tests/hal) runs once with a mock
  `Mmio` layer. `esp stage` copies the driver sources into a temporary
  Blood package, removes export annotations and makes the memory service
  replaceable. The tests check register addresses, access order and
  fault handling.
- Separately, the host builds the ordinary and native ABI archives and
  runs their built-in tests. For each profile the linker retains all
  76 entries. A [Blood caller](../tests/hal/host) exercises GPIO and
  timer callbacks through the C ABI and checks trap status.
- The [target checks](../tests/check-hal.sh) force all 76 exports into the
  link, check the memory routines and compare dependency requirements.
  The standard relocatable object with unused sections and symbol records
  removed retains 4,460 bytes of `.tbss` and a reference to `free`.
- The native final link with `-nostdlib` retained all 76 operations in
  21,098 bytes of text, with zero data, BSS, TLS or undefined symbols.
  A second link rooted only the [Blood caller](../tests/hal/client/probe.blood)
  and retained a 134-byte GPIO read path. Both use the pinned toolchain.
  These sizes describe link probes without board startup code.
- The [fault probe](../tests/check-native-hal.sh) checks the compiler's
  generated Xtensa trap instruction in a disposable test entry. It runs offline.

Real measurements still need a verified board and safe wiring. Check pad
transitions and loopback, timer progression against an external clock,
I²C ACK and repeated START, SPI edge and CS timing, and recovery on faults.
The [separate startup profile](rt.md) uses UART0 for the [QEMU check](standalone.md).
Measure UART timing, PWM frequency and duty, DMA data integrity and abort
recovery on the intended hardware before relying on those features.
