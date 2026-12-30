/* ESP-IDF v6.0.2 components/esp_system/ld/esp32s3/memory.ld.in and
   bootloader/subproject/main/ld/esp32s3/bootloader.memory.ld.in.
   IRAM and DRAM alias the same internal SRAM at an offset of 0x6f0000.
   Split off two 128 KiB budgets after the maximum instruction cache and
   end before the ROM download buffers at DRAM 0x3fcd7e00. */
ENTRY(_start)
MEMORY {
    iram (rx) : ORIGIN = 0x40378000, LENGTH = 128K
    dram (rw) : ORIGIN = 0x3fca8000, LENGTH = 128K
}
ASSERT(ORIGIN(iram) + LENGTH(iram) - 0x6f0000 <= ORIGIN(dram), "overlapping SRAM aliases")
ASSERT(ORIGIN(dram) + LENGTH(dram) <= 0x3fcd7e00, "ROM download buffer overlap")

PHDRS {
    code PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}

SECTIONS {
    .text : {
        KEEP(*(.vectors))
        __vectors_end = .;
        *(.literal .literal.* .text .text.*)
        . = ALIGN(4);
    } > iram :code
    ASSERT(__vectors == ORIGIN(iram) && __vectors_end - __vectors == 0x400, "invalid vectors")

    .data : {
        KEEP(*(.data.rt))
        *(.data .data.* .sdata .sdata.* .rodata .rodata.* .srodata .srodata.*)
        . = ALIGN(4);
    } > dram :data

    .bss (NOLOAD) : {
        __bss_start = .;
        *(.bss .bss.* .sbss .sbss.* COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } > dram :data

    __stack_top = ORIGIN(dram) + LENGTH(dram);
    __stack_bottom = __stack_top - 16K;
    ASSERT(__bss_end <= __stack_bottom, "data overlaps CPU0 stack")

    .unsupported : {
        *(.tbss .tbss.* .tdata .tdata.*)
        KEEP(*(.init_array* .preinit_array* .fini_array* .ctors* .dtors*))
    } > dram :data
    .unexpected : { INPUT_SECTION_FLAGS(SHF_ALLOC) *(*) } > dram :data
    ASSERT(SIZEOF(.unexpected) == 0, "unexpected loadable section")
    ASSERT(SIZEOF(.unsupported) == 0, "startup does not support TLS or constructors")
}
