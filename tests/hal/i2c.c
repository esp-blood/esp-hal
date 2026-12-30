#ifdef NDEBUG
#error I2C tests require assertions
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "esp32s3_hal.h"

// Independent bus model. ESP-IDF v6.0.2 components/soc/esp32s3/register/soc/
// reg_base.h and i2c_reg.h. The controller signals completion before command
// writeback in one case and sets error and completion together in others.
static struct {
    uint32_t base;
    int32_t (*init)(int32_t, int32_t);
    int32_t (*read)(int32_t, int32_t, int32_t);
    int32_t (*write)(int32_t, int32_t, int32_t, int32_t);
} const ports[] = {
    {0x60027000, esp32s3_i2c_init, esp32s3_i2c_read_reg, esp32s3_i2c_write_reg},
    {0x60013000, esp32s3_i2c0_init, esp32s3_i2c0_read_reg, esp32s3_i2c0_write_reg}
};
static unsigned port;

enum { CTR = 4, SR = 8, FIFO = 0x18, DATA = 0x1c, RAW = 0x20, CLR = 0x24, CMD = 0x58 };
enum { BUSY = 16, COMPLETE = 128, NACK = 1024 };
static struct controller {
    uint32_t regs[32], tx[32], result, done, late_error, rx_count, rx[32];
    unsigned accesses, stores, reset, queued, cleared, starts, polls, pop, delay, synced;
} dev;
#define REG(offset) dev.regs[(offset) / 4]
#define CHECK(expr, expected) do { assert((expr) == (expected)); assert(!blood_last_trap_code()); } while (0)

static unsigned offset(uint32_t addr)
{
    assert(addr >= ports[port].base && addr <= ports[port].base + 0x74 && !(addr & 3));
    ++dev.accesses;
    return addr - ports[port].base;
}

uint32_t esp_blood_load32(uint32_t addr)
{
    const unsigned r = offset(addr);
    if (r == RAW && dev.starts) {
        ++dev.polls;
        if (dev.polls > dev.delay) {
            REG(RAW) |= dev.result;
        }
    }
    if (r == SR) {
        if (!dev.starts) return REG(SR) | (dev.queued << 18);
        REG(RAW) |= dev.late_error;
        return REG(SR) | ((dev.rx_count - dev.pop) << 8);
    }
    if (r >= CMD && dev.starts && (dev.done & (1u << ((r - CMD) / 4)))) {
        return REG(r) | (1u << 31);
    }
    if (r == DATA) {
        assert(dev.starts == 1 && dev.pop < dev.rx_count && dev.pop < 32);
        return dev.rx[dev.pop++];
    }
    return REG(r);
}

void esp_blood_store32(uint32_t addr, uint32_t value)
{
    const unsigned r = offset(addr);
    ++dev.stores;
    assert(!dev.starts);
    if (r == FIFO) {
        assert((value & 0x4400) == 0x4000);
        assert((value & 0x3000) == (dev.reset ? 0 : 0x3000));
        if (value & 0x2000) dev.queued = 0;
        ++dev.reset;
    }
    if (r == CLR) {
        REG(RAW) &= ~value;
        ++dev.cleared;
        return;
    }
    if (r == DATA) {
        assert(dev.reset == 2 && dev.queued < 32 && value <= 255);
        dev.tx[dev.queued++] = value;
        return;
    }
    if (r == CTR) {
        if (value & 0x800) ++dev.synced;
        if (value & 0x20) {
            assert(dev.synced && dev.cleared && !REG(RAW));
            assert(REG(CMD) == 0x3000);
            if (dev.queued == 1) assert(port == 0 && (dev.tx[0] & 1));
            else assert(dev.queued >= 3);
            ++dev.starts;
        }
        value &= ~0xc20u; // write triggers
    }
    if (r >= CMD) dev.synced = 0;
    REG(r) = value;
}

static void reset_model(void)
{
    dev = (struct controller){.done = 0x7f, .result = COMPLETE, .rx_count = 1, .rx = {0xa5}};
    REG(CTR) = 0x13;
    REG(RAW) = 0x7de4; // all watched flags are stale until cleared
}

static void timing(int rate, int low, int high, int wait, int hold, int sample, int timeout)
{
    reset_model();
    REG(CTR) = 0x3cf;
    CHECK(ports[port].init(40000000, rate), 0);
    assert(REG(CTR) == 0x113 && REG(0x54) == (1u << 21) && dev.synced);
    assert(REG(0) == (unsigned)low && REG(0x38) == (unsigned)(high | (wait << 9)));
    assert(REG(0x30) == (unsigned)hold && REG(0x34) == (unsigned)sample);
    for (unsigned r = 0x40; r <= 0x4c; r += 4) assert(REG(r) == (unsigned)low);
    assert(REG(0xc) == (unsigned)(timeout | 32) && REG(0x50) == 0x377);
}

// ESP-IDF v6.0.2 S3 i2c_ll.h. One 32-byte FIFO in each direction.
static void read_bursts(void)
{
    for (unsigned len = 1; len <= 32; ++len) {
        reset_model();
        dev.rx_count = len;
        for (unsigned i = 0; i < len; ++i) dev.rx[i] = 0xff - i;
        if (len == 1) dev.done = 0x3f;
        CHECK(esp32s3_i2c_read_burst(0x3c, 0x55, len, 1), 0);
        assert(dev.starts == 1 && !dev.pop && dev.queued == 3);
        assert(dev.tx[0] == 0x78 && dev.tx[1] == 0x55 && dev.tx[2] == 0x79);
        assert(REG(CMD + 4) == 0x902 && REG(CMD + 8) == 0x3000 && REG(CMD + 12) == 0x901);
        unsigned last = CMD + 16;
        if (len > 1) {
            assert(REG(last) == 0x1800 + len - 1); // ACK all but the last byte
            last += 4;
        }
        assert(REG(last) == 0x1c01 && REG(last + 4) == 0x1000);
        for (unsigned i = 0; i < len; ++i) CHECK(esp32s3_i2c_read_byte(), (int)(0xff - i));
        CHECK(esp32s3_i2c_read_byte(), -6);
        assert(dev.pop == len);
    }
}

// ESP32-S3 TRM v1.8 sections 27.4.9–10. A raw read queues only
// the read address, with no register byte or second START.
static void raw_reads(void)
{
    for (unsigned len = 1; len <= 32; ++len) {
        reset_model();
        dev.rx_count = len;
        dev.done = len == 1 ? 0x0f : 0x1f;
        for (unsigned i = 0; i < len; ++i) dev.rx[i] = 0x80 + i;
        CHECK(esp32s3_i2c_read_raw(0x53, len, 1), 0);
        assert(dev.starts == 1 && !dev.pop && dev.queued == 1 && dev.tx[0] == 0xa7);
        assert(REG(CMD + 4) == 0x901);
        if (len > 1) assert(REG(CMD + 8) == 0x1800 + len - 1);
        unsigned last = len == 1 ? CMD + 8 : CMD + 12;
        assert(REG(last) == 0x1c01 && REG(last + 4) == 0x1000);
        for (unsigned i = 0; i < len; ++i) CHECK(esp32s3_i2c_read_byte(), (int)(0x80 + i));
        CHECK(esp32s3_i2c_read_byte(), -6);
    }
    reset_model();
    dev.done = 7; // STOP missing for one byte
    CHECK(esp32s3_i2c_read_raw(8, 1, 3), -2);
    assert(!dev.pop && dev.polls == 3 && dev.tx[0] == 0x11);
    reset_model();
    dev.done = 0x0f; // STOP missing for two bytes
    dev.rx_count = 2;
    CHECK(esp32s3_i2c_read_raw(119, 2, 3), -2);
    assert(!dev.pop && dev.polls == 3 && dev.tx[0] == 0xef);
    reset_model();
    CHECK(esp32s3_i2c_read_raw(8, 2, 1), -6);
    assert(!dev.pop);
    reset_model();
    dev.result |= NACK;
    CHECK(esp32s3_i2c_read_raw(8, 1, 1), -4);
    assert(!dev.pop);
    reset_model();
    REG(SR) = BUSY;
    CHECK(esp32s3_i2c_read_raw(8, 1, 1), -3);
    REG(SR) = REG(CTR) = 0;
    CHECK(esp32s3_i2c_read_raw(8, 1, 1), -7);
    assert(!dev.stores);
}

static void write_bursts(void)
{
    for (unsigned len = 1; len <= 30; ++len) {
        reset_model();
        dev.done = 7;
        dev.rx_count = 0;
        CHECK(esp32s3_i2c_write_begin(0x3c, 0x55, len), 0);
        assert(!dev.starts && dev.queued == 2 && dev.tx[0] == 0x78 && dev.tx[1] == 0x55);
        for (unsigned i = 0; i < len; i += 4) {
            unsigned chunk = len - i < 4 ? len - i : 4;
            uint32_t word = 0;
            for (unsigned j = 0; j < chunk; ++j) word |= (0xff - i - j) << (j * 8);
            CHECK(esp32s3_i2c_write_push(word, chunk), 0);
        }
        assert(!dev.starts && dev.queued == len + 2);
        for (unsigned i = 0; i < len; ++i) assert(dev.tx[2 + i] == 0xff - i);
        CHECK(esp32s3_i2c_write_commit(1), 0);
        assert(dev.starts == 1 && !dev.pop);
        assert(REG(CMD + 4) == 0x902 + len && REG(CMD + 8) == 0x1000);
    }
}

static void burst_errors(void)
{
    reset_model();
    REG(RAW) = 0;
    CHECK(esp32s3_i2c_write_push(1, 1), -6);
    CHECK(esp32s3_i2c_write_commit(1), -6);
    CHECK(esp32s3_i2c_read_byte(), -6);
    assert(!dev.stores && !dev.pop);
    CHECK(esp32s3_i2c_write_begin(8, 0, 2), 0);
    CHECK(esp32s3_i2c_write_push(0xff, 1), 0);
    unsigned staged = dev.stores;
    CHECK(esp32s3_i2c_write_push(0xffff, 2), -6);
    CHECK(esp32s3_i2c_write_commit(1), -6);
    REG(SR) = BUSY;
    CHECK(esp32s3_i2c_write_push(0, 1), -3);
    CHECK(esp32s3_i2c_write_commit(1), -3);
    REG(SR) = 0;
    REG(CTR) = 0;
    CHECK(esp32s3_i2c_write_commit(1), -7);
    CHECK(esp32s3_i2c_read_byte(), -7);
    REG(CTR) = 0x13;
    REG(RAW) = COMPLETE;
    CHECK(esp32s3_i2c_write_push(0, 1), -6);
    REG(RAW) = 1u << 11; // TX overflow
    CHECK(esp32s3_i2c_write_push(0, 1), -6);
    REG(RAW) = 0;
    REG(CMD + 8) = 0x3000; // invalid staged sequence
    CHECK(esp32s3_i2c_write_push(0, 1), -6);
    assert(dev.stores == staged && !dev.starts);
    reset_model();
    CHECK(esp32s3_i2c_write_begin(8, 0, 2), 0);
    CHECK(esp32s3_i2c_write_push(0xffff, 2), 0);
    REG(CMD + 4) |= 1u << 31; // already executed
    CHECK(esp32s3_i2c_write_commit(1), -6);
    REG(CMD + 4) &= ~(1u << 31);
    assert(!dev.starts);
    dev.late_error = NACK;
    CHECK(esp32s3_i2c_write_commit(1), -4);
    assert(dev.starts == 1);
    reset_model();
    dev.rx_count = 31;
    CHECK(esp32s3_i2c_read_burst(8, 0, 32, 1), -6);
    assert(!dev.pop);
    reset_model();
    dev.rx_count = 32;
    dev.done = 0x3f; // STOP writeback missing
    CHECK(esp32s3_i2c_read_burst(8, 0, 32, 3), -2);
    assert(!dev.pop && dev.polls == 3);
    reset_model();
    dev.result |= NACK;
    CHECK(esp32s3_i2c_read_burst(8, 0, 2, 1), -4);
    assert(!dev.pop);
}

static void register_transfers(void)
{
    reset_model();
    CHECK(ports[port].init(80000000, 100000), -1);
    CHECK(ports[port].init(40000000, 0), -1);
    CHECK(ports[port].read(7, 0, 1), -1);
    CHECK(ports[port].read(120, 0, 1), -1);
    CHECK(ports[port].read(8, 256, 1), -1);
    CHECK(ports[port].write(8, -1, 1, 1), -1);
    CHECK(ports[port].write(8, 0, INT32_MAX, 1), -1);
    CHECK(ports[port].write(8, 0, -1, 1), -1);
    CHECK(ports[port].write(8, 0, 1, 0), -1);
    CHECK(ports[port].read(8, 0, 65536), -1);
    assert(!dev.accesses);

    timing(100000, 199, 102, 98, 49, 99, 12);
    timing(400000, 49, 27, 23, 11, 24, 10);
    reset_model();
    REG(SR) = BUSY;
    CHECK(ports[port].init(40000000, 100000), -3);
    CHECK(ports[port].read(8, 0, 1), -3);
    REG(SR) = REG(CTR) = 0;
    CHECK(ports[port].read(8, 0, 1), -7);
    assert(!dev.stores);

    reset_model();
    dev.delay = 2;
    CHECK(ports[port].read(0x3c, 0x55, 3), 0xa5);
    assert(dev.pop == 1 && dev.tx[0] == 0x78 && dev.tx[1] == 0x55 && dev.tx[2] == 0x79);
    const uint32_t read_cmd[] = {0x3000, 0x902, 0x3000, 0x901, 0x1c01, 0x1000};
    for (unsigned i = 0; i < 6; ++i) assert(REG(CMD + i * 4) == read_cmd[i]);
    reset_model();
    dev.done = 7;
    dev.rx_count = 0;
    CHECK(ports[port].write(119, 255, 0, 1), 0);
    assert(!dev.pop && dev.tx[0] == 0xee && dev.tx[1] == 255 && dev.tx[2] == 0);
    assert(REG(CMD + 4) == 0x903 && REG(CMD + 8) == 0x1000);

    const struct { uint32_t flag; int code; } errors[] = {
        {1u << 5, -5}, {NACK, -4}, {1u << 8, -2}, {1u << 13, -2}, {1u << 14, -2},
        {1u << 2, -6}, {1u << 6, -6}, {1u << 11, -6}, {1u << 12, -6},
    };
    for (unsigned i = 0; i < sizeof errors / sizeof *errors; ++i) {
        reset_model();
        dev.result |= errors[i].flag;
        CHECK(ports[port].read(8, 0, 2), errors[i].code);
        assert(!dev.pop);
    }
    reset_model();
    dev.late_error = NACK;
    CHECK(ports[port].read(8, 0, 1), -4);
    assert(!dev.pop);
    reset_model();
    dev.rx_count = 0;
    CHECK(ports[port].read(8, 0, 1), -6);
    assert(!dev.pop);
    reset_model();
    dev.done &= ~(1u << 3);
    CHECK(ports[port].read(8, 0, 4), -2);
    assert(!dev.pop && dev.polls == 4);
    reset_model();
    dev.result = 0;
    CHECK(ports[port].write(8, 0, 255, 3), -2);
    assert(!dev.pop && dev.polls == 3);
}

int main(void)
{
    CHECK(esp32s3_i2c_read_raw(7, 1, 1), -1);
    CHECK(esp32s3_i2c_read_raw(120, 1, 1), -1);
    CHECK(esp32s3_i2c_read_raw(8, 0, 1), -1);
    CHECK(esp32s3_i2c_read_raw(8, 33, 1), -1);
    CHECK(esp32s3_i2c_read_raw(8, 1, 0), -1);
    CHECK(esp32s3_i2c_read_raw(8, 1, 65536), -1);
    CHECK(esp32s3_i2c_read_burst(7, 0, 2, 1), -1);
    CHECK(esp32s3_i2c_read_burst(8, 0, 0, 1), -1);
    CHECK(esp32s3_i2c_read_burst(8, 0, 33, 1), -1);
    CHECK(esp32s3_i2c_read_burst(8, 0, 1, 0), -1);
    CHECK(esp32s3_i2c_write_begin(8, 256, 2), -1);
    CHECK(esp32s3_i2c_write_begin(8, 0, 0), -1);
    CHECK(esp32s3_i2c_write_begin(8, 0, 31), -1);
    CHECK(esp32s3_i2c_write_push(0, 0), -1);
    CHECK(esp32s3_i2c_write_push(0, 5), -1);
    CHECK(esp32s3_i2c_write_commit(0), -1);
    CHECK(esp32s3_i2c_write_commit(65536), -1);
    assert(!dev.accesses);

    raw_reads();
    read_bursts();
    write_bursts();
    burst_errors();

    for (port = 0; port < sizeof ports / sizeof *ports; ++port) register_transfers();
    puts("ESP32-S3 I2C0 and I2C1 register transfers, timing, faults and I2C1 raw reads and bursts passed");
}
