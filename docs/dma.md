# ESP32-S3 GDMA memory copy

The [Blood driver](../esp-hal/esp32s3/dma.blood) submits one internal
DRAM copy on GDMA channel pair 0. The caller reserves both directions,
interrupts disabled, and selector 9 in both directions. Keep RMT idle and
do not assign selector 9 elsewhere. Serialize register access across cores
and interrupts. No other channel pair is reset.

Call `esp32s3_dma_enable()` with exclusive access to the shared clock and
reset registers. It enables GDMA and releases reset. It returns 0 on
success or -3 on a failed readback.

Call `esp32s3_dma_copy(src, dst, size, desc, polls)` with four unsigned
32-bit arguments and a signed 32-bit poll limit.

- Supply **trusted addresses of dedicated allocations**. All three regions
  must be disjoint, four-byte aligned and wholly within the internal DMA
  window `[0x3fc88000, 0x3fd00000)`. The driver can check addresses and
  lengths only. The caller must prove allocation, access permissions and
  lifetimes, including any instruction RAM aliases, linker reservations,
  stacks and ROM work areas. Never pass untrusted addresses.
- `size` is the byte count for each payload, a multiple of four from 4 to
  4,092. Reserve 24 bytes at `desc` for adjacent TX and RX descriptors.
  Zero that storage before first use. Keep all three allocations alive
  and inaccessible to other code or devices until ownership returns.
  Use storage that outlives the call in case recovery is required.
- `polls` is 1 through 65,535 iterations for completion. On failure the
  driver requests STOP on both halves and allows up to the same number
  of iterations for the descriptor engines to park. This is no time guarantee.

| Result | Meaning and recovery |
| --- | --- |
| 0 | TX and RX completed, both engines parked, both descriptors returned to the CPU and the RX byte count matched. All three allocations may be reused. |
| -1 | Invalid arguments. The driver performed no memory service calls. |
| -3 | Clock or reset unavailable, pending channel work, enabled interrupts or a descriptor still owned by DMA. No writes. Resolve the conflict before retrying. |
| -2 | The copy timed out. STOP completed and the driver reset both channel state machines. Discard the destination. |
| -4 | A descriptor, FIFO, EOF, ownership or length check failed. STOP completed and the driver reset both state machines. Discard the destination. |
| -5 | STOP did not complete within budget. Keep both channels and all three allocations reserved until a platform reset has quiesced DMA. |

On -2 or -4 the driver never clears an owner bit in software. If bit 31
of either control word at `desc` and `desc + 12` remains set, keep the
pair and allocations reserved until a platform reset has quiesced DMA.
After both ownership bits have returned to the CPU and the channels have
stopped, reinitialize the descriptors before retrying.

## Design and verification

The [ESP32-S3 TRM v1.8](https://documentation.espressif.com/esp32-s3_technical_reference_manual_en.pdf)
describes the descriptor format in §3.4.1, memory bounds in §3.4.6,
events in §3.5 and setup in §3.6. This driver starts TX then RX per
the S3 procedure in §3.6.4. The portable
[esp-hal M2M implementation](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src/dma/m2m.rs)
starts RX first for ESP32-S2 compatibility and checks both TX completion
and RX successful EOF. The selector policy follows the
[Espressif S3 GDMA definitions](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_hal_dma/esp32s3/include/hal/gdma_ll.h).
The fixed selector requires an explicit caller reservation.

Run the [HAL checks](hal.md#build-and-check). The
[host fixture](../tests/hal/dma.blood) simulates descriptors, data movement,
status and stop faults. Silicon validation still needs dedicated internal
allocations, byte comparisons, guards around all three regions, back-to-back
copies, failure recovery and confirmation of the clock and trigger configuration.
