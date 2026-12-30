/* M4KK1 4P1 - wiretrap_gui.ld
 * Wiretrap loads at 0x19C0000 in the rolling window (private page table).
 */

ENTRY(_start)

SECTIONS
{
    . = 0x19C0000;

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
