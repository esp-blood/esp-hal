/* The linker must reject each retained section independently. */
.global bad
#if defined(BAD_TLS)
.section .tbss.bad,"awT",@nobits
bad: .space 4
#elif defined(BAD_STACK)
.section .bss.bad,"aw",@nobits
bad: .space 131072
#elif defined(BAD_ALIEN)
.section .alien,"a",@progbits
bad: .long 1
#elif defined(BAD_CTORS)
.section .init_array,"aw",@init_array
bad: .long 0
#else
#error "select a rejection case"
#endif
.section .note.GNU-stack,"",@progbits
