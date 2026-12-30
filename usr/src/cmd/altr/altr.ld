/* M4KK1 4P1 - altr.ld
 * ALTR2 (VSCode-style editor) loads at 0x1800000 in the rolling window
 * (8..32 MiB).  Its .bss (pixel buffer + doc line arena, ~2.7MB) fits
 * the window, and address spaces are private page tables (passby), so
 * nothing can overrun a neighbour any more. */

ENTRY(_start)

SECTIONS
{
    . = 0x1800000;

    .text : {
        *(.text*)
    }

    .rodata ALIGN(4096) : {
        *(.rodata*)
    }

    .data ALIGN(4096) : {
        *(.data*)
    }

    .bss ALIGN(4096) : {
        __bss_start = .;
        *(.bss*)
        *(COMMON)
        __bss_end = .;
    }

    /DISCARD/ : {
        *(.comment*)
        *(.note*)
        *(.eh_frame*)
    }
}
