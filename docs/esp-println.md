# ESP32-S3 UART console

The [Blood console](../esp-println/console.blood) queues bytes on an
already configured [UART0](uart.md). Reserve the console across cores,
tasks and interrupt handlers for the entire message. The formatter has no
lock, heap allocation, global buffer or pin configuration.

The API takes its byte output and flush model from the
[historical esp-rs printer](https://github.com/esp-rs/esp-hal/blob/8c84855597b6145ab3579d243574a0c50408c8ea/esp-println/src/lib.rs#L114-L132).
That package was [removed upstream](https://github.com/esp-rs/esp-hal/commit/5741e7cadb8ad732f43fc564a5a302a7a935b49f).
This implementation uses a fixed-width ABI. A line ends with CRLF and
one explicit drain to match the [ROM boot test](../tests/rt/hello/main.blood).

## Calls

Every call returns an `i32`. The `polls` and `count` arguments are `i32`.
The budget of 1 to 65,535 iterations applies separately to each byte
and to the final drain. It is independent of elapsed time.

| Function | Output |
| --- | --- |
| `esp_println_word(value, count, polls)` | The first 1 to 4 bytes of a `u32`, low byte first. NUL is a byte. Higher unused bytes are ignored. |
| `esp_println_decimal(value, polls)` | A signed `i32` in decimal, including −2147483648. No leading zeros or plus sign. |
| `esp_println_hex(value, polls)` | A `u32` as eight lowercase hex digits, zero-padded, without a prefix. |
| `esp_println_end(polls)` | Carriage return and line feed, then wait for UART0 to drain. |

For example, queue `abc=` with `esp_println_word(0x3d636261, 4, polls)`.
Then call `esp_println_decimal(-7, polls)` and `esp_println_end(polls)` to
finish the line. Check each status before making the next call.

Zero means success. An invalid count or budget returns −1 before any
UART access. A UART failure stops formatting at the first error and
returns its status. A write timeout can leave a partial message. If
the final drain times out, the terminator has already been queued.
Use `esp32s3_uart_flush` to retry the drain without duplicating bytes.

## Check the formatter

With the [host compiler](build.md) installed, run these commands from the SDK root.

```bash
out=$(mktemp -d)
./tools/build-library.sh host esp_println esp-println "$out"
cc -std=c11 -Wall -Wextra -Werror -I"$out" tests/esp-println/host.c "$out/libesp_println.a" -o "$out/test"
"$out/test"
```

The [host test](../tests/esp-println/host.c) compares byte streams with
C formatting across all signed 16-bit values, powers of ten and the
signed 32-bit limits. It checks partial writes, flush failures, and
invalid arguments. UART routing, baud rate and timing need separate
hardware evidence.
