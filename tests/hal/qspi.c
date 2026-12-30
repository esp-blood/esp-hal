#ifdef NDEBUG
#error QSPI tests require assertions
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "esp32s3_hal.h"

// ESP-IDF v6.0.2 components/soc/esp32s3/register/soc/{reg_base,spi_reg,
// system_reg,gpio_reg}.h. SPI3 has its own register bank and clock gate.
enum {
    CLK_EN = 0x600c0018, RESET = 0x600c0020, SPI3 = 1 << 16,
    OUT = 0x60004554,
    CMD = 0x60025000, ADDR = 0x60025004, CTRL = 0x60025008, CLOCK = 0x6002500c,
    USER = 0x60025010, USER1 = 0x60025014, USER2 = 0x60025018,
    LEN = 0x6002501c, MISC = 0x60025020,
    DMA = 0x60025030, ENABLE = 0x60025034, CLEAR = 0x60025038, RAW = 0x6002503c,
    DATA = 0x60025098, SLAVE = 0x600250e0, GATE = 0x600250e8,
    UPDATE = 1 << 23, USR = 1 << 24, DONE = 1 << 12, RX_ERR = 1 << 17, TX_ERR = 1 << 18
};

typedef struct {
    char op;
    uint32_t address, value;
} access_t;

static access_t trace[40];
static unsigned next, steps;

static void expect(char op, uint32_t address, uint32_t value)
{
    assert(steps < sizeof trace / sizeof *trace);
    trace[steps++] = (access_t){op, address, value};
}

uint32_t esp_blood_load32(uint32_t address)
{
    assert(next < steps);
    const access_t event = trace[next++];
    assert(event.op == 'r' && event.address == address);
    return event.value;
}

void esp_blood_store32(uint32_t address, uint32_t value)
{
    assert(next < steps);
    const access_t event = trace[next++];
    assert(event.op == 'w' && event.address == address && event.value == value);
}

static void result(int32_t actual, int32_t expected)
{
    assert(blood_last_trap_code() == 0);
    assert(actual == expected && next == steps);
    next = steps = 0;
}

static void idle(uint32_t cmd)
{
    expect('r', CLK_EN, SPI3);
    expect('r', RESET, 0);
    expect('r', CMD, cmd);
}

static void ready(void)
{
    idle(0);
    expect('r', GATE, 3);
}

static void init_sequence(int mode)
{
    expect('r', CLK_EN, 1);
    expect('r', CLK_EN, 1);
    expect('w', CLK_EN, 1 | SPI3);
    expect('r', CLK_EN, 1 | SPI3);
    expect('r', RESET, 2);
    expect('w', RESET, 2 | SPI3);
    expect('r', RESET, 2 | SPI3);
    expect('w', RESET, 2);
    expect('r', RESET, 2);
    expect('w', GATE, 3);
    expect('w', SLAVE, 0);
    expect('w', ENABLE, 0);
    expect('w', DMA, 0);
    expect('w', CTRL, 15u << 18);
    expect('w', CLOCK, 1u << 31);
    expect('w', MISC, (mode == 3 ? 1u << 29 : 0u) | 6u);
    expect('w', USER1, (23u << 27) | (1u << 22) | (1u << 16));
    expect('w', USER, 0);
    expect('w', LEN, 0);
    expect('w', CMD, UPDATE);
}

static void startup(void)
{
    result(esp32s3_qspi_init(0), -1);
    result(esp32s3_qspi_init_mode(1, 1), -1);
    result(esp32s3_qspi_init_mode(2, 1), -1);
    result(esp32s3_qspi_init_mode(3, 65536), -1);
    idle(USR);
    result(esp32s3_qspi_init(1), -3);
    expect('r', CLK_EN, 0);
    expect('r', CLK_EN, 0);
    expect('w', CLK_EN, SPI3);
    expect('r', CLK_EN, 0);
    result(esp32s3_qspi_init(1), -3);
    init_sequence(3);
    expect('r', CMD, UPDATE);
    result(esp32s3_qspi_init(1), -2);
    init_sequence(0);
    expect('r', CMD, 0);
    result(esp32s3_qspi_init_mode(0, 1), 0);
    init_sequence(3);
    expect('r', CMD, UPDATE);
    expect('r', CMD, 0);
    result(esp32s3_qspi_init(2), 0);
}

// ESP-IDF v6.0.2 soc/esp32s3/include/soc/gpio_sig_map.h. D, Q, WP, HD.
// Ensure CS0 moves from the software latch to peripheral control last.
static void routing(void)
{
    // Select distinct low pads plus a claimed strap pad for CS0.
    int32_t pins[] = {7, 9, 1, 14, 13, 45};
    const uint32_t signal[] = {66, 68, 67, 70, 69, 71};
    for (int i = 0; i < 6; i++) {
        int32_t saved = pins[i];
        for (int j = 0; j <= i; j++) {
            pins[i] = j < i ? pins[j] : INT32_MAX;
            result(esp32s3_qspi_route(pins[0], pins[1], pins[2], pins[3], pins[4], pins[5]), -1);
        }
        pins[i] = saved;
    }
    result(esp32s3_qspi_route(45, 9, 1, 14, 13, 4), -1);
    result(esp32s3_qspi_route(7, 9, 1, 14, 13, 15), -1);
    result(esp32s3_qspi_route(7, 9, 1, 14, 13, 46), -1);
    idle(UPDATE);
    result(esp32s3_qspi_route(7, 9, 1, 14, 13, 45), -3);
    const int32_t chip_selects[] = {4, 45};
    for (unsigned n = 0; n < sizeof chip_selects / sizeof *chip_selects; n++) {
        const int32_t cs = chip_selects[n];
        pins[5] = cs;
        ready();
        for (int i = 0; i < 6; ++i) {
            expect('r', OUT + 4 * pins[i], UINT32_MAX);
            expect('w', OUT + 4 * pins[i], 0xfffff000u | signal[i]);
        }
        result(esp32s3_qspi_route(7, 9, 1, 14, 13, cs), 0);
    }
}

// ESP32-S3 TRM v1.8 sections 30.5.2, 30.5.8.4 and 30.9. The command and
// address stay single-lane when the data switches to four lanes.
static uint32_t phases(int count, int quad)
{
    return (3u << 30) | (3u << 6) | ((count > 0) << 27) | (quad << 13);
}

static void pending(int count, int quad)
{
    ready();
    expect('r', RAW, 0);
    expect('r', USER, phases(count, quad));
    if (count) expect('r', LEN, 8 * count - 1);
}

static void start(void)
{
    expect('w', CMD, UPDATE);
    expect('r', CMD, 0);
    expect('w', DMA, 7u << 29);
    expect('w', CMD, USR);
}

static void transfer(int count, int quad)
{
    const int words = (count + 3) / 4;
    const int command = quad ? 255 : 2;
    const int address = quad ? 0xffffff : 0xa52c01;
    ready();
    expect('r', MISC, 6);
    expect('w', CLEAR, DONE | TX_ERR | RX_ERR);
    expect('w', ADDR, (uint32_t)address << 8);
    expect('w', USER2, (7u << 28) | (1u << 27) | command);
    expect('w', LEN, count ? count * 8 - 1 : 0);
    for (int i = 0; i < words; i++) expect('w', DATA + i * 4, 0);
    expect('w', USER, phases(count, quad));
    result(esp32s3_qspi_prepare(command, address, count, quad), 0);

    for (int i = 0; i < words; i++) {
        const uint32_t word = 0xfedcba98u + i;
        const int remaining = count - i * 4;
        const uint32_t mask = remaining >= 4 ? UINT32_MAX : (1u << (remaining * 8)) - 1;
        pending(count, quad);
        expect('w', DATA + i * 4, word & mask);
        result(esp32s3_qspi_stage(i, word), 0);
    }
    if (words < 16) {
        pending(count, quad);
        result(esp32s3_qspi_stage(words, 0), -1);
    }

    pending(count, quad);
    start();
    expect('r', CMD, USR);
    expect('r', RAW, DONE);
    expect('r', CMD, 0);
    expect('r', RAW, DONE);
    result(esp32s3_qspi_send(2), 0);
    ready();
    expect('r', RAW, DONE);
    result(esp32s3_qspi_send(1), -5);
}

static void failures(void)
{
    result(esp32s3_qspi_prepare(-1, 0, 1, 0), -1);
    result(esp32s3_qspi_prepare(256, 0, 1, 0), -1);
    result(esp32s3_qspi_prepare(0, -1, 1, 0), -1);
    result(esp32s3_qspi_prepare(0, 0x1000000, 1, 0), -1);
    result(esp32s3_qspi_prepare(0, 0, -1, 0), -1);
    result(esp32s3_qspi_prepare(0, 0, 65, 1), -1);
    result(esp32s3_qspi_prepare(0, 0, 0, 1), -1);
    result(esp32s3_qspi_prepare(0, 0, 1, 2), -1);
    result(esp32s3_qspi_stage(-1, 0), -1);
    result(esp32s3_qspi_stage(16, 0), -1);
    result(esp32s3_qspi_send(0), -1);
    result(esp32s3_qspi_send(65536), -1);
    result(esp32s3_qspi_repeat16(256, 0, 0, 1, 1), -1);
    result(esp32s3_qspi_repeat16(0, -1, 0, 1, 1), -1);
    result(esp32s3_qspi_repeat16(0, 0, -1, 1, 1), -1);
    result(esp32s3_qspi_repeat16(0, 0, 65536, 1, 1), -1);
    result(esp32s3_qspi_repeat16(0, 0, 0, 0, 1), -1);
    result(esp32s3_qspi_repeat16(0, 0, 0, INT32_MIN, 1), -1);
    result(esp32s3_qspi_repeat16(0, 0, 0, 1, 0), -1);
    result(esp32s3_qspi_repeat16(0, 0, 0, 1, 65536), -1);
    idle(USR);
    result(esp32s3_qspi_repeat16(0, 0, 0, 1, 1), -3);
    ready();
    expect('r', MISC, 1u << 30);
    result(esp32s3_qspi_prepare(0, 0, 0, 0), -3);
    expect('r', CLK_EN, 0);
    result(esp32s3_qspi_prepare(0, 0, 0, 0), -3);
    expect('r', CLK_EN, SPI3);
    expect('r', RESET, SPI3);
    result(esp32s3_qspi_prepare(0, 0, 0, 0), -3);
    idle(0);
    expect('r', GATE, 0);
    result(esp32s3_qspi_prepare(0, 0, 0, 0), -3);
    idle(USR);
    result(esp32s3_qspi_prepare(0, 0, 0, 0), -3);
    ready();
    expect('r', RAW, 0);
    expect('r', USER, 0);
    result(esp32s3_qspi_send(1), -5);
    ready();
    expect('r', RAW, 0);
    expect('r', USER, phases(1, 1));
    expect('r', LEN, 511 + 8);
    result(esp32s3_qspi_stage(0, 0), -5);
    ready();
    expect('r', RAW, 0);
    expect('r', USER, phases(1, 0));
    expect('r', LEN, 8);
    result(esp32s3_qspi_send(1), -5);
    ready();
    expect('r', RAW, TX_ERR | DONE);
    result(esp32s3_qspi_stage(0, 0), -4);
    pending(1, 0);
    expect('w', CMD, UPDATE);
    expect('r', CMD, UPDATE);
    result(esp32s3_qspi_send(1), -2);
    pending(4, 1);
    start();
    expect('r', CMD, 0);
    expect('r', RAW, 0);
    result(esp32s3_qspi_send(1), -2);
    pending(1, 1);
    start();
    expect('r', CMD, 0);
    expect('r', RAW, RX_ERR | DONE);
    result(esp32s3_qspi_send(1), -4);
}

int main(void)
{
    startup();
    routing();
    failures();
    transfer(0, 0);
    for (int count = 1; count <= 64; count++) {
        transfer(count, 0);
        transfer(count, 1);
    }
    puts("SPI3 mode 0/3, matrix, command, single and quad writes, and fault paths passed");
    return 0;
}
