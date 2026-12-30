/*
 * M4KK1 4P1 - sys/src/arch/aarch64/linker_aarch64.ld
 * Description: Kernel image layout for QEMU virt (AArch64, RAM at 0x40000000).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

ENTRY(_start)

SECTIONS
{
	. = 0x40080000;

	.text ALIGN(4096) : {
		*(.text.boot)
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
		. = ALIGN(16);
		__bss_end = .;
	}

	__kernel_end = .;

	/DISCARD/ : {
		*(.comment)
		*(.eh_frame)
		*(.note*)
	}
}
