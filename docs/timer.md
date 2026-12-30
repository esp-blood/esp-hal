# ESP32-S3 timer

This driver turns timer 1 in timer group 1 (TIMG1/T1) into a free-running
54-bit up-counter. A capture latches both words in hardware. Calls use a
scalar ABI, with no shared software cache or output pointers.

## Before use

Reserve T1 exclusively, including its interrupt, before calling any function.
Keep the TIMG1 clock enabled and reset released. Coordinate the clock and
reset with the owners of T0 and the watchdog. Resetting or gating a shared
group can disrupt either one. In an ESP-IDF system, leave a channel managed
by GPTimer or another service under that service's control.

The driver selects the channel's APB clock. Ticks per second equal the actual
APB frequency divided by the chosen prescaler. Keep the frequency stable and
prevent sleep across a timed interval if converting ticks to wall time.
There is no implicit APB frequency or power-management lock.

## Calls

The [Blood implementation](../esp-hal/esp32s3/timer.blood) exports these
functions. Arguments and results are signed 32-bit integers except for
`since`, `ticks`, and the two counter words, which are unsigned 32-bit values.

| Export | Behavior |
| --- | --- |
| `esp32s3_timer_start(divider)` | Accepts 2–65536. Initializes a stopped, idle T1 at zero with alarm and auto-reload disabled. Returns 0 on success. |
| `esp32s3_timer_capture(budget)` | Requests a snapshot and returns 0 when both words are ready. |
| `esp32s3_timer_low()` | Reads the latched low 32 bits. |
| `esp32s3_timer_high()` | Reads the latched high 22 bits. |
| `esp32s3_timer_elapsed(since, ticks, budget)` | Takes one new snapshot. Returns 1 if the unsigned low-word delta is at least `ticks`, otherwise 0. |
| `esp32s3_timer_stop()` | Stops counting without resetting the count. Returns 0 even when already stopped. |

Use the word getters only after a successful capture. Serialize the entire
capture and read sequence across tasks and cores. Read both words before
calling capture or elapsed again. Form the full count as
`((uint64_t)high << 32) | low`. For a short interval, save the initial low
word as `since`. Call elapsed before 2³² ticks have passed. A single rollover
within that interval works. Additional full periods cannot be detected.
A zero interval completes on a successful sample.

- −1 means the divider or poll budget was out of range. No register was touched.
- −2 means the update bit remained set for the polling budget. Discard the
  snapshot. The request may still complete later.
- −3 means busy. Capture and elapsed refuse to overwrite an outstanding
  request. Start also rejects an enabled counter, armed alarm, enabled
  interrupt or pending interrupt. Stop refuses an armed alarm.

A budget allows 1–65535 status reads after issuing a capture, plus one
preflight status read. Its duration depends on register access latency.
No call configures interrupts, resets the group or controls the watchdog.

## Reference and verification

The [esp-hal timer](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src/timer/timg.rs#L474-L504)
uses a single latch for both halves and decodes divider zero as 65536. The
[ESP32-S3 register map](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/register/soc/timer_group_reg.h#L165-L313),
[divider reset field](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/register/soc/timer_group_struct.h#L15-L51)
and [ESP-IDF low-level operations](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_hal_timg/esp32s3/include/hal/timer_ll.h)
define the channel configuration, reload sequence and capture handshake.

The [scripted host test](../tests/hal/timer.blood) checks register addresses,
values, operation order, busy and timeout handling, rollover and stop.
The [Blood tests](../esp-hal/esp32s3/timer_tests.blood) cover divider
encoding and modular subtraction. The Xtensa build verifies compilation.
Counter progression, timing accuracy and sleep behavior need physical tests.
