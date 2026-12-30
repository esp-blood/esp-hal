// mutatrum/blood@8521d2d compiler/resolve/names.blood restricts volatile
// intrinsics to trusted code. These leaves match the windowed ABI and
// word access ordering of xtensa-esp32s3-elf-gcc 15.2.0 volatile uint32_t.
#if !defined(__XTENSA_WINDOWED_ABI__) || !defined(__XTENSA_EL__)
#error "ESP32-S3 MMIO requires the little-endian windowed Xtensa ABI"
#endif
    .text
    .align 4
    .global esp_blood_load32
    .type esp_blood_load32, @function
esp_blood_load32:
    entry sp, 32
    memw
    l32i.n a2, a2, 0
    retw.n
    .size esp_blood_load32, .-esp_blood_load32

    .align 4
    .global esp_blood_store32
    .type esp_blood_store32, @function
esp_blood_store32:
    entry sp, 32
    memw
    s32i.n a3, a2, 0
    retw.n
    .size esp_blood_store32, .-esp_blood_store32
    .section .note.GNU-stack,"",@progbits
