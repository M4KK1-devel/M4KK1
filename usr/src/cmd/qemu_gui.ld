/* M4KK1 4P1 - qemu_gui.ld
 * QEMU-Forked GUI loads at 0x1940000 in the rolling window (private page table).
 */

ENTRY(_start)

SECTIONS
{
    . = 0x1940000;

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
