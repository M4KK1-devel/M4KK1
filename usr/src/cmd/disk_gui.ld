/* M4KK1 4P1 - disk_gui.ld
disk loads at 0x1500000 in the rolling window (8..32 MiB): address spaces are
 * private page tables (passby), so the old GUI-app passthrough window
 * is no longer needed and every image stays inside the rolling zone.
 */

ENTRY(_start)

SECTIONS
{
    . = 0x1500000;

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
