# ESP32-S3 I2S0 transmit and input level

The [Blood driver](../esp-hal/esp32s3/i2s.blood) supports one finite
Philips I2S master transfer at a time. It expects a 40 MHz crystal. The
configured rates are 4.096 MHz MCLK, 512 kHz BCLK and 16 kHz WS. Each
frame contains two little-endian 16-bit samples in slot order. Data goes
out MSB first, one bit clock after each WS transition. WS starts low.

The rates are configuration targets. The caller configures any external
codec and controls speaker power. The TX driver sends one buffer per call.

## Call sequence

1. Reserve I2S0, its shared MCLK, GDMA OUT channel 0, the I2S0 TX trigger
   and the selected pads. Serialize shared clock, reset and matrix changes
   across cores and interrupts. Keep GDMA OUT0 interrupts disabled. A
   parked channel does not prove ownership. Exclude concurrent use by
   [GDMA copy](dma.md), SPI DMA or another outlink owner.
2. Call `esp32s3_dma_enable()` then `esp32s3_i2s_init(polls)`. The latter
   resets the whole I2S0 block, including RX. It selects XTAL and divides
   by `9 + 49/64` for MCLK, by 8 for BCLK and by 32 for the frame rate.
   Initialization leaves MCLK enabled.
3. Claim four distinct, board-approved pads as digital push-pull outputs
   with `esp32s3_gpio_claim_output(pin, 0, 0, 0)`. Check the board schematic,
   boot straps, debugging and crystal use before claiming any pad. Call
   `esp32s3_i2s_route(mclk, bclk, ws, dout)` to connect the output matrix.
   The HAL checks each output selector and its polarity by reading the
   matrix registers. A readback mismatch returns -3. Some outputs may
   already be connected. Keep the amplifier off and reclaim all four pads
   before retrying. The HAL cannot verify physical routing or pad ownership.
4. When the receiver is ready, call
   `esp32s3_i2s_write(src, size, desc, polls)`. Supply trusted unsigned
   32-bit addresses of disjoint, four-byte-aligned allocations wholly in
   internal DMA DRAM `[0x3fc88000, 0x3fd00000)`. At `src` supply `size`
   bytes, a multiple of four from 4 to 4092. At `desc` reserve a separate
   12-byte descriptor, zeroed before first use. The caller proves allocation,
   permissions, aliases and lifetimes. Retain both allocations beyond a
   failed call until ownership is resolved. No other writer may touch them.
   Routing and transmission both reject a switch to RX as the MCLK source
   or an enabled PCM-to-PDM conversion stage. Both return -3 before any write.
5. On success the driver verifies total DMA EOF, TX done, TX idle,
   outlink park, no pending fault and CPU ownership of the descriptor.
   It stops transmission and disconnects the GDMA selector. The pads and
   MCLK remain configured for a subsequent buffer. Gaps are expected.

All calls return a signed 32-bit status. Pin numbers and `polls` are
signed 32-bit values. The budget is 1 to 65535 poll iterations for update
or transmission, with up to the same number again for abort. It is not a
duration. A 1023-frame buffer needs about 64 ms on the wire. Use shorter
bursts if a CPU exhausts the budget sooner.

| Status | Meaning and recovery |
| --- | --- |
| 0 | Completed |
| -1 | Invalid argument, before hardware or descriptor access |
| -2 | Configuration update or transmission timed out. Confirm clocks and budget. A stuck update requires a peripheral reset before reuse. |
| -3 | Bad gate or configuration, busy engine, enabled interrupt or descriptor already owned by GDMA. Resolve the prerequisite before retrying. |
| -4 | GDMA fault, TX hung or missing descriptor writeback |
| -5 | Stop could not be confirmed. Quarantine the channel, trigger and buffers until platform reset. |

On a transfer timeout or fault the driver clears TX start, requests DMA
stop and waits for both TX idle and outlink park before resetting the
transmitter and channel. It never clears DMA ownership in software. Even
after a confirmed stop, retain both buffers if the descriptor's bit 31
remains set. Recover through a platform reset before reusing them.

## Input level

The [duplex driver](../esp-hal/esp32s3/i2s_level.blood) measures one
finite burst with `esp32s3_i2s_level(din, src, scratch, polls)`. Initialize
and route TX first. Reserve both directions of GDMA channel 0, disable
their interrupts and prepare a distinct digital input pad for `din`.

Reserve two disjoint, four-byte-aligned 4092-byte regions in internal
DMA DRAM. Fill `src` with known stereo frames, using zeros for silence.
Zero `scratch` before use. The driver stores the two descriptors in its
last 24 bytes. Keep both regions live until DMA has released them.

The driver transmits 1017 frames and receives 896 frames on the same
clock. It skips the first 384 input frames and measures the signed right
slot over the last 512 frames. The result is a peak-to-peak span from
0 to 65535. Constant samples produce a valid zero. These are raw counts
without sound pressure calibration.

Negative results indicate failure. If the driver cannot confirm a stop
(`-5`), quarantine both channels and buffers until platform reset. The
driver clears captured samples after DMA parks. Do not assume the samples
are cleared if the stop failed.

## Evidence

- ESP32-S3 Technical Reference Manual v1.8 §§3.4–3.8, 28.6–28.9,
  28.11.1 and 28.12 describe descriptors, clocking, framing, reset,
  completion and interrupts.
- ESP-IDF v6.0.2 [I2S low-level reference](https://github.com/espressif/esp-idf/blob/v6.0.2/components/esp_hal_i2s/esp32s3/include/hal/i2s_ll.h)
  specifies the fractional divider programming order. The register,
  signal and selector headers are cited beside their uses.
- [esp-hal I2S master v2](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src/i2s/master/low_level/v2.rs)
  provides the standard-mode and transmitter reference.
- `./tests/check-hal.sh host` exercises the [simulated bus](../tests/hal/i2s.blood)
  and [input level tests](../tests/hal/i2s_level.blood) with mock memory access.
  `./tests/check-hal.sh esp32s3` and
  `./tests/check-hal.sh native` check target archives and link closure.
  These checks cannot establish oscillator frequency, on-wire ordering,
  DMA arbitration or audible output.
