#ifdef NDEBUG
#error I2S checks require assertions
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "esp32s3_hal.h"

// ESP32-S3 TRM v1.8 chapters 3 and 28. IDF v6.0.2 components/soc/esp32s3/
// register/soc/{reg_base,system_reg,gdma_reg,i2s_reg,gpio_reg}.h.
// Only the engine may access the payload. No GDMA RX addresses are mapped.
enum {
    SYSTEM = 0x600c0018, I2S = 0x6000f000, TX = 0x6003f060,
    MATRIX = 0x60004554, SRC = 0x3fc88000, DESC = 0x3fd00000 - 12,
    RAW = 3, ENABLE = 5, CLEAR = 6, RX_CONF = 8, CONF = 9, CONF1 = 11,
    RX_CLK = 12, CLK = 13, DIV = 15, PDM = 16, TDM = 21, STATE = 27,
    START = 4, UPDATE = 256, DONE = 2, HUNG = 8, PARK = 1 << 23,
    LINK = 8, PERI = 18, GO = 1 << 21, STOP = 1 << 20
};
enum mode { OK, NO_MCLK, NO_GATE, NO_SYNC, STALL, STUCK, FAULT, TIMEOUT, LATE, OWNED, NO_DONE, NO_EOF };
static struct {
    uint32_t sys[4], i2s[28], dma[19], matrix[49], desc[3], size;
    unsigned reads, writes, syncs, starts, stops, polls, resets, clocks;
    enum mode mode;
} hw;

static void prepare(enum mode mode)
{
    memset(&hw, 0, sizeof hw);
    hw.mode = mode;
    hw.sys[0] = 2;
    hw.sys[1] = 64;
    hw.sys[2] = 1;
    hw.i2s[STATE] = 1;
    hw.i2s[PDM] = (1 << 25) | 5;
    hw.i2s[RX_CLK] = (1 << 29) | 2;
    hw.dma[LINK] = PARK;
    for (int i = 0; i < 49; ++i) hw.matrix[i] = 0xabcdffff;
}

static uint32_t *reg(uint32_t a)
{
    assert((a & 3) == 0);
    if (a >= SYSTEM && a < SYSTEM + sizeof hw.sys) return hw.sys + (a - SYSTEM) / 4;
    if (a >= I2S && a < I2S + sizeof hw.i2s) {
        assert((hw.sys[0] & 16) && !(hw.sys[2] & 16));
        return hw.i2s + (a - I2S) / 4;
    }
    if (a >= TX && a < TX + sizeof hw.dma) {
        assert((hw.sys[1] & 64) && !(hw.sys[3] & 64));
        return hw.dma + (a - TX) / 4;
    }
    if (a >= MATRIX && a < MATRIX + sizeof hw.matrix) return hw.matrix + (a - MATRIX) / 4;
    assert(a >= DESC && a < DESC + sizeof hw.desc);
    return hw.desc + (a - DESC) / 4;
}

uint32_t esp_blood_load32(uint32_t a)
{
    assert(++hw.reads < 500);
    uint32_t *p = reg(a);
    if (p == &hw.i2s[CONF] && (*p & UPDATE) && ++hw.syncs == 2 && hw.mode != NO_SYNC)
        *p &= ~UPDATE;
    if (p == &hw.dma[2] && (hw.i2s[CONF] & START)) {
        ++hw.polls;
        if (hw.mode == STALL || hw.mode == STUCK) return 0;
        if (hw.mode != NO_EOF) hw.dma[2] |= 8;
        if (hw.mode == FAULT) hw.dma[2] |= 4;
        if (hw.mode == TIMEOUT) hw.i2s[RAW] |= HUNG;
        if (hw.mode != OWNED) hw.desc[0] &= 0x7fffffff;
        hw.dma[LINK] |= PARK;
        if (hw.polls >= 2) {
            if (hw.mode != NO_DONE) hw.i2s[RAW] |= DONE;
            hw.i2s[STATE] = 1;
        }
        if (hw.mode == LATE && hw.polls >= 3) hw.dma[2] |= 16;
    }
    return *p;
}

void esp_blood_store32(uint32_t a, uint32_t v)
{
    ++hw.writes;
    uint32_t *p = reg(a);
    if (p == &hw.sys[0] && hw.mode == NO_GATE) return;
    if (p == &hw.matrix[10] && hw.mode == NO_MCLK) return;
    if (p == &hw.i2s[CLEAR]) { hw.i2s[RAW] &= ~v; return; }
    if (p == &hw.dma[5]) { hw.dma[2] &= ~v; return; }
    if (p == &hw.i2s[CLK] || p == &hw.i2s[DIV]) {
        // i2s_ll_tx_set_raw_clk_div in IDF v6.0.2 requires this coefficient order.
        static const uint32_t values[] = {
            0x24000002, 0x200, 0x8000200, 0x800020f, 0x800080f, 0x80c080f, 0x24000009
        };
        assert(hw.clocks < sizeof values / sizeof values[0]);
        assert(v == values[hw.clocks++]);
    }
    if (p == &hw.i2s[CONF]) {
        if (v & 3) {
            assert((v & 3) == 3 && !(v & START));
            ++hw.resets;
            v &= ~3u;
        }
        if (v & START) {
            assert(hw.starts == 1 && hw.i2s[RAW] == 0 && hw.dma[2] == 0);
            hw.i2s[STATE] = 0;
        }
    }
    if (p == hw.desc) {
        assert(hw.desc[1] == SRC && hw.desc[2] == 0);
        assert(v == (0xc0000000 | (hw.size << 12) | hw.size));
    }
    if (p == &hw.dma[LINK]) {
        assert((v & 0xfffff) == (DESC & 0xfffff));
        if (v & GO) {
            assert(hw.dma[PERI] == 3 && hw.dma[0] == 12 && hw.dma[1] == 4096);
            assert(hw.desc[0] >> 31 && hw.resets >= 2);
            ++hw.starts;
            v &= ~GO;
        } else if (v & STOP) {
            ++hw.stops;
            assert(!(hw.i2s[CONF] & START));
            if (hw.mode != STUCK) {
                hw.i2s[STATE] = 1;
                v = (v & ~STOP) | PARK;
            }
        }
    }
    *p = v;
}

static void init(void)
{
    assert(esp32s3_i2s_init(2) == 0);
    assert(hw.clocks == 7 && hw.syncs == 2 && hw.resets == 1);
    assert(hw.sys[0] == 18 && hw.sys[2] == 1);
    assert(hw.i2s[CLK] == 0x24000009 && hw.i2s[RX_CLK] == 2);
    assert(hw.i2s[DIV] == ((1 << 27) | (3 << 18) | (4 << 9) | 15));
    assert(hw.i2s[CONF1] == ((3 << 29) | (15 << 24) | (15 << 18) | (15 << 13) | (7 << 7) | 15));
    assert(hw.i2s[CONF] == 0x8b200 && hw.i2s[TDM] == 0x10003 && hw.i2s[PDM] == 5);
}

static void submit(enum mode mode, uint32_t size, int expected)
{
    prepare(mode);
    init();
    hw.size = size;
    hw.dma[2] = 0xff;
    hw.i2s[RAW] = DONE | HUNG;
    hw.desc[2] = UINT32_MAX;
    assert(esp32s3_i2s_write(SRC, size, DESC, 3) == expected);
    assert(hw.starts == 1 && !(hw.i2s[CONF] & START));
    assert(hw.stops == (unsigned)(expected != 0));
    if (expected == -5) assert(hw.dma[PERI] == 3);
    else assert(hw.dma[PERI] == 63 && (hw.dma[LINK] & PARK));
    if (mode == STALL || mode == STUCK || mode == OWNED) assert(hw.desc[0] >> 31);
    if (mode == STALL || mode == STUCK) assert(hw.polls == 3);
    if (mode == OK) assert(hw.polls >= 2 && !(hw.desc[0] >> 31));
}

int main(void)
{
    prepare(OK);
    assert(esp32s3_i2s_init(0) == -1 && esp32s3_i2s_init(65536) == -1);
    assert(esp32s3_i2s_route(1, 1, 2, 4) == -1 && esp32s3_i2s_route(1, 2, 4, 46) == -1);
    assert(esp32s3_i2s_write(SRC, 0, DESC, 1) == -1);
    assert(esp32s3_i2s_write(SRC, 6, DESC, 1) == -1);
    assert(esp32s3_i2s_write(SRC, 4096, DESC, 1) == -1);
    assert(esp32s3_i2s_write(SRC + 1, 4, DESC, 1) == -1);
    assert(esp32s3_i2s_write(SRC, 4, DESC + 4, 1) == -1);
    assert(esp32s3_i2s_write(SRC, 4, SRC, 1) == -1);
    assert(esp32s3_i2s_write(UINT32_MAX - 3, 4, DESC, 1) == -1);
    assert(esp32s3_i2s_write(SRC, 4, DESC, -1) == -1);
    assert(hw.reads == 0 && hw.writes == 0);
    assert(esp32s3_i2s_route(1, 2, 4, 16) == -3 && esp32s3_i2s_write(SRC, 4, DESC, 1) == -3);
    assert(hw.writes == 0);
    prepare(NO_GATE);
    assert(esp32s3_i2s_init(3) == -3);
    prepare(NO_SYNC);
    assert(esp32s3_i2s_init(3) == -2 && hw.syncs == 3 && !hw.resets);
    prepare(OK);
    hw.sys[0] |= 16;
    hw.i2s[RX_CONF] = START;
    assert(esp32s3_i2s_init(2) == -3 && !hw.writes);
    hw.i2s[RX_CONF] = 0;
    init();
    // The shared MCLK must belong to TX, and PCM must stay in standard mode.
    unsigned clean = hw.writes;
    hw.i2s[RX_CLK] |= 1 << 29;
    assert(esp32s3_i2s_route(10, 11, 12, 16) == -3);
    assert(esp32s3_i2s_write(SRC, 4, DESC, 2) == -3);
    hw.i2s[RX_CLK] &= ~(1 << 29);
    hw.i2s[PDM] |= 1 << 25;
    assert(esp32s3_i2s_route(10, 11, 12, 16) == -3);
    assert(esp32s3_i2s_write(SRC, 4, DESC, 2) == -3);
    hw.i2s[PDM] &= ~(1 << 25);
    assert(hw.writes == clean);

    // Four distinct matrix outputs. Simulate a dropped MCLK write first.
    hw.mode = NO_MCLK;
    assert(esp32s3_i2s_route(10, 11, 12, 16) == -3);
    hw.mode = OK;
    assert(esp32s3_i2s_route(10, 11, 12, 16) == 0);
    assert(hw.matrix[10] == 0xabcdf017 && hw.matrix[11] == 0xabcdf016);
    assert(hw.matrix[12] == 0xabcdf018 && hw.matrix[16] == 0xabcdf019);
    assert(esp32s3_i2s_route(1, 2, 4, 16) == 0);
    assert(hw.matrix[1] == 0xabcdf017 && hw.matrix[2] == 0xabcdf016);
    assert(hw.matrix[4] == 0xabcdf018 && hw.matrix[16] == 0xabcdf019);
    unsigned writes = hw.writes;
    hw.i2s[CONF] |= START;
    assert(esp32s3_i2s_route(1, 2, 4, 16) == -3 && esp32s3_i2s_init(2) == -3);
    hw.i2s[CONF] &= ~START;
    hw.sys[3] |= 64;
    assert(esp32s3_i2s_write(SRC, 4, DESC, 2) == -3);
    hw.sys[3] = 0;
    hw.dma[4] = 1;
    assert(esp32s3_i2s_write(SRC, 4, DESC, 2) == -3);
    hw.dma[4] = 0;
    hw.dma[LINK] = GO | PARK;
    assert(esp32s3_i2s_write(SRC, 4, DESC, 2) == -3);
    hw.dma[LINK] = PARK;
    hw.desc[0] = 0x80000000;
    assert(esp32s3_i2s_write(SRC, 4, DESC, 2) == -3 && hw.writes == writes);

    submit(OK, 4, 0);
    submit(OK, 4092, 0);
    submit(FAULT, 8, -4);
    submit(TIMEOUT, 8, -4);
    submit(LATE, 8, -4);
    submit(OWNED, 8, -4);
    submit(NO_DONE, 8, -2);
    submit(NO_EOF, 8, -2);
    submit(STALL, 8, -2);
    submit(STUCK, 8, -5);
    assert(blood_last_trap_code() == 0);
    puts("I2S0 master TX and GDMA simulation passed");
}
