/* Minimal windowed application for the linker and terminal startup paths. */
.section .text.blood_main,"ax",@progbits
.balign 4
.global blood_main, probe_site
blood_main:
    entry a1, 32
probe_site:
#if defined(FAIL)
    movi a2, -13
#elif defined(TRAP)
    break 1, 15
#else
    movi a2, 0
#endif
    retw.n

/* Only the layout test roots this unaligned allocation. */
.section .bss.fixture,"aw",@nobits
.global scratch
scratch:
    .space 7
.section .note.GNU-stack,"",@progbits
