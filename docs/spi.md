# Native ESP32-S3 SPI2 master

The [Blood driver](../esp-hal/esp32s3/spi.blood) exchanges **1 to 64 bytes per
hardware CS0 assertion**. It uses separate MOSI and MISO lines in full
duplex, MSB first, mode 0. The target rate is 1 MHz from the 40 MHz
crystal. CS0 is active low with one clock of setup and one clock of hold.
Choose a device compatible with these timings. CS returns high after each successful
exchange. Separate exchanges cannot share one assertion.

## Before use

1. Reserve SPI2 and four suitable, distinct pins. Check the board schematic,
   boot functions, signal levels and timing. Keep the device deselected
   during setup. Never take SPI2 from a display driver or another owner.
2. [Prepare the pads](matrix.md) under GPIO control. Keep CS high with
   external bias at startup. Configure CS high, SCLK low and MOSI high
   as push-pull outputs. Configure MISO as an input. Check every result.
3. Enable the SPI2 bus clock and pulse the controller reset with
   `esp32s3_spi_enable()` under the shared clock/reset lock. Keep the clock
   running and serialize every call. This driver never accesses SPI0 or SPI1.
4. Call `esp32s3_spi_init(polls)` once and check for zero. Then connect the
   [SPI2 signals](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_hal_gpspi/esp32s3/spi_periph.c#L36-L68)
   with `esp32s3_spi_route(sclk, mosi, miso, cs)`. Require success before any
   transfer. The driver relies on the caller to maintain this configuration.

## Transfers

The driver resets the three asynchronous FIFOs after loading the data
registers and before starting each transfer. This follows the full-duplex
master procedure in the [S3 TRM](https://documentation.espressif.com/esp32-s3_technical_reference_manual_en.pdf),
section 30.5.8.3. Confirm the first and last bytes under continuous transfers on silicon.

Hold exclusive access through the last result read. Preparing a frame and
using the single-byte API both discard the previous frame and its results.

`esp32s3_spi_transfer(value, polls)` takes one byte in 0 to 255 and returns
the simultaneous receive byte or a negative error. It selects eight clocks
even after a longer exchange.

For a frame of 1 to 64 bytes, follow these steps. Stop on any nonzero
status in steps 1 to 3.

1. `esp32s3_spi_prepare(count)` sets the frame length in bytes. It clears
   every word in the frame. An unstaged word sends zeros.
2. `esp32s3_spi_stage(index, word)` writes one unsigned 32-bit word.
   Word indices start at zero and end at `(count - 1) / 4` rounded down.
   You may replace a word before starting the exchange.
3. `esp32s3_spi_exchange(polls)` issues one full-duplex transaction.
   Prepare a new frame before each exchange. The latched completion flag
   blocks a second launch of received data.
4. `esp32s3_spi_result(index)` returns an unsigned 32-bit receive word.
   Only read valid indices after a successful exchange. An invalid or
   unavailable word returns zero, which is also valid data. Check the
   status in step 3 to decide whether the frame succeeded.

Pack the earliest byte into bits 7 through 0 of each word. The controller
shifts each byte MSB first. For a five-byte frame, staging `0x44332211`
then `0x00000055` sends `11 22 33 44 55` in hexadecimal. The driver
masks unused high bytes in the last word on both transmit and receive.

## Errors and timeouts

All arguments except `word` are signed 32-bit integers. Each wait accepts
1 to 65,535 polling iterations. Elapsed time depends on the clock.
Initialization waits for UPDATE. A transfer can spend the budget twice,
first on UPDATE and then on completion and idle.

| Result | Meaning |
| --- | --- |
| −1 | Invalid length, word index, byte or poll budget. No register writes. |
| −2 | Wait exhausted. An operation may still be active. |
| −3 | USR or UPDATE active at entry. No register writes. |
| −4 | Master TX FIFO underrun or RX FIFO overflow. Discard the frame. |
| −5 | No prepared frame. Check the call order and prepare a fresh frame. |

A timeout does not cancel a transaction or guarantee CS release. On timeout
or a FIFO fault, stop issuing transfers and check idle and chip select before
resetting the controller and repeating setup. Follow the device's own recovery
procedure. Do not assume that a failed transfer had no external effect.

## Evidence

The [S3 clock tree](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/include/soc/clk_tree_defs.h#L356-L365)
and [clock fields](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/register/soc/spi_reg.h#L160-L195)
give a divisor of 1 × 40 and a high period of 20 source clocks.
The [esp-hal transfer sequence](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src/spi/master/low_level/mod.rs#L839-L862)
and [Espressif low-level routines](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_hal_gpspi/esp32s3/include/hal/spi_ll.h#L280-L311)
inform synchronization and phase selection. Blood clears only stale completion
and FIFO fault flags before launch. It reads the latched status after the
command register and accepts data only when idle, done and fault-free.

The [S3 buffer limit](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/include/soc/soc_caps.h#L286)
is 64 bytes. The [esp-hal FIFO code](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src/spi/master/low_level/mod.rs#L313-L410)
uses little-endian words and handles the final partial word separately.

The [host test](../tests/hal/spi.blood) checks all 64 frame lengths, register
order, invalid parameters, busy hardware, timeouts, late faults and
single-byte transfers after a full frame. Real loopback, wire timing
and recovery remain unverified.
