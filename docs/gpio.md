# Native GPIO on ESP32-S3

The [initializer](gpio-init.md) sets up eligible digital pads. The lower-level
read and write APIs operate on an already configured pin. Both live in the
[ESP32-S3 HAL package](hal.md). Use its build commands for either profile.
The SDK checks use simulated register access.

## Interface and limits

The caller must already own the pin and set up its mux and direction.
Check the board schematic and boot configuration for each use. The driver
does not detect conflicts with peripherals, strapping pins, USB, or JTAG.
Do not share a pad with another driver.

| Blood function | Export | Result |
| --- | --- | --- |
| `read(pin)` | `esp32s3_gpio_read` | 0 or 1 from the input register, −1 for an excluded pin |
| `write(pin, level)` | `esp32s3_gpio_write` | 0 after issuing a latch write, −1 for an excluded pin or a level outside 0 and 1 |

All public arguments and results are signed 32-bit integers. A write result
does not verify voltage at a pad. A disabled input can read as zero. The
target compiler's generated header includes host runtime helpers that may
be absent on Xtensa. Do not rely on host trap queries in device code.

The [ESP32-S3 capability mask](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/include/soc/soc_caps.h#L181-L190)
includes 0–21 and 26–48 for input and output. The driver also excludes
26–37 because they can be wired to [flash or PSRAM](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/docs/en/api-reference/peripherals/gpio/esp32s3.inc#L252-L254).
The remaining 33 numbers are candidates only. GPIO46 has a strapping
role at reset. Board-specific restrictions still apply after boot.

## Implementation and verification

As in the [esp-hal GPIO implementation](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src/gpio/mod.rs#L1948-L1962),
the pin selects a bank and a bit within it. [Blood](../esp-hal/esp32s3/gpio.blood)
checks the arguments, chooses the register and constructs an unsigned mask.
A single write to W1TS or W1TC sets or clears the selected bit without a
read-modify-write. The offsets below come from the
[register definitions](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/register/soc/gpio_reg.h)
relative to [GPIO base `0x60004000`](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/register/soc/reg_base.h).

| Operation | Bank 0 | Bank 1 |
| --- | --- | --- |
| Sample input | `0x3c` | `0x40` |
| Set output | `0x08` | `0x14` |
| Clear output | `0x0c` | `0x18` |

The [pinned compiler](https://github.com/mutatrum/blood/blob/8521d2dbd97fa33a1e9e7880b8ab32edcc11819b/compiler/resolve/names.blood#L127-L134)
restricts volatile intrinsics to trusted packages. [Two assembly routines](../esp-hal/esp32s3/mmio.S)
implement the windowed ABI with `memw` followed by a single aligned word
load or store. They contain no pin or register policy.

- [Host tests](../tests/hal/gpio.c) replace both memory operations with
  fakes. For 67 pin inputs they check two reads, two valid-level writes and
  four invalid-level writes each. They check final addresses, masks, exact
  access counts, trap status, and rejection before any access.
- [Target tests](../tests/check-hal.sh) link the archive into an Xtensa
  relocatable object and inspect its architecture, register literals, relocation
  targets and load/store instructions. The [runtime checks](native-hal.md)
  also inspect the final freestanding link. Physical loopback, reset and
  electrical behavior still need a verified pin assignment.
