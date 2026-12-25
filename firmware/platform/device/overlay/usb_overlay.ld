ENTRY(USB_OVERLAY_ENTRY)

MEMORY
{
    USB_IMAGE (rx) : ORIGIN = 0x0307A000, LENGTH = 0x10000
    HIGH_RAM (rw) : ORIGIN = 0x0307A000, LENGTH = 0x18000
}

SECTIONS
{
    .overlay :
    {
        LONG(0) LONG(0) LONG(0) LONG(0)
        KEEP(*(.rodata.USB_OVERLAY_ENTRY))
        *(SORT_BY_ALIGNMENT(.text) SORT_BY_ALIGNMENT(.text.*))
        KEEP(*(.debug_seam .debug_seam.*))
        *(SORT_BY_ALIGNMENT(.rodata) SORT_BY_ALIGNMENT(.rodata.*))
        KEEP(*(.debug_seam_ro .debug_seam_ro.*))
        . = ALIGN(4);
    } > USB_IMAGE

    .data : { *(.data .data.*) } > USB_IMAGE

    .bss ADDR(.overlay) + SIZEOF(.overlay) (NOLOAD) :
    {
        *(.bss .bss.* COMMON)
        . = ALIGN(4);
    } > HIGH_RAM

    .comment 0 : { *(.comment) }
    .ARM.attributes 0 : { *(.ARM.attributes) }

    /DISCARD/ :
    {
        *(.ARM.exidx*)
        *(.ARM.extab*)
    }
}

ASSERT(ADDR(.overlay) == 0x0307A000, "the overlay must start at 0x0307A000")
ASSERT(USB_OVERLAY_ENTRY == 0x0307A010, "the entry table must follow the 16-byte header")
ASSERT(SIZEOF(.data) == 0, "the overlay may not hold initialised data")
ASSERT(ADDR(.bss) >= ADDR(.overlay) + SIZEOF(.overlay), "the overlay's .bss must follow its code")
