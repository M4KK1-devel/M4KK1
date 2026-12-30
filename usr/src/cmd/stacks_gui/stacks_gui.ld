/* M4KK1 4P1 - stacks_gui.ld
 * stacks loads at 0x1900000 in the rolling window (8..32 MiB): address spaces
 * are private page tables (passby), so every image stays inside the rolling
 * zone well below the user stack guard (0x1EEE000).
 */

ENTRY(_start)

SECTIONS
{
    . = 0x1900000;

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
