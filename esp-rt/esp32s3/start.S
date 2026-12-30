/*
 * ESP32-S3 CPU0, Xtensa LX7 windowed ABI. References under ESP-IDF v6.0.2
 * components/xtensa: esp32s3/include/xtensa/config/{core-isa,specreg}.h
 * define the vector offsets and PC registers. xtensa_vectors.S and
 * include/xt_instr_macros.h describe the windowed ABI save areas.
 */
#ifndef __XTENSA_WINDOWED_ABI__
#error "ESP32-S3 startup requires the Xtensa windowed ABI"
#endif

.section .vectors,"ax",@progbits
.global __vectors
__vectors:
    .begin no-transform
    // A window saves a0..a3 just below its callee's SP. The other registers
    // go below the parent SP already saved at this window's SP minus 12.
    .macro extras op, count
    .if \count > 4
        l32e a3, a1, -12
        .irp r,4,5,6,7,8,9,10,11
            .if \r < \count
                \op a\r, a3, 4*(\r - \count - 4)
            .endif
        .endr
    .endif
    .endm

    .macro window offset, count, nextsp
    .org \offset
__overflow\count:
    s32e a0, \nextsp, -16
    s32e a1, \nextsp, -12
    s32e a2, \nextsp, -8
    s32e a3, \nextsp, -4
    extras s32e, \count
    rfwo

    .org \offset + 0x40
__underflow\count:
    l32e a0, \nextsp, -16
    l32e a1, \nextsp, -12
    l32e a2, \nextsp, -8
    extras l32e, \count
    l32e a3, \nextsp, -4
    rfwu
    .endm

    window 0x000,  4, a5
    window 0x080,  8, a9
    window 0x100, 12, a13

    // Fatal, including interrupts. Preserve the vector offset and fault PC
    // for a debugger without assuming a working stack or console.
    .macro fatal offset, pc
    .org \offset
__vector_\offset:
    movi a2, \offset
    rsr a3, \pc
    j __rt_fault
    .endm
    fatal 0x180, epc2
    fatal 0x1c0, epc3
    fatal 0x200, epc4
    fatal 0x240, epc5
    fatal 0x280, epc6
    fatal 0x2c0, epc7
    fatal 0x300, epc1
    fatal 0x340, epc1
    fatal 0x3c0, depc
    .org 0x400
    .end no-transform

.section .data.rt,"aw",@progbits
.balign 4
.global __rt_state, __rt_pc
__rt_state: .long 0x424c4f44
__rt_pc:    .long 0

.section .bss.rt,"aw",@nobits
.balign 4
.global __rt_result
__rt_result: .space 4

.section .text.start,"ax",@progbits
.balign 4
.global _start
.type _start,@function
_start:
    // The ROM can leave live windows. Mask interrupts and clear WOE before
    // replacing the whole register-window context. See xtensa/corebits.h.
    movi a2, 15
    wsr.ps a2
    rsync
    movi a2, 0
    wsr.intenable a2
    wsr.lcount a2
    wsr.windowbase a2
    rsync
    movi a2, 1
    wsr.windowstart a2
    rsync
    movi a0, 0
    movi a2, __vectors
    wsr.vecbase a2
    isync

    // ESP32-S3 erratum 572. Disable the loop buffer only. ESP-IDF v6.0.2
    // xtensa/esp32s3/include/xtensa/config/core.h and xtensa/corebits.h.
    rsr.memctl a2
    movi a3, -2
    and a2, a2, a3
    wsr.memctl a2
    isync

    // Seed the synthetic caller frame for a spill of the root window.
    // SET_STACK in ESP-IDF v6.0.2 xtensa/include/xt_instr_macros.h.
    movi a3, __stack_top
    addi a1, a3, -48
    addi a2, a1, -12
    s32i a3, a2, 0

    // ESP-IDF v6.0.2 bootloader_support/src/{esp32s3/bootloader_esp32s3,
    // bootloader_init}.c. Watchdog keys, masks and register addresses from
    // soc/esp32s3/register/soc/{reg_base,rtc_cntl_reg,timer_group_reg}.h
    // and esp_hal_wdt/esp32s3/include/hal/{mwdt,rwdt}_ll.h.
    .macro boot_wdt base, lock, reg, key, op, mask
    movi a2, \base
    movi a3, \key
    movi a4, \mask
    s32i a3, a2, \lock
    memw
    l32i a3, a2, \reg
    \op a3, a3, a4
    memw
    s32i a3, a2, \reg
    memw
    s32i a0, a2, \lock
    memw
    .endm
    // Enable SWD auto-feed. Clear only the RWDT and MWDT0 flashboot bits.
    boot_wdt 0x60008000, 0xb8, 0xb4, 0x8f1d312a, or,  0x80000000
    boot_wdt 0x60008000, 0xb0, 0x98, 0x50d83aa1, and, 0xffffefff
    boot_wdt 0x6001f000, 0x64, 0x48, 0x50d83aa1, and, 0xffffbfff

    // Check the ROM-loaded data word and force one nonzero BSS word to
    // make failure of the fill observable even on a zeroed emulator.
    movi a5, __rt_state
    l32i a6, a5, 0
    movi a7, 0x424c4f44
    bne a6, a7, __fail_ram
    movi a4, __rt_result
    s32i a7, a4, 0
    memw
    movi a2, __bss_start
    movi a3, __bss_end
    bgeu a2, a3, .Lready
.Lzero:
    s32i a0, a2, 0
    addi a2, a2, 4
    bltu a2, a3, .Lzero
.Lready:
    memw
    l32i a6, a4, 0
    bnez a6, __fail_ram
    // PS.WOE | PS.UM, INTENABLE remains zero. Debug traps stay observable.
    movi a2, 0x40020
    wsr.ps a2
    rsync
    movi a3, 1
    s32i a3, a5, 0
    memw
    call8 blood_main
    movi a2, __rt_state
    bnez a10, __bad_return
    movi a3, 2
    s32i a3, a2, 0
    memw
.global __returned
__returned:
    j __returned

__bad_return:
    movi a4, __rt_result
    s32i a10, a4, 0
    movi a3, 3
    s32i a3, a2, 0
    memw
.global __failed
__failed:
    j __failed

__fail_ram:
    movi a3, 4
    s32i a3, a5, 0
    memw
.global __bad_ram
__bad_ram:
    j __bad_ram
.size _start, .-_start

.global __rt_fault
__rt_fault:
    // Leave the interrupted return address and SP visible to a debugger.
    // ESP-IDF v6.0.2 xtensa/xtensa_vectors.S preserves a0 in EXCSAVE_1.
    // This terminal handler never resumes and cannot unwind nested faults.
    wsr.excsave1 a0
    rsync
    movi a0, __rt_state
    s32i a3, a0, 4
    s32i a2, a0, 0
    memw
    rsr.excsave1 a0
.global __faulted
__faulted:
    j __faulted

.section .note.GNU-stack,"",@progbits
