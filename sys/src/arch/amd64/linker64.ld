/*
 * M4KK1 4P1 - arch/amd64/linker64.ld
 * Kernel image layout for the x86-64 backend.
 *
 * The image is loaded at 1 MiB and identity mapped by boot.asm before
 * any C code runs, so every symbol address is also a physical address.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

ENTRY(_start)

SECTIONS
{
    . = 0x100000;

    /* Multiboot header must sit within the first 8 KiB of the file. */
    .text ALIGN(4096) : {
        *(.multiboot)
        *(.text)
        *(.text.*)
    }

    .rodata ALIGN(4096) : {
        *(.rodata)
        *(.rodata.*)
    }

    .data ALIGN(4096) : {
        *(.data)
        *(.data.*)
    }

    .bss ALIGN(4096) : {
        __bss_start = .;
        *(.bss)
        *(.bss.*)
        *(COMMON)
        __bss_end = .;
    }

    __kernel_end = .;

    /DISCARD/ : {
        *(.comment)
        *(.eh_frame)
        *(.note*)
    }
}
