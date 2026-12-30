# Native ESP32-S3 SPI2 full-duplex DMA

[spi_dma.blood](../esp-hal/esp32s3/spi_dma.blood) sends and receives the
same number of bytes in **one hardware CS0 assertion**. It uses two
descriptors on general-purpose DMA (GDMA) channel pair 0. The API supports
4 through 4,092 bytes in multiples of four, separate TX and RX buffers in
internal DRAM, and the [SPI2 master](spi.md) mode 0 configuration at 1 MHz.
It has no device-specific commands, half-duplex mode, descriptor chains,
external RAM support or asynchronous completion.

## Before the transfer

1. Follow the [SPI2 setup](spi.md#before-use) including pin routing and
   `esp32s3_spi_init`. Keep the controller idle and reserve it through
   completion or recovery. Starting DMA discards any staged PIO frame and
   previous PIO result. Check the peripheral is ready for a transaction.
2. Under the system clock lock call `esp32s3_dma_enable()` and require zero.
   Keep the separate SPI2_DMA gate enabled and its reset released. Those are
   its reset defaults in Espressif's [S3 system register definitions](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/register/soc/system_reg.h).
   The transfer checks these bits and leaves the shared controls unchanged.
3. Reserve both directions on GDMA pair 0 with interrupts off and both
   selectors detached (63). No other pair may use the SPI2 trigger (0).
   Exclude other callers, interrupts and cores, including [GDMA memory
   copies](dma.md). The driver checks pair 0 only.
4. Supply three trusted, disjoint, four-byte-aligned allocations wholly in
   `[0x3fc88000, 0x3fd00000)`. Reserve `size` bytes at `src` for TX and at
   `dst` for RX. Reserve 24 bytes at `desc` for adjacent TX and RX descriptors
   and zero them before first use. The caller must prove allocation, access
   permissions and lifetime. Exclude aliases, stacks, ROM work areas and
   linker reservations as described in [GDMA memory copy](dma.md). Retain
   all three allocations without other accesses until ownership returns,
   even if recovery outlasts the call.

Call `esp32s3_spi_dma_transfer(src, dst, size, desc, polls)`. The addresses
and byte count are unsigned 32-bit integers. The signed 32-bit `polls`
argument allows 1 to 65,535 iterations **per wait** for SPI configuration
synchronization, transfer completion and GDMA STOP on failure. This limit
does not specify wall-clock time. Choose a budget for the full frame.

| Result | Caller action |
| --- | --- |
| 0 | Both engines parked, both descriptors returned to the CPU, both EOF events and SPI completion observed, and RX length matched. Read the received bytes from `dst`. |
| -1 | Correct invalid arguments. No memory service calls took place. |
| -3 | Resolve a clock, reset, configuration, interrupt, channel or ownership conflict. No writes took place. |
| -2 | A wait expired. SPI is idle and both channels stopped. Discard the RX data and check ownership. |
| -4 | Route readback, SPI FIFO, GDMA, length or ownership check failed. Discard the RX data and check ownership. A failed route check does not start either link. |
| -5 | SPI activity or an unconfirmed GDMA stop prevents reuse. Retain SPI2, GDMA and all three allocations until a platform reset has quiesced both peripherals. |

On -2 or -4, if bit 31 at `desc` or `desc + 12` still indicates DMA ownership,
retain the allocations and channel pair until a platform reset. Never force
ownership back in software. When both descriptors have returned to the CPU,
reinitialize them before retrying. Check the external device after a partial
transaction. On 0, -2 or -4 the driver disables SPI DMA and clears the SPI
frame length and status. Start a new PIO frame with `esp32s3_spi_prepare` or
`esp32s3_spi_transfer` before using PIO again.

## Design and validation

The [ESP32-S3 TRM v1.8](https://documentation.espressif.com/esp32-s3_technical_reference_manual_en.pdf)
covers descriptors, events and channel selection in §§3.4, 3.5 and 3.8,
DMA lengths and EOF in §30.5.6, and full-duplex setup in §30.5.8.3.
The driver arms RX before TX and pulses the SPI FIFO resets before the
user transaction, following [esp-rs esp-hal at 2332dba](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src/spi/master/dma.rs#L1897-L2028).
[Espressif's SPI register definitions](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/register/soc/spi_reg.h)
document the transaction-driven RX EOF setting and write-one-to-clear flags.
These sources are design references. The driver has no ESP-IDF dependency.

Run the [HAL checks](hal.md#build-and-check). The [host fixture](../tests/hal/spi_dma.blood)
scripts register responses, descriptor ownership, FIFO faults, stall paths
and return to PIO. It cannot verify actual data movement or timing. On
authorized hardware, verify loopback bytes with guards around all buffers,
single CS assertions, first and last bytes, repeated DMA and PIO frames,
and recovery from short polling budgets. Confirm board routing first.
