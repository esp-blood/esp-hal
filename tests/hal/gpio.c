#ifdef NDEBUG
#error GPIO tests need assertions enabled
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "esp32s3_hal.h"

// Independent address oracle from IDF v6.0.2 components/soc/esp32s3/register/soc/
// reg_base.h and gpio_reg.h. Only these fakes are linked on hosts.
static uint32_t input, address, data;
static int loads, stores;

uint32_t esp_blood_load32(uint32_t addr)
{
    ++loads;
    address = addr;
    return input;
}

void esp_blood_store32(uint32_t addr, uint32_t value)
{
    ++stores;
    address = addr;
    data = value;
}

static void check_pin(int32_t pin, int allowed)
{
    uint32_t bit = UINT32_C(1) << ((uint32_t)pin & 31);
    for (int level = 0; level <= 1; ++level) {
        loads = stores = 0;
        input = level ? bit : ~bit;
        assert(esp32s3_gpio_read(pin) == (allowed ? level : -1));
        assert(blood_last_trap_code() == 0);
        assert(loads == allowed && stores == 0);
        if (allowed) {
            assert(address == (pin < 32 ? 0x6000403c : 0x60004040));
        }

        loads = stores = 0;
        assert(esp32s3_gpio_write(pin, level) == (allowed ? 0 : -1));
        assert(blood_last_trap_code() == 0);
        assert(stores == allowed && loads == 0);
        if (allowed) {
            uint32_t set = pin < 32 ? 0x60004008 : 0x60004014;
            uint32_t clear = pin < 32 ? 0x6000400c : 0x60004018;
            assert(address == (level ? set : clear));
            assert(data == bit);
        }
    }
    static const int32_t invalid[] = {INT32_MIN, -1, 2, INT32_MAX};
    loads = stores = 0;
    for (unsigned i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
        assert(esp32s3_gpio_write(pin, invalid[i]) == -1);
        assert(blood_last_trap_code() == 0);
        assert(loads == 0 && stores == 0);
    }
}

int main(void)
{
    // IDF v6.0.2 soc_caps.h and docs/en/api-reference/peripherals/gpio/esp32s3.inc.
    // Absent pads 22..25 and all potential memory pads 26..37 stay inaccessible.
    for (int pin = 0; pin < 64; ++pin) {
        check_pin(pin, pin <= 21 || (pin >= 38 && pin <= 48));
    }
    check_pin(-1, 0);
    check_pin(INT32_MIN, 0);
    check_pin(INT32_MAX, 0);
    puts("ESP32-S3 GPIO passed 67 pin cases with fake MMIO");
}
