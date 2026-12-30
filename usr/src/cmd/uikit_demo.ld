/* M4KK1 4P1 - uikit_demo.ld
uikit-demo loads at 0x1C40000 in the rolling window (8..32 MiB): address
 * spaces are private page tables (passby), so the old GUI-app
 * passthrough window is no longer needed.
 */

ENTRY(_start)

SECTIONS
{
    . = 0x1C40000;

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
