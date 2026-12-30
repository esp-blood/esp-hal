# ESP32-S3 digital GPIO initialization

[The Blood driver](../esp-hal/esp32s3/gpio_init.blood) configures one
awake, exclusively owned digital pad. It supports input, push-pull output
and open-drain output on both GPIO banks.

## Contract

| Export | Effect |
| --- | --- |
| `esp32s3_gpio_input(pin, pull)` | Disable output, clear open-drain mode and enable input. |
| `esp32s3_gpio_output(pin, initial, open_drain, pull)` | Preload the output latch and then enable output. Enable input for open drain only. |

All arguments and results are signed 32-bit integers. Pull values are 0 for neither resistor,
1 for pull-up and 2 for pull-down. Initial levels are 0 or 1. Use
`open_drain = 0` for push-pull or `1` for open drain. In open-drain mode
a level of 1 releases the line. The circuit needs an appropriate bias to
read high. A successful call returns 0 after issuing writes. Invalid
arguments return −1 before any register access.

The default pair accepts only GPIO1–2, 4–14, 17–18, 21 and 38. This is a
conservative subset of the [raw GPIO operations](gpio.md). It excludes
strapping, flash and PSRAM, USB, JTAG, UART0, crystal and differential
clock pins using the [ESP32-S3 GPIO notes](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/docs/en/api-reference/peripherals/gpio/esp32s3.inc#L251-L254)
and [esp-hal pin metadata](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-metadata/devices/esp32s3/gpio.toml#L7-L52).
The list does not establish availability on a board.

Before calling, check the schematic and obtain exclusive ownership.
Quiesce any previous peripheral and disconnect its signals. The board
must already have released pad holds and selected the
[digital domain](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_hal_gpio/esp32s3/include/hal/rtc_io_ll.h#L68-L90).
Keep concurrent code and interrupt handlers from changing the same pad.
A reconfiguration can leave the line briefly undriven. External bias and
the attached circuit determine its level during that interval.

## Opt in to additional pads after boot

Use `esp32s3_gpio_claim_input(pin, pull)` and
`esp32s3_gpio_claim_output(pin, initial, open_drain, pull)` only after
reserving the pad. The arguments, results and sequence match the default
pair. The caller is responsible for ownership and electrical checks.
These calls neither arbitrate access nor remember a reservation.

Both claim functions accept the 17 default pads plus the nine below.
The [ESP32-S3 TRM v1.8](https://documentation.espressif.com/esp32-s3_technical_reference_manual_en.pdf)
lists function 1 in Table 6.12-1. See sections 6.10.2, 8.1 and 8.4 for
power domains and strapping. Confirm the exact part and circuit first.

| Pads | Before using a claim function |
| --- | --- |
| 15, 16 | Confirm the external 32 kHz crystal is absent or disconnected. Release RTC control and select the digital domain. |
| 39 to 42 | Release pad JTAG and disconnect any debugger driving MTCK, MTDO, MTDI or MTMS. Check other peripheral use, including SUBSPICS1 on GPIO39. |
| 45 | Wait until the reset strap has latched. Check VDD_SPI selection and ensure the external circuit presents the correct strap level at every reset. |
| 47, 48 | Verify both differential clock functions are unused. Check the pad supply and pull-up voltage. The [S3 datasheet v2.2](https://documentation.espressif.com/esp32-s3_datasheet_en.pdf), page 18, notes 3 and 4, identifies 1.8 V operation on ESP32-S3R8V and ESP32-S3R16V. |

The driver does not change power domains, clock sources, strapping or
eFuses. A claim leaves the I2C1 and SPI2 [routing policy](matrix.md)
unchanged. Each peripheral validates its own supported pads.

## Sequence and tests

The driver clears the selected output enable bit with a write-one-to-clear
operation. It routes signal 256 to the pad with software output enable and
clears both inversion flags. It then updates the open-drain bit and
[IO_MUX function, pull and input fields](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/register/soc/io_mux_reg.h#L41-L70).
The driver preserves unrelated fields, including drive strength, sleep
settings, input filtering and interrupt configuration. Like
[esp-hal Output::new](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src/gpio/mod.rs#L672-L680),
it writes the requested initial level before enabling an output.

The [host test](../tests/hal/gpio_init.blood) checks every register access for
the 17 default pins and 26 opt-in pins, three pull choices, two register starting patterns,
one input mode and four output combinations. It also checks rejection
before register access, including attempts to route the extra pads using
the original I2C1 and SPI2 functions. Target compilation and linker
inspection cannot establish voltage levels, transition timing or loopback.
