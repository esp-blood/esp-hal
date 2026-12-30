#ifdef NDEBUG
#error RMT tests require assertions
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "esp32s3_hal.h"

// Independent ESP32-S3 TRM v1.8 §37.3, §37.6 and IDF v6.0.2
// soc/esp32s3/{register/soc/{reg_base,system_reg,gpio_reg,rmt_reg}.h,
// include/soc/gpio_sig_map.h}. The fake rejects RAM accesses during TX.
enum {
    CLOCK = 0x600c0018, RESET = 0x600c0020, GATE = 1u << 9,
    PAD4 = 0x60004564, PAD40 = 0x600045f4,
    CONF = 0x60016020, STATUS = 0x60016050, RAW = 0x60016070,
    ENABLE = 0x60016078, CLEAR = 0x6001607c, SYS = 0x600160c0,
    DIV_RESET = 0x600160c8, RAM = 0x60016800, WORDS = 48,
    TX = 0x10240, STOP = 1u << 7, UPDATE = 1u << 24, ACTIVE = 1u << 22,
    END = 1, ERR = 16, EMPTY = 1u << 25, OVERFLOW = 1u << 26
};

static const uint32_t xtal = 0x87040003, pulse = 0x00128007;
static uint32_t clocks = 0x8001, resets = 0x4002, source, conf, status, raw;
static uint32_t ram[WORDS], expected[WORDS], interrupt, fault, expected_pad;
static unsigned accesses, writes, resets_seen, starts, stops, routes, length;
static unsigned complete_at, stop_at, polls, stop_polls;
static int drop_clock, drop_source, drop_conf, drop_ram, sticky, disabled;
static enum { IDLE, DIVIDER, POINTER, SYNC, RUNNING, STOP_REQ, STOPPING } phase;

static int in_ram(uint32_t address)
{
    if (address < RAM || address >= RAM + sizeof ram) return 0;
    assert(address % 4 == 0 && phase == IDLE && !(status & ACTIVE));
    assert(source == xtal && conf == TX && disabled);
    return 1;
}

uint32_t esp_blood_load32(uint32_t address)
{
    ++accesses;
    if (address == CLOCK) return clocks;
    if (address == RESET) return resets;
    assert((clocks & GATE) && !(resets & GATE));
    if (in_ram(address)) return ram[(address - RAM) / 4];
    switch (address) {
    case SYS: return source;
    case CONF:
        if (phase == STOPPING && ++stop_polls == stop_at) {
            conf &= ~STOP;
            status &= ~ACTIVE;
            phase = IDLE;
        }
        return conf;
    case STATUS: return status;
    case RAW:
        if (phase == RUNNING && ++polls == complete_at) {
            raw |= interrupt;
            status |= fault;
            if (interrupt == END && !fault) {
                status = 0;
                phase = IDLE;
            }
        }
        return raw;
    case PAD4:
    case PAD40:
        assert(address == expected_pad);
        return 0x5a5affff;
    default:
        assert(0);
        return 0;
    }
}

void esp_blood_store32(uint32_t address, uint32_t value)
{
    ++accesses;
    ++writes;
    if (address == CLOCK) {
        assert(value == (0x8001 | GATE));
        if (!drop_clock) clocks = value;
        return;
    }
    assert(clocks & GATE);
    if (address == RESET) {
        assert((value & ~GATE) == 0x4002);
        if (value & GATE) {
            ++resets_seen;
            phase = IDLE;
            source = conf = status = disabled = 0;
            raw = 0x31;
            for (unsigned i = 0; i < WORDS; ++i) ram[i] = pulse;
        } else {
            assert(resets & GATE);
        }
        resets = value;
        return;
    }
    assert(!(resets & GATE));
    if (in_ram(address)) {
        if (!drop_ram) ram[(address - RAM) / 4] = value;
        return;
    }
    switch (address) {
    case SYS:
        assert(value == xtal);
        if (!drop_source) source = value;
        break;
    case ENABLE:
        assert(value == 0);
        disabled = 1;
        break;
    case CLEAR:
        assert(value == (END | ERR) && phase == IDLE);
        if (!sticky) raw &= ~value;
        break;
    case DIV_RESET:
        assert(phase == IDLE && value == 1 && raw == 0x20);
        assert(length > 0 && length < WORDS && ram[length] == 0);
        for (unsigned i = 0; i < length; ++i) assert(ram[i] == expected[i]);
        phase = DIVIDER;
        break;
    case CONF:
        assert(source == xtal && disabled);
        if (value == TX) {
            assert(phase == IDLE);
        } else if (value == (TX | 6)) {
            assert(phase == DIVIDER);
            phase = POINTER;
        } else if (value == (TX | UPDATE)) {
            assert(phase == IDLE || phase == POINTER);
            if (phase == POINTER) phase = SYNC;
        } else if (value == (TX | 1)) {
            assert(phase == SYNC);
            phase = RUNNING;
            status = ACTIVE;
            polls = 0;
            ++starts;
        } else if (value == (TX | STOP)) {
            assert(phase == IDLE || phase == RUNNING || phase == STOPPING);
            phase = STOP_REQ;
        } else {
            assert(value == (TX | STOP | UPDATE) && phase == STOP_REQ);
            phase = STOPPING;
            stop_polls = 0;
            ++stops;
        }
        if (!drop_conf) conf = value & ~(UPDATE | 7u);
        break;
    case PAD4:
    case PAD40:
        assert(address == expected_pad && value == (0x5a5af000 | 81));
        ++routes;
        break;
    default:
        assert(0);
    }
}

static void check(int32_t result, int32_t expected_result)
{
    assert(blood_last_trap_code() == 0 && result == expected_result);
    if (result == -1) assert(accesses == 0);
    accesses = writes = 0;
}

static void empty(void)
{
    assert(phase == IDLE && raw == 0x20);
    for (unsigned i = 0; i < WORDS; ++i) assert(!ram[i]);
}

int main(void)
{
    for (int i = 0; i < 6; ++i) {
        int bad = (int[]){INT32_MIN, -1, 0, 65536, 65537, INT32_MAX}[i];
        check(esp32s3_rmt_stop(bad), -1);
        check(esp32s3_rmt_send(1, bad), -1);
    }
    check(esp32s3_rmt_route(0), -1);
    check(esp32s3_rmt_route(26), -1);
    check(esp32s3_rmt_route(46), -1);
    check(esp32s3_rmt_route(INT32_MAX), -1);
    check(esp32s3_rmt_stage(-1, pulse), -1);
    check(esp32s3_rmt_stage(47, pulse), -1);
    check(esp32s3_rmt_stage(INT32_MAX, pulse), -1);
    check(esp32s3_rmt_send(0, 1), -1);
    check(esp32s3_rmt_send(48, 1), -1);
    check(esp32s3_rmt_send(INT32_MAX, 1), -1);
    for (unsigned i = 0; i < 6; ++i) {
        check(esp32s3_rmt_stage(0, 0xffff8000 | i), -1);
        check(esp32s3_rmt_stage(0, 0x8000ffff | i << 16), -1);
    }
    check(esp32s3_rmt_route(4), -3);
    check(esp32s3_rmt_stage(0, pulse), -3);
    check(esp32s3_rmt_send(1, 1), -3);
    check(esp32s3_rmt_stop(1), -3);
    drop_clock = 1;
    check(esp32s3_rmt_init(), -3);
    assert(!resets_seen);
    drop_clock = 0;
    drop_source = 1;
    check(esp32s3_rmt_init(), -3);
    drop_source = 0;
    drop_conf = 1;
    check(esp32s3_rmt_init(), -3);
    drop_conf = 0;
    drop_ram = 1;
    check(esp32s3_rmt_init(), -4); // a dropped clear must not expose an old frame
    drop_ram = 0;
    check(esp32s3_rmt_init(), 0);
    assert(resets_seen == 4);
    empty();

    expected_pad = PAD4;
    check(esp32s3_rmt_route(4), 0);
    expected_pad = PAD40;
    check(esp32s3_rmt_route(40), 0);
    assert(routes == 2);
    status = ACTIVE;
    assert(esp32s3_rmt_stage(0, pulse) == -3 && !writes);
    assert(esp32s3_rmt_route(4) == -3 && !writes);
    assert(esp32s3_rmt_send(1, 1) == -3 && !writes);
    assert(esp32s3_rmt_init() == -3 && !writes);
    status = 0;
    source ^= 0x10;
    assert(esp32s3_rmt_send(1, 1) == -3 && !writes);
    source = xtal;
    conf |= 8;
    assert(esp32s3_rmt_stage(0, pulse) == -3 && !writes);
    conf = TX;
    resets |= GATE;
    assert(esp32s3_rmt_stop(1) == -3 && !writes);
    resets &= ~GATE;
    drop_ram = 1;
    check(esp32s3_rmt_stage(0, pulse), -4);
    drop_ram = 0;
    check(esp32s3_rmt_stage(1, pulse), 0);
    check(esp32s3_rmt_send(2, 1), -3); // hole
    raw |= END;
    sticky = 1;
    check(esp32s3_rmt_stage(0, pulse), 0);
    check(esp32s3_rmt_send(1, 1), -4);
    assert(!starts);
    sticky = 0;
    complete_at = 3;
    interrupt = END;
    for (length = 1; length < WORDS; ++length) {
        for (unsigned i = 0; i < length; ++i) {
            expected[i] = (uint32_t[]){pulse, 0x80068006, 0xffffffff, 0x00060006}[i % 4];
            check(esp32s3_rmt_stage(i, expected[i]), 0);
        }
        if (length < WORDS - 1) check(esp32s3_rmt_stage(length, pulse), 0);
        raw |= END | ERR;
        check(esp32s3_rmt_send(length, 3), 0);
        assert(polls == 3 && starts == length && !stops);
        empty();
        check(esp32s3_rmt_send(1, 1), -3);
    }
    length = 1;
    stop_at = 2;
    check(esp32s3_rmt_stage(0, pulse), 0);
    check(esp32s3_rmt_send(1, 2), -2);
    assert(polls == 2 && stop_polls == 2 && stops == 1);
    empty();
    complete_at = 1;
    for (int i = 0; i < 4; ++i) {
        interrupt = (unsigned[]){ERR, ERR | END, END, 0}[i];
        fault = (unsigned[]){0, 0, EMPTY, OVERFLOW}[i];
        check(esp32s3_rmt_stage(0, pulse), 0);
        check(esp32s3_rmt_send(1, 3), -4);
        assert(stop_polls == 2);
        empty();
        if (fault) {
            check(esp32s3_rmt_stage(0, pulse), -4);
            check(esp32s3_rmt_init(), 0);
        }
    }
    check(esp32s3_rmt_stage(0, pulse), 0);
    drop_ram = 1;
    check(esp32s3_rmt_stop(2), -4);
    drop_ram = 0;
    check(esp32s3_rmt_init(), 0);
    stop_at = complete_at = 0;
    check(esp32s3_rmt_stage(0, pulse), 0);
    check(esp32s3_rmt_send(1, 2), -5);
    assert(ram[0] == pulse && polls == 2 && stop_polls == 2);
    check(esp32s3_rmt_stage(0, pulse), -3);
    stop_at = 1;
    check(esp32s3_rmt_stop(1), 0);
    empty();
    puts("ESP32-S3 RMT TX0 passed routing, lengths, termination, fault and stop checks");
}
