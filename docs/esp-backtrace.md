# ESP32-S3 crash backtraces

[esp-backtrace](../esp-backtrace/decode.py) decodes an Espressif QEMU monitor
capture from CPU0 against the matching unstripped standalone esp-rt ELF.
It runs on the host with Python 3 and the Xtensa `nm`, `objdump` and
`addr2line` tools on PATH. It adds no symbol tables or printing to the image.

## Run the tests

From the SDK root with the standalone S3 build tools and QEMU on PATH, run

```sh
python3 tests/esp-backtrace/check.py
```

The test boots three images through emulated SPI flash. A Blood
[`assert false`](../tests/esp-backtrace/crash/main.blood) yields two frames,
`blood_main` and its caller `_start`. An [assembly fixture](../tests/esp-backtrace/nested.S)
uses `call4`, `call8` and `call12` before a debug break. Its shallow case has
four live frames. The recursive case has 24 frames including spilled windows.
The test also changes registers and stack words to exercise diagnostic failures.
These are simulator checks. The fixtures deliberately stop CPU0.

## Decode a capture

Use the same ELF and flash image that reproduced the fault. In the QEMU
human monitor with CPU0 selected, save the output from a single stop.
Substitute the hexadecimal symbol addresses printed by
`xtensa-esp32s3-elf-nm -g --defined-only image.elf` for the placeholders.

```text
stop
info registers
xp /3wx <__rt_state>
xp /4096wx <__stack_bottom>
```

The last command reads the full 16 KiB CPU0 stack reserved by
[ram.ld](../esp-rt/esp32s3/ram.ld). It can be omitted if all callers are
still in registers. For early boot faults, the [QEMU helper](../tests/rt/qemu.py)
also accepts `run(image, tmp, state_address, stack=(base_address, word_count))`.
Its third return value contains the monitor bytes. Keep captures private as
they may contain application data. The decoder accepts at most 1 MiB.

```sh
python3 esp-backtrace/decode.py image.elf monitor.txt
```

Each line shows the frame index, instruction PC and SP in hex, register
(`live`) or stack (`spill`) source, function and file location. Frame zero
uses the fault PC. Other frames point at the calling instruction. Missing
debug line data appears as `??:?` with the tested Blood compiler.

## Supported state

The [terminal handler](../esp-rt/esp32s3/start.S) preserves a0 via EXCSAVE1
and leaves a1 intact. CPU0 must be parked in `__faulted`. The decoder
checks the level 2–7 vector and saved EPC against the runtime fault record.
It reads the interrupted PS from EPS for that level, requiring window
overflow enabled and exception mode clear. The exercised vector is level 6.
Level 1, double or nested exceptions, call0, other stacks and ROM frames
are unsupported.

The decoder follows WINDOWBASE and WINDOWSTART in the
[QEMU register dump](https://github.com/espressif/qemu/blob/esp-develop-9.2.2-20250817/target/xtensa/translate.c#L1211-L1250)
before using the caller's saved a0 and a1 at SP minus 16 and SP minus 12.
Return address recovery follows the
[esp-rs Xtensa port](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-backtrace/src/xtensa.rs)
and the [Xtensa stack layout](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_system/port/arch/xtensa/debug_helpers.c#L24-L34).
Each return must match a windowed call in the ELF. Stack pointers must be
16-byte aligned, within the linker bounds and strictly increasing toward
the startup frame. The decoder rejects incomplete chains or more than
64 frames without printing a partial trace.
