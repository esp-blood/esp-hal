#!/bin/bash
# Run each fake in its own process. Only the target builds link actual MMIO.
set -euo pipefail
if [[ $# != 1 || ( $1 != host && $1 != esp32s3 && $1 != native ) ]]; then
    echo "usage: $0 host|esp32s3|native" >&2
    exit 2
fi
root=$(cd "$(dirname "$0")/.." && pwd)
src=$root/esp-hal/esp32s3
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
check_hal_host() {
    ESP=${ESP:-esp}
    compiler=${ESP_BLOOD_CACHE:-$HOME/Library/Caches/esp-blood-dev}/blood-host/blood
    export BLOOD_OFFLINE=1 BLOOD_CACHE_DIR="$tmp/cache" BLOOD_STD_STORE="${compiler%/*}/std-store"
    unset BLOOD_CC BLOOD_LLVM_BIN BLOOD_CPU BLOOD_DB
    "$root/tools/build-library.sh" host esp32s3_hal "$src" regular
    "$ESP" abi test-stage "$root" "$tmp"
    "$root/tools/build-library.sh" host esp32s3_hal staged bare

    # Link the same independent caller against both archives. Its prefixed
    # runtime leaves blood_last_trap_code bound to the library under test.
    cp -R "$root/tests/hal/host" caller
    (cd caller && "$compiler" build --db "$tmp/db" --emit staticlib --rt-prefix caller \
        --emit-header caller.h -o caller.a hal_probe)
    "$ESP" abi imports "$tmp/caller" "$tmp/regular/esp32s3_hal.h" > regular/imports
    "$ESP" abi imports "$tmp/caller" "$tmp/native.h" > bare/imports
    diff -u regular/imports bare/imports
    # Root the full public surface, even the entries outside this ABI probe.
    local roots=()
    for op in "${exports[@]}"; do
        roots+=("-Wl,-u,_esp32s3_$op")
    done
    for profile in regular bare; do
        echo "Checking $profile HAL ABI and register callbacks"
        cc -Wl,-e,_probe_main,-u,_probe_main "${roots[@]}" caller/caller.a \
            "$profile/libesp32s3_hal.a" -o "$profile/host"
        "$profile/host" > "$profile/events"
        diff -u - "$profile/events" <<'EXPECTED'
GPIO_IN1
GPIO_OUT_W1TS
TIMG1_T1LO
ok
EXPECTED
    done

    # Suite-local names can overlap. Stage the real drivers and one independent
    # register model per package, retaining the original host process isolation.
    for suite in gpio gpio_init gates matrix timer i2c i2c0 spi spi_dma qspi uart pwm dma adc i2s i2s_level rmt psram psram_map; do
        echo "Testing $suite with simulated registers"
        tests=("$root/tests/hal/$suite.blood")
        case $suite in
            gpio|gpio_init|gates|matrix|timer|i2c0|spi|qspi|uart)
                tests+=("$root/tests/hal/support/trace.blood") ;;
        esac
        "$ESP" stage "$src" "$tmp/$suite" --tests "${tests[@]}"
        (cd "$suite" && "$compiler" test --db "$tmp/$suite-db" --no-color)
    done
}

lib=libesp32s3_hal.a
# Every advertised driver must be present, even if the linker drops unused sections.
exports=(
    gpio_input gpio_output gpio_read gpio_write
    timer_start timer_capture timer_low timer_high timer_elapsed timer_stop
    i2c_enable i2c_route i2c_route_claimed i2c_init i2c_read_reg i2c_write_reg
    i2c_read_raw i2c_read_burst i2c_read_byte i2c_write_begin i2c_write_push i2c_write_commit
    spi_enable spi_route spi_init spi_transfer
    spi_prepare spi_stage spi_exchange spi_result
    uart_init uart_write uart_flush uart_read
    pwm_start pwm_route pwm_duty pwm_stop
    dma_enable dma_copy
    spi_dma_transfer
    rmt_init rmt_route rmt_send rmt_stage rmt_stop
    qspi_init qspi_init_mode qspi_prepare qspi_repeat16 qspi_route qspi_send qspi_stage
    pwm_channel_duty pwm_channel_route pwm_channel_start pwm_channel_stop
    i2s_init i2s_route i2s_write i2s_level
    psram_mode psram_probe psram_read psram_write psram_map
    i2c0_enable i2c0_init i2c0_read_reg i2c0_route i2c0_write_reg
    gpio_claim_input gpio_claim_output
    adc_init adc_pad adc_read
)
if [[ $1 == host ]]; then
    check_hal_host
    exit 0
elif [[ $1 == native ]]; then
    "$root/tools/build-hal.sh" esp32s3 "$tmp" --native
else
    "$root/tools/build-hal.sh" esp32s3 "$tmp"
fi
roots=()
for op in "${exports[@]}"; do
    grep -Eq "^extern (u?int32_t) esp32s3_$op\\(" esp32s3_hal.h
    roots+=("-Wl,-u,esp32s3_$op")
done
xtensa-esp32s3-elf-gcc -nostdlib -r -Wl,--gc-sections "${roots[@]}" "$lib" -o hal.o
xtensa-esp-elf-readelf -h hal.o > header
grep -q 'Machine:.*Xtensa' header
grep -q 'Data:.*little endian' header
xtensa-esp-elf-nm -g --defined-only hal.o > symbols
for op in "${exports[@]}"; do
    grep -q " T esp32s3_$op$" symbols
done
grep -q ' T esp_blood_load32$' symbols
grep -q ' T esp_blood_store32$' symbols

check_freestanding_link() {
    xtensa-esp-elf-nm -u "$1" > imports
    test ! -s imports
    xtensa-esp-elf-readelf -lW "$1" > segments
    xtensa-esp-elf-objdump -d "$1" > asm
    if grep -Eq '^[[:space:]]*TLS[[:space:]]' segments || grep -qi threadptr asm; then
        echo "$1 unexpectedly accesses thread-local storage" >&2
        exit 1
    fi
    xtensa-esp-elf-size "$1"
}

if [[ $1 == native ]]; then
    # Static link probes only. Neither ELF has a boot routine or board map.
    xtensa-esp32s3-elf-gcc -nostdlib -Wl,-e,esp32s3_gpio_read "${roots[@]}" "$lib" -o hal.elf
    check_freestanding_link hal.elf

    # Root only the Blood caller. Its references must pull in the HAL and MMIO.
    "$root/tools/build-library.sh" esp32s3 probe "$root/tests/hal/client" "$PWD/client"
    xtensa-esp32s3-elf-gcc -nostdlib -Wl,--gc-sections,-e,probe_level,-u,probe_level \
        client/libprobe.a "$lib" -o client.elf
    xtensa-esp-elf-nm -g --defined-only client.elf > client.symbols
    for symbol in probe_level esp32s3_gpio_read esp_blood_load32; do
        grep -q " T $symbol$" client.symbols
    done
    if grep -q ' probe_anchor$' client.symbols; then
        echo "Temporary Blood anchor remained in client ELF" >&2
        exit 1
    fi
    check_freestanding_link client.elf
else
    # Omit symbol-table entries left behind by GC without live relocations.
    xtensa-esp-elf-objcopy --strip-unneeded hal.o live.o
    xtensa-esp-elf-size -A live.o | grep -E '^[.]t(bss|data)'
    xtensa-esp-elf-nm -u live.o | awk '{print $NF}' > imports
    if grep -Ev '^(__atomic_store_8|_exit|free|heap_caps_get_allocated_size|malloc|memalign|memcpy|memset|posix_memalign|strlen)$' imports; then
        echo "Unexpected HAL dependency" >&2
        exit 1
    fi
    echo "Runtime imports: $(paste -sd ' ' imports)"
fi
# ESP-IDF v6.0.2 components/soc/esp32s3/register/soc/{gpio_reg,reg_base}.h.
# Check both input and all four atomic output addresses in the compiled HAL.
xtensa-esp-elf-objdump -dr libesp32s3_hal.a > driver
for suffix in 08 0c 14 18 3c 40; do
    grep -Eq "[[:space:]]600040$suffix[[:space:]]" driver
done
grep -Eq 'R_XTENSA_32[[:space:]]+esp_blood_load32$' driver
grep -Eq 'R_XTENSA_32[[:space:]]+esp_blood_store32$' driver

# Each primitive issues exactly one ordered access, no read-modify-write.
xtensa-esp-elf-ar p libesp32s3_hal.a mmio.o > mmio.o
xtensa-esp-elf-objdump -d mmio.o | awk '
    /<esp_blood_/ {print $2}
    $1 ~ /^[0-9a-f]+:$/ {print $3 (NF > 3 ? " " $4 $5 $6 : "")}
' > instructions
diff -u - instructions <<'EXPECTED'
<esp_blood_load32>:
entry a1,32
memw
l32i.n a2,a2,0
retw.n
<esp_blood_store32>:
entry a1,32
memw
s32i.n a3,a2,0
retw.n
EXPECTED
echo "ESP32-S3 HAL exports, GPIO register literals, MMIO and link checks passed"
