#ifdef NDEBUG
#error PSRAM tests require assertions enabled
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "esp32s3_hal.h"

// S3 ESP-IDF v6.0.2 components/soc/esp32s3/{include/soc/{soc,ext_mem_defs},
// register/soc/{extmem_reg,reg_base,spi_mem_reg,syscon_reg}}.h. Keep expectations
// independent of the driver. The mock stores dirty and physical words apart.
enum {
    BASE = 0x3c000000, SIZE = 8 << 20, MMU = 0x600c5000, INVALID = 0x4000,
    SYSTEM = 0x600c0048, CONNECT = 0x600c1004, USAGE = 0x600c1014, ICACHE = 0x600c4060,
    CACHE = 0x600c4000, BUS = 0x600c4004, SYNC = 0x600c4028,
    ADDRESS = 0x600c402c, COUNT = 0x600c4030, PRELOAD = 0x600c4040,
    AUTOLOAD = 0x600c404c, FAULT = 0x600c40e4, WRAP = 0x600c4128, OWNER = 0x600c4148,
    ACE0 = 0x60026058, SPI = 0x60003000, REQ = 0x3c, CTRL = 0x40, CMD = 0x44, RD = 0x48, WR = 0x4c,
    DIV = 0x50, TIMING = 0xdc, DDR = 0xe4, CORE = 0xec,
};

static uint32_t table[512], spi[64], dirty[270], physical[270];
static uint32_t control, connect, usage, icache, attribute;
static uint32_t cache, bus, owner, busy, sync_state, address, count, fault;
static unsigned accesses, writes, stored, loaded, fail_page, corrupt, lost, alias, stall;
static int flushed, invalidated;

static void reset(void)
{
    for (unsigned i = 0; i < 512; ++i) table[i] = INVALID;
    memset(spi, 0, sizeof spi);
    memset(physical, 0, sizeof physical);
    spi[REQ / 4] = 0x102;
    spi[DIV / 4] = 0x30103;
    spi[TIMING / 4] = 0x0400b18f;
    spi[DDR / 4] = 0x302c;
    control = 5; connect = 0x2f; usage = 0x7f7; icache = 0;
    attribute = 0xff;
    cache = 1;
    bus = 2;
    owner = 0xffffff;
    busy = fault = 0;
    sync_state = 8;
    address = count = 123;
    accesses = writes = stored = loaded = corrupt = lost = alias = stall = 0;
    fail_page = 512;
    flushed = invalidated = 0;
}

static unsigned slot(uint32_t addr)
{
    unsigned page = (addr - BASE) >> 16;
    unsigned offset = addr & 65535;
    assert(cache == 1 && bus == 2 && spi[REQ / 4] == 0x103);
    assert(spi[CTRL / 4] == 0x1f7c479 && spi[CMD / 4] == 0x7c0000);
    assert(spi[RD / 4] == 0xf0000000 && spi[WR / 4] == 0xf0008080);
    assert(spi[DDR / 4] == 0x3023);
    assert(page < 128 && table[page] == 0x8000 + page);
    if (page == 0 && offset != 0 && offset != 65532) {
        assert((offset & (offset - 1)) == 0);
        return 256 + __builtin_ctz(offset) - 2;
    }
    assert(offset == 0 || offset == 65532);
    return 2 * page + (offset != 0);
}

uint32_t esp_blood_load32(uint32_t addr)
{
    ++accesses;
    assert(!(addr & 3));
    if (addr >= MMU && addr < MMU + sizeof table) return table[(addr - MMU) / 4];
    if (addr >= SPI && addr < SPI + sizeof spi) return spi[(addr - SPI) / 4];
    if (addr >= BASE && addr < BASE + SIZE) {
        unsigned i = slot(addr);
        ++loaded;
        return invalidated ? physical[i] ^ (corrupt && i == 255) : dirty[i];
    }
    switch (addr) {
    case ACE0: return attribute;
    case SYSTEM: return control;
    case ICACHE: return icache;
    case USAGE: return usage;
    case CONNECT: return connect;
    case CACHE: return cache;
    case BUS: return bus;
    case OWNER: return owner;
    case SYNC: return sync_state;
    case PRELOAD: return 2;
    case AUTOLOAD: return 8 | busy;
    case WRAP: return 0;
    case FAULT: return fault;
    default: assert(!"unexpected register"); return 0;
    }
}

void esp_blood_store32(uint32_t addr, uint32_t value)
{
    ++accesses;
    ++writes;
    assert(!(addr & 3));
    if (addr >= MMU && addr < MMU + sizeof table && value == INVALID) {
        assert(!cache && !icache && bus == 3 && owner == 0xffffff);
        table[(addr - MMU) / 4] = INVALID;
        return;
    }
    if (addr >= MMU && addr < MMU + 128 * 4) {
        unsigned i = (addr - MMU) / 4;
        assert(!(cache & 1) && bus == 3 && value == 0x8000 + i);
        if (i != fail_page) table[i] = value;
        return;
    }
    if (addr >= BASE && addr < BASE + SIZE) {
        dirty[slot(addr)] = value;
        ++stored;
        invalidated = 0;
        return;
    }
    if (addr >= SPI && addr < SPI + sizeof spi) {
        unsigned offset = addr - SPI;
        assert(offset == CTRL || offset == CMD || offset == RD || offset == WR ||
               offset == DDR || offset == REQ);
        spi[offset / 4] = value;
        return;
    }
    switch (addr) {
    case SYSTEM: assert(value == 13 || value == 5); control = value; break;
    case OWNER: assert(!owner && !cache && !icache); owner = value; break;
    case CONNECT: assert(value == 0x2f); connect = value; break;
    case USAGE: assert(value == 0x7f7); usage = value; break;
    case CACHE: cache = value; break;
    case BUS: bus = value; break;
    case ADDRESS: address = value; break;
    case COUNT: count = value; break;
    case SYNC:
        assert(!address && !count && (value == 1 || value == 2));
        if (stall == value) { sync_state = value; return; }
        if (value == 2) {
            if (!lost) memcpy(physical, dirty, sizeof dirty);
            if (alias) physical[0] = physical[128];
            flushed = 1;
        } else if (flushed) {
            invalidated = 1;
        }
        sync_state = 8;
        break;
    default: assert(!"unexpected store");
    }
}

int main(void)
{
    reset();
    assert(esp32s3_psram_map(0, 100) == -1);
    assert(esp32s3_psram_map(SIZE, 0) == -1);
    assert(esp32s3_psram_map(SIZE, 65536) == -1);
    assert(!accesses);
    spi[DIV / 4] = 0;
    assert(esp32s3_psram_map(SIZE, 100) == -4 && !writes);
    reset(); spi[TIMING / 4] |= 0x10000;
    assert(esp32s3_psram_map(SIZE, 100) == -4 && !writes);
    reset(); attribute |= 0x100;
    assert(esp32s3_psram_map(SIZE, 100) == -4 && !writes);
    reset(); usage = 0x7ff;
    assert(esp32s3_psram_map(SIZE, 100) == -5 && !writes);
    reset(); control = 1;
    assert(esp32s3_psram_map(SIZE, 100) == -5 && !writes);
    reset(); owner = 0;
    assert(esp32s3_psram_map(SIZE, 100) == -5 && !writes);
    reset(); owner = cache = 0; bus = 3; icache = 1;
    assert(esp32s3_psram_map(SIZE, 100) == -5 && !writes);
    reset(); owner = cache = 0; bus = 3; usage = 0x7ff; connect = 0xff;
    memset(table, 0xa5, sizeof table);
    assert(esp32s3_psram_map(SIZE, 100) == BASE);
    assert(connect == 0x2f && usage == 0x7f7 && control == 5);
    assert(table[511] == INVALID && owner == 0xffffff);
    reset(); busy = 4;
    assert(esp32s3_psram_map(SIZE, 100) == -3 && !writes);
    reset(); table[127] = 0;
    assert(esp32s3_psram_map(SIZE, 100) == -3 && !writes);
    reset(); table[412] = 0x8003;
    assert(esp32s3_psram_map(SIZE, 100) == -3 && !writes);
    reset(); fail_page = 93;
    assert(esp32s3_psram_map(SIZE, 100) == -6 && !stored && bus == 3);
    reset(); fault = 0x20;
    assert(esp32s3_psram_map(SIZE, 5) == -2 && !stored && bus == 3);
    reset(); stall = 2;
    assert(esp32s3_psram_map(SIZE, 5) == -2 && !loaded && bus == 3);
    reset(); stall = 1;
    assert(esp32s3_psram_map(SIZE, 5) == -2 && !loaded && bus == 3);
    reset(); lost = 1;
    assert(esp32s3_psram_map(SIZE, 100) == -7 && bus == 3);
    reset(); corrupt = 1;
    assert(esp32s3_psram_map(SIZE, 100) == -7 && bus == 3);
    reset(); alias = 1;
    assert(esp32s3_psram_map(SIZE, 100) == -7 && bus == 3);
    reset(); table[511] = 3;
    assert(esp32s3_psram_map(SIZE, 65535) == BASE);
    assert(stored == 270 && loaded == 270 && flushed && invalidated);
    for (unsigned i = 0; i < 128; ++i) {
        assert(table[i] == 0x8000 + i);
        assert(physical[2 * i] == (0xa55a3cc3u ^ (i << 16)));
        assert(physical[2 * i + 1] == (0xa55a3cc3u ^ ((i << 16) + 65532)));
    }
    for (unsigned bit = 2; bit < 16; ++bit) {
        assert(physical[256 + bit - 2] == (0xa55a3cc3u ^ (1u << bit)));
    }
    assert(table[511] == 3);
    unsigned before = writes;
    assert(esp32s3_psram_map(SIZE, 65535) == -3 && writes == before);
    puts("PSRAM map passed page boundaries, writeback, invalidation, alias and fault checks");
}
