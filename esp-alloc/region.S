/* Optional CPU0 arena. esp-rt/esp32s3/ram.ld checks BSS against the stack.
 * Section GC drops both the function and the storage if there is no caller. */
    .section .bss.esp_alloc,"aw",@nobits
    .balign 16
.Larena:
    .space 4096
    .section .text.esp_alloc_region,"ax",@progbits
    .balign 4
    .global esp_alloc_region
    .type esp_alloc_region,@function
esp_alloc_region:
    entry a1, 32
    movi a2, .Larena
    retw.n
    .size esp_alloc_region, .-esp_alloc_region
    .section .note.GNU-stack,"",@progbits
