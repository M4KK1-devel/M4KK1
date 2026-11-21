/* M4KK1 4P1 - uikit_demo.ld
 * uikit-demo loads at 0x3900000, the next free slot in the GUI-app
 * window (0x3000000..0x4000000; 0x3800000 is the last one in use). */

ENTRY(_start)

SECTIONS
{
    . = 0x3900000;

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
