#ifdef NDEBUG
#error PWM tests require assertions
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "esp32s3_hal.h"

// ESP-IDF v6.0.2 components/soc/esp32s3/register/soc/{reg_base,ledc_reg,
// gpio_reg,system_reg}.h and include/soc/gpio_sig_map.h. Treat command
// bits as write-only. Simulate completion separately from each request.
enum {
    CLOCK = 0x600c0018, RESET = 0x600c0020, LEDC = 1u << 11,
    CONF0 = 0x60019000, HPOINT = 0x60019004, DUTY = 0x60019008,
    CONF1 = 0x6001900c, TIMER = 0x600190a0, RAW = 0x600190c0,
    CLEAR = 0x600190cc, SOURCE = 0x600190d0,
    ROUTE4 = 0x60004564, ROUTE8 = 0x60004574, ROUTE38 = 0x600045ec
};

static uint32_t clocks = 0x8001, resets = 0x2002, channel[8], raw, source, timer[4];
static unsigned accesses, writes, updates, resets_seen, timer_writes[4], source_writes;
static unsigned enabled[8], staged[8], duty[8], target_ch, target_timer;
static int drop_clock, drop_source;
static uint32_t expected_timer, expected_duty, expected_pad;

uint32_t esp_blood_load32(uint32_t address)
{
    ++accesses;
    if (address == CLOCK) return clocks;
    if (address == RESET) return resets;
    assert((clocks & LEDC) && !(resets & LEDC));
    for (unsigned n = 0; n < 8; ++n)
        if (address == CONF0 + 20 * n) return channel[n];
    if (address == TIMER + 8 * target_timer) return timer[target_timer];
    switch (address) {
    case SOURCE: return source;
    case RAW: return raw;
    case ROUTE4:
    case ROUTE8:
    case ROUTE38:
        assert(address == expected_pad);
        return 0xa5a5ffff;
    default: assert(0); return 0;
    }
}

void esp_blood_store32(uint32_t address, uint32_t value)
{
    ++accesses;
    ++writes;
    if (address == CLOCK) {
        assert(value == (0x8001 | LEDC));
        if (!drop_clock) clocks = value;
        return;
    }
    assert(clocks & LEDC);
    if (address == RESET) {
        assert((value & ~LEDC) == 0x2002);
        if (value & LEDC) {
            ++resets_seen;
            for (unsigned n = 0; n < 8; ++n) {
                assert(!(channel[n] & 4)); // never reset an active output
                channel[n] = enabled[n] = staged[n] = duty[n] = 0;
            }
            for (unsigned n = 0; n < 4; ++n) timer[n] = 0;
            source = raw = 0;
        } else {
            assert(resets & LEDC);
        }
        resets = value;
        return;
    }
    assert(!(resets & LEDC));
    unsigned n = target_ch;
    uint32_t event = 1u << (4 + n);
    if (address >= CONF0 && address < TIMER) {
        assert((address - CONF0) / 20 == n);
        address -= 20 * n;
    } else if (address == TIMER + 8 * target_timer) {
        assert(source == 3 && value == ((1u << 25) | expected_timer));
        timer[target_timer] = value & ~(1u << 25);
        ++timer_writes[target_timer];
        return;
    }
    switch (address) {
    case SOURCE:
        assert(value == 3);
        if (!drop_source) source = value;
        ++source_writes;
        break;
    case HPOINT:
        assert(timer[target_timer] && value == 0);
        enabled[n] = 1;
        break;
    case CLEAR:
        assert(value == event);
        raw &= ~value;
        break;
    case DUTY:
        assert(enabled[n] && value == (expected_duty << 4));
        staged[n] = 1;
        duty[n] = value >> 4;
        break;
    case CONF1:
        assert(staged[n] == 1 && !(raw & event) && channel[n] == (4 | target_timer));
        assert(value == 0xc0100400);
        staged[n] = 2;
        break;
    case CONF0:
        assert((value & 3) == target_timer);
        assert((value & ~3u) == 4 || (value & ~3u) == 20 || (value & ~3u) == 16);
        if ((value & ~3u) == 20) {
            assert(staged[n] == 2);
            staged[n] = 0;
            ++updates;
        }
        channel[n] = value & ~16u;
        break;
    case ROUTE4:
    case ROUTE8:
    case ROUTE38:
        assert(address == expected_pad && value == 0xa5a5f049 + n);
        expected_pad = 0;
        break;
    default: assert(0);
    }
}

static void check(int32_t result, int32_t expected)
{
    assert(blood_last_trap_code() == 0 && result == expected);
    if (expected == -1) assert(accesses == 0);
    if (expected == -3 && !drop_clock && !drop_source) assert(writes == 0);
    accesses = writes = 0;
}

static void multi_channel(void)
{
    const int bad_channels[] = {INT32_MIN, -1, 8, INT32_MAX};
    const int bad_timers[] = {INT32_MIN, -1, 4, INT32_MAX};
    for (unsigned n = 0; n < 4; ++n) {
        int c = bad_channels[n], t = bad_timers[n];
        check(esp32s3_pwm_channel_start(c, 0, 5000, 0), -1);
        check(esp32s3_pwm_channel_start(0, t, 5000, 0), -1);
        check(esp32s3_pwm_channel_duty(c, 0, 0), -1);
        check(esp32s3_pwm_channel_duty(0, t, 0), -1);
        check(esp32s3_pwm_channel_route(c, 0, 8), -1);
        check(esp32s3_pwm_channel_route(1, t, 8), -1);
        check(esp32s3_pwm_channel_stop(c, 0), -1);
        check(esp32s3_pwm_channel_stop(1, t), -1);
    }
    check(esp32s3_pwm_channel_start(7, 3, 0, 20), -1);
    check(esp32s3_pwm_channel_start(7, 3, 5000, 1025), -1);
    check(esp32s3_pwm_channel_duty(7, 3, -1), -1);
    check(esp32s3_pwm_channel_route(1, 0, 3), -1);
    check(esp32s3_pwm_channel_stop(1, 0), -3);

    target_ch = target_timer = 1;
    expected_timer = 0x7d0a;
    expected_duty = 0;
    check(esp32s3_pwm_channel_start(1, 1, 5000, 0), 0);
    expected_pad = ROUTE8;
    check(esp32s3_pwm_channel_route(1, 1, 8), 0);
    assert(!expected_pad);
    // A retained binding must survive a gated APB clock. 5001 Hz and
    // 5000 Hz round to the same encoded divider at this resolution.
    clocks &= ~LEDC;
    unsigned before = resets_seen, writes1 = timer_writes[1];
    target_ch = 2;
    expected_duty = 512;
    check(esp32s3_pwm_channel_start(2, 1, 5001, 512), 0);
    assert(resets_seen == before && timer_writes[1] == writes1);
    expected_pad = ROUTE4;
    check(esp32s3_pwm_channel_route(2, 1, 4), 0);
    assert(!expected_pad);
    raw |= 32;
    check(esp32s3_pwm_channel_duty(2, 1, 0), -3);
    target_ch = 1;
    check(esp32s3_pwm_channel_duty(1, 1, 512), 0);
    check(esp32s3_pwm_channel_stop(1, 1), 0);
    assert(channel[2] == 5 && duty[2] == 512);
    check(esp32s3_pwm_channel_start(1, 1, 1000, 512), -3);

    // Once the last user stops, retune its timer without a module reset.
    target_timer = 3;
    check(esp32s3_pwm_channel_start(1, 3, 5000, 512), 0);
    target_ch = 2;
    target_timer = 1;
    check(esp32s3_pwm_channel_stop(2, 1), 0);
    expected_timer = 0x2710a;
    check(esp32s3_pwm_channel_start(2, 1, 1000, 512), 0);
    assert(resets_seen == before && timer_writes[1] == writes1 + 1);
    assert(channel[1] == 7 && duty[1] == 512 && timer[3] == 0x7d0a);
    check(esp32s3_pwm_channel_stop(2, 1), 0);
    target_ch = 1;
    target_timer = 3;
    check(esp32s3_pwm_channel_stop(1, 3), 0);

    // Exercise every channel/timer pair. Start the upper channels first
    // to prove the legacy path recognizes outputs beyond channel zero.
    const int hz[] = {5000, 1000, 2500, 2000};
    const uint32_t config[] = {0x7d0a, 0x2710a, 0xfa0a, 0x1388a};
    for (unsigned round = 0; round < 4; ++round) {
        unsigned before = resets_seen, sources = source_writes;
        for (int n = 7; n >= 0; --n) {
            target_ch = n;
            unsigned t = target_timer = (n / 2 + round) % 4;
            expected_duty = 80 * n;
            expected_timer = config[t];
            unsigned old = timer_writes[t];
            if (n % 2 == 0) {
                check(esp32s3_pwm_channel_start(n, t, 6000, 0), -3);
                for (unsigned bit = 22; bit <= 24; ++bit) {
                    timer[t] |= 1u << bit;
                    check(esp32s3_pwm_channel_start(n, t, hz[t], 0), -3);
                    timer[t] &= ~(1u << bit);
                }
                source = 1;
                check(esp32s3_pwm_channel_start(n, t, hz[t], 0), -3);
                source = 3;
            }
            if (n == 0 && !t) check(esp32s3_pwm_start(hz[t], expected_duty), 0);
            else check(esp32s3_pwm_channel_start(n, t, hz[t], expected_duty), 0);
            assert(timer_writes[t] == old + n % 2 && timer[t] == config[t]);
            assert(resets_seen == before + 1 && source_writes == sources + 1);
            check(esp32s3_pwm_channel_start(n, (t + 1) % 4, hz[t], 0), -3);
            assert(channel[n] == (4 | t) && duty[n] == expected_duty);
            expected_pad = ROUTE8;
            check(esp32s3_pwm_channel_route(n, t, 8), 0);
            assert(!expected_pad);
        }
        for (unsigned n = 0; n < 8; ++n) {
            target_ch = n;
            unsigned t = target_timer = (n / 2 + round) % 4;
            check(esp32s3_pwm_channel_route(n, (t + 1) % 4, 8), -3);
            check(esp32s3_pwm_channel_stop(n, (t + 1) % 4), -3);
            raw = UINT32_MAX;
            check(esp32s3_pwm_channel_duty(n, (t + 1) % 4, 512), -3);
            uint32_t event = 1u << (n + 4);
            raw = ~event;
            check(esp32s3_pwm_channel_duty(n, t, 512), -3);
            raw = UINT32_MAX;
            expected_duty = 1024 - n;
            check(esp32s3_pwm_channel_duty(n, t, expected_duty), 0);
            assert(raw == ~event && duty[n] == expected_duty);
            check(esp32s3_pwm_channel_stop(n, t), 0);
            assert(!(channel[n] & 4) && timer[t] == config[t]);
            check(esp32s3_pwm_channel_stop(n, t), -3);
            for (unsigned m = n + 1; m < 8; ++m) {
                assert(channel[m] == (4u | ((m / 2 + round) % 4)));
                assert(duty[m] == 80 * m);
            }
        }
    }
}

int main(void)
{
    const int32_t bad_hz[] = {INT32_MIN, 0, 38, 39063, INT32_MAX};
    for (unsigned i = 0; i < sizeof(bad_hz) / sizeof(*bad_hz); ++i)
        check(esp32s3_pwm_start(bad_hz[i], 128), -1);
    const int32_t bad_duty[] = {INT32_MIN, -1, 1025, INT32_MAX};
    for (unsigned i = 0; i < sizeof(bad_duty) / sizeof(*bad_duty); ++i) {
        check(esp32s3_pwm_start(1000, bad_duty[i]), -1);
        check(esp32s3_pwm_duty(bad_duty[i]), -1);
    }
    const int32_t bad_pins[] = {INT32_MIN, -1, 0, 3, 19, 22, 33, 47, 49, INT32_MAX};
    for (unsigned i = 0; i < sizeof(bad_pins) / sizeof(*bad_pins); ++i)
        check(esp32s3_pwm_route(bad_pins[i]), -1);

    check(esp32s3_pwm_route(4), -3);
    check(esp32s3_pwm_duty(512), -3);
    check(esp32s3_pwm_stop(), -3);
    drop_clock = 1;
    check(esp32s3_pwm_start(1000, 512), -3);
    assert(resets_seen == 0);
    drop_clock = 0;
    drop_source = 1;
    check(esp32s3_pwm_start(1000, 512), -3);
    assert(resets_seen == 1 && !source && !timer[0]);
    drop_source = 0;

    // Independent encodings for the minimum, a fractional divider rounded
    // up, 1 kHz and the largest integer frequency in the fixed 10-bit range.
    const int32_t frequencies[] = {39, 6000, 1000, 39062};
    const uint32_t timers[] = {0x3e99aa, 0x683a, 0x2710a, 0x100a};
    for (unsigned i = 0; i < 4; ++i) {
        expected_timer = timers[i];
        expected_duty = i == 0 ? 1024 : 0;
        check(esp32s3_pwm_start(frequencies[i], expected_duty), 0);
        assert(resets_seen == i + 2 && channel[0] == 4 && timer[0] == expected_timer);
        check(esp32s3_pwm_start(50, 200), -3);
        expected_pad = i % 2 ? ROUTE38 : ROUTE4;
        check(esp32s3_pwm_route(i % 2 ? 38 : 4), 0);
        assert(!expected_pad);
        raw = 16;
        source = 1; // APB clock
        check(esp32s3_pwm_duty(0), -3);
        source = 3;
        timer[0] |= 1u << 22; // paused timer
        check(esp32s3_pwm_duty(0), -3);
        timer[0] = 0x0ffa; // 255 is below the minimum 10.8 divider
        check(esp32s3_pwm_route(4), -3);
        timer[0] = 0x000a;
        check(esp32s3_pwm_route(4), -3);
        timer[0] = expected_timer;
        channel[0] = 5; // bound to a different timer
        check(esp32s3_pwm_route(4), -3);
        channel[0] = 4;
        resets |= LEDC;
        check(esp32s3_pwm_stop(), -3);
        resets &= ~LEDC;
        raw = 0xffffffef; // unrelated completion flags never count
        check(esp32s3_pwm_duty(512), -3);
        for (expected_duty = 0; expected_duty <= 1024; ++expected_duty) {
            raw |= 16;
            check(esp32s3_pwm_duty(expected_duty), 0);
            assert(raw == 0xffffffef);
        }
        check(esp32s3_pwm_stop(), 0);
        assert(channel[0] == 0 && updates == (i + 1) * 1026);
        check(esp32s3_pwm_duty(0), -3);
        check(esp32s3_pwm_route(4), -3);
    }
    multi_channel();
    puts("ESP32-S3 LEDC PWM passed duty, routing, four shared timers and eight channels");
}
