#ifdef NDEBUG
#error GDMA checks require assertions
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "esp32s3_hal.h"

// ESP32-S3 TRM v1.8 §§3.4, 3.6, 3.8 and IDF v6.0.2
// components/soc/esp32s3/register/soc/{reg_base,gdma_reg,system_reg}.h.
// Fake bus. Only the simulated DMA engine can access the payload buffers.
enum {
    CLOCK = 0x600c001c, RESET = 0x600c0024, GATE = 64,
    RX = 0x6003f000, TX = 0x6003f060,
    RX_IDLE = 1 << 24, TX_IDLE = 1 << 23,
    LOW = 0x3fc88000, HIGH = 0x3fd00000,
    SRC = LOW, DST = LOW + 4092, DESC = HIGH - 24
};
enum outcome { GOOD, OFF, HELD, STALL, STUCK, ERROR, SHORT, OWNED, LATE, NO_RX, NO_TX };
static struct {
    uint32_t source[1023], dest[1023], words[6], rx[19], tx[19];
    uint32_t clock, reset, size, rx_fault, tx_fault;
    unsigned reads, writes, polls, starts, stops, resets;
    enum outcome mode;
} hw;

static void prepare(enum outcome mode, uint32_t size)
{
    memset(&hw, 0, sizeof hw);
    hw.mode = mode;
    hw.size = size;
    hw.clock = GATE;
    hw.rx[8] = RX_IDLE;
    hw.tx[8] = TX_IDLE;
    hw.rx[2] = 0x3ff; // A stale successful or failed transfer must not affect the new one.
    hw.tx[2] = 0xff;
    for (unsigned i = 0; i < 1023; i++) hw.source[i] = 0x12340000 + i;
}

static void complete(void)
{
    if (hw.mode == ERROR) {
        hw.rx[2] = hw.rx_fault | 2;
        hw.tx[2] = hw.tx_fault | 8;
        return;
    }
    if (hw.mode == STALL || hw.mode == STUCK) return;
    hw.rx[2] = hw.mode == NO_RX ? 0 : 0x23;
    hw.tx[2] = hw.mode == NO_TX ? 0 : 0xb;
    hw.rx[8] |= RX_IDLE;
    hw.tx[8] |= TX_IDLE;
    memcpy(hw.dest, hw.source, hw.size);
    if (hw.mode != OWNED) hw.words[0] &= 0x7fffffff;
    hw.words[3] = 0x40000000 | hw.size | ((hw.size - (hw.mode == SHORT ? 4 : 0)) << 12);
}

uint32_t esp_blood_load32(uint32_t a)
{
    assert(++hw.reads < 1000);
    if (a == CLOCK) return hw.clock;
    if (a == RESET) return hw.reset;
    assert((hw.clock & GATE) && !(hw.reset & GATE));
    assert(!(a & 3));
    if (a >= DESC && a < HIGH) return hw.words[(a - DESC) / 4];
    if (a == RX + 8 && hw.starts == 2 && !hw.stops) {
        if (++hw.polls == 2) complete();
        if (hw.mode == LATE && hw.polls == 3) hw.rx[2] |= 8;
    }
    if (a >= RX && a <= RX + 0x48) return hw.rx[(a - RX) / 4];
    assert(a >= TX && a <= TX + 0x48);
    return hw.tx[(a - TX) / 4];
}

void esp_blood_store32(uint32_t a, uint32_t v)
{
    hw.writes++;
    if (a == CLOCK) {
        if (hw.mode != OFF) hw.clock = v;
        return;
    }
    if (a == RESET) {
        assert((hw.clock & GATE) && !(v & GATE));
        if (hw.mode != HELD) hw.reset = v;
        return;
    }
    assert((hw.clock & GATE) && !(hw.reset & GATE));
    assert(!(a & 3));
    if (a >= DESC && a < HIGH) {
        assert(!hw.starts);
        hw.words[(a - DESC) / 4] = v;
        return;
    }
    int rx = a < TX;
    uint32_t *regs = rx ? hw.rx : hw.tx;
    uint32_t offset = a - (rx ? RX : TX);
    uint32_t idle = rx ? RX_IDLE : TX_IDLE;
    switch (offset) {
    case 0:
        if (v & 1) hw.resets++;
        break;
    case 4:
    case 0x48:
        break;
    case 0x14:
        regs[2] &= ~v;
        return;
    case 0x20:
        assert((v & 0xfffff) == ((DESC + (rx ? 12 : 0)) & 0xfffff));
        if (v & (idle >> 2)) {
            assert(hw.starts++ == (unsigned)rx);
            assert(hw.resets == 2 && hw.rx[0] == 16 && hw.tx[0] == 12);
            assert(hw.rx[1] & hw.tx[1] & 4096);
            assert(hw.rx[18] == 9 && hw.tx[18] == 9);
            assert(!hw.rx[2] && !hw.tx[2]);
            assert(hw.words[0] == (0xc0000000 | hw.size << 12 | hw.size));
            assert(hw.words[1] == SRC && !hw.words[2]);
            assert(hw.words[3] == (0x80000000 | hw.size));
            assert(hw.words[4] == DST && !hw.words[5]);
            regs[8] = v & 0xfffff;
        } else if (v & (idle >> 3)) {
            hw.stops++;
            if (hw.mode != STUCK) regs[8] |= idle;
        } else {
            regs[8] = idle | v;
        }
        return;
    default:
        assert(0);
    }
    regs[offset / 4] = v;
}

static void invalid(uint32_t src, uint32_t dst, uint32_t n, uint32_t desc, int32_t polls)
{
    assert(esp32s3_dma_copy(src, dst, n, desc, polls) == -1);
    assert(!blood_last_trap_code() && !hw.reads && !hw.writes);
}

static void check(int32_t result)
{
    assert(esp32s3_dma_copy(SRC, DST, hw.size, DESC, 3) == result);
    assert(!blood_last_trap_code());
    if (result == -3) {
        assert(!hw.writes);
        return;
    }
    assert(hw.starts == 2);
    if (!result) {
        assert(!hw.stops && !memcmp(hw.dest, hw.source, hw.size));
        if (hw.size < 4092) assert(!hw.dest[hw.size / 4]);
    } else {
        assert(hw.stops == 2);
        if (result != -5) assert(hw.resets == 4);
    }
    if (result != -5) assert(hw.rx[18] == 63 && hw.tx[18] == 63);
}

int main(void)
{
    for (int mode = GOOD; mode <= HELD; mode++) {
        prepare(mode, 4);
        hw.clock = 0x80000001;
        hw.reset = 0x80000041;
        assert(esp32s3_dma_enable() == (mode == GOOD ? 0 : -3));
        assert(!blood_last_trap_code());
        assert(hw.clock == (mode == OFF ? 0x80000001 : 0x80000041));
        assert(hw.reset == (mode == GOOD ? 0x80000001 : 0x80000041));
    }

    prepare(GOOD, 4);
    invalid(SRC, DST, 4, DESC, -1);
    invalid(SRC, DST, 4, DESC, 0);
    invalid(SRC, DST, 4, DESC, 65536);
    invalid(SRC, DST, 0, DESC, 1);
    invalid(SRC, DST, 4096, DESC, 1);
    invalid(SRC, DST, UINT32_MAX, DESC, 1);
    invalid(SRC, DST, 6, DESC, 1);
    invalid(SRC, DST, 4, SRC, 1);
    invalid(SRC, DST, 4, DST - 20, 1);
    invalid(SRC, SRC + 4, 8, DESC, 1);
    invalid(DST, DST - 4, 8, DESC, 1);
    const uint32_t bad[] = {0, LOW - 4, LOW + 1, HIGH - 4, UINT32_MAX - 3};
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        invalid(bad[i], DST, 8, DESC, 1);
        invalid(SRC, bad[i], 8, DESC, 1);
        invalid(SRC, DST, 8, bad[i], 1);
    }
    prepare(GOOD, 4); hw.clock = 0; check(-3);
    prepare(GOOD, 4); hw.reset = GATE; check(-3);
    prepare(GOOD, 4); hw.rx[8] = 0; check(-3);
    prepare(GOOD, 4); hw.tx[8] = 0; check(-3);
    prepare(GOOD, 4); hw.rx[8] |= 1 << 22; check(-3);
    prepare(GOOD, 4); hw.tx[8] |= 1 << 20; check(-3);
    prepare(GOOD, 4); hw.rx[4] = 1; check(-3);
    prepare(GOOD, 4); hw.tx[4] = 1; check(-3);
    prepare(GOOD, 4); hw.words[0] = 0x80000000; check(-3);
    prepare(GOOD, 4); hw.words[3] = 0x80000000; check(-3);

    prepare(GOOD, 4); check(0);
    prepare(GOOD, 4092); check(0);
    prepare(STALL, 8); check(-2); assert(hw.polls == 3);
    prepare(STUCK, 8); check(-5);
    prepare(NO_RX, 8); check(-2);
    prepare(NO_TX, 8); check(-2);
    prepare(SHORT, 8); check(-4);
    prepare(OWNED, 8); check(-4);
    prepare(LATE, 8); check(-4);
    for (uint32_t mask = 1; mask <= 512; mask <<= 1) {
        if (mask & 0x3dc) { prepare(ERROR, 8); hw.rx_fault = mask; check(-4); }
        if (mask & 0xf4) { prepare(ERROR, 8); hw.tx_fault = mask; check(-4); }
    }
    puts("ESP32-S3 GDMA CH0 copy, ownership, bounds, faults and bounded stop passed");
}
