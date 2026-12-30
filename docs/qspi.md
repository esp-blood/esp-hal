# ESP32-S3 SPI3 single and quad writes

The [Blood driver](../esp-hal/esp32s3/qspi.blood) sends an 8-bit command,
a 24-bit address and a payload under **one active-low CS0 assertion**.
The header always uses one line. Stage up to 64 bytes on one or four
lines, or repeat a 16-bit pattern on four lines.
Each byte goes out MSB first. This polling interface uses the CPU
FIFO without DMA, interrupts, dummy cycles or a read phase.

## Bring-up

1. Reserve SPI3 and six distinct, electrically compatible pads. Serialize
   calls across tasks, cores and interrupts. Keep the slave deselected.
   Prepare push-pull outputs with CS high, clock at its idle level and
   data at the board’s inactive levels. Use the [GPIO initialization](gpio-init.md) rules. Only CS
   may additionally use GPIO45, after boot and a successful explicit
   `esp32s3_gpio_claim_output`. The caller must verify the VDD_SPI strap
   and reset conditions on the actual board. Routing cannot verify that
   the caller acquired a pad.
2. With exclusive access to the shared [clock and reset registers](gates.md),
   call `esp32s3_qspi_init(polls)` for mode 3, idle high. For mode 0 with
   idle-low clock, call `esp32s3_qspi_init_mode(0, polls)` instead.
   The explicit mode entry also accepts 3. Initialization enables the bus,
   pulses the SPI3 reset and selects the 40 MHz crystal directly.
   Both modes use one clock each of CS setup and hold.
3. Call `esp32s3_qspi_route(clk, d0, d1, d2, d3, cs)` to connect the
   clock and SIO0 through SIO3, then hand CS to the peripheral last.
   Do this once after initialization. Keep the clock enabled and the
   [matrix](matrix.md) connections intact for all transfers.

Check for zero at every step. The driver has no software ownership tracker.
The board driver owns pad reservation, power sequencing and device reset.

## Sending a frame

1. `esp32s3_qspi_prepare(command, address, count, quad)` replaces any
   pending frame. Pass unshifted values in the ranges 0–255 and 0–0xffffff.
   The payload count excludes the four header bytes. Use `quad = 0` for
   a single line or `quad = 1` for four. For the header alone, set
   `count = 0` and `quad = 0` and skip staging.
2. `esp32s3_qspi_stage(index, word)` writes up to four payload bytes.
   Put the earliest byte in bits 7–0. Indices start at zero and each
   must address a word in the requested payload. Unstaged words contain
   zeros. High bytes beyond the end of the last word are ignored.
3. `esp32s3_qspi_send(polls)` updates the hardware, resets the asynchronous
   FIFOs and starts the frame. Success requires idle, completion and no
   FIFO error. The latched completion flag prevents a second launch until
   another prepare. Each new frame starts with a fresh header and CS
   assertion. Larger transfers require a device protocol that supports
   this boundary.

For example, preparing `(0x32, 0x002c00, 2, 1)` and staging word zero
as `0x00003412` requests the four single-line bytes `32 00 2c 00`
followed by the quad bytes `12 34`. The caller decides the wire order
of multi-byte values.

## Repeating a word

Call `esp32s3_qspi_repeat16(command, address, word, count, polls)` directly.
This replaces any pending frame. The header uses the same ranges as
`prepare`. Pass a word in `0x0000..0xffff` and a positive count of
16-bit words. The low byte goes first. For example, word `0x3412` and
count 33 send 66 bytes of alternating `12 34` after one header.

In CPU master mode, SPI3 wraps its transmit address at 64 bytes.
The driver fills up to 16 FIFO registers once. The 18-bit length field
allows 16,384 words per launch. Larger counts use data-only continuations
with CS0 held low. The slave must tolerate clock pauses between launches.
Each launch has its own UPDATE and completion budgets. See ESP32-S3 TRM
v1.8 §30.5.5.1, §30.5.8.2 and the `SPI_MS_DLEN` and `SPI_MISC` registers.

## Status

All results and arguments use signed 32-bit integers except the unsigned
32-bit `word` in `esp32s3_qspi_stage`. A poll budget of 1–65,535 counts iterations. Initialization
waits for UPDATE. A send can spend this budget once on UPDATE and again
on transfer completion.

| Result | Meaning |
| --- | --- |
| 0 | Success |
| −1 | Invalid argument, pin selection or payload index |
| −2 | Poll budget exhausted |
| −3 | Busy controller, CS still held, unavailable clock or failed reset readback |
| −4 | TX FIFO underrun or RX FIFO overflow |
| −5 | Frame absent, complete or inconsistent |

Timeout does not stop a transfer or guarantee CS release. After a timeout
or FIFO error, stop sending. Verify idle and the slave's state before
reinitializing or following its recovery procedure. A partial write may
already have reached the device. If a failed stream leaves
`CS_KEEP_ACTIVE` set, both prepare and repeat reject new headers with
`-3` until SPI3 is reinitialized.

## Evidence and limits

The [ESP32-S3 TRM](https://documentation.espressif.com/esp32-s3_technical_reference_manual_en.pdf)
v1.8 sections 30.5.2, 30.5.8.4, 30.7 and 30.9 specify the D/Q/WP/HD lane
order, half-duplex sequence, clock controls and SPI3 capabilities.
The [matrix indices](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/include/soc/gpio_sig_map.h#L135-L146),
[clock source](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/register/soc/spi_reg.h#L1713-L1732)
and [command and address placement](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_hal_gpspi/esp32s3/include/hal/spi_ll.h#L1020-L1060)
match Espressif's S3 sources. See also the esp-rs
[FIFO packing](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src/spi/master/low_level/mod.rs#L337-L356)
and [half-duplex phases](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src/spi/master/low_level/mod.rs#L869-L949).

The [simulated MMIO test](../tests/hal/qspi.blood) exercises both clock modes,
pin handoff, header-only frames, every payload length and width, busy
states, stale completion, timeouts and FIFO errors. Native link checks
cover Xtensa symbols and runtime dependencies. Measure SCLK, lane order,
CS timing, the last partial word and fault recovery on the actual board
before claiming physical operation.
