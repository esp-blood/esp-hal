#ifdef NDEBUG
#error GPIO initialization tests require assertions
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "esp32s3_hal.h"

// Register oracle from IDF v6.0.2 components/soc/esp32s3/register/soc/
// reg_base.h, gpio_reg.h, io_mux_reg.h and include/soc/gpio_sig_map.h.
typedef struct {
    char op;
    uint32_t address;
    uint32_t value;
} access_t;

static access_t trace[9];
static unsigned count;
static uint32_t seed;

uint32_t esp_blood_load32(uint32_t address)
{
    assert(count < 9);
    trace[count++] = (access_t){'R', address, seed};
    return seed;
}

void esp_blood_store32(uint32_t address, uint32_t value)
{
    assert(count < 9);
    trace[count++] = (access_t){'W', address, value};
}

static void expect(unsigned i, char op, uint32_t address, uint32_t value)
{
    assert(i < count);
    assert(trace[i].op == op && trace[i].address == address && trace[i].value == value);
}

enum { INPUT, PUSH_PULL, OPEN_DRAIN };

static void check(int pin, int mode, int pull, int initial, int claim)
{
    count = 0;
    int od = mode == OPEN_DRAIN;
    int32_t status;
    if (mode == INPUT) {
        status = claim ? esp32s3_gpio_claim_input(pin, pull) : esp32s3_gpio_input(pin, pull);
    } else {
        status = claim ? esp32s3_gpio_claim_output(pin, initial, od, pull)
                       : esp32s3_gpio_output(pin, initial, od, pull);
    }
    assert(blood_last_trap_code() == 0 && status == 0);
    assert(count == (mode == INPUT ? 7 : 9));

    uint32_t bit = UINT32_C(1) << (pin % 32);
    uint32_t route = 0x60004554 + pin * 4;
    uint32_t pad = 0x60004074 + pin * 4;
    uint32_t mux = 0x60009004 + pin * 4;
    uint32_t config = (seed & ~0x7380u) | (1u << 12);
    if (mode != PUSH_PULL) config |= 1u << 9;
    if (pull == 1) config |= 1u << 8;
    if (pull == 2) config |= 1u << 7;

    expect(0, 'W', pin < 32 ? 0x60004028 : 0x60004034, bit);
    expect(1, 'R', route, seed);
    expect(2, 'W', route, (seed & ~0xfffu) | (1u << 10) | 256u);
    expect(3, 'R', pad, seed);
    expect(4, 'W', pad, (seed & ~4u) | (od ? 4u : 0u));
    expect(5, 'R', mux, seed);
    expect(6, 'W', mux, config);
    if (mode != INPUT) {
        uint32_t set = pin < 32 ? 0x60004008 : 0x60004014;
        uint32_t clear = pin < 32 ? 0x6000400c : 0x60004018;
        expect(7, 'W', initial ? set : clear, bit);
        expect(8, 'W', pin < 32 ? 0x60004024 : 0x60004030, bit);
    }
}

static void reject(int32_t result)
{
    assert(result == -1 && count == 0 && blood_last_trap_code() == 0);
}

int main(void)
{
    // Conservatively exclude straps, USB, JTAG/console, clocks and memory.
    // See esp-hal 2332dba esp-metadata/devices/esp32s3/gpio.toml.
    const int pads[] = {1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 17, 18, 21, 38};
    // ESP32-S3 TRM v1.8 Table 6.12-1 and sections 8.1 and 8.4.
    const int extra[] = {15, 16, 39, 40, 41, 42, 45, 47, 48};
    for (int pin = -1; pin <= 49; ++pin) {
        int standard = 0, extended = 0;
        for (unsigned i = 0; i < sizeof pads / sizeof *pads; ++i) standard |= pads[i] == pin;
        for (unsigned i = 0; i < sizeof extra / sizeof *extra; ++i) extended |= extra[i] == pin;
        count = 0;
        if (!standard) {
            reject(esp32s3_gpio_input(pin, 0));
            reject(esp32s3_gpio_output(pin, 1, 0, 0));
        }
        if (!standard && !extended) {
            reject(esp32s3_gpio_claim_input(pin, 0));
            reject(esp32s3_gpio_claim_output(pin, 1, 0, 0));
            continue;
        }
        for (int claim = extended; claim <= 1; ++claim) {
            for (int pull = 0; pull <= 2; ++pull) {
                for (int filled = 0; filled <= 1; ++filled) {
                    seed = filled ? UINT32_MAX : 0;
                    check(pin, INPUT, pull, 0, claim);
                    for (int level = 0; level <= 1; ++level) {
                        check(pin, PUSH_PULL, pull, level, claim);
                        check(pin, OPEN_DRAIN, pull, level, claim);
                    }
                }
            }
        }
        if (extended) {
            // Configuring a pad must never expand the original routing policy.
            count = 0;
            reject(esp32s3_i2c_route(pin, 4));
            reject(esp32s3_spi_route(4, 5, 6, pin));
        }
    }
    count = 0;
    reject(esp32s3_gpio_claim_input(INT32_MIN, 0));
    reject(esp32s3_gpio_claim_output(INT32_MAX, 1, 1, 0));
    reject(esp32s3_gpio_input(INT32_MIN, 0));
    reject(esp32s3_gpio_output(INT32_MAX, 1, 1, 0));
    const int32_t invalid[] = {INT32_MIN, -1, 2, 3, INT32_MAX};
    for (unsigned i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        int32_t v = invalid[i];
        reject(esp32s3_gpio_output(38, v, 1, 0));
        reject(esp32s3_gpio_output(38, 1, v, 0));
        reject(esp32s3_gpio_claim_output(45, v, 1, 0));
        reject(esp32s3_gpio_claim_output(47, 1, v, 0));
        if (v != 2) {
            reject(esp32s3_gpio_claim_input(15, v));
            reject(esp32s3_gpio_claim_output(42, 1, 1, v));
            reject(esp32s3_gpio_input(1, v));
            reject(esp32s3_gpio_output(1, 1, 1, v));
        }
    }
    puts("ESP32-S3 GPIO passed default and opt-in masks, matrix exclusions, pulls and output ordering");
}
