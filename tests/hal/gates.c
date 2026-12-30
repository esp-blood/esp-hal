#ifdef NDEBUG
#error Gate checks require assertions
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "esp32s3_hal.h"

// ESP-IDF 6.0.2 components/soc/esp32s3/register/soc/{reg_base,system_reg}.h.
// Addresses and masks are independent of the Blood package.
enum { CLOCK = 0x600c0018, RESET = 0x600c0020 };
enum { I2C1 = 1u << 18, SPI2 = 1u << 6 };
enum fault { OK, CLOCK_OFF, RESET_LOW, RESET_HIGH };

static uint32_t clock_bits, reset_bits, select_bit;
static unsigned step;
static enum fault fault;

uint32_t esp_blood_load32(uint32_t address)
{
    assert(step == 0 || step == 2 || step == 3 || step == 5 || step == 7);
    assert(address == (step < 3 ? CLOCK : RESET));
    ++step;
    return address == CLOCK ? clock_bits : reset_bits;
}

void esp_blood_store32(uint32_t address, uint32_t value)
{
    assert(step == 1 || step == 4 || step == 6);
    if (step == 1) {
        assert(address == CLOCK && value == (clock_bits | select_bit));
        if (fault != CLOCK_OFF) clock_bits = value;
    } else if (step == 4) {
        assert(address == RESET && value == (reset_bits | select_bit));
        if (fault != RESET_LOW) reset_bits = value;
    } else {
        assert(address == RESET && value == (reset_bits & ~select_bit));
        if (fault != RESET_HIGH) reset_bits = value;
    }
    ++step;
}

static void check(uint32_t bit, int32_t (*enable)(void),
                  uint32_t initial_clock, uint32_t initial_reset, enum fault error)
{
    step = 0;
    fault = error;
    select_bit = bit;
    clock_bits = initial_clock;
    reset_bits = initial_reset;
    int32_t result = enable();
    assert(blood_last_trap_code() == 0);
    assert(result == (error == OK ? 0 : -3));
    assert(step == (error == CLOCK_OFF ? 3 : 8));
    assert(clock_bits == (error == CLOCK_OFF ? initial_clock : initial_clock | bit));
    assert(reset_bits == (error == RESET_HIGH ? initial_reset | bit : initial_reset & ~bit));
}

static void exercise(uint32_t bit, int32_t (*enable)(void))
{
    // Exercise already enabled, held in reset and unrelated bits set or clear.
    check(bit, enable, 0, 0, OK);
    check(bit, enable, bit, 0, OK);
    check(bit, enable, UINT32_MAX, UINT32_MAX, OK);
    check(bit, enable, 0xaaaaaaaa, 0x55555555, OK);
    check(bit, enable, ~bit, ~bit, CLOCK_OFF);
    check(bit, enable, ~bit, ~bit, RESET_LOW);
    check(bit, enable, ~bit, ~bit, RESET_HIGH);
}

int main(void)
{
    exercise(I2C1, esp32s3_i2c_enable);
    exercise(SPI2, esp32s3_spi_enable);
    puts("ESP32-S3 I2C1 and SPI2 gate, reset and readback tests passed");
}
