#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "roundtrip.h"

static int calls;
static int32_t observed;

int32_t sdk_echo(int32_t value)
{
    ++calls;
    observed = value;
    return ~value;
}

int main(void)
{
    const int32_t values[] = { INT32_MIN, -1, 0, 1, INT32_MAX };
    for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); ++i) {
        const int32_t result = roundtrip_echo(values[i]);
        assert(blood_last_trap_code() == 0);
        assert(calls == (int)i + 1 && observed == values[i]);
        assert(result == ~values[i]);
    }
    puts("Host C -> Blood -> C callback passed");
    return 0;
}
