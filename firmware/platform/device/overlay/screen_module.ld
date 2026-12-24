MEMORY
{
    MODULE_RAM (rx) : ORIGIN = DEFINED(radio_bytes) ? 0x03048000 - radio_bytes : 0x03084400,
                      LENGTH = DEFINED(radio_bytes) ? radio_bytes : 0xAC00
    MODULE_ZEROED (rw) : ORIGIN = ORIGIN(MODULE_RAM), LENGTH = LENGTH(MODULE_RAM)
}

SECTIONS
{
    .overlay :
    {
        LONG(0) LONG(0) LONG(0) LONG(0)
        module_entry = .;
        KEEP(*(.rodata.*_MODULE_ENTRY))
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

ASSERT(ADDR(.overlay) == ORIGIN(MODULE_RAM), "a module must start at its slot")
ASSERT(module_entry == ORIGIN(MODULE_RAM) + 16, "the entry table must follow the 16-byte header")
ASSERT(module_entry_end - module_entry >= 8, "a module needs one entry table named <NAME>_MODULE_ENTRY")
ASSERT(SIZEOF(.data) == 0, "a module may not hold initialised data: make it const")
ASSERT(ADDR(.bss) >= ADDR(.overlay) + SIZEOF(.overlay), "a module's .bss must follow its code")
