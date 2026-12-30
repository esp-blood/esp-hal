    .text
    .balign 4
    .global blood_main
    .type blood_main, @function
blood_main:
    entry a1, 64
    movi a6, DEPTH
    call4 recurse
    retw
    .size blood_main, .-blood_main

    .balign 4
    .global recurse
    .type recurse, @function
recurse:
    entry a1, 48
    beqz a2, 1f
    addi a10, a2, -1
    call8 recurse
    retw
1:
    call12 leaf
    retw
    .size recurse, .-recurse

    .balign 4
    .global leaf
    .type leaf, @function
leaf:
    entry a1, 32
    break 1, 15
    retw
    .size leaf, .-leaf
    .section .note.GNU-stack,"",@progbits
