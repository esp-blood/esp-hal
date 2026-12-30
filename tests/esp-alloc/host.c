#ifdef NDEBUG
#error Allocation tests require assertions
#endif

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "esp_alloc.h"

// SDK esp-rt/esp32s3/ram.ld. Exercise both edges of the data interval.
// These addresses belong to a host array, not a board allocation.
enum { LOW = 0x3fca8000, HIGH = 0x3fcc4000, SIZE = 4096, BASE = LOW + 0x1000 };
static uint32_t ram[(HIGH - LOW) / 4];
static uint32_t lo, hi, writes;

static uint32_t *word(uint32_t address)
{
    assert(address >= lo && address < hi && !(address & 3u));
    return &ram[(address - LOW) / 4];
}

uint32_t esp_blood_load32(uint32_t address)
{
    return *word(address);
}

void esp_blood_store32(uint32_t address, uint32_t value)
{
    ++writes;
    *word(address) = value;
}

static void initialize(uint32_t base, uint32_t size)
{
    lo = base;
    hi = base + size;
    memset(word(base), 0xa5, size);
    assert(esp_alloc_init(base, size) == 0);
}

static void boundaries(void)
{
    const uint32_t invalid[] = {0, LOW - 16, LOW + 4, HIGH - 32, HIGH, UINT32_MAX};
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        assert(esp_alloc_init(invalid[i], SIZE) < 0);
        assert(!esp_alloc_take(invalid[i], 1, 16));
        assert(esp_alloc_release(invalid[i], BASE) < 0);
    }
    const uint32_t bad_sizes[] = {0, 32, SIZE - 1, 0x80000000, UINT32_MAX};
    for (size_t i = 0; i < sizeof bad_sizes / sizeof *bad_sizes; ++i)
        assert(esp_alloc_init(BASE, bad_sizes[i]) < 0);
    assert(esp_alloc_init(HIGH - 48, 64) < 0);
    initialize(HIGH - 48, 48);
    uint32_t p = esp_alloc_take(lo, 16, 16);
    assert(p == HIGH - 16 && !esp_alloc_take(lo, 1, 1));
    assert(!esp_alloc_release(lo, p));
    initialize(LOW, HIGH - LOW);
    p = esp_alloc_take(lo, 65537, 4096);
    assert(p && !(p & 4095u) && p + 65537 <= HIGH);
    assert(!esp_alloc_release(lo, p));

    initialize(BASE, SIZE);
    uint32_t before = writes;
    assert(!esp_alloc_take(BASE, 0, 1));
    assert(!esp_alloc_take(BASE, UINT32_MAX, 1));
    assert(!esp_alloc_take(BASE, SIZE, 16));
    assert(!esp_alloc_take(BASE, 32, 0));
    assert(!esp_alloc_take(BASE, 32, 3));
    assert(!esp_alloc_take(BASE, 32, 8192));
    assert(!esp_alloc_take(BASE, 32, 0x80000000u));
    assert(esp_alloc_release(BASE, 0) < 0);
    assert(writes == before);
}

static void corruption(void)
{
    initialize(BASE, SIZE);
    uint32_t p = esp_alloc_take(BASE, 321, 16);
    assert(p > BASE && p < BASE + SIZE / 2);
    for (uint32_t address = BASE; address < p; address += 4) {
        for (unsigned bit = 0; bit < 32; ++bit) {
            uint32_t before = writes;
            *word(address) ^= 1u << bit;
            assert(!esp_alloc_take(BASE, 32, 16));
            assert(esp_alloc_release(BASE, p) < 0);
            assert(writes == before);
            *word(address) ^= 1u << bit;
        }
    }
    assert(!esp_alloc_release(BASE, p));

    // Consistent inverses still cannot make a reserved state, an orphan
    // continuation or any occupied padding slot into a valid allocation.
    const uint32_t words[] = {3u, 2u, 1u << 30};
    const uint32_t offsets[] = {16u, 16u, 136u};
    for (unsigned i = 0; i < 3; ++i) {
        initialize(BASE, SIZE);
        uint32_t before = writes;
        *word(BASE + offsets[i]) = words[i];
        *word(BASE + offsets[i] + 4) = ~words[i];
        assert(!esp_alloc_take(BASE, 1, 16));
        assert(writes == before);
    }
}

static uint32_t seed = 5137;
static uint32_t random_word(void)
{
    seed = seed * 1664525u + 1013904223u;
    return seed >> 8;
}

// Independent byte-level first-fit oracle and payload sentinels.
static void stress(void)
{
    initialize(BASE, SIZE);
    uint32_t first = esp_alloc_take(BASE, 1, 1);
    assert(first > BASE && first < hi && first % 16 == 0);
    assert(!esp_alloc_release(BASE, first));
    uint32_t payload = hi - first;
    assert(esp_alloc_take(BASE, payload, 16) == first);
    uint32_t before = writes;
    assert(!esp_alloc_take(BASE, 1, 16));
    assert(esp_alloc_release(BASE, first + 1) < 0);
    assert(esp_alloc_release(BASE, first + 16) < 0);
    assert(esp_alloc_release(BASE, first - 16) < 0);
    assert(esp_alloc_release(BASE, hi) < 0);
    assert(esp_alloc_release(BASE, UINT32_MAX) < 0);
    assert(writes == before);
    assert(!esp_alloc_release(BASE, first));
    assert(esp_alloc_release(BASE, first) < 0);

    uint32_t starts[64] = {0}, sizes[64] = {0};
    uint8_t used[SIZE] = {0};
    for (size_t step = 0; step < 10000; ++step) {
        unsigned k = random_word() % 64;
        if (starts[k]) {
            uint8_t *data = (uint8_t *)word(starts[k]);
            for (unsigned j = 0; j < sizes[k]; ++j) assert(data[j] == k + 1);
            assert(!esp_alloc_release(BASE, starts[k]));
            memset(used + (starts[k] - BASE), 0, sizes[k]);
            starts[k] = 0;
        } else {
            uint32_t n = random_word() % 513 + 1, align = 1u << (random_word() % 13);
            uint32_t expected = 0;
            for (uint32_t p = first; p + n <= hi; p += 16) {
                if (p % align) continue;
                unsigned j = 0;
                while (j < n && !used[p - BASE + j]) ++j;
                if (j == n) { expected = p; break; }
            }
            uint32_t p = esp_alloc_take(BASE, n, align);
            assert(p == expected);
            if (!p) continue;
            starts[k] = p;
            sizes[k] = n;
            memset(used + (p - BASE), 1, n);
            memset(word(p), (int)k + 1, n);
        }
    }
    for (unsigned k = 0; k < 64; ++k)
        if (starts[k]) assert(!esp_alloc_release(BASE, starts[k]));
    assert(esp_alloc_take(BASE, payload, 16) == first);
}

int main(void)
{
    boundaries();
    corruption();
    stress();
    puts("esp-alloc bounds, corruption, alignment and 10000 operations passed");
}
