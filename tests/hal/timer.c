#ifdef NDEBUG
#error Timer tests require assertions enabled
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "esp32s3_hal.h"

// ESP-IDF v6.0.2 components/soc/esp32s3/register/soc/{reg_base,timer_group_reg}.h.
// TIMG1/T1 has a 0x24-byte channel stride. Every unexpected access fails.
enum {
    CONFIG = 0x60020000 + 0x24,
    LOW = CONFIG + 4, HIGH = CONFIG + 8, UPDATE = CONFIG + 12,
    LOAD_LO = CONFIG + 24, LOAD_HI = CONFIG + 28, LOAD = CONFIG + 32,
    ENABLED = 0x60020070, RAW = 0x60020074,
};

typedef struct {
    uint32_t address, value;
    int write;
} access_t;

#define RD(a, v) {a, v, 0}
#define WR(a, v) {a, v, 1}
#define BUSY (UINT32_C(1) << 31)
#define CHECK(call, result, ...) do { \
    const access_t trace[] = {{0, 0, 0}, __VA_ARGS__}; \
    cursor = trace + 1; \
    end = trace + sizeof trace / sizeof *trace; \
    assert((call) == (result)); \
    assert(blood_last_trap_code() == 0); \
    assert(cursor == end); \
} while (0)

static const access_t *cursor, *end;

uint32_t esp_blood_load32(uint32_t address)
{
    assert(cursor < end && !cursor->write && cursor->address == address);
    return (cursor++)->value;
}

void esp_blood_store32(uint32_t address, uint32_t value)
{
    assert(cursor < end && cursor->write && cursor->address == address);
    assert(cursor->value == value);
    cursor++;
}

static void check_start(void)
{
    CHECK(esp32s3_timer_start(INT32_MIN), -1);
    CHECK(esp32s3_timer_start(1), -1);
    CHECK(esp32s3_timer_start(65537), -1);
    CHECK(esp32s3_timer_start(INT32_MAX), -1);
    CHECK(esp32s3_timer_start(2), -3, RD(CONFIG, BUSY));
    CHECK(esp32s3_timer_start(2), -3, RD(CONFIG, 1u << 10));
    CHECK(esp32s3_timer_start(2), -3, RD(CONFIG, 0), RD(ENABLED, 2));
    CHECK(esp32s3_timer_start(2), -3, RD(CONFIG, 0), RD(ENABLED, 0), RD(RAW, 2));
    CHECK(esp32s3_timer_start(2), -3,
          RD(CONFIG, 0), RD(ENABLED, 0), RD(RAW, 0), RD(UPDATE, BUSY));

    // Preserve reserved bits. Ignore other interrupt sources. Reset the
    // prescaler after writing the divisor (timer_group_struct.h bit 12).
    const int32_t dividers[] = {2, 80, 65535, 65536};
    for (size_t i = 0; i < sizeof dividers / sizeof *dividers; ++i) {
        const uint32_t setup = (1u << 30) | ((uint32_t)(uint16_t)dividers[i] << 13) | 0x855;
        CHECK(esp32s3_timer_start(dividers[i]), 0,
              RD(CONFIG, 0x3ffffa55), RD(ENABLED, 5), RD(RAW, 5), RD(UPDATE, 0),
              WR(CONFIG, setup), WR(CONFIG, setup | (1u << 12)),
              WR(LOAD_HI, 0), WR(LOAD_LO, 0), WR(LOAD, 1),
              WR(CONFIG, setup | (1u << 31)));
    }
    CHECK(esp32s3_timer_stop(), 0, RD(CONFIG, 0xc00a0855), WR(CONFIG, 0x400a0855));
    CHECK(esp32s3_timer_stop(), 0, RD(CONFIG, 0x400a0855));
    CHECK(esp32s3_timer_stop(), -3, RD(CONFIG, 0xc00a0400));
}

#define CAPTURE RD(UPDATE, 0), WR(UPDATE, BUSY)
#define READY CAPTURE, RD(UPDATE, 0)

static void check_capture(void)
{
    CHECK(esp32s3_timer_capture(0), -1);
    CHECK(esp32s3_timer_capture(65536), -1);
    CHECK(esp32s3_timer_capture(1), -3, RD(UPDATE, BUSY));
    CHECK(esp32s3_timer_capture(2), -2, CAPTURE, RD(UPDATE, BUSY), RD(UPDATE, BUSY));
    CHECK(esp32s3_timer_capture(2), 0, CAPTURE, RD(UPDATE, BUSY), RD(UPDATE, 0));
    CHECK(esp32s3_timer_low(), UINT32_MAX, RD(LOW, UINT32_MAX));
    CHECK(esp32s3_timer_high(), 0x003fffffu, RD(HIGH, UINT32_MAX));
    CHECK(esp32s3_timer_capture(65535), 0, READY);
    CHECK(esp32s3_timer_low(), 0u, RD(LOW, 0));
    CHECK(esp32s3_timer_high(), 0x200000u, RD(HIGH, 0x200000u));
}

static void check_elapsed(void)
{
    CHECK(esp32s3_timer_elapsed(1, 1, -1), -1);
    CHECK(esp32s3_timer_elapsed(1, 1, INT32_MAX), -1);
    CHECK(esp32s3_timer_elapsed(1, 1, 2), -3, RD(UPDATE, BUSY));
    CHECK(esp32s3_timer_elapsed(1, 1, 1), -2, CAPTURE, RD(UPDATE, BUSY));
    CHECK(esp32s3_timer_elapsed(77, 0, 1), 1, READY, RD(LOW, 77));
    CHECK(esp32s3_timer_elapsed(77, 9, 1), 0, READY, RD(LOW, 85));
    CHECK(esp32s3_timer_elapsed(77, 9, 1), 1, READY, RD(LOW, 86));
    CHECK(esp32s3_timer_elapsed(UINT32_MAX, 3, 1), 0, READY, RD(LOW, 1));
    CHECK(esp32s3_timer_elapsed(UINT32_MAX, 3, 1), 1, READY, RD(LOW, 2));
    CHECK(esp32s3_timer_elapsed(1, UINT32_MAX, 1), 1, READY, RD(LOW, 0));
}

int main(void)
{
    check_start();
    check_capture();
    check_elapsed();
    puts("ESP32-S3 TIMG1/T1 setup, capture, timeout, wrap and stop passed");
}
