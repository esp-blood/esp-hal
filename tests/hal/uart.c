#ifdef NDEBUG
#error UART tests require assertions enabled
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "esp32s3_hal.h"

// ESP-IDF v6.0.2 components/soc/esp32s3/register/soc/{reg_base,uart_reg}.h.
// Check every bus access. In particular, a FIFO read consumes an RX byte.
enum {
    FIFO = 0x60000000, RAW = 0x60000004, ENABLE = 0x6000000c, CLEAR = 0x60000010,
    DIVIDER = 0x60000014, STATUS = 0x6000001c, CONF0 = 0x60000020,
    CONF1 = 0x60000024, FLOW = 0x60000034, IDLE = 0x60000048,
    RS485 = 0x6000004c, FSM = 0x6000006c, CLOCK = 0x60000078, ID = 0x60000080,
    PARITY = 1 << 2, FRAME = 1 << 3, OVERFLOW = 1 << 4, BREAK = 1 << 7, GLITCH = 1 << 11,
    FAULTS = PARITY | FRAME | OVERFLOW | BREAK | GLITCH,
    RX_RESET = 1 << 17, EIGHT_N_ONE = (1 << 28) | (1 << 26) | (1 << 4) | (3 << 2),
    HIGH_SPEED = 1 << 30, TX_BUSY = 1 << 4, TX_FULL = 128 << 16
};

static const uint32_t update = 1u << 31;
static const uint32_t ident = 0x2456;
static struct access {
    char mode;
    uint32_t address, value;
} script[40];
static unsigned used, cursor;

static void expect(char mode, uint32_t address, uint32_t value)
{
    assert(used < sizeof script / sizeof *script);
    script[used++] = (struct access){mode, address, value};
}

uint32_t esp_blood_load32(uint32_t address)
{
    assert(cursor < used);
    struct access op = script[cursor++];
    assert(op.mode == 'r' && op.address == address);
    return op.value;
}

void esp_blood_store32(uint32_t address, uint32_t value)
{
    assert(cursor < used);
    struct access op = script[cursor++];
    assert(op.mode == 'w' && op.address == address && op.value == value);
}

static void result(int32_t actual, int32_t expected)
{
    assert(blood_last_trap_code() == 0);
    assert(actual == expected && cursor == used);
    cursor = used = 0;
}

static void start_init(void)
{
    expect('r', STATUS, 5); // pending RX data will be discarded
    expect('r', FSM, 0);
    expect('r', ID, ident | HIGH_SPEED);
    expect('w', ENABLE, 0);
    expect('w', ID, ident);
    expect('w', CLOCK, (2u << 24) | (1u << 22) | (3u << 20));
    // ESP-IDF v6.0.2 esp_hal_uart/esp32s3/include/hal/uart_ll.h, _uart_ll_set_baudrate
    uint32_t divisor = 40000000u * 16u / 115200u;
    expect('w', DIVIDER, (divisor >> 4) | ((divisor & 15u) << 20));
    expect('w', FLOW, 0);
    expect('w', RS485, 0);
    expect('w', IDLE, 0);
    expect('w', CLOCK, (3u << 24) | (1u << 22) | (3u << 20));
    expect('r', CONF1, 0xdeadbeefu);
    expect('w', CONF1, 0xdeadbeefu & ~((1u << 20) | (1u << 22)));
    expect('w', CONF0, EIGHT_N_ONE | RX_RESET);
    expect('w', ID, update | ident);
}

static void release_rx(void)
{
    expect('r', ID, ident);
    expect('w', CONF0, EIGHT_N_ONE);
    expect('w', ID, update | ident);
}

int main(void)
{
    int32_t invalid[] = {INT32_MIN, -1, 0, 65536, INT32_MAX};
    for (unsigned i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        result(esp32s3_uart_write(0, invalid[i]), -1);
        result(esp32s3_uart_flush(invalid[i]), -1);
        result(esp32s3_uart_read(invalid[i]), -1);
        result(esp32s3_uart_init(invalid[i]), -1);
    }
    result(esp32s3_uart_write(-1, 1), -1);
    result(esp32s3_uart_write(256, 1), -1);

    // Boot writes never read the FIFO or touch configuration.
    expect('r', STATUS, TX_FULL);
    expect('r', STATUS, TX_FULL);
    result(esp32s3_uart_write(255, 2), -2);
    expect('r', STATUS, 256u << 16);
    expect('r', STATUS, (127u << 16) | 0xe000ffffu);
    expect('w', FIFO, 255);
    result(esp32s3_uart_write(255, 2), 0);
    expect('r', STATUS, 0);
    expect('w', FIFO, 0);
    result(esp32s3_uart_write(0, 65535), 0);

    expect('r', STATUS, 1u << 16);
    expect('r', STATUS, 0);
    expect('r', FSM, TX_BUSY);
    result(esp32s3_uart_flush(2), -2);
    expect('r', STATUS, 0);
    expect('r', FSM, 0x80);
    expect('r', STATUS, 0x20000001);
    expect('r', FSM, 7); // RX activity does not prevent TX drain.
    result(esp32s3_uart_flush(2), 0);

    expect('r', STATUS, TX_FULL);
    expect('r', RAW, 1);
    result(esp32s3_uart_read(1), -2);
    for (unsigned i = 0; i <= 255; ++i) {
        expect('r', STATUS, 0xf000);
        expect('r', RAW, 0);
        expect('r', STATUS, 1);
        expect('r', RAW, 1);
        expect('r', FIFO, 0xaaf0e000u | i);
        expect('r', RAW, 0);
        result(esp32s3_uart_read(2), i);
    }
    int errors[] = {PARITY, FRAME, OVERFLOW, BREAK, GLITCH};
    for (unsigned i = 0; i < sizeof errors / sizeof *errors; ++i) {
        expect('r', STATUS, 1);
        expect('r', RAW, errors[i]);
        result(esp32s3_uart_read(1), -4);
    }
    expect('r', STATUS, 0);
    expect('r', RAW, OVERFLOW);
    result(esp32s3_uart_read(1), -4);
    expect('r', STATUS, 1);
    expect('r', RAW, 0);
    expect('r', FIFO, 42);
    expect('r', RAW, FRAME);
    result(esp32s3_uart_read(1), -4);

    expect('r', STATUS, TX_FULL);
    result(esp32s3_uart_init(1), -3);
    for (unsigned state = 1; state <= TX_BUSY; state <<= 4) {
        expect('r', STATUS, 0);
        expect('r', FSM, state);
        result(esp32s3_uart_init(1), -3);
    }
    expect('r', STATUS, 0);
    expect('r', FSM, 0);
    expect('r', ID, update);
    result(esp32s3_uart_init(1), -3);

    start_init();
    expect('r', ID, update);
    result(esp32s3_uart_init(1), -2);
    start_init();
    release_rx();
    expect('r', ID, update);
    result(esp32s3_uart_init(1), -2);
    start_init();
    expect('r', ID, update);
    release_rx();
    expect('r', ID, update);
    expect('r', ID, ident);
    expect('w', CLEAR, FAULTS);
    result(esp32s3_uart_init(2), 0);
    puts("UART0 boot TX, drain, receive errors and clock synchronization passed");
}
