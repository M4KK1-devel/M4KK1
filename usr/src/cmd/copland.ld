/*
 * M4KK1 4P1 - copland.ld
 * Description: Linker script for the Copland display server.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * Copland loads at 0x1C00000.  The flat address space has no paging,
 * so each live image needs its own zone:
 *   0x800000 init / login / m4sh / mdm (shell zone), 0x900000 heaptest
 *   0xB00000 pcc, 0xC00000 terminal, 0xE00000 cptest, 0xF00000 m4sht
 *   0x1100000 Sprach (window manager; BSS reaches ~0x1BB10E0, its
 *             brk window is capped below 0x1C00000)
 *   0x1C00000 Copland (display server; 54KB image, brk window ends
 *             at 0x1CF00000, same 0.9MB headroom it had at 0x600000)
 *   0x1C80000 info, 0x1D00000 filemgr
 *   0x2000000 ramdisk (kernel-reserved, up to 0x3000000)
 *   0x4000000 Copland shared region (COPLAND_SHM_BASE, 4MB)
 * Above 0x4400000 is the kernel buddy allocator — user ELFs must
 * stay below it.  Copland forks and execs Sprach; init forks
 * Copland and stays in the 0x800000 zone for the login chain.
 *
 * History: Copland used to sit at 0x600000, below the kernel heap
 * end (0x69C000 at the time).  The MMU work (docs/design/mmu-plan.md)
 * moved it into the rolling zone 0x800000..0x2000000 so the whole
 * zone can become per-process page-table state.
 */

ENTRY(_start)

SECTIONS {
    . = 0x1C00000;

    .text ALIGN(4096) : {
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

    __end = .;

    /DISCARD/ : {
        *(.comment)
        *(.eh_frame)
        *(.note*)
    }
}
