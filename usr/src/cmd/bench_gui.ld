/* M4KK1 4P1 - bench_gui.ld
 * Bench loads at 0x1A00000 in the rolling window (private page table).
 */

ENTRY(_start)

SECTIONS
{
    . = 0x1A00000;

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
