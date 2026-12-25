MEMORY
{
    MODULE_RAM (rx) : ORIGIN = 0x03076800, LENGTH = 0x3800
    MODULE_ZEROED (rw) : ORIGIN = 0x03076800, LENGTH = 0x3800
}

SECTIONS
{
    .overlay :
    {
        LONG(0) LONG(0) LONG(0) LONG(0)
        module_entry = .;
        KEEP(*(.rodata.EXTENSION2_MODULE_ENTRY))
        module_entry_end = .;
        *(SORT_BY_ALIGNMENT(.text) SORT_BY_ALIGNMENT(.text.*))
        KEEP(*(.debug_seam .debug_seam.*))
        *(SORT_BY_ALIGNMENT(.rodata) SORT_BY_ALIGNMENT(.rodata.*))
        KEEP(*(.debug_seam_ro .debug_seam_ro.*))
        . = ALIGN(4);
    } > MODULE_RAM

    .data : { *(.data .data.*) } > MODULE_RAM

    .bss ADDR(.overlay) + SIZEOF(.overlay) (NOLOAD) :
    {
        *(.bss .bss.* COMMON)
        . = ALIGN(4);
    } > MODULE_ZEROED

    .comment 0 : { *(.comment) }
    .ARM.attributes 0 : { *(.ARM.attributes) }

    /DISCARD/ :
    {
        *(.ARM.exidx*)
        *(.ARM.extab*)
    }
}

ASSERT(ADDR(.overlay) == 0x03076800, "a module must start at 0x03076800")
ASSERT(module_entry == 0x03076810, "the entry table must follow the 16-byte header")
ASSERT(module_entry_end - module_entry >= 8, "the second extension module needs its entry table EXTENSION2_MODULE_ENTRY")
ASSERT(SIZEOF(.data) == 0, "a module may not hold initialised data: make it const")
ASSERT(ADDR(.bss) >= ADDR(.overlay) + SIZEOF(.overlay), "a module's .bss must follow its code")

ASSERT(SIZEOF(.bss) == 0, "the second extension module must keep all state in the main program")
