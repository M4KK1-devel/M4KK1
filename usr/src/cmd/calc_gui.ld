/* M4KK1 4P1 - calc_gui.ld
Calculator loads at 0x1700000 in the rolling window (8..32 MiB): address spaces
 * are private page tables (passby), so neither its old 0xE80000 slot
 * (pcc mutex zone) nor the GUI-app passthrough window is needed.
 */

ENTRY(_start)

SECTIONS
{
    . = 0x1700000;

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
