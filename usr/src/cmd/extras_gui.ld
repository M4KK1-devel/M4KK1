/* M4KK1 4P1 - extras_gui.ld
 * Extras Suite loads at 0x1880000 in the rolling window (private page table).
 */

ENTRY(_start)

SECTIONS
{
    . = 0x1880000;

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
