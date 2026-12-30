#ifdef NDEBUG
#error ADC tests require assertions enabled
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "esp32s3_hal.h"

// Independent addresses from ESP-IDF v6.0.2 soc/esp32s3/register/soc/
// {system,sens,rtc_io,rtc_cntl,apb_saradc}_reg.h and reg_base.h.
enum {
    CLOCK = 0x600c0018, RESET = 0x600c0020, APB_ENA = 0x6004005c,
    APB_RAW = 0x60040060, APB_CLR = 0x60040068, RTC_ENA = 0x60008040, RTC_RAW = 0x60008044,
    RTC_CLR = 0x6000804c, GPIO_EN = 0x6000840c, GPIO_CLR = 0x60008414,
    PAD1 = 0x60008488, READER = 0x60008800, AMP = 0x60008808,
    CTRL = 0x6000880c, MUX = 0x60008810, ATTEN = 0x60008814,
    WAIT12 = 0x60008818, WAIT3 = 0x6000881c, FSM = 0x60008820,
    POWER = 0x6000883c, STATUS = 0x60008840, HALL = 0x600088fc, GATE = 0x60008904,
    START = 1 << 17, DONE = 1 << 16, IRQ = 1 << 11, SAR = 1 << 28
};

static uint32_t clk = 1, rst = SAR | 2, gate = 3, apb = 1, rtc = 2, raw = IRQ | 4;
static uint32_t output = ~0u, pads[10], reader = 0x100200ef, amp = 5, ctrl;
static uint32_t mux = 0x80000010, atten = 0xabababab, wait12, wait3 = ~0u, fsm = ~0u;
static uint32_t power = 9, status, hall = 6, channel, sample, stale = DONE | 42;
static unsigned reads, writes, triggers, polls, complete, clears;
static uint32_t apb_raw = 7;
static int apb_only, atten_stuck, channel_stuck;
static int clock_stuck, pad_stuck, clear_stuck, done_missing;

static uint32_t *reg(uint32_t addr)
{
    if (addr >= PAD1 && addr < PAD1 + sizeof pads && !(addr & 3)) {
        return &pads[(addr - PAD1) / 4];
    }
    switch (addr) {
    case CLOCK: return &clk;
    case RESET: return &rst;
    case GATE: return &gate;
    case READER: return &reader;
    case AMP: return &amp;
    case MUX: return &mux;
    case ATTEN: return &atten;
    case WAIT12: return &wait12;
    case WAIT3: return &wait3;
    case FSM: return &fsm;
    case POWER: return &power;
    case HALL: return &hall;
    default: assert(!"unexpected register"); return NULL;
    }
}

uint32_t esp_blood_load32(uint32_t addr)
{
    ++reads;
    switch (addr) {
    case STATUS: return status;
    case APB_ENA: assert((clk & SAR) && !(rst & SAR)); return apb;
    case RTC_ENA: return rtc;
    case GPIO_EN: return output;
    case APB_RAW: return apb_raw;
    case RTC_RAW:
        if ((ctrl & START) && ++polls == complete) {
            if (apb_only) apb_raw |= 1u << 31;
            else raw |= IRQ;
            stale = sample | (done_missing ? 0 : DONE);
        }
        return raw;
    case CTRL: return ctrl | stale;
    default: return *reg(addr);
    }
}

void esp_blood_store32(uint32_t addr, uint32_t value)
{
    ++writes;
    switch (addr) {
    case GPIO_CLR:
        assert(value == (1u << (channel + 11)));
        if (!pad_stuck) output &= ~value;
        return;
    case APB_CLR: assert(value == 0x80000000u); apb_raw &= ~value; ++clears; return;
    case RTC_CLR: assert(value == IRQ); if (!clear_stuck) raw &= ~value; return;
    case CTRL:
        if (value & START) {
            assert(!(ctrl & START) && !(raw & IRQ));
            assert(value == (0x80060000u | (1u << (channel + 19))));
            assert(ctrl == (value & ~START));
            polls = 0;
            ++triggers;
        }
        if (!channel_stuck) ctrl = value;
        return;
    default:
        if (addr == CLOCK && clock_stuck) return;
        if (addr == ATTEN && atten_stuck) return;
        *reg(addr) = value;
    }
}

int main(void)
{
    assert(esp32s3_adc_pad(-1) == -1 && esp32s3_adc_pad(10) == -1);
    assert(esp32s3_adc_read(-1, 0, 1) == -1 && esp32s3_adc_read(10, 0, 1) == -1);
    assert(esp32s3_adc_read(0, -1, 1) == -1 && esp32s3_adc_read(0, 4, 1) == -1);
    assert(esp32s3_adc_read(0, 0, 0) == -1 && esp32s3_adc_read(0, 0, 65536) == -1);
    assert(reads == 0 && writes == 0);
    assert(esp32s3_adc_read(2, 3, 1) == -4 && esp32s3_adc_pad(2) == -4 && !writes);
    clock_stuck = 1;
    assert(esp32s3_adc_init() == -4);
    clock_stuck = 0;
    status = 1 << 22;
    assert(esp32s3_adc_init() == -3 && !ctrl);
    status = 0;
    rtc |= IRQ;
    assert(esp32s3_adc_init() == -3 && !ctrl);
    rtc &= ~IRQ;
    assert(esp32s3_adc_init() == 0);
    assert(clk == (SAR | 1) && rst == 2 && gate == 0xc0000003);
    assert(reader == 0x20020001 && amp == 0x03000005 && mux == 16);
    assert(wait12 == 0x00010001 && wait3 == 0x1ffff && fsm == 0xfff000ff);
    assert(power == 0xe0000009 && hall == 0xa0000006 && ctrl == 0x80040000);
    assert(raw == 4 && clears == 1 && output == ~0u);
    channel = 2;
    assert(esp32s3_adc_read(2, 0, 1) == -4);
    pad_stuck = 1;
    assert(esp32s3_adc_pad(2) == -4 && pads[2] == 0);
    pad_stuck = 0;
    for (channel = 0; channel < 10; ++channel) {
        pads[channel] = 0x18062001;
        assert(esp32s3_adc_pad(channel) == 0 && pads[channel] == 0x80001);
        uint32_t shift = 2 * channel, code = channel % 4;
        uint32_t next = (atten & ~(3u << shift)) | (code << shift);
        complete = 3;
        sample = channel * 455; // Includes 0 and 4095.
        assert(esp32s3_adc_read(channel, code, 3) == (int32_t)sample);
        assert(polls == 3 && atten == next && raw == 4 && !(ctrl & START));
    }
    assert(output == ~(0x3ffu << 11) && triggers == 10);
    channel = 2;
    status = 1 << 29;
    unsigned before = writes;
    assert(esp32s3_adc_read(2, 1, 1) == -3 && writes == before);
    status = 0;
    apb |= 1u << 31;
    assert(esp32s3_adc_read(2, 1, 1) == -3 && writes == before);
    apb &= ~(1u << 31);
    raw |= IRQ;
    clear_stuck = 1;
    assert(esp32s3_adc_read(2, 1, 1) == -4 && triggers == 10);
    clear_stuck = 0;
    atten_stuck = 1;
    assert(esp32s3_adc_read(2, 1, 1) == -4 && triggers == 10);
    atten_stuck = 0;
    channel_stuck = 1;
    assert(esp32s3_adc_read(2, 1, 1) == -4 && triggers == 10);
    channel_stuck = 0;
    complete = 0; // A stale SENS.DONE alone must never satisfy this read.
    assert(esp32s3_adc_read(2, 1, 65535) == -2 && polls == 65535 && !(ctrl & START));
    complete = 1;
    done_missing = 1;
    assert(esp32s3_adc_read(2, 1, 2) == -2 && polls == 2 && raw == 4);
    done_missing = 0;
    apb_only = 1;
    sample = 17;
    assert(esp32s3_adc_read(2, 1, 1) == 17 && polls == 1 && apb_raw == 7);
    pads[2] |= 1 << 13;
    assert(esp32s3_adc_read(2, 1, 1) == -4);
    pads[2] &= ~(1u << 13);
    mux |= 1u << 31;
    assert(esp32s3_adc_read(2, 1, 1) == -4 && triggers == 13);
    puts("ADC1 clock, isolated pads, guarded one-shot and recovery passed");
}
