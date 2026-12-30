# ESP32-S3 cached octal PSRAM

The [Blood mapping driver](../esp-hal/esp32s3/psram_map.blood) reserves a
contiguous 8 MiB window on CPU0's data bus. It targets the standalone
[esp-rt SRAM layout](../esp-rt/esp32s3/ram.ld). The driver needs no ESP-IDF
library or external ROM callback.

## Startup contract

Call `esp32s3_psram_map(bytes, polls)` once during startup. Pass the successful
result of `esp32s3_psram_probe(polls)` as `bytes`. The driver accepts 8,388,608
bytes and a budget of 1 to 65,535 iterations per cache operation. Keep the
probe's octal latency, divider and chip-select timing in place. Keep the
reset memory protection ranges, with ECC disabled on region zero.

Reserve the entire PSRAM, SRAM2, both caches, the MMU and both MSPI controllers.
Keep CPU1, interrupts and DMA idle. Run entirely in internal SRAM1, including
the stack, constants and interrupt vectors. Never call this routine from XIP
or alongside a bootloader or OS that manages the cache.

When the caches are off and the MMU has no owner, the driver initializes all
512 entries and assigns 32 KiB of SRAM2 to DCache. It also accepts an initialized
ROM cache with 16-byte lines and free target entries. The driver rejects
existing PSRAM mappings. It maps physical pages 0 through 127 to the same
virtual page indices and enables CPU0 alone.

## Result

Success returns `0x3c000000`. The half-open window
`[0x3c000000, 0x3c800000)` supports aligned CPU word access. The driver
leaves 270 test words in PSRAM. It writes the first and last word of each
64 KiB page and the remaining aligned power-of-two offsets. The driver then
writes back the cache, invalidates it and compares every marker. This sample
checks for address aliases. It does not test every byte.

Use the mapped window only after success. Keep DCache active and avoid
SPI1 transactions until reset. Allocate DMA descriptors and payloads in
owned internal SRAM1. The [internal arena](esp-alloc.md) stays within
SRAM1. The [DMA driver](dma.md) checks the whole internal DRAM range
and cannot determine which SRAM2 blocks the cache owns.

| Error | Meaning |
| --- | --- |
| `-1` | Wrong byte count or poll budget. No register access occurred. |
| `-2` | A cache sync operation timed out or reported a fault. |
| `-3` | An active cache operation or an existing mapping conflicts with startup. |
| `-4` | The probe timing changed, ECC is enabled, or SPI0 configuration failed. |
| `-5` | The cache clock, SRAM ownership or initial cache state is unsupported. |
| `-6` | The cache or MMU register readback failed. |
| `-7` | At least one marker differed after writeback and invalidation. |

Reset before another attempt. A failed call can leave partial MMU entries
and both data buses closed. The polling budget covers cache sync commands.
It cannot interrupt a stalled CPU memory access.

## Evidence

The [ESP32-S3 TRM v1.8](https://documentation.espressif.com/esp32-s3_technical_reference_manual_en.pdf)
describes external memory and SRAM2 ownership in sections 4.3.3 and 15.3.2.4.
The [esp-hal S3 driver](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src/psram/xtensa/esp32s3.rs)
provides the octal phase and MMU reference. Espressif's 20241011
`esp32s3_rev0_rom.elf` supplies the default DCache layout and sync parameters.

The [host tests](../tests/hal/psram_map.blood) model the cache and backing storage
separately. `./tests/check-hal.sh host` runs them with a mock `Mmio` layer.
The target archive checks in [the HAL guide](hal.md) establish linkage.
Physical memory integrity, clock margins and repeatability require board tests.
