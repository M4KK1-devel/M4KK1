/* M4KK1 4P1 - diff_gui.ld
 * Diff GUI loads at 0x1A80000 in the rolling window (private page table).
 */

ENTRY(_start)

SECTIONS
{
    . = 0x1A80000;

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
