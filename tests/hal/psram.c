#ifdef NDEBUG
#error PSRAM tests require assertions enabled
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "esp32s3_hal.h"

// ESP-IDF v6.0.2 soc/esp32s3/register/soc/{reg_base,spi_mem_reg,
// system_reg,efuse_reg,io_mux_reg,gpio_reg}.h. Model only MSPI, the
// selected memory pads, shadow words and one caller-owned output word.
enum {
    CLOCK = 0x600c0018, RESET = 0x600c0020,
    SPI1 = 0x60002000, SPI0 = 0x60003000, EFUSE = 0x60007000,
    MUX = 0x60009004, MATRIX = 0x60004154, DST = 0x3fcb8000,
    CMD = SPI1, ADDR = SPI1 + 4, CTRL = SPI1 + 8, CLK = SPI1 + 20,
    USER = SPI1 + 24, USER1 = SPI1 + 28, USER2 = SPI1 + 32,
    MOSI = SPI1 + 36, MISO = SPI1 + 40, MISC = SPI1 + 52,
    FCTRL = SPI1 + 60, W0 = SPI1 + 88, DDR = SPI1 + 224,
    RAM_CLK = SPI0 + 80, TIMING = SPI0 + 220, CORE = SPI0 + 236,
    CAPACITY = 8388608
};
static uint32_t regs[0x10000 / 4], ram[CAPACITY / 4], result;
#define REG(a) regs[((a) & 0xffff) / 4]
static uint32_t mr[5], stuck, ticks, starts, accesses, writes, mrwrites, ignore_mrw, delay_at;

static void reset(void)
{
    memset(regs, 0, sizeof regs);
    REG(CLOCK) = 2;
    REG(EFUSE + 0x54) = 0x88;
    REG(MISC) = 2;
    REG(CTRL) = 0x208000;
    REG(CLK) = 0x30103;
    REG(USER) = 0x80000000;
    REG(TIMING) = 0xb107;
    REG(W0) = 0xbabecafe;
    // S3 mode register fixture, RAM ELF f5c9e10ea225b708 in docs/psram.md.
    mr[0] = 0x0d09;
    mr[1] = 0x6093;
    mr[2] = 0x40;
    mr[4] = 5;
    for (unsigned i = 26; i <= 37; ++i) REG(MUX + i * 4) = 0x1b00;
    for (unsigned i = 0; i <= 11; ++i) REG(MATRIX + i * 4) = 0x80;
    result = 42;
    stuck = ticks = starts = accesses = writes = mrwrites = ignore_mrw = delay_at = 0;
}

// esp-hal 2332dba octal_spi_impl, IDF v6.0.2 esp_psram_impl_octal.c.
static void command(void)
{
    const uint32_t op = REG(USER2) & 0xffff;
    const uint32_t addr = REG(ADDR);
    const int tx = (op & 0x8000) != 0;
    const int mode = (op & 0x4000) != 0;
    const int bits = mode ? (addr >= 4 ? 8 : 16) : 32;
    const int dummy = tx ? (mode ? 0 : 8) : (mode ? 8 : 18);
    assert(REG(CMD) == (1u << 18));
    assert((REG(MISC) & 0xf83) == 1);
    assert(REG(CLK) == 0x30103 && REG(RAM_CLK) == 0x30103);
    assert((REG(TIMING) & 0x7e000fff) == 0x0400018f);
    assert((REG(CTRL) & 0x01906ff8) == 0x2270 && REG(DDR) == 3 && REG(FCTRL) == 2);
    assert(REG(USER) == ((tx ? 0xc8000000u : 0xd0000000u) | (dummy ? 1u << 29 : 0)));
    assert(REG(USER1) == ((31u << 26) | (dummy ? dummy - 1 : 0)));
    assert(REG(USER2) >> 28 == 15);
    assert(REG(tx ? MOSI : MISO) == (unsigned)bits - 1);
    for (unsigned pin = 26; pin <= 37; ++pin) {
        if (pin == 29 || pin == 30) continue;
        assert((REG(MUX + 4 * pin) & 0x7200) == (pin < 33 ? 0x200 : 0x4200));
    }
    for (unsigned sig = 0; sig <= 11; ++sig) {
        if (sig <= 3 || sig >= 7) assert(!(REG(MATRIX + 4 * sig) & 0x80));
    }
    starts++;
    if (!mode) assert(addr < CAPACITY && !(addr & 3) && (mr[0] & 63) == 0x28);
    switch (op) {
    case 0x4040:
        assert(addr == 0 || addr == 2 || addr == 4 || addr == 8);
        REG(W0) = mr[addr / 2];
        break;
    case 0xc0c0:
        assert(!addr && (REG(W0) & 0xffc0) == (mr[0] & 0xffc0));
        if (!ignore_mrw) mr[0] = REG(W0);
        mrwrites++;
        break;
    case 0x8080:
        ram[addr / 4] = REG(W0);
        break;
    case 0:
        REG(W0) = ram[addr / 4];
        break;
    default:
        assert(0);
    }
    ticks = starts == delay_at ? 3 : 2;
}

uint32_t esp_blood_load32(uint32_t addr)
{
    assert(addr >= SPI1 && addr <= RESET && !(addr & 3));
    accesses++;
    if (addr == CMD && ticks && --ticks == 0) REG(CMD) = 0;
    return REG(addr);
}

void esp_blood_store32(uint32_t addr, uint32_t value)
{
    accesses++;
    writes++;
    assert(!ticks && !(addr & 3));
    if (addr == DST) {
        result = value;
        return;
    }
    assert((addr >= SPI1 && addr <= DDR) || addr == RAM_CLK || addr == TIMING ||
           (addr >= MATRIX && addr <= MATRIX + 4 * 11) ||
           (addr >= MUX + 4 * 26 && addr <= MUX + 4 * 37 &&
            addr != MUX + 4 * 29 && addr != MUX + 4 * 30));
    if (addr == stuck) return;
    REG(addr) = value;
    if (addr == CMD) command();
}

int main(void)
{
    reset();
    assert(esp32s3_psram_mode(1, 2) == -1);
    assert(esp32s3_psram_probe(0) == -1);
    assert(esp32s3_psram_probe(65536) == -1);
    assert(esp32s3_psram_write(CAPACITY, 0, 2) == -1);
    assert(esp32s3_psram_write(3, 0, 2) == -1);
    assert(esp32s3_psram_read(0, DST + 2, 2) == -1);
    assert(esp32s3_psram_read(0, MISC, 2) == -1);
    assert(esp32s3_psram_read(~0u, DST, 2) == -1);
    assert(!accesses);
    uint32_t before[64];
    memcpy(before, &REG(SPI1), sizeof before);
    assert(esp32s3_psram_mode(0, 2) == 0xd09);
    assert(esp32s3_psram_mode(2, 2) == 0x6093);
    assert(esp32s3_psram_mode(4, 2) == 0x40);
    assert(esp32s3_psram_mode(8, 2) == 5);
    assert(esp32s3_psram_write(0, 1, 2) == -6);
    assert(!mrwrites && ram[0] == 0);
    assert(esp32s3_psram_probe(2) == CAPACITY);
    assert(esp32s3_psram_probe(2) == CAPACITY);
    assert(mrwrites == 1 && mr[0] == 0xd28);
    assert(esp32s3_psram_write(0, 0xfeedcafe, 2) == 0);
    assert(esp32s3_psram_write(CAPACITY - 4, ~0u, 2) == 0);
    assert(esp32s3_psram_read(0, DST, 2) == 0 && result == 0xfeedcafe);
    assert(esp32s3_psram_read(CAPACITY - 4, DST, 2) == 0 && result == ~0u);
    assert(!memcmp(before, &REG(SPI1), sizeof before));
    // Each address bit and the last word. Read only after all writes
    // so a folded address cannot pass by immediate read-after-write.
    for (unsigned i = 0; i <= 22; ++i) {
        uint32_t addr = i == 22 ? CAPACITY - 4 : i ? 2u << i : 0;
        assert(esp32s3_psram_write(addr, 0xa5948372u ^ addr, 2) == 0);
    }
    for (unsigned i = 0; i <= 22; ++i) {
        uint32_t addr = i == 22 ? CAPACITY - 4 : i ? 2u << i : 0;
        assert(esp32s3_psram_read(addr, DST, 2) == 0 && result == (0xa5948372u ^ addr));
    }

    // Reject incompatible shadow values and ownership conflicts without
    // claiming a pin or changing either controller.
    const struct { uint32_t addr, flip; int error; } guards[] = {
        {EFUSE + 0x54, 1 << 7, -5}, {EFUSE + 0x54, 1 << 3, -5},
        {EFUSE + 0x58, 1 << 19, -5}, {EFUSE + 0x3c, 1 << 9, -5},
        {EFUSE + 0x48, 1 << 16, -5}, {EFUSE + 0x4c, 1, -5},
        {EFUSE + 0x50, 1, -5}, {EFUSE + 0x50, 1 << 21, -5},
        {CMD, 1 << 18, -3}, {SPI0, 1, -3}, {CORE, 2, -3},
        {SPI0 + 64, 1 << 21, -3}, {RESET, 2, -3}, {CLOCK, 2, -3},
        {MISC, 1, -3}, {MISC, 1 << 10, -3}, {MISC, 1 << 8, -3}
    };
    for (unsigned i = 0; i < sizeof guards / sizeof guards[0]; ++i) {
        reset();
        REG(guards[i].addr) ^= guards[i].flip;
        assert(esp32s3_psram_probe(2) == guards[i].error && !writes);
    }
    const uint32_t failed[] = {MUX + 4 * 26, MATRIX, TIMING, RAM_CLK, MISC,
                               CTRL, DDR, FCTRL, USER, USER1, USER2, MISO};
    for (unsigned i = 0; i < sizeof failed / sizeof failed[0]; ++i) {
        reset();
        stuck = failed[i];
        assert(esp32s3_psram_probe(2) == -4 && !starts);
    }
    const uint32_t failed_write[] = {MOSI, W0};
    for (unsigned i = 0; i < sizeof failed_write / sizeof failed_write[0]; ++i) {
        reset();
        stuck = failed_write[i];
        assert(esp32s3_psram_probe(2) == -4 && !mrwrites);
    }
    const uint32_t bad_mode[][2] = {
        {0, 0x1a09}, {1, 0x6013}, {1, 0x6095}, {1, 0x2093}, {2, 0x80}, {2, 0x41}
    };
    for (unsigned i = 0; i < sizeof bad_mode / sizeof bad_mode[0]; ++i) {
        reset();
        mr[bad_mode[i][0]] = bad_mode[i][1];
        assert(esp32s3_psram_probe(2) == -5 && !mrwrites);
        assert(!memcmp(before, &REG(SPI1), sizeof before));
    }
    reset();
    mr[0] = 0xadc9;
    assert(esp32s3_psram_probe(2) == CAPACITY && mr[0] == 0xade8);
    reset();
    mr[0] = 0xd28;
    delay_at = 4;
    assert(esp32s3_psram_read(0, DST, 2) == -2);
    assert(REG(MISC) == 1 && starts == 4 && result == 42);
    reset();
    ignore_mrw = 1;
    assert(esp32s3_psram_probe(2) == -6 && mrwrites == 1);
    reset();
    assert(esp32s3_psram_read(0, DST, 1) == -2);
    assert(REG(MISC) == 1 && starts == 1 && result == 42);
    assert(esp32s3_psram_probe(2) == -3 && starts == 1);
    puts("PSRAM package, CS1 protocol, identity, word I/O, restoration and timeout passed");
}
