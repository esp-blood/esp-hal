#ifdef NDEBUG
#error Console tests require assertions
#endif

#include <assert.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#include "esp_println.h"

static uint8_t output[64];
static size_t used, calls, drains, fail_at;
static int32_t budget;

static void begin(int32_t polls, size_t fail)
{
    used = calls = drains = 0;
    budget = polls;
    fail_at = fail;
}

int32_t esp32s3_uart_write(int32_t byte, int32_t polls)
{
    assert(polls == budget && byte >= 0 && byte <= 255 && drains == 0);
    assert(used < sizeof(output));
    if (++calls == fail_at) return -2;
    output[used++] = (uint8_t)byte;
    return 0;
}

int32_t esp32s3_uart_flush(int32_t polls)
{
    assert(polls == budget);
    ++drains;
    return ++calls == fail_at ? -2 : 0;
}

static void expect(const void *bytes, size_t length, size_t flushes)
{
    assert(blood_last_trap_code() == 0);
    assert(used == length && memcmp(output, bytes, length) == 0);
    assert(drains == flushes && calls == (fail_at ? fail_at : length + flushes));
}

static void number(int32_t value)
{
    char text[16];
    int length = snprintf(text, sizeof(text), "%" PRId32, value);
    assert(length > 0 && (size_t)length < sizeof(text));
    begin(65535, 0);
    assert(esp_println_decimal(value, budget) == 0);
    expect(text, (size_t)length, 0);
    length = snprintf(text, sizeof(text), "%08" PRIx32, (uint32_t)value);
    assert(length == 8);
    begin(1, 0);
    assert(esp_println_hex((uint32_t)value, budget) == 0);
    expect(text, 8, 0);
}

int main(void)
{
    number(INT32_MIN);
    number(INT32_MAX);
    number(0);
    for (int32_t n = 1; n <= 1000000000; n *= 10) {
        for (int offset = -1; offset <= 1; ++offset) {
            number(n + offset);
            number(-n - offset);
        }
        if (n == 1000000000) break;
    }
    for (int32_t n = INT16_MIN; n <= INT16_MAX; ++n) number(n);

    const uint8_t bytes[] = {0, 0x80, 0xfe, 0xff};
    for (int32_t count = 1; count <= 4; ++count) {
        begin(7, 0);
        assert(esp_println_word(0xfffe8000u, count, budget) == 0);
        expect(bytes, (size_t)count, 0);
    }

    begin(21, 0);
    assert(esp_println_word(0x3d636261u, 4, budget) == 0);
    assert(esp_println_decimal(INT32_MIN, budget) == 0);
    assert(esp_println_word(' ', 1, budget) == 0);
    assert(esp_println_hex(0xa0b1c2d3, budget) == 0);
    assert(esp_println_end(budget) == 0);
    const char line[] = "abc=-2147483648 a0b1c2d3\r\n";
    expect(line, sizeof(line) - 1, 1);

    const int32_t invalid[] = {INT32_MIN, -1, 0, 65536, INT32_MAX};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        begin(invalid[i], 0);
        assert(esp_println_word(0, 4, budget) == -1);
        assert(esp_println_decimal(-1, budget) == -1);
        assert(esp_println_hex(1, budget) == -1);
        assert(esp_println_end(budget) == -1);
        assert(esp_println_word(0, invalid[i], 1) == -1);
        expect("", 0, 0);
    }
    assert(esp_println_word(0, 5, 1) == -1);
    expect("", 0, 0);

    for (size_t i = 1; i <= 11; ++i) {
        begin(15, i);
        assert(esp_println_decimal(INT32_MIN, budget) == -2);
        expect("-2147483648", i - 1, 0);
        if (i <= 8) {
            begin(15, i);
            assert(esp_println_hex(0x1234abcd, budget) == -2);
            expect("1234abcd", i - 1, 0);
        }
        if (i <= 4) {
            begin(15, i);
            assert(esp_println_word(0xfffe8000u, 4, budget) == -2);
            expect(bytes, i - 1, 0);
        }
        if (i <= 3) {
            begin(15, i);
            assert(esp_println_end(budget) == -2);
            expect("\r\n", i - 1, i == 3);
        }
    }
    puts("esp-println UART bytes, decimal, hex, CRLF and first error passed");
    return 0;
}
