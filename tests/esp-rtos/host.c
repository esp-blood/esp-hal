#ifdef NDEBUG
#error Scheduler checks require assertions
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "esp_rtos.h"

// ESP-IDF v6.0.2 components/soc/esp32s3/include/soc/soc.h SOC_DRAM_LOW/HIGH.
// Map only two separate tables. Fail any unexpected access.
enum { LOW = 0x3fc88000, LIMIT = 0x3fd00000, HIGH = LIMIT - 80 };
static uint32_t words[2][20];
static unsigned reads, writes;

static uint32_t *address(uint32_t addr)
{
    assert(!(addr & 3));
    if (addr >= LOW && addr < LOW + 80) return &words[0][(addr - LOW) / 4];
    assert(addr >= HIGH && addr < LIMIT);
    return &words[1][(addr - HIGH) / 4];
}

uint32_t esp_blood_load32(uint32_t addr)
{
    reads++;
    return *address(addr);
}

void esp_blood_store32(uint32_t addr, uint32_t value)
{
    writes++;
    *address(addr) = value;
}

#define CHECK(call, expected) do { \
    unsigned before = writes; \
    int32_t got = call; \
    assert(blood_last_trap_code() == 0); \
    assert(got == (expected)); \
    if (got < 0) assert(before == writes); \
} while (0)

static void invalid(void)
{
    const uint32_t bad[] = {0, LOW-4, LOW+1, LOW+2, HIGH+4, LIMIT, 0xfffffffcu};
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; ++i) {
        CHECK(esp_rtos_init(bad[i]), -1);
        CHECK(esp_rtos_next(bad[i], 0), -1);
        CHECK(esp_rtos_spawn(bad[i], 1), -1);
    }
    CHECK(esp_rtos_spawn(LOW, -1), -1);
    CHECK(esp_rtos_spawn(LOW, 0), -1);
    CHECK(esp_rtos_cancel(LOW, 9), -1);
    CHECK(esp_rtos_wake(LOW, INT32_MAX), -1);
    CHECK(esp_rtos_exit(LOW, INT32_MIN), -1);
    CHECK(esp_rtos_sleep(LOW, 1, 0, 0), -1);
    CHECK(esp_rtos_sleep(LOW, 1, 0, 0x80000000u), -1);
    assert(reads == 0 && writes == 0);
    CHECK(esp_rtos_spawn(LOW, 1), -2);
    CHECK(esp_rtos_next(LOW, 42), -2);
    CHECK(esp_rtos_init(LOW), 0);
    words[0][1] = UINT32_MAX; // corrupt cursor
    CHECK(esp_rtos_next(LOW, 0), -2);
    CHECK(esp_rtos_init(LOW), 0);
    words[0][18] = UINT32_MAX; // invalid state on slot 8
    CHECK(esp_rtos_spawn(LOW, 1), -2);
}

static void lifecycle(void)
{
    CHECK(esp_rtos_init(LOW), 0);
    CHECK(esp_rtos_next(LOW, 0), 0);
    CHECK(esp_rtos_cancel(LOW, 1), -3);
    CHECK(esp_rtos_spawn(LOW, 1), 0);
    CHECK(esp_rtos_spawn(LOW, 2), 0);
    CHECK(esp_rtos_spawn(LOW, 2), -3);
    CHECK(esp_rtos_exit(LOW, 2), -3);
    CHECK(esp_rtos_next(LOW, 0), 1);
    CHECK(esp_rtos_next(LOW, 0), -3);
    CHECK(esp_rtos_cancel(LOW, 1), -3);
    CHECK(esp_rtos_yield(LOW, 2), -3);
    CHECK(esp_rtos_sleep(LOW, 2, 0, 2), -3);
    CHECK(esp_rtos_sleep(LOW, 1, 0, 2), 0);
    CHECK(esp_rtos_next(LOW, 1), 2);
    CHECK(esp_rtos_yield(LOW, 2), 0);
    CHECK(esp_rtos_next(LOW, 2), 1);
    CHECK(esp_rtos_exit(LOW, 1), 0);
    CHECK(esp_rtos_next(LOW, 2), 2);
    CHECK(esp_rtos_sleep(LOW, 2, 2, 10), 0);
    CHECK(esp_rtos_next(LOW, 5), 0);
    CHECK(esp_rtos_wake(LOW, 2), 0);
    CHECK(esp_rtos_wake(LOW, 2), -3);
    CHECK(esp_rtos_next(LOW, 5), 2);
    CHECK(esp_rtos_sleep(LOW, 2, 6, 11), 0);
    CHECK(esp_rtos_cancel(LOW, 2), 0);
    CHECK(esp_rtos_next(LOW, 17), 0);
    CHECK(esp_rtos_spawn(LOW, 2), 0);
    CHECK(esp_rtos_cancel(LOW, 2), 0);
}

static void clock_wrap(void)
{
    CHECK(esp_rtos_init(LOW), 0);
    CHECK(esp_rtos_spawn(LOW, 7), 0);
    CHECK(esp_rtos_next(LOW, UINT32_MAX-1), 7);
    CHECK(esp_rtos_sleep(LOW, 7, UINT32_MAX-2, 1), -4);
    CHECK(esp_rtos_sleep(LOW, 7, UINT32_MAX-1, 3), 0);
    CHECK(esp_rtos_next(LOW, UINT32_MAX), 0);
    CHECK(esp_rtos_next(LOW, 0), 0);
    CHECK(esp_rtos_next(LOW, UINT32_MAX), -4);
    CHECK(esp_rtos_next(LOW, 1), 7);
    CHECK(esp_rtos_sleep(LOW, 7, 1, INT32_MAX), 0);
    CHECK(esp_rtos_next(LOW, 0x80000001u), -4);
    CHECK(esp_rtos_next(LOW, 0x7fffffffu), 0);
    CHECK(esp_rtos_next(LOW, 0x80000000u), 7);
    CHECK(esp_rtos_exit(LOW, 7), 0);

    // A task sleeping across two near-half-range jumps must become ready
    // on the first jump, even when that observation comes from sleep().
    CHECK(esp_rtos_init(LOW), 0);
    CHECK(esp_rtos_spawn(LOW, 2), 0);
    CHECK(esp_rtos_spawn(LOW, 5), 0);
    CHECK(esp_rtos_next(LOW, 0), 2);
    CHECK(esp_rtos_sleep(LOW, 2, 0, 1), 0);
    CHECK(esp_rtos_next(LOW, 0), 5);
    CHECK(esp_rtos_sleep(LOW, 5, INT32_MAX, INT32_MAX), 0);
    CHECK(esp_rtos_next(LOW, UINT32_MAX-1), 2);
    CHECK(esp_rtos_exit(LOW, 2), 0);
    CHECK(esp_rtos_next(LOW, 0), 5);
    CHECK(esp_rtos_exit(LOW, 5), 0);
}

static void fairness(void)
{
    CHECK(esp_rtos_init(LOW), 0);
    CHECK(esp_rtos_init(HIGH), 0);
    CHECK(esp_rtos_spawn(HIGH, 3), 0);
    CHECK(esp_rtos_next(HIGH, 20), 3);
    for (int i = 8; i > 0; --i) CHECK(esp_rtos_spawn(LOW, i), 0);
    for (int i = 0; i < 8192; ++i) {
        int id = 1 + i % 8;
        CHECK(esp_rtos_next(LOW, (uint32_t)i), id);
        CHECK(esp_rtos_yield(LOW, id), 0);
    }
    CHECK(esp_rtos_exit(HIGH, 3), 0);
    CHECK(esp_rtos_next(HIGH, 21), 0);
    for (int i = 1; i <= 8; ++i) {
        CHECK(esp_rtos_next(LOW, 8192), i);
        CHECK(esp_rtos_sleep(LOW, i, 8192, 10), 0);
    }
    CHECK(esp_rtos_next(LOW, 8201), 0);
    for (int i = 1; i <= 8; ++i) {
        CHECK(esp_rtos_next(LOW, 8202), i);
        CHECK(esp_rtos_exit(LOW, i), 0);
    }
}

int main(void)
{
    memset(words, 0xa5, sizeof words);
    invalid();
    lifecycle();
    clock_wrap();
    fairness();
    puts("esp-rtos dispatch, isolation, sleep, cancellation and tick wrap passed");
}
