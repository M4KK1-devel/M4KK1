/* M4KK1 4P1 - turing_gui.ld
 * Turing Web Browser loads at 0x1600000 in the private address space (passby).
 */

ENTRY(_start)

SECTIONS
{
    . = 0x1980000;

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
