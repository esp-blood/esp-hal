# ESP32-S3 octal PSRAM over SPI1

The [Blood driver](../esp-hal/esp32s3/psram.blood) identifies an embedded
8 MiB AP 3.3 V part and transfers aligned words on CS1. It runs before
[cache mapping](psram-map.md). It uses no ROM callbacks or ESP-IDF libraries.

## Ownership

Use the standalone [CPU0 runtime](rt.md) with its code, data, and stack in
internal SRAM. Reserve SPI0, SPI1, the memory pads, and the entire PSRAM.
Keep CPU1, interrupts, DMA, and all external memory clients idle. Leave
ECC disabled. The driver assumes the reset MSPI clock source and sets a
divide-by-four clock for SPI1 and PSRAM. It leaves the SPI0 flash clock alone.

The driver accepts the QFN56 package with default memory pads and a
four-line flash interface. The package check reads eFuse shadows only.
The driver configures GPIO26 for CS1, GPIO27, GPIO28, GPIO31, and GPIO32
for the low data lines, and GPIO33 through GPIO37 for IO4 through IO7 and DQS.
It leaves GPIO29 and GPIO30 under ROM control. The driver checks that CS0
is disabled before each SPI1 command. A completed call restores SPI1
registers. PSRAM timing and pad settings persist until reset.

## Interface

All functions return `i32`. The `polls` argument allows 1 to 65,535
iterations per command. A probe needs up to five commands. Each word
transfer uses three mode reads and one data command. The poll budget
does not bound a stalled CPU register access.

| Function | Success |
| --- | --- |
| `esp32s3_psram_mode(index, polls)` | At index 0 or 2, returns two mode bytes with the lower index first in the low byte. Index 4 or 8 returns one byte. This raw diagnostic leaves the mode unchanged. |
| `esp32s3_psram_probe(polls)` | Returns 8,388,608 after checking vendor, density, good die, voltage, write latency, and full refresh. Sets MR0 to fixed read latency 10 and drive code 0. Verifies any change by readback. |
| `esp32s3_psram_read(offset, dst, polls)` | Returns 0 after copying one word into the caller's internal DRAM. |
| `esp32s3_psram_write(offset, value, polls)` | Returns 0 after the controller completes a word write. Read back the data to check the memory. |

Probe before data access. Use a physical byte offset divisible by four
from `0` to `0x7ffffc`. The offset, destination address, and value are
unsigned 32-bit integers. Reserve four writable, aligned bytes for `dst`
in `[0x3fc88000, 0x3fd00000)`. The caller verifies ownership, permissions,
and SRAM aliases. The driver rejects direct access once SPI0 enables
octal PSRAM. Never mix SPI1 transfers with cache access.

| Status | Meaning |
| --- | --- |
| -1 | Invalid argument. The call made no hardware access. |
| -2 | A command may still be active. CS0 stays disabled. Reset before any further MSPI access. |
| -3 | Clock, reset, controller, selection, or cache ownership conflict. |
| -4 | A pin, timing, or command register failed readback. |
| -5 | Unsupported package, pad assignment, device identity, write latency, or refresh mode. |
| -6 | MR0 lacks the required configuration or failed verification. |

Reset before retrying a failed setup. The driver leaves any changes to
the memory pads, timing, and mode in place.

## Evidence

The [host model](../tests/hal/psram.blood) checks command phases, chip selection,
register restoration, rejected inputs and timeout handling with mock MMIO.
Run the [HAL checks](hal.md) for host and Xtensa coverage.

A RAM diagnostic ran on one ESP32-S3 v0.2 with a 40 MHz crystal on
2026-12-30 UTC. The PCB revision was unknown.
The diagnostic used SDK base `224de9d`, Blood 0.0.25, and standalone
Xtensa GCC 15.2.0. The measured values belong to that diagnostic.

| Register pair or byte | Readback |
| --- | --- |
| MR0 and MR1 | `0x00000d09` before the probe, `0x00000d28` after |
| MR2 and MR3 | `0x6093` |
| MR4 | `0x40` |
| MR8 | `0x05` |

Each of two passes wrote 23 words before any comparison. The offsets
were zero, each power of two from four bytes through 4 MiB, and the last
word. The first pass used `0x5a6b7c8d XOR offset`. The second used
`0xa5948372 XOR offset`. All 46 comparisons matched. These samples leave
full-array integrity, clock margins, and cold starts unverified.

The following SHA-256 digests identify the original RAM run. Later checks
for the SPI0 octal mode, transfer lengths, and FIFO contents need separate
hardware evidence.

| Input or image | SHA-256 |
| --- | --- |
| Driver | `283ef09fd8efdbd5c1fc0c97b1f7f1aa43aa2968150c06931da1d28fe31384ca` |
| Diagnostic entry | `e8c49790b4b9465ab619a3c81632231d6f818b526cc8a1fe255cc05afb8cecd1` |
| RAM ELF | `f5c9e10ea225b708634f5ce0eb7db983909c1ba39df8059c23da06fd0cd52fab` |

## References

- [esp-hal S3 octal implementation](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src/psram/xtensa/esp32s3.rs) defines the low-speed divider, pad selection, and CS1 timing.
- [Espressif S3 octal implementation](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_psram/esp32s3/esp_psram_impl_octal.c) uses 8 dummy edges for mode reads and 18 for fixed-latency data reads. This driver follows that distinction.
- [AP Memory APS6408L-3OBMx revision 3.8](https://www.apmemory.com/wp-content/uploads/APS6408L-3OBM.pdf#page=16) gives the mode fields in tables 5 through 17. The matching fields do not establish an exact ordering code.
- [S3 register definitions](https://github.com/espressif/esp-idf/tree/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/register/soc) define the register offsets. The ESP32-S3 target in the [historical tooling](../THIRD_PARTY.md#historical-inputs) provided the reference for package checks.
