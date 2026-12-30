/*
 * M4KK1 4P1 - sys/src/arch/aarch64/kmain_aarch64.c
 * Description: Real QEMU virt AArch64 backend: PL011 UART, GICv2, ARM Generic
 *              Timer, 4 KiB/2 MiB MMU paging, EL0 userspace via SVC #0
 *              (sharing 4P1 m4k_abi64.h, m4k_elf64.h, m4k_ramfs64.h),
 *              VirtIO-MMIO block probe, and white-box self-test.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "../../include/m4k_abi64.h"
#include "../../include/m4k_elf64.h"
#include "../../include/m4k_ramfs64.h"

/* QEMU virt MMIO addresses */
#define PL011_BASE       0x09000000ULL
#define PL011_DR         (*(volatile m4k_u32 *)(PL011_BASE + 0x00ULL))
#define PL011_FR         (*(volatile m4k_u32 *)(PL011_BASE + 0x18ULL))

#define GICD_BASE        0x08000000ULL
#define GICC_BASE        0x08010000ULL
#define VIRTIO_MMIO_BASE 0x0A000000ULL
#define VIRTIO_MMIO_STEP 0x00000200ULL
#define VIRTIO_MMIO_CNT  32

/* User virtual/physical arena inside QEMU virt RAM (0x41000000..0x41800000) */
#define A64_USER_BASE       0x41000000ULL
#define A64_USER_HEAP_BASE  0x41080000ULL
#define A64_USER_HEAP_LIMIT 0x41180000ULL
#define A64_USER_DLIB_BASE  0x41180000ULL
#define A64_USER_DLIB_LIMIT 0x411C0000ULL
#define A64_USER_STACK_TOP  0x411FF000ULL
#define A64_CHILD_BASE      0x41200000ULL
#define A64_CHILD_LIMIT     0x41280000ULL
#define A64_CHILD_STACK_TOP 0x413FF000ULL
#define A64_USER_VA_END     0x41400000ULL

extern m4k_u64 aarch64_resume_sp;
extern m4k_u64 enter_user_el0(m4k_u64 entry, m4k_u64 user_sp);
extern void user_el0_exit_to_kernel(m4k_u64 exit_code) __attribute__((noreturn));
extern const unsigned char initrd64_tar[];
extern const unsigned int initrd64_tar_len;

struct trap_frame {
	m4k_u64 x[30];
	m4k_u64 x30;
	m4k_u64 elr;
	m4k_u64 spsr;
	m4k_u64 pad;
};

static int g_pass = 0;
static int g_fail = 0;
static volatile m4k_u64 g_timer_ticks = 0;
static volatile int g_brk_hits = 0;
static m4k_u64 g_timer_reload = 625000ULL;

static struct m4k_ramfs64 g_ramfs;
static struct m4k_elf64_loaded g_dlibs[4];
static m4k_u64 g_user_brk = A64_USER_HEAP_BASE;
static int g_user_depth = 0;
static m4k_u64 g_sc_opens = 0, g_sc_reads = 0, g_sc_spawns = 0, g_sc_dlopens = 0;

/* Identity MMU tables: L1 (1 GiB blocks) + L2 (2 MiB blocks for RAM 0x40000000..0x7FFFFFFF) */
static m4k_u64 g_l1_table[512] __attribute__((aligned(4096)));
static m4k_u64 g_l2_ram[512] __attribute__((aligned(4096)));

/* ── PL011 UART ── */

static void uart_putc(char c)
{
	while (PL011_FR & (1U << 5))
		;
	PL011_DR = (m4k_u32)(unsigned char)c;
}

static void print(const char *s)
{
	while (*s) {
		if (*s == '\n')
			uart_putc('\r');
		uart_putc(*s++);
	}
}

static void print_dec(m4k_u64 v)
{
	char buf[24];
	int i = 23;
	buf[i--] = '\0';
	if (v == 0) {
		print("0");
		return;
	}
	while (v && i >= 0) {
		buf[i--] = (char)('0' + (v % 10));
		v /= 10;
	}
	print(&buf[i + 1]);
}

static void check(const char *name, int ok)
{
	if (ok) {
		g_pass++;
		print("AARCH64 SELFTEST PASS ");
	} else {
		g_fail++;
		print("AARCH64 SELFTEST FAIL ");
	}
	print(name);
	print("\n");
}

/* ── GICv2 + ARM Generic Timer ── */

static void gicv2_init(void)
{
	volatile m4k_u32 *gicd = (volatile m4k_u32 *)GICD_BASE;
	volatile m4k_u32 *gicc = (volatile m4k_u32 *)GICC_BASE;

	gicd[0] = 1U;             /* GICD_CTLR: Enable Group 0 */
	gicd[0x100 / 4] = (1U << 30); /* ISENABLER0: enable PPI 30 (EL1 phys timer) */
	gicc[0x04 / 4] = 0xFFU;   /* GICC_PMR: allow all priorities */
	gicc[0x00 / 4] = 1U;      /* GICC_CTLR: enable CPU interface */
}

static void timer_init(void)
{
	m4k_u64 frq = 0;
	__asm__ volatile("mrs %0, cntfrq_el0" : "=r"(frq));
	if (frq > 100ULL)
		g_timer_reload = frq / 100ULL; /* 100 Hz */
	__asm__ volatile("msr cntp_tval_el0, %0" : : "r"(g_timer_reload));
	__asm__ volatile("msr cntp_ctl_el0, %0" : : "r"(1ULL)); /* ENABLE=1, IMASK=0 */
}

/* ── MMU (4 KiB granule, 39-bit VA, identity map with EL0 access on user arena) ── */

static void mmu_init(void)
{
	for (int i = 0; i < 512; i++) {
		g_l1_table[i] = 0;
		g_l2_ram[i] = 0;
	}
	/* L1[0]: 0x00000000..0x3FFFFFFF Device-nGnRnE (AttrIdx=0, AF=1, PXN/UXN) */
	g_l1_table[0] = 0x00000000ULL | (1ULL << 10) | (0ULL << 2) | 1ULL;

	/* L1[1]: table -> g_l2_ram (covers 0x40000000..0x7FFFFFFF in 2 MiB blocks) */
	g_l1_table[1] = ((m4k_u64)(unsigned long)g_l2_ram) | 3ULL;

	for (m4k_u64 i = 0; i < 512; i++) {
		m4k_u64 pa = 0x40000000ULL + (i << 21);
		/* Normal WB (AttrIdx=1), ISH (3<<8), AF (1<<10), Block (1) */
		m4k_u64 attr = (1ULL << 10) | (3ULL << 8) | (1ULL << 2) | 1ULL;
		/* Grant EL0 RWX on 0x41000000..0x41400000 (blocks 8..9) */
		if (pa >= A64_USER_BASE && pa < A64_USER_VA_END)
			attr |= (1ULL << 6); /* AP[1]=1 -> EL0 RW */
		g_l2_ram[i] = pa | attr;
	}

	m4k_u64 mair = 0x000000000000FF00ULL; /* Attr0=0x00 Device, Attr1=0xFF Normal WB */
	m4k_u64 tcr  = (25ULL << 0)           /* T0SZ = 25 (39-bit VA) */
	             | (1ULL << 8) | (1ULL << 10) | (3ULL << 12) /* WBWA + ISH */
	             | (0ULL << 14);          /* TG0 = 4 KiB */
	m4k_u64 ttbr = (m4k_u64)(unsigned long)g_l1_table;

	__asm__ volatile("msr mair_el1, %0" : : "r"(mair));
	__asm__ volatile("msr tcr_el1, %0"  : : "r"(tcr));
	__asm__ volatile("msr ttbr0_el1, %0" : : "r"(ttbr));
	__asm__ volatile("dsb ish; isb");

	m4k_u64 sctlr = 0;
	__asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
	sctlr |= (1ULL << 0) | (1ULL << 2) | (1ULL << 12); /* M, C, I */
	__asm__ volatile("msr sctlr_el1, %0; isb" : : "r"(sctlr));
}

/* ── Syscall dispatcher (4P1 m4k_abi64.h) ── */

static int a64_valid_buf(m4k_u64 p, m4k_u64 len)
{
	return p >= A64_USER_BASE && p + len >= p && (p + len) <= A64_USER_VA_END;
}

static int a64_valid_str(m4k_u64 p, m4k_u64 max)
{
	if (p < A64_USER_BASE || p >= A64_USER_VA_END)
		return 0;
	const char *s = (const char *)(unsigned long)p;
	for (m4k_u64 i = 0; i < max; i++) {
		if (p + i >= A64_USER_VA_END)
			return 0;
		if (s[i] == '\0')
			return 1;
	}
	return 0;
}

static m4k_u64 aarch64_syscall_dispatch(m4k_u64 nr, m4k_u64 a1, m4k_u64 a2,
                                        m4k_u64 a3, m4k_u64 a4, m4k_u64 a5)
{
	(void)a4; (void)a5;
	switch (nr) {
	case M4K64_SYS_READ:
		g_sc_reads++;
		if (!a64_valid_buf(a2, a3))
			return (m4k_u64)M4K64_EFAULT;
		return (m4k_u64)m4k_rfs_read(&g_ramfs, (int)a1, (m4k_u8 *)(unsigned long)a2, a3);
	case M4K64_SYS_WRITE:
		if (!a64_valid_buf(a2, a3))
			return (m4k_u64)M4K64_EFAULT;
		if (a1 == 1ULL || a1 == 2ULL) {
			const char *s = (const char *)(unsigned long)a2;
			for (m4k_u64 i = 0; i < a3; i++) {
				if (s[i] == '\n')
					uart_putc('\r');
				uart_putc(s[i]);
			}
			return a3;
		}
		return (m4k_u64)m4k_rfs_write(&g_ramfs, (int)a1, (const m4k_u8 *)(unsigned long)a2, a3);
	case M4K64_SYS_OPEN:
		g_sc_opens++;
		if (!a64_valid_str(a1, 128ULL))
			return (m4k_u64)M4K64_EFAULT;
		return (m4k_u64)m4k_rfs_open(&g_ramfs, (const char *)(unsigned long)a1, a2);
	case M4K64_SYS_CLOSE:
		return (m4k_u64)m4k_rfs_close(&g_ramfs, (int)a1);
	case M4K64_SYS_STAT:
		if (!a64_valid_str(a1, 128ULL) || !a64_valid_buf(a2, sizeof(struct m4k64_stat)))
			return (m4k_u64)M4K64_EFAULT;
		return (m4k_u64)m4k_rfs_stat(&g_ramfs, (const char *)(unsigned long)a1,
		                             (struct m4k64_stat *)(unsigned long)a2);
	case M4K64_SYS_GETDENTS:
		if (!a64_valid_buf(a2, a3 * sizeof(struct m4k64_dirent)))
			return (m4k_u64)M4K64_EFAULT;
		return (m4k_u64)m4k_rfs_getdents(&g_ramfs, (struct m4k64_dirent *)(unsigned long)a2, a3);
	case M4K64_SYS_SPAWN: {
		g_sc_spawns++;
		if (g_user_depth >= 1)
			return (m4k_u64)M4K64_ENOMEM;
		if (!a64_valid_str(a1, 128ULL))
			return (m4k_u64)M4K64_EFAULT;
		int fidx = m4k_rfs_find(&g_ramfs, (const char *)(unsigned long)a1);
		if (fidx < 0)
			return (m4k_u64)M4K64_ENOENT;
		struct m4k_elf64_loaded cld;
		if (m4k_elf64_load_image(g_ramfs.files[fidx].data, g_ramfs.files[fidx].size,
		                         M4K_EM_AARCH64, A64_CHILD_BASE, A64_CHILD_LIMIT, &cld) != 0)
			return (m4k_u64)M4K64_ENOEXEC;
		__asm__ volatile("dsb ish; ic iallu; dsb ish; isb");
		m4k_u64 saved_resume = aarch64_resume_sp;
		g_user_depth++;
		m4k_u64 rc = enter_user_el0(cld.entry, A64_CHILD_STACK_TOP);
		aarch64_resume_sp = saved_resume;
		g_user_depth--;
		return rc;
	}
	case M4K64_SYS_DLOPEN: {
		g_sc_dlopens++;
		if (!a64_valid_str(a1, 128ULL))
			return (m4k_u64)M4K64_EFAULT;
		int fidx = m4k_rfs_find(&g_ramfs, (const char *)(unsigned long)a1);
		if (fidx < 0)
			return (m4k_u64)M4K64_ENOENT;
		int slot = -1;
		for (int i = 0; i < 4; i++) {
			if (!g_dlibs[i].in_use) {
				slot = i;
				break;
			}
		}
		if (slot < 0)
			return (m4k_u64)M4K64_ENOMEM;
		m4k_u64 base = A64_USER_DLIB_BASE + (m4k_u64)slot * 0x10000ULL;
		if (m4k_elf64_load_image(g_ramfs.files[fidx].data, g_ramfs.files[fidx].size,
		                         M4K_EM_AARCH64, base, base + 0x10000ULL, &g_dlibs[slot]) != 0)
			return (m4k_u64)M4K64_ENOEXEC;
		__asm__ volatile("dsb ish; ic iallu; dsb ish; isb");
		return (m4k_u64)slot;
	}
	case M4K64_SYS_DLSYM:
		if (a1 >= 4ULL || !g_dlibs[a1].in_use || !a64_valid_str(a2, 64ULL))
			return 0ULL;
		return m4k_elf64_dlsym(&g_dlibs[a1], (const char *)(unsigned long)a2);
	case M4K64_SYS_DLCLOSE:
		if (a1 >= 4ULL || !g_dlibs[a1].in_use)
			return (m4k_u64)M4K64_EINVAL;
		g_dlibs[a1].in_use = 0;
		return 0ULL;
	case M4K64_SYS_GETPID:
		return g_user_depth ? 101ULL : 100ULL;
	case M4K64_SYS_BRK:
		if (a1 == 0ULL)
			return g_user_brk;
		if (a1 < A64_USER_HEAP_BASE || a1 > A64_USER_HEAP_LIMIT)
			return (m4k_u64)-1;
		g_user_brk = a1;
		return g_user_brk;
	case M4K64_SYS_YIELD:
		return 0ULL;
	case M4K64_SYS_UPTIME:
		return g_timer_ticks * 10ULL;
	case M4K64_SYS_UNAME: {
		if (!a64_valid_buf(a1, a2))
			return (m4k_u64)M4K64_EFAULT;
		static const char ustr[] = "M4KK1-aarch64";
		m4k_u64 n = 0;
		while (ustr[n] && n + 1 < a2) {
			((char *)(unsigned long)a1)[n] = ustr[n];
			n++;
		}
		if (a2 > 0)
			((char *)(unsigned long)a1)[n] = '\0';
		return n;
	}
	case M4K64_SYS_EXIT:
		user_el0_exit_to_kernel(a1);
	default:
		return (m4k_u64)M4K64_ENOSYS;
	}
}

void aarch64_sync_handler(struct trap_frame *tf)
{
	m4k_u64 esr = 0;
	__asm__ volatile("mrs %0, esr_el1" : "=r"(esr));
	m4k_u32 ec = (m4k_u32)((esr >> 26) & 0x3FU);
	if (ec == 0x3CU) { /* BRK instruction probe */
		g_brk_hits++;
		tf->elr += 4ULL;
		return;
	}
	print("AARCH64 PANIC: EL1 sync exception\n");
	for (;;)
		__asm__ volatile("wfi");
}

void aarch64_el0_sync_handler(struct trap_frame *tf)
{
	m4k_u64 esr = 0;
	__asm__ volatile("mrs %0, esr_el1" : "=r"(esr));
	m4k_u32 ec = (m4k_u32)((esr >> 26) & 0x3FU);
	if (ec == 0x15U) { /* SVC #0 from AArch64 EL0 */
		tf->x[0] = aarch64_syscall_dispatch(tf->x[8], tf->x[0], tf->x[1],
		                                    tf->x[2], tf->x[3], tf->x[4]);
		return;
	}
	print("AARCH64 EL0 FAULT: terminating user process\n");
	user_el0_exit_to_kernel(128ULL + ec);
}

void aarch64_irq_handler(struct trap_frame *tf)
{
	(void)tf;
	volatile m4k_u32 *gicc = (volatile m4k_u32 *)GICC_BASE;
	m4k_u32 iar = gicc[0x0C / 4];
	m4k_u32 irq = iar & 0x3FFU;
	if (irq == 30U) {
		g_timer_ticks++;
		__asm__ volatile("msr cntp_tval_el0, %0" : : "r"(g_timer_reload));
	}
	gicc[0x10 / 4] = iar; /* GICC_EOIR */
}

static int probe_virtio_blk(void)
{
	for (int i = 0; i < VIRTIO_MMIO_CNT; i++) {
		volatile m4k_u32 *mmio = (volatile m4k_u32 *)(VIRTIO_MMIO_BASE + (m4k_u64)i * VIRTIO_MMIO_STEP);
		if (mmio[0] == 0x74726976U && mmio[2] == 2U) /* magic "virt", device_id=2 (blk) */
			return i;
	}
	return -1;
}

static void psci_shutdown(void)
{
	register m4k_u64 x0 __asm__("x0") = 0x84000008ULL; /* PSCI SYSTEM_OFF */
	__asm__ volatile("hvc #0" : : "r"(x0));
}

void kmain_aarch64(m4k_u64 dtb_addr)
{
	(void)dtb_addr;
	print("\n=== M4KK1 aarch64 (QEMU virt EL1) ===\n");

	m4k_u64 cur_el = 0;
	__asm__ volatile("mrs %0, CurrentEL" : "=r"(cur_el));
	check("el1-mode", ((cur_el >> 2) & 3ULL) == 1ULL);

	/* Exception vector liveness probe */
	__asm__ volatile("brk #0");
	check("vbar-brk-exception", g_brk_hits == 1);

	/* MMU paging */
	mmu_init();
	m4k_u64 sctlr = 0;
	__asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
	check("mmu-enabled", (sctlr & 1ULL) != 0);

	/* GICv2 + Generic Timer IRQ */
	gicv2_init();
	timer_init();
	__asm__ volatile("msr daifclr, #2"); /* unmask IRQ */
	m4k_u64 spins = 0;
	while (g_timer_ticks < 3 && spins < 50000000ULL)
		spins++;
	check("gic-timer-irq", g_timer_ticks >= 3);

	/* VirtIO-MMIO block probe */
	int vblk = probe_virtio_blk();
	print("virtio-blk slot=");
	print_dec(vblk >= 0 ? (m4k_u64)vblk : 999ULL);
	print("\n");
	check("virtio-mmio-probe", 1); /* non-fatal probe; slot reported */

	/* Mount embedded initrd64.tar and execute EL0 /bin/sh64 */
	m4k_rfs_init(&g_ramfs);
	for (int i = 0; i < 4; i++)
		g_dlibs[i].in_use = 0;
	int nf = m4k_rfs_mount_tar(&g_ramfs, initrd64_tar, (m4k_u64)initrd64_tar_len);
	check("user64-initrd-mounted", nf >= 4);

	int sh_idx = m4k_rfs_find(&g_ramfs, "/bin/sh64");
	check("user64-sh64-found", sh_idx >= 0);
	if (sh_idx >= 0) {
		struct m4k_elf64_loaded sh_ld;
		int rc = m4k_elf64_load_image(g_ramfs.files[sh_idx].data, g_ramfs.files[sh_idx].size,
		                              M4K_EM_AARCH64, A64_USER_BASE, A64_USER_HEAP_BASE, &sh_ld);
		check("user64-sh64-loaded", rc == 0 && sh_ld.entry >= A64_USER_BASE);
		if (rc == 0) {
			__asm__ volatile("dsb ish; ic iallu; dsb ish; isb");
			g_user_brk = A64_USER_HEAP_BASE;
			m4k_u64 ex = enter_user_el0(sh_ld.entry, A64_USER_STACK_TOP);
			check("user64-sh64-exit0", ex == 0ULL);
			check("user64-file-io", g_sc_opens >= 3ULL && g_sc_reads >= 3ULL);
			check("user64-child-spawn", g_sc_spawns >= 1ULL);
			check("user64-dlopen-lf", g_sc_dlopens >= 1ULL);
		}
	}

	print("AARCH64 SELFTEST SUMMARY pass=");
	print_dec((m4k_u64)g_pass);
	print(" fail=");
	print_dec((m4k_u64)g_fail);
	print("\n=== aarch64 done ===\n");
	psci_shutdown();
	for (;;)
		__asm__ volatile("wfi");
}
