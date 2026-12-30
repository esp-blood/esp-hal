# ESP32-S3 cooperative task scheduling

The [Blood package](../esp-rtos) provides one round-robin scheduler per
caller-owned table. The scheduler selects one of eight task IDs. The
application maps that ID to a bounded step, keeps its own progress and
returns control explicitly. All steps use the application's current stack.
There is no preemption, interrupt integration, task stack switching,
priority scheduling or multicore synchronization.

The state model follows the separation of [task state](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-rtos/src/task/mod.rs#L76)
and [ready task selection](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-rtos/src/run_queue.rs)
in esp-rs. This profile has one priority and uses a fixed scan instead of
allocating queue nodes. A continuously ready task gets a turn within eight
successful dispatches if running tasks return control.

## Table and time source

Reserve 80 bytes of four-byte-aligned, writable internal DRAM. Keep that
allocation live and exclusive until the scheduler stops. The
[scheduler](../esp-rtos/scheduler.blood) checks alignment and the
[ESP32-S3 DRAM window](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/include/soc/soc.h#L163-L164).
Only the caller can exclude stacks, ROM reservations, code aliases, or
other allocations. Never accept an untrusted address. Use one owner.
Never call these functions from an interrupt or concurrently on the same table.

The caller passes a monotonic 32-bit tick counter to dispatch and sleep.
A successful call to either advances the scheduler clock and readies every
expired sleeper. The first sample may have any value. Subsequent samples
may advance by 0 to 2,147,483,647 ticks, including across rollover. Longer
gaps can appear to go backwards. Whole missed wraps are undetectable.
Keep polling even when no task is ready. The scheduler does not drive a
timer or put the processor to sleep.

## Interface

Every function takes the table address `base: u32` first and returns
`i32`. Task IDs are `i32` values 1 through 8. Times and delays are `u32`
in the same tick units. Except for dispatch, success returns zero.

| Function | Operation |
| --- | --- |
| `esp_rtos_init(base)` | Initialize an empty table. Calling it again discards all task state. |
| `esp_rtos_spawn(base, id)` | Make an empty slot ready. |
| `esp_rtos_next(base, now)` | When no task is running, scan after the last dispatch, wrapping at ID 8. Return the chosen running ID or zero if idle. |
| `esp_rtos_yield(base, id)` | Return the running task to the ready set. |
| `esp_rtos_sleep(base, id, now, delay)` | Suspend the running task for 1 to 2,147,483,647 ticks. |
| `esp_rtos_wake(base, id)` | Make a sleeping task ready early. |
| `esp_rtos_cancel(base, id)` | Discard a ready or sleeping task. |
| `esp_rtos_exit(base, id)` | Release the running slot for reuse. |

On failure the operation leaves the table unchanged. A negative result
means invalid arguments (`-1`), an invalid table header or task state
(`-2`), a disallowed transition (`-3`), or an ambiguous clock sample
(`-4`). Release task-owned resources separately before reusing an ID.

## Host checks

Use the [host setup](build.md). Run from the SDK root.

```bash
out=$(mktemp -d)
./tools/build-library.sh host esp_rtos esp-rtos "$out"
cc -std=c11 -Wall -Wextra -Werror -I "$out" tests/esp-rtos/host.c "$out/libesp_rtos.a" -o "$out/check"
"$out/check"
```

The [host test](../tests/esp-rtos/host.c) uses two simulated tables.
It checks task transitions, fairness, early wake, simultaneous deadlines,
tick rollover, invalid inputs, rejected writes and isolation. It makes no
claim about the execution time of an application step or physical clock.
