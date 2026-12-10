ENTRY(core1_reset)

MEMORY
{
    CORE1_CODE (rx) : ORIGIN = 0x00000000, LENGTH = 0x20000
    CORE1_WORK (rw) : ORIGIN = 0x01045000, LENGTH = 0x1B000
    CORE1_DATA (rw) : ORIGIN = 0x01021000, LENGTH = 0xC000
}

SECTIONS
{
    .text :
    {
        KEEP(*(.core1_vectors))
        *(.text .text.*)
        *(.rodata .rodata.*)
        *(.data .data.*)
        . = ALIGN(4);
    } > CORE1_CODE

    .code_ram 0x01000000 + ALIGN(SIZEOF(.text), 16) (NOLOAD) : { *(.wma_code_ram) }

    .bss (NOLOAD) :
    {
        core1_bss_start = .;
        *(.bss .bss.*)
        . = ALIGN(4);
        core1_bss_end = .;
    } > CORE1_DATA

    .workspace (NOLOAD) : { *(.wma) } > CORE1_WORK

    .comment 0 : { *(.comment) }
    .ARM.attributes 0 : { *(.ARM.attributes) }

    /DISCARD/ :
    {
        *(.ARM.exidx*)
        *(.ARM.extab*)
    }
}

ASSERT(ADDR(.text) == 0, "core 1 code must start at its address 0")
ASSERT(core1_bss_end <= 0x0102B000, "the WMA program needs 12 KB of stack below 0x0102E000")
ASSERT(ADDR(.code_ram) + SIZEOF(.code_ram) <= 0x01020000, "the WMA buffers must fit in core 1 code RAM after the program")
