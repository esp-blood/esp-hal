# ESP32-S3 controller clocks and reset

Use these optional operations before configuring an idle controller. Each
call enables its bus clock and pulses its module reset. Repeating a call
discards the controller configuration. Keep devices deselected and bus
lines safe while changing the clock, reset and pin routing.

| Export | Module | SYSTEM bit in both registers |
| --- | --- | --- |
| `esp32s3_i2c_enable()` | I2C1 | 18 |
| `esp32s3_spi_enable()` | SPI2 | 6 |

Acquire exclusive ownership of the controller, then serialize both SYSTEM
registers against writers on either core and in interrupt handlers for the
entire call. Early startup with one writer is one way to meet this condition.
The [esp-hal peripheral guard](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src/system/mod.rs#L64-L87)
tracks peripheral use. This API relies on the caller for ownership and
locking. It cannot detect an active transfer, an IDF owner, or another
clock manager. Skip it if the platform already prepared the controller.

Both functions return 0 when all three register changes read back correctly.
A return of −3 signals a failed readback. If clock enable failed, the driver
skips reset. After requesting reset, it always attempts to release it.
On any failure keep the peripheral idle and check the clock and reset state
before retrying. The functions leave the bus clock enabled on success.
They do not select the functional clock source or configure bus timing.

The [implementation](../esp-hal/esp32s3/gates.blood) follows ESP-IDF 6.0.2
[I2C acquisition](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_driver_i2c/i2c_common.c#L114-L119)
and [SPI acquisition](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_hw_support/spi_share_hw_ctrl.c#L32-L41).
It updates only the selected bit of
[`SYSTEM_PERIP_CLK_EN0` and `SYSTEM_PERIP_RST_EN0`](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/register/soc/system_reg.h#L105-L556).
SPI0/1, DMA and timer group controls remain unchanged.

TIMG1 timer 1 requires a platform-provided group clock and released reset.
Timer 0 and the watchdog share this group. IDF coordinates their
[reference counts](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_driver_gptimer/src/gptimer_common.c#L49-L55),
and its [group reset](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_hal_timg/esp32s3/include/hal/timg_ll.h#L60-L70)
also changes watchdog state. A single channel owner cannot assume control
of the group.

The [host test](../tests/hal/gates.blood) checks register addresses, ordering,
unrelated bits and failed readbacks using fake registers. It cannot verify
clock behavior, reset pulse timing, or electrical effects on the board.
