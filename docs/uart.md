# ESP32-S3 UART0

The [Blood driver](../esp-hal/esp32s3/uart.blood) uses polling and one
byte per call. For early output on an already configured UART0, use
`esp32s3_uart_write` and `esp32s3_uart_flush` directly. Both keep the
existing clock, baud rate, line format and pin routing.

## Prerequisites

Reserve UART0 across both cores, interrupts and DMA. Keep its bus clock on,
its reset released and the default 128-byte FIFO allocation in place.
The caller owns the pin routing. Verify the board and the selected console
before using either direction. The
[chip IOMUX definitions](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/soc/esp32s3/include/soc/uart_pins.h)
list GPIO43 for TX and GPIO44 for RX. Board wiring and actual routing
depend on the hardware and the previous boot stage. Espressif documents
[ROM output at 115200 baud](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/advanced-topics/boot-mode-selection.html#boot-log).
An attached USB console alone cannot establish UART0 availability.

## Calls

All arguments and return values are signed 32-bit integers. Each wait accepts
`polls` between 1 and 65,535 iterations. Elapsed time depends on the clocks.

| Function | Success |
| --- | --- |
| `esp32s3_uart_write(value, polls)` | Returns 0 after queuing one byte in the range 0 to 255. Transmission can still be in progress. |
| `esp32s3_uart_flush(polls)` | Returns 0 after the TX FIFO empties and the transmitter reaches idle. |
| `esp32s3_uart_read(polls)` | Returns a byte in the range 0 to 255. |
| `esp32s3_uart_init(polls)` | Returns 0 after setting 115200 baud, eight data bits, no parity, one stop bit and no flow control. |

Initialization gates the TX clock while updating the idle-bit count.
Initialization **discards pending RX bytes** and disables UART interrupts.
Stop the peer and drain TX first. Initialization selects the 40 MHz crystal
and uses the [baud divider](https://github.com/espressif/esp-idf/blob/7101770dc6db2667b3c477cc31365dd1acd6db4e/components/esp_hal_uart/esp32s3/include/hal/uart_ll.h#L232-L252)
of 347 + 3/16. It applies the polling budget separately to each edge of
the RX FIFO reset. Both edges use
[explicit register synchronization](https://github.com/esp-rs/esp-hal/blob/2332dba50b78db7cb5c64eeecbde4b3560f188e5/esp-hal/src/uart/low_level/v1.rs#L10-L37).

## Errors and recovery

| Result | Meaning |
| --- | --- |
| −1 | Invalid byte or budget. No register access. |
| −2 | Poll budget exhausted. A timed-out write has queued no new byte. A timed-out flush leaves TX running. |
| −3 | Initialization found queued TX, an active TX or RX state machine, or an unfinished register update. No writes. |
| −4 | RX parity, framing, overflow, break or glitch fault. A late fault can discard a byte already read. |

The read path keeps faults latched. Stop the peer, flush TX and reinitialize
before accepting more data. An initialization timeout can leave the RX FIFO
in reset. Stop I/O until the update finishes and initialization succeeds.
If synchronization stays busy, the platform owner must restore UART0.

The [host test](../tests/hal/uart.blood) checks register accesses, all 256 byte
values on RX, late errors, synchronization and bounded waits. The tests do
not verify ROM state, baud timing, physical routing or loopback on a board.
