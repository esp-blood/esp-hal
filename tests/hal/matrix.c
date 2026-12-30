#ifdef NDEBUG
#error Matrix tests require assertions
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "esp32s3_hal.h"

// Absolute register addresses from ESP-IDF v6.0.2 components/soc/esp32s3/
// register/soc/{reg_base,gpio_reg}.h. Signals from include/soc/gpio_sig_map.h.
// Seed every selection and inversion bit, and check preservation of upper bits.
struct route {
    uint32_t address, value;
};

static const struct route *trace;
static unsigned steps, next_write;
static int loaded;

uint32_t esp_blood_load32(uint32_t address)
{
    assert(next_write < steps && !loaded);
    assert(address == trace[next_write].address);
    loaded = 1;
    return 0xa5a5ffff;
}

void esp_blood_store32(uint32_t address, uint32_t value)
{
    assert(next_write < steps && loaded);
    assert(address == trace[next_write].address);
    assert(value == trace[next_write].value);
    ++next_write;
    loaded = 0;
}

static void check(int32_t result)
{
    assert(blood_last_trap_code() == 0);
    assert(result == (steps ? 0 : -1));
    assert(!loaded && next_write == steps);
    steps = next_write = 0;
}

int main(void)
{
    // With zero expected accesses, even a speculative read fails.
    const int32_t excluded[] = {INT32_MIN, -1, 0, 3, 19, 22, 26, 37, 46, 49, INT32_MAX};
    for (unsigned i = 0; i < sizeof(excluded) / sizeof(*excluded); ++i) {
        int32_t bad = excluded[i];
        check(esp32s3_i2c_route_claimed(bad, 4));
        check(esp32s3_i2c_route_claimed(4, bad));
        check(esp32s3_i2c_route(bad, 4));
        check(esp32s3_i2c_route(4, bad));
        check(esp32s3_spi_route(bad, 2, 4, 5));
        check(esp32s3_spi_route(1, bad, 4, 5));
        check(esp32s3_spi_route(1, 2, bad, 5));
        check(esp32s3_spi_route(1, 2, 4, bad));
    }
    check(esp32s3_i2c_route(4, 4));
    check(esp32s3_i2c_route(38, 39));
    check(esp32s3_i2c_route_claimed(39, 39));
    check(esp32s3_spi_route(1, 1, 4, 5));
    check(esp32s3_spi_route(1, 2, 1, 5));
    check(esp32s3_spi_route(1, 2, 4, 1));
    check(esp32s3_spi_route(1, 2, 2, 5));
    check(esp32s3_spi_route(1, 2, 4, 2));
    check(esp32s3_spi_route(1, 2, 4, 4));

    static const struct route i2c[] = {
        {0x600042c0, 0xa5a5ff84}, // SCL input 91 from pad 4
        {0x600042c4, 0xa5a5ffa6}, // SDA input 92 from pad 38
        {0x60004564, 0xa5a5f05b}, // SCL output 91
        {0x600045ec, 0xa5a5f05c}, // SDA output 92
    };
    trace = i2c;
    steps = sizeof(i2c) / sizeof(*i2c);
    check(esp32s3_i2c_route(4, 38));

    // Exercise two adjacent high-numbered pads on the claimed-pad path.
    static const struct route claimed_i2c[] = {
        {0x600042c0, 0xa5a5ffa6}, // SCL input 91 from pad 38
        {0x600042c4, 0xa5a5ffa7}, // SDA input 92 from pad 39
        {0x600045ec, 0xa5a5f05b}, // SCL output 91
        {0x600045f0, 0xa5a5f05c}, // SDA output 92
    };
    trace = claimed_i2c;
    steps = sizeof(claimed_i2c) / sizeof(*claimed_i2c);
    check(esp32s3_i2c_route_claimed(38, 39));

    static const struct route spi[] = {
        {0x600042ec, 0xa5a5ff95}, // FSPIQ input 102 from pad 21
        {0x600045ec, 0xa5a5f065}, // FSPICLK output 101 on pad 38
        {0x60004558, 0xa5a5f067}, // FSPID output 103 on pad 1
        {0x6000455c, 0xa5a5f06e}, // FSPICS0 output 110 on pad 2
    };
    trace = spi;
    steps = sizeof(spi) / sizeof(*spi);
    check(esp32s3_spi_route(38, 1, 21, 2));
    puts("ESP32-S3 matrix passed I2C1 and SPI2 routing and invalid pad checks");
}
