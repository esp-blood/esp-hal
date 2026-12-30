/* ESP-IDF v6.0.2 components/xtensa/esp32s3/include/xtensa/config/core-isa.h
 * gives 64 physical address registers. Twenty nested calls exhaust them
 * for every window size. See components/xtensa/xtensa_vectors.S for the
 * window save areas. Each frame reserves 64 bytes including its canary. */
    .text
    .macro probe width, arg
    .p2align 2
.Lprobe\width:
    entry a1, 64
    beqz a2, .Lpass\width
    s32i a2, a1, 0
    .irp r,3,4,5,6,7,8,9,10,11
        .if \r < \width
            addi a\r, a2, \r
        .endif
    .endr
    addi \arg, a2, -1
    call\width .Lprobe\width
    bnez \arg, .Lfail\width
    l32i a12, a1, 0
    bne a2, a12, .Lfail\width
    .irp r,3,4,5,6,7,8,9,10,11
        .if \r < \width
            addi a12, a2, \r
            bne a\r, a12, .Lfail\width
        .endif
    .endr
.Lpass\width:
    movi a2, 0
    retw
.Lfail\width:
    movi a2, \width
    retw
    .endm
    probe 4, a6
    probe 8, a10
    probe 12, a14

    /* Only the diagnostic ELF links with --wrap=blood_main. The real Blood
     * application prints its UART marker after all three probes return. */
    .p2align 2
    .global __wrap_blood_main
    .type __wrap_blood_main, @function
__wrap_blood_main:
    entry a1, 64
    .irp width,4,8,12
        movi a10, 20
        call8 .Lprobe\width
        bnez a10, .Ldone
    .endr
    call8 __real_blood_main
.Ldone:
    mov a2, a10
    retw
    .size __wrap_blood_main, .-__wrap_blood_main
    .section .note.GNU-stack, "", @progbits
