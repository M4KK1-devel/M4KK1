/* M4KK1 4P1 - info_gui.ld
info loads at 0x1C80000, inside the rolling window (8..32 MiB) and below
 * the fixed user stack (0x1EF0000..0x1F00000) it must not overlap.
 */

ENTRY(_start)

SECTIONS
{
    . = 0x1C80000;

    .text : {
        *(.text*)
        *(.rodata*)
    }

    .data : {
        *(.data*)
    }

    .bss : {
        __bss_start = .;
        *(COMMON)
        *(.bss*)
        __bss_end = .;
    }

    /DISCARD/ : {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
        *(.rel*)
        *(.symtab)
        *(.strtab)
    }
}
