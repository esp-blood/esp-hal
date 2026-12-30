# ESP32-S3 CPU0 startup

The [ESP32-S3 ROM](https://docs.espressif.com/projects/esp-idf/en/v6.0.2/esp32s3/api-guides/startup.html)
reads a bootloader image at flash offset `0x0`. In this profile the ROM
loads the entire program into internal RAM and enters `_start`. The program
uses the standard ESP image format. It needs no ESP-IDF second stage,
partition table, flash mapping, or operating system. This profile assumes
a cold boot with CPU1 inactive. It does not support secure boot, flash
encryption, or an existing OTA layout. Writing at offset zero replaces
the existing bootloader. The runtime tests use emulated flash only.

Use the [standalone instructions](standalone.md) to reproduce the emulator run.

## Memory

The [linker script](../esp-rt/esp32s3/ram.ld) partitions shared SRAM.
Instruction and data addresses differ by `0x6f0000` for the same word.
The layout avoids the largest instruction cache and the ROM buffers for
downloads. It also keeps the ROM stacks and static data intact. The bounds
come from the [S3 memory map](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_system/ld/esp32s3/memory.ld.in)
and the [ROM reservations](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/bootloader/subproject/main/ld/esp32s3/bootloader.memory.ld.in).

| Use | Start | End, exclusive |
| --- | --- | --- |
| Vectors, instructions, and literal pools | `0x40378000` | `0x40398000` |
| Data, read-only constants, and BSS | `0x3fca8000` | `0x3fcc4000` |
| CPU0 stack, grows down | `0x3fcc4000` | `0x3fcc8000` |

The 16 KiB stack is a reservation. The linker detects overlap with static
data. There is no stack guard or automatic heap.
The optional [esp-alloc](esp-alloc.md) region uses a separate BSS
reservation. The layout leaves room for a ROM RAM download.

## Entry and exceptions

The [entry sequence](../esp-rt/esp32s3/start.S) uses the Xtensa windowed ABI.
It starts a fresh register window, disables maskable interrupts, installs
the vector table, and reserves a root frame for register spills.
The [esp-rs runtime](https://github.com/esp-rs/esp-hal/tree/2332dba50b78db7cb5c64eeecbde4b3560f188e5/xtensa-lx-rt/src)
provides the reference for stack, BSS, and exception setup. Before enabling window exceptions, startup clears the loop count and
disables the zero-overhead loop buffer for [S3 erratum 572](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/xtensa/esp32s3/include/xtensa/config/core.h#L136-L145).
The ROM loads initialized data at its final address. Startup checks one initialized word,
dirties one BSS word, clears the BSS, and verifies that word.

The runtime enables super watchdog auto-feed and clears the flash boot bits
on the RTC and timer group 0 watchdogs. It leaves the normal watchdog enable
bits unchanged and restores register write protection. This follows
[Espressif's S3 setup](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/bootloader_support/src/esp32s3/bootloader_esp32s3.c)
and [boot watchdog handoff](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/bootloader_support/src/bootloader_init.c).
The runtime inherits ROM clocks and has no application watchdog policy.

Startup calls `blood_main(void) -> i32` with `call8`. A return parks CPU0.
The six register window handlers spill and reload registers for calls with
increments of 4, 8, or 12. Other vectors stop execution. The runtime has no
interrupt dispatch, dynamic stack allocation handler, TLS, or constructors.

| `__rt_state` | Meaning | Debugger evidence |
| --- | --- | --- |
| `1` | Startup reached the call site | The return value is pending. |
| `2` | Entry returned zero | PC stays at `__returned`. |
| `3` | Entry returned an error | PC stays at `__failed`. `__rt_result` holds the return value. |
| `4` | Data or BSS check failed | PC stays at `__bad_ram`. |
| Vector offset | Fatal exception or interrupt | PC stays at `__faulted`. `__rt_pc` holds the interrupted PC. |

Fatal handlers preserve a0 via EXCSAVE1. For a supported CPU0 fault,
capture the stopped registers and stack for [offline decoding](esp-backtrace.md).
The handler never allocates or invokes a console routine.

## Checks

`esp run tests/runtime layout` checks vector placement, the entry call, and
BSS bounds. It rejects live TLS, constructors, unknown allocated
sections and data that would overlap the stack.
`esp run tests/runtime faults` runs three ROM images under Espressif QEMU.
It verifies a nonzero return, a breakpoint, and a corrupt data word.
Run both commands from the SDK root with the [standalone tools](standalone.md#prepare-the-tools).
The fault tests require QEMU with ESP32-S3 support. Measure watchdog timing
and stack margins separately on the intended hardware.
