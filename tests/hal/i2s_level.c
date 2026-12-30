#ifdef NDEBUG
#error The I2S level check requires assertions
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "esp32s3_hal.h"

// ESP32-S3 TRM v1.8 §§3.8 and 28.13, IDF v6.0.2 gpio_sig_map.h.
enum {
    SYS = 0x600c0018, I2S = 0x6000f000, IN = 0x6003f000, OUT = 0x6003f060,
    DIN = 0x60004154 + 25 * 4, SRC = 0x3fcb0000, BUF = 0x3fcb2000,
    DESC = BUF + 4068, PARK_RX = 1 << 24, PARK_TX = 1 << 23,
    RX = 8, TX = 9, START = 4, UPDATE = 256, SHARE = 1 << 27
};
enum mode { SIGNAL, CONSTANT, FULL, BAD_SYNC, STALL, STUCK, SHORT, BAD_EOF, HUNG, TX_HUNG, BUS, OWNED, WRONG_RX, WRONG_TX, NO_RX, NO_TX };
static struct {
    uint32_t sys[4], audio[28], rx[19], tx[19], buf[1023], din;
    unsigned reads, writes, transfers;
    enum mode mode;
} hw;

static void setup(enum mode mode)
{
    memset(&hw, 0, sizeof hw);
    hw.mode = mode;
    hw.sys[0] = 16;
    hw.sys[1] = 64;
    hw.audio[TX] = 0x8b200;
    hw.audio[11] = (3u << 29) | (15 << 24) | (15 << 18) | (15 << 13) | (7 << 7) | 15;
    hw.audio[12] = 2;
    hw.audio[13] = 0x24000009;
    hw.audio[15] = 0x080c080f;
    hw.audio[21] = 0x10003;
    hw.audio[27] = 1;
    hw.rx[8] = PARK_RX;
    hw.tx[8] = PARK_TX;
    hw.rx[18] = hw.tx[18] = 63;
    hw.rx[2] = 0x3ff;
    hw.tx[2] = 0xff;
    hw.audio[3] = 15;
}

static uint32_t *reg(uint32_t a)
{
    assert(!(a & 3));
    if (a >= SYS && a < SYS + sizeof hw.sys) return hw.sys + (a - SYS) / 4;
    if (a >= IN && a < IN + sizeof hw.rx) return hw.rx + (a - IN) / 4;
    if (a >= OUT && a < OUT + sizeof hw.tx) return hw.tx + (a - OUT) / 4;
    if (a >= I2S && a < I2S + sizeof hw.audio) return hw.audio + (a - I2S) / 4;
    if (a == DIN) return &hw.din;
    assert(a >= BUF && a < BUF + sizeof hw.buf);
    if (a < DESC) assert(hw.rx[8] & PARK_RX);
    return hw.buf + (a - BUF) / 4;
}

uint32_t esp_blood_load32(uint32_t a)
{
    assert(++hw.reads < 3000);
    return *reg(a);
}

static void transfer(void)
{
    assert(++hw.transfers == 1 && hw.din == (128 | 15));
    assert(hw.audio[TX] == (0x8b200 | START | SHARE));
    assert(hw.audio[RX] == (0x8b208 | START));
    assert(hw.audio[10] == (hw.audio[11] & ~(1u << 30)));
    assert(hw.audio[12] == 0x04000009 && hw.audio[14] == 0x080c080f);
    assert(hw.audio[20] == 0x10003 && hw.audio[25] == 3584);
    assert(hw.rx[18] == 3 && hw.tx[18] == 3);
    assert(hw.tx[8] == (DESC & 0xfffff) && hw.rx[8] == ((DESC + 12) & 0xfffff));
    assert(!hw.audio[3] && !hw.rx[2] && !hw.tx[2]);
    uint32_t *d = hw.buf + 1017;
    assert(d[0] == (0xc0000000 | (4068 << 12) | 4068) && d[1] == SRC && !d[2]);
    assert(d[3] == (0x80000000 | 4068) && d[4] == BUF && !d[5]);
    // Left slot varies wildly. Ignore it and the initial startup transient.
    for (unsigned i = 0; i < 896; ++i)
        hw.buf[i] = ((i & 1) ? 0x8000 : 0x7fff) | 0x00050000;
    hw.buf[0] = 0x80000000;
    if (hw.mode == STALL || hw.mode == STUCK) return;
    if (hw.mode == SIGNAL) {
        hw.buf[600] = 0xfff00000;
        hw.buf[712] = 0x000b0000;
    }
    if (hw.mode == FULL) {
        hw.buf[600] = 0x80000000;
        hw.buf[712] = 0x7fff0000;
    }
    // RX_STOP_MODE=1 can stop at IN_SUC_EOF without RX_DONE.
    hw.audio[3] = hw.mode == HUNG ? 7 : hw.mode == TX_HUNG ? 10 : hw.mode == FULL ? 3 : 2;
    hw.tx[2] = hw.mode == NO_TX ? 0 : 8;
    hw.rx[2] = hw.mode == BUS ? 10 : hw.mode == NO_RX ? 0 : 2;
    hw.tx[10] = hw.mode == WRONG_TX ? DESC + 12 : DESC;
    hw.rx[10] = hw.mode == WRONG_RX ? DESC : DESC + 12;
    hw.tx[8] |= PARK_TX;
    hw.rx[8] |= PARK_RX;
    d[0] &= 0x7fffffff;
    d[3] = 4068 | ((hw.mode == SHORT ? 3580 : 3584) << 12);
    if (hw.mode != BAD_EOF) d[3] |= 1u << 30;
    if (hw.mode == OWNED) d[3] |= 1u << 31;
}

void esp_blood_store32(uint32_t a, uint32_t v)
{
    assert(++hw.writes < 2000);
    uint32_t *r = reg(a);
    if (a == IN + 20) { hw.rx[2] &= ~v; return; }
    if (a == OUT + 20) { hw.tx[2] &= ~v; return; }
    if (a == I2S + 24) { hw.audio[3] &= ~v; return; }
    if (a == IN + 32 || a == OUT + 32) {
        uint32_t park = a == IN + 32 ? PARK_RX : PARK_TX;
        if (v & (park >> 3)) {
            if (hw.mode != STUCK) *r |= park;
        } else {
            *r = (v & 0xfffff) | ((v & (park >> 2)) ? 0 : park);
        }
        return;
    }
    if (r == hw.audio + RX || r == hw.audio + TX) {
        v &= ~3u;
        if (hw.mode != BAD_SYNC || r != hw.audio + RX) v &= ~UPDATE;
    }
    *r = v;
    if (r == hw.audio + TX && (v & START)) transfer();
}

static void run(enum mode mode, int expected)
{
    setup(mode);
    assert(esp32s3_i2s_level(15, SRC, BUF, 8) == expected);
    assert(!blood_last_trap_code() && hw.transfers == (mode != BAD_SYNC));
    if (mode == STUCK) {
        assert(hw.buf[0] && !(hw.rx[8] & PARK_RX));
        return;
    }
    assert(hw.audio[TX] == 0x8b200 && !(hw.audio[RX] & START));
    assert(hw.tx[18] == 63 && hw.rx[18] == 63);
    for (unsigned i = 0; i < 1017; ++i) assert(hw.buf[i] == 0);
}

int main(void)
{
    setup(SIGNAL);
    assert(esp32s3_i2s_level(32, SRC, BUF, 1) == -1);
    assert(esp32s3_i2s_level(15, SRC, BUF, 0) == -1);
    assert(esp32s3_i2s_level(15, SRC + 1, BUF, 1) == -1);
    assert(esp32s3_i2s_level(15, DESC, BUF, 1) == -1);
    assert(esp32s3_i2s_level(15, SRC, UINT32_MAX - 3, 1) == -1);
    assert(!hw.reads && !hw.writes);
    hw.audio[RX] = START;
    assert(esp32s3_i2s_level(15, SRC, BUF, 1) == -3 && !hw.writes);
    hw.audio[RX] = 0;
    hw.buf[1020] = 1u << 31;
    assert(esp32s3_i2s_level(15, SRC, BUF, 1) == -3 && !hw.writes);
    run(SIGNAL, 27);
    run(CONSTANT, 0);
    run(FULL, 65535);
    run(BAD_SYNC, -2);
    run(STALL, -2);
    run(STUCK, -5);
    run(SHORT, -4);
    run(BAD_EOF, -4);
    run(HUNG, -4);
    run(TX_HUNG, -4);
    run(WRONG_RX, -4);
    run(WRONG_TX, -4);
    run(NO_RX, -2);
    run(NO_TX, -2);
    run(BUS, -4);
    run(OWNED, -4);
    puts("I2S duplex level, right slot, sample clearing and fault checks passed");
}
