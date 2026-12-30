#ifdef NDEBUG
#error I2C0 setup tests require assertions
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "esp32s3_hal.h"

// ESP-IDF v6.0.2 components/soc/esp32s3/register/soc/{system_reg,
// reg_base,gpio_reg}.h and include/soc/gpio_sig_map.h. Preserve unrelated bits.
enum { CLOCK = 0x600c0018, RESET = 0x600c0020, GATE = 1u << 7 };
struct access { char op; uint32_t address, value; };
static const struct access *trace;
static unsigned count, cursor;

uint32_t esp_blood_load32(uint32_t addr)
{
    assert(cursor < count && trace[cursor].op == 'r' && trace[cursor].address == addr);
    return trace[cursor++].value;
}

void esp_blood_store32(uint32_t addr, uint32_t value)
{
    assert(cursor < count && trace[cursor].op == 'w' && trace[cursor].address == addr);
    assert(trace[cursor].value == value);
    ++cursor;
}

static void check(int result, int expected)
{
    assert(!blood_last_trap_code() && result == expected && cursor == count);
    count = cursor = 0;
}

#define EXPECT(steps) do { trace = steps; count = sizeof(steps) / sizeof(*steps); } while (0)

int main(void)
{
    const struct access gate[] = {
        {'r', CLOCK, 0x40000}, {'w', CLOCK, 0x40000 | GATE}, {'r', CLOCK, 0x40000 | GATE},
        {'r', RESET, 0x11}, {'w', RESET, 0x11 | GATE}, {'r', RESET, 0x11 | GATE},
        {'w', RESET, 0x11}, {'r', RESET, 0x11}
    };
    EXPECT(gate);
    check(esp32s3_i2c0_enable(), 0);
    const struct access failed_gate[] = {
        {'r', CLOCK, 0}, {'w', CLOCK, GATE}, {'r', CLOCK, 0}
    };
    EXPECT(failed_gate);
    check(esp32s3_i2c0_enable(), -3);

    check(esp32s3_i2c0_route(47, 47), -1);
    check(esp32s3_i2c0_route(4, 26), -1);
    check(esp32s3_i2c0_route(49, 4), -1);
    check(esp32s3_i2c0_route(-1, 4), -1);
    // ESP32-S3 TRM v1.8 p. 486. I2C0 SCL=89 and SDA=90 in both directions.
    const struct access extended[] = {
        {'r', 0x600042b8, ~0u}, {'w', 0x600042b8, 0xffffffb0}, // SCL input 48
        {'r', 0x600042bc, ~0u}, {'w', 0x600042bc, 0xffffffaf}, // SDA input 47
        {'r', 0x60004614, ~0u}, {'w', 0x60004614, 0xfffff059},
        {'r', 0x60004610, ~0u}, {'w', 0x60004610, 0xfffff05a}
    };
    EXPECT(extended);
    check(esp32s3_i2c0_route(48, 47), 0);
    const struct access basic[] = {
        {'r', 0x600042b8, 0}, {'w', 0x600042b8, 0x84},
        {'r', 0x600042bc, 0}, {'w', 0x600042bc, 0x85},
        {'r', 0x60004564, 0}, {'w', 0x60004564, 89},
        {'r', 0x60004568, 0}, {'w', 0x60004568, 90}
    };
    EXPECT(basic);
    check(esp32s3_i2c0_route(4, 5), 0);
    puts("ESP32-S3 I2C0 clock, reset, matrix and rejection checks passed");
}
