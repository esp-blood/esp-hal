# ESP32-S3 signal matrix

The [Blood routing functions](../esp-hal/esp32s3/matrix.blood) connect
prepared digital pads to I2C1 or SPI2. They follow the direction-specific
connections in [esp-hal](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src/gpio/interconnect.rs#L119-L157).

| Export | Connections |
| --- | --- |
| `esp32s3_i2c_route(scl, sda)` | Bidirectional SCL and SDA on I2C1 |
| `esp32s3_i2c_route_claimed(scl, sda)` | I2C1 with the additional opt-in GPIO set enabled after explicit pin claim |
| `esp32s3_spi_route(sclk, mosi, miso, cs)` | SPI2 master SCLK, MOSI and hardware CS0 outputs, MISO input |

All return 0 after the writes or −1 before any register access if a pin
is duplicated or outside the [GPIO initialization](gpio-init.md) allowlist.
Arguments and results are signed 32-bit integers. The caller must exclusively
own all selected pins, peripheral signals and the idle controller. Check the
board wiring independently. The API cannot detect other owners, check the
electrical setup, or disconnect a previous output on another pad.

## Initial connection

Use the GPIO matrix through `PIN_FUNC_GPIO`, with no RTC override or hold.
Check each operation's result before continuing. Keep the controller idle
and the pins on GPIO control through reset and peripheral setup.

- **I2C1**. Provide external pull-ups appropriate for the bus. Prepare both
  lines with `esp32s3_gpio_output(pin, 1, 1, 0)` for released open-drain
  outputs with input enabled. Enable and initialize I2C1, then call
  `esp32s3_i2c_route` before starting transfers. Both inputs connect before
  the peripheral takes over the outputs. For an extended pad such as
  GPIO39, release pad JTAG first, call `esp32s3_gpio_claim_output` for
  both open-drain lines, then use `esp32s3_i2c_route_claimed`. It checks
  pin eligibility only. Ownership stays with the caller.
- **SPI2**. Keep the active-low CS0 line high with an external pull-up
  through startup. First prepare CS as a high push-pull output. Prepare
  SCLK low for mode 0, MOSI high and MISO as an input. Enable and initialize
  SPI2. Call `esp32s3_spi_route` before starting transfers. It connects MISO,
  SCLK and MOSI before handing off CS0 to the idle peripheral. Confirm the
  actual CS and clock waveforms on hardware.

Quiesce the controller and disconnect its outputs before resetting it,
changing pins or returning the pads to other owners.

## Register evidence

The ESP32-S3 [signal map](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/include/soc/gpio_sig_map.h#L173-L204)
assigns 91 and 92 to [I2C1](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_hal_i2c/esp32s3/i2c_periph.c#L23-L30).
[SPI2](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_hal_gpspi/esp32s3/spi_periph.c#L39-L68)
uses FSPICLK 101, FSPIQ 102, FSPID 103 and FSPICS0 110.
[Input routing](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/register/soc/gpio_reg.h#L2669-L2688)
is indexed by signal. Output routing is indexed by pad.
[Output enable](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_hal_gpio/esp32s3/include/hal/gpio_ll.h#L539-L565)
comes from the peripheral with no inversion.

The [host test](../tests/hal/matrix.blood) checks exact addresses and ordering,
reserved-bit preservation, output enable and rejection before any access.
The test pins are synthetic inputs. Verify routing and timing on hardware.
