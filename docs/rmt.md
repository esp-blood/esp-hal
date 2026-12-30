# ESP32-S3 RMT TX0

The [Blood driver](../esp-hal/esp32s3/rmt.blood) sends one finite frame
from RAM block 0. Reserve **the entire RMT peripheral** before initialization.
The [SYSTEM reset](gates.md) affects every channel and the driver replaces
the shared clock and disables RMT interrupts. Serialize the complete
transaction, pad changes and SYSTEM writes across cores and interrupts.
Keep APB at 40 MHz or faster and XTAL at 40 MHz throughout. Avoid sleep
and clock changes while a frame is staged or transmitting.

## Operations

| Export | Effect |
| --- | --- |
| `esp32s3_rmt_init()` | Reset the idle controller, select XTAL, set TX0 to idle low and clear all 48 words. |
| `esp32s3_rmt_route(pin)` | Route TX0 through the GPIO matrix to a prepared push-pull output. |
| `esp32s3_rmt_stage(index, word)` | Write and read back two packed pulses at index 0–46. |
| `esp32s3_rmt_send(count, polls)` | Check the first 1–47 words, append a zero end marker and wait for TX end and idle. |
| `esp32s3_rmt_stop(polls)` | Request a synchronized stop, wait for idle and discard the staged frame. |

All arguments and results use signed 32-bit integers except `word`, which
uses an unsigned 32-bit integer. Check each result before continuing.
Prepare a verified free pad low via [GPIO](gpio-init.md) before routing.
Use `esp32s3_gpio_output(pin, 0, 0, 0)` for ordinary pads. Extended pads
require the explicit `esp32s3_gpio_claim_output(pin, 0, 0, 0)` call after
checking boot, voltage and alternate-function restrictions, including JTAG
release where applicable. The route call assumes the caller owns the pad.
It cannot verify a prior claim. Routes persist after send and stop. Return
each routed pad to GPIO control before resetting RMT or changing owners.

## Encoding

The channel divides 40 MHz by two. One tick is nominally 50 ns. Bits
14–0 hold the first duration and bit 15 its level. Bits 30–16 hold the
second duration and bit 31 its level. Each duration must be 6–32,767
ticks. The lower bound exceeds 275 ns at a 40 MHz APB clock under equations
37.1–2 of the [ESP32-S3 TRM v1.8](https://documentation.espressif.com/esp32-s3_technical_reference_manual_en.pdf).
For example, `0x00128007` requests 350 ns high followed by 900 ns low.
The caller supplies protocol-specific bit order and any low gap between
frames. No wrap, carrier, DMA or receive mode is enabled.

## Results and recovery

- `0` means the requested operation completed. A successful send or
  successful stop discards **all** staged words, including unused entries.
- `-1` means invalid arguments. The driver skips MMIO.
- `-2` means send timed out and the driver confirmed a stop. Restage the
  entire frame before retrying. A partial waveform may have reached the pad.
- `-3` means a missing clock, reset or profile mismatch, a busy channel or
  an incomplete frame. Check ownership and state before retrying. A failed
  init may leave the module partially configured.
- `-4` means a RAM readback failure, a stale event that could not be cleared
  or a TX fault. A fault detected during TX triggers a bounded stop.
  A failed cleanup can leave old pulses in RAM even if the frame went out.
  Reinitialize the idle peripheral before further use.
- `-5` means stop could not be confirmed. The driver leaves RAM untouched
  after requesting stop. Do not reuse the channel until a bounded stop
  succeeds or the platform resets the peripheral safely.

A budget of 1–65,535 iterations applies separately to TX and any stop wait.
It sets no wall-clock duration. Long pulses can exhaust the budget.

## Evidence

The design follows [esp-hal RMT](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src/rmt.rs)
and the [ESP32-S3 low-level register sequence](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_hal_rmt/esp32s3/include/hal/rmt_ll.h).
The [host fake](../tests/hal/rmt.blood) checks ordered register access, pulse
bounds, end markers, missing data, timeouts, errors and cleanup. See the
[HAL checks](hal.md#build-and-check) for linkage. On hardware, confirm
TX RAM readback, the idle state encoding, stop completion, pad levels,
tick widths and frame lengths with a logic analyzer. Test each LED
protocol independently.
