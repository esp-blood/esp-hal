#ifdef NDEBUG
#error SPI DMA checks require assertions
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "esp32s3_hal.h"

// ESP32-S3 TRM v1.8 §§3.4, 3.8, 30.5 and ESP-IDF v6.0.2
// components/soc/esp32s3/register/soc/{reg_base,gdma_reg,system_reg,spi_reg}.h.
enum {
    CLK0 = 0x600c0018, CLK1 = CLK0 + 4, RST0 = CLK0 + 8, RST1 = CLK0 + 12,
    SPI = 0x60024000, USER = 4, DLEN = 7, CONF = 12, INT_ENA = 13,
    RAW = 15, SLAVE = 56, CLK_GATE = 58, UPDATE = 1 << 23, USR = 1 << 24,
    ENABLE = 0x18000000, DONE = 1 << 12, CLEAR = 0x61003,
    RX = 0x6003f000, TX = 0x6003f060, RX_IDLE = 1 << 24, TX_IDLE = 1 << 23,
    SRC = 0x3fc88000, DST = SRC + 4092, DESC = 0x3fd00000 - 24
};
enum outcome {
    GOOD, NO_DONE, NO_RX, NO_TX, DMA_ERROR, SPI_ERROR, LATE, OWNED, SHORT,
    STALLED, STOP_STUCK, UPDATE_STUCK, USR_STUCK, BAD_ROUTE, EARLY_ERROR
};
static struct {
    uint32_t gates[4], spi[59], rx[19], tx[19], words[6], size, fault;
    unsigned reads, writes, starts, stops, resets, pulses, updates, commands, polls, pio;
    enum outcome mode;
} hw;

static void prepare(enum outcome mode, uint32_t size)
{
    memset(&hw, 0, sizeof hw);
    hw.mode = mode;
    hw.size = size;
    hw.gates[0] = 0x400040;
    hw.gates[1] = 64;
    hw.spi[CLK_GATE] = 3;
    hw.spi[USER] = 0x180000c1;
    hw.spi[CONF] = 3; // read-only FIFO status bits
    hw.spi[RAW] = CLEAR;
    hw.rx[8] = RX_IDLE;
    hw.tx[8] = TX_IDLE;
    hw.rx[18] = hw.tx[18] = 63;
    hw.rx[2] = 0x3ff;
    hw.tx[2] = 0xff;
}

static void finish(void)
{
    if (hw.mode == USR_STUCK) return;
    hw.spi[0] = 0;
    if (hw.mode == STALLED || hw.mode == STOP_STUCK) return;
    hw.spi[RAW] = hw.mode == NO_DONE ? 0 : DONE;
    if (hw.mode == SPI_ERROR) hw.spi[RAW] |= hw.fault;
    hw.rx[2] = hw.mode == NO_RX ? 0 : 2;
    hw.tx[2] = hw.mode == NO_TX ? 0 : 8;
    if (hw.mode == DMA_ERROR) hw.tx[2] |= 4;
    hw.rx[8] |= RX_IDLE;
    hw.tx[8] |= TX_IDLE;
    if (hw.mode != OWNED) hw.words[0] &= 0x7fffffff;
    hw.words[3] = 0x40000000 | hw.size | ((hw.size - (hw.mode == SHORT ? 4 : 0)) << 12);
}

uint32_t esp_blood_load32(uint32_t a)
{
    assert(!(a & 3) && ++hw.reads < 256);
    if (a >= CLK0 && a <= RST1) return hw.gates[(a - CLK0) / 4];
    if (a >= SPI && a <= SPI + 0xe8) {
        assert((hw.gates[0] & 0x400040) == 0x400040 && !(hw.gates[2] & 0x400040));
        if (a == SPI && hw.commands && !hw.stops && ++hw.polls == 2) finish();
        return hw.spi[(a - SPI) / 4];
    }
    assert((hw.gates[1] & 64) && !(hw.gates[3] & 64));
    if (a >= DESC && a < DESC + 24) {
        if (hw.mode == LATE && hw.commands) hw.spi[RAW] |= 1;
        return hw.words[(a - DESC) / 4];
    }
    if (a >= RX && a <= RX + 0x48) return hw.rx[(a - RX) / 4];
    assert(a >= TX && a <= TX + 0x48);
    return hw.tx[(a - TX) / 4];
}

void esp_blood_store32(uint32_t a, uint32_t v)
{
    assert(!(a & 3) && ++hw.writes < 128);
    if (a >= SPI && a <= SPI + 0xe8) {
        switch (a - SPI) {
        case 0x38:
            hw.spi[RAW] &= ~v;
            return;
        case 0x30:
            if (hw.pio) {
                assert(v == 0xe0000000 && hw.pio == 2);
                hw.pio++;
                return;
            }
            assert(!v || v == ENABLE || v == 0xf8000000);
            if (v == 0xf8000000) {
                assert(hw.starts == 2);
                hw.pulses++;
            }
            hw.spi[CONF] = (v & ENABLE) | 3;
            return;
        case 0:
            if (hw.pio) {
                assert(hw.spi[DLEN] == 31 && hw.spi[CONF] == 3 && !hw.spi[RAW]);
                if (v == USR) {
                    assert(hw.pio == 3 && hw.spi[0x98 / 4] == 0x12345678);
                    hw.spi[0x98 / 4] = 0x87654321;
                    hw.spi[RAW] = DONE;
                } else {
                    assert(v == UPDATE && hw.pio == 1);
                }
                hw.pio++;
                return;
            }
            assert(hw.spi[DLEN] == 8 * hw.size - 1 && hw.spi[CONF] == (ENABLE | 3));
            assert(!hw.spi[RAW] && hw.pulses == 1 && !hw.spi[0]);
            if (v == UPDATE) {
                assert(!hw.updates++);
                if (hw.mode == EARLY_ERROR) hw.rx[2] |= 8;
                if (hw.mode != UPDATE_STUCK) return;
            } else {
                assert(v == USR && hw.updates && !hw.commands++);
            }
            break;
        case 0x1c:
        case 0x98: // W0 for a fresh PIO frame
            break;
        default:
            assert(0);
        }
        hw.spi[(a - SPI) / 4] = v;
        return;
    }
    if (a >= DESC && a < DESC + 24) {
        assert(!hw.starts);
        if (a == DESC) assert(hw.words[1] == SRC && !hw.words[2]);
        if (a == DESC + 12) assert(hw.words[4] == DST && !hw.words[5]);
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
        break;
    case 0x48:
        if (hw.mode == BAD_ROUTE && !rx && !v) return;
        break;
    case 0x14:
        regs[2] &= ~v;
        return;
    case 0x20:
        assert((v & 0xfffff) == ((DESC + (rx ? 12 : 0)) & 0xfffff));
        if (v & (idle >> 2)) {
            assert(hw.starts++ == (unsigned)!rx);
            assert(hw.resets == 2 && !hw.rx[0] && hw.tx[0] == 12);
            assert(hw.rx[1] & hw.tx[1] & 4096);
            assert(!hw.rx[18] && !hw.tx[18] && !hw.rx[2] && !hw.tx[2]);
            assert(hw.words[0] == (0xc0000000 | hw.size << 12 | hw.size));
            assert(hw.words[3] == (0x80000000 | hw.size));
            regs[8] = v & 0xfffff;
        } else if (v & (idle >> 3)) {
            hw.stops++;
            if (hw.mode != STOP_STUCK) regs[8] |= idle;
        } else {
            regs[8] = idle | v;
        }
        return;
    default:
        assert(0);
    }
    regs[offset / 4] = v;
}

static void check(int32_t result)
{
    assert(esp32s3_spi_dma_transfer(SRC, DST, hw.size, DESC, 3) == result);
    assert(!blood_last_trap_code());
    if (result == -3) {
        assert(!hw.writes);
        return;
    }
    if (hw.mode == BAD_ROUTE) {
        assert(!hw.starts && !hw.commands && !hw.words[0] && !hw.words[3]);
    } else {
        assert(hw.starts == 2 && hw.stops == (result ? 2u : 0u));
        assert(hw.commands == (hw.mode == UPDATE_STUCK || hw.mode == EARLY_ERROR ? 0u : 1u));
    }
    if (result == -5) {
        assert(hw.spi[CONF] == (ENABLE | 3));
        return;
    }
    assert(hw.rx[18] == 63 && hw.tx[18] == 63);
    assert(hw.spi[CONF] == 3 && !hw.spi[DLEN]);
    assert(esp32s3_spi_exchange(1) == -5 && !esp32s3_spi_result(0));
    hw.pio = 1;
    assert(!esp32s3_spi_prepare(4) && !esp32s3_spi_stage(0, 0x12345678));
    assert(!esp32s3_spi_exchange(1) && esp32s3_spi_result(0) == 0x87654321);
    assert(hw.pio == 4 && !blood_last_trap_code());
}

int main(void)
{
    prepare(GOOD, 4);
    assert(esp32s3_spi_dma_transfer(SRC, DST, 4, DESC, 0) == -1);
    assert(esp32s3_spi_dma_transfer(SRC, DST, 4, DESC, 65536) == -1);
    assert(esp32s3_spi_dma_transfer(SRC, DST, 6, DESC, 1) == -1);
    assert(esp32s3_spi_dma_transfer(SRC, DST, 4096, DESC, 1) == -1);
    assert(esp32s3_spi_dma_transfer(SRC, SRC + 4, 8, DESC, 1) == -1);
    assert(esp32s3_spi_dma_transfer(SRC, DST, 8, DST, 1) == -1);
    assert(esp32s3_spi_dma_transfer(SRC, DST, 8, SRC + 4, 1) == -1);
    assert(esp32s3_spi_dma_transfer(UINT32_MAX - 3, DST, 8, DESC, 1) == -1);
    assert(esp32s3_spi_dma_transfer(SRC, DST, 8, DESC + 4, 1) == -1);
    assert(!hw.reads && !hw.writes && !blood_last_trap_code());

    prepare(GOOD, 4); hw.gates[0] = 64; check(-3);
    prepare(GOOD, 4); hw.gates[1] = 0; check(-3);
    prepare(GOOD, 4); hw.gates[2] = 0x400000; check(-3);
    prepare(GOOD, 4); hw.gates[3] = 64; check(-3);
    prepare(GOOD, 4); hw.spi[CLK_GATE] = 0; check(-3);
    prepare(GOOD, 4); hw.spi[USER] = 0; check(-3);
    prepare(GOOD, 4); hw.spi[SLAVE] = 1 << 26; check(-3);
    prepare(GOOD, 4); hw.spi[CONF] = ENABLE; check(-3);
    prepare(GOOD, 4); hw.spi[INT_ENA] = 1; check(-3);
    prepare(GOOD, 4); hw.spi[0] = USR; check(-3);
    prepare(GOOD, 4); hw.tx[18] = 2; check(-3);
    prepare(GOOD, 4); hw.rx[18] = 0; check(-3);
    prepare(GOOD, 4); hw.tx[8] = 0; check(-3);
    prepare(GOOD, 4); hw.rx[4] = 1; check(-3);
    prepare(GOOD, 4); hw.words[3] = 0x80000000; check(-3);

    prepare(GOOD, 4); check(0);
    prepare(GOOD, 4092); check(0);
    prepare(NO_DONE, 8); check(-2);
    prepare(NO_RX, 8); check(-2);
    prepare(NO_TX, 8); check(-2);
    prepare(STALLED, 8); check(-2); assert(hw.words[0] & hw.words[3] & 0x80000000);
    prepare(STOP_STUCK, 8); check(-5);
    prepare(UPDATE_STUCK, 8); check(-5);
    prepare(USR_STUCK, 8); check(-5);
    prepare(DMA_ERROR, 8); check(-4);
    prepare(BAD_ROUTE, 8); check(-4);
    prepare(EARLY_ERROR, 8); check(-4);
    prepare(SHORT, 8); check(-4);
    prepare(OWNED, 8); check(-4); assert(hw.words[0] & 0x80000000);
    prepare(LATE, 8); check(-4);
    for (uint32_t mask = 1; mask <= 0x40000; mask <<= 1) {
        if (mask & 0x60003) { prepare(SPI_ERROR, 8); hw.fault = mask; check(-4); }
    }
    puts("ESP32-S3 SPI2 full-duplex GDMA, preflight, EOF, stop and PIO recovery passed");
}
