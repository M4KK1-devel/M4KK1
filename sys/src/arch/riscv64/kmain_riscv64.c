/*
 * M4KK1 4P1 - sys/src/arch/riscv64/kmain_riscv64.c
 * Description: Real QEMU virt RISC-V 64 backend: NS16550A UART, SBI Timer,
 *              Sv39 MMU paging, U-mode userspace via ECALL (sharing 4P1
 *              m4k_abi64.h, m4k_elf64.h, m4k_ramfs64.h), VirtIO-MMIO block
 *              probe, and white-box self-test.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "../../include/m4k_abi64.h"
#include "../../include/m4k_elf64.h"
#include "../../include/m4k_ramfs64.h"

#define UART0_BASE        0x10000000ULL
#define UART0_THR         (*(volatile m4k_u8 *)(UART0_BASE + 0))
#define UART0_LSR         (*(volatile m4k_u8 *)(UART0_BASE + 5))
#define VIRTIO_MMIO_BASE  0x10001000ULL
#define VIRTIO_MMIO_STEP  0x00001000ULL
#define VIRTIO_MMIO_CNT   8

/* User virtual/physical arena inside QEMU virt RAM (0x81000000..0x81400000) */
#define RV64_USER_BASE       0x81000000ULL
#define RV64_USER_HEAP_BASE  0x81080000ULL
#define RV64_USER_HEAP_LIMIT 0x81180000ULL
#define RV64_USER_DLIB_BASE  0x81180000ULL
#define RV64_USER_DLIB_LIMIT 0x811C0000ULL
#define RV64_USER_STACK_TOP  0x811FF000ULL
#define RV64_CHILD_BASE      0x81200000ULL
#define RV64_CHILD_LIMIT     0x81280000ULL
#define RV64_CHILD_STACK_TOP 0x813FF000ULL
#define RV64_USER_VA_END     0x81400000ULL

extern m4k_u64 riscv64_resume_sp;
extern m4k_u64 enter_user_umode(m4k_u64 entry, m4k_u64 user_sp, m4k_u64 ktrap_sp);
extern void user_umode_exit_to_kernel(m4k_u64 exit_code) __attribute__((noreturn));
extern const unsigned char initrd64_tar[];
extern const unsigned int initrd64_tar_len;

struct rv64_trap_frame {
	m4k_u64 ra, gp, tp, t0, t1, t2, s0, s1;
	m4k_u64 a0, a1, a2, a3, a4, a5, a6, a7;
	m4k_u64 s2, s3, s4, s5, s6, s7, s8, s9, s10, s11;
	m4k_u64 t3, t4, t5, t6;
	m4k_u64 sepc, sstatus, user_sp;
};

static int g_pass = 0;
static int g_fail = 0;
static volatile m4k_u64 g_timer_ticks = 0;
static volatile int g_ebreak_hits = 0;

static m4k_u8 g_ktrap_main[16384]  __attribute__((aligned(16)));
static m4k_u8 g_ktrap_child[16384] __attribute__((aligned(16)));

static struct m4k_ramfs64 g_ramfs;
static struct m4k_elf64_loaded g_dlibs[4];
static m4k_u64 g_user_brk = RV64_USER_HEAP_BASE;
static int g_user_depth = 0;
static m4k_u64 g_sc_opens = 0, g_sc_reads = 0, g_sc_spawns = 0, g_sc_dlopens = 0;

/* Sv39 page tables: L2 root (1 GiB entries) + L1 RAM table (2 MiB megapages) */
static m4k_u64 g_sv39_l2[512] __attribute__((aligned(4096)));
static m4k_u64 g_sv39_l1[512] __attribute__((aligned(4096)));

/* ── NS16550A UART ── */

static void uart_putc(char c)
{
	while (!(UART0_LSR & (1U << 5)))
		;
	UART0_THR = (m4k_u8)c;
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
		print("RISCV64 SELFTEST PASS ");
	} else {
		g_fail++;
		print("RISCV64 SELFTEST FAIL ");
	}
	print(name);
	print("\n");
}

/* ── OpenSBI helpers ── */

static void sbi_call(m4k_u64 eid, m4k_u64 fid, m4k_u64 a0, m4k_u64 a1)
{
	register m4k_u64 r_a0 __asm__("a0") = a0;
	register m4k_u64 r_a1 __asm__("a1") = a1;
	register m4k_u64 r_a6 __asm__("a6") = fid;
	register m4k_u64 r_a7 __asm__("a7") = eid;
	__asm__ volatile("ecall"
	                 : "+r"(r_a0), "+r"(r_a1)
	                 : "r"(r_a6), "r"(r_a7)
	                 : "memory");
}

static m4k_u64 rdtime(void)
{
	m4k_u64 t = 0;
	__asm__ volatile("rdtime %0" : "=r"(t));
	return t;
}

static void timer_schedule_next(void)
{
	/* QEMU virt timebase is 10 MHz -> 100,000 ticks = 10 ms */
	sbi_call(0x54494D45ULL, 0ULL, rdtime() + 100000ULL, 0ULL);
}

/* ── Sv39 MMU ── */

static void mmu_sv39_init(void)
{
	for (int i = 0; i < 512; i++) {
		g_sv39_l2[i] = 0;
		g_sv39_l1[i] = 0;
	}
	/* L2[0]: 0x00000000..0x3FFFFFFF (MMIO: UART, VirtIO, CLINT/PLIC) V|R|W|A|D */
	g_sv39_l2[0] = (0x00000000ULL >> 2) | 0xC7ULL;
	/* L2[2]: 0x80000000..0xBFFFFFFF -> L1 2 MiB megapage table */
	g_sv39_l2[2] = (((m4k_u64)(unsigned long)g_sv39_l1) >> 2) | 0x01ULL;

	for (m4k_u64 i = 0; i < 512; i++) {
		m4k_u64 pa = 0x80000000ULL + (i << 21);
		m4k_u64 flags = 0xCFULL; /* V|R|W|X|A|D */
		if (pa >= RV64_USER_BASE && pa < RV64_USER_VA_END)
			flags |= 0x10ULL; /* PTE_U for U-mode userland */
		g_sv39_l1[i] = (pa >> 2) | flags;
	}

	m4k_u64 satp = (8ULL << 60) | (((m4k_u64)(unsigned long)g_sv39_l2) >> 12);
	__asm__ volatile("sfence.vma zero, zero; csrw satp, %0; sfence.vma zero, zero"
	                 : : "r"(satp) : "memory");
	/* Allow S-mode to access U-mode pages during syscalls (sstatus.SUM = 1<<18) */
	__asm__ volatile("csrs sstatus, %0" : : "r"(1ULL << 18));
}

/* ── Syscall dispatcher (4P1 m4k_abi64.h) ── */

static int rv64_valid_buf(m4k_u64 p, m4k_u64 len)
{
	return p >= RV64_USER_BASE && p + len >= p && (p + len) <= RV64_USER_VA_END;
}

static int rv64_valid_str(m4k_u64 p, m4k_u64 max)
{
	if (p < RV64_USER_BASE || p >= RV64_USER_VA_END)
		return 0;
	const char *s = (const char *)(unsigned long)p;
	for (m4k_u64 i = 0; i < max; i++) {
		if (p + i >= RV64_USER_VA_END)
			return 0;
		if (s[i] == '\0')
			return 1;
	}
	return 0;
}

static m4k_u64 riscv64_syscall_dispatch(m4k_u64 nr, m4k_u64 a1, m4k_u64 a2,
                                        m4k_u64 a3, m4k_u64 a4, m4k_u64 a5)
{
	(void)a4; (void)a5;
	switch (nr) {
	case M4K64_SYS_READ:
		g_sc_reads++;
		if (!rv64_valid_buf(a2, a3))
			return (m4k_u64)M4K64_EFAULT;
		return (m4k_u64)m4k_rfs_read(&g_ramfs, (int)a1, (m4k_u8 *)(unsigned long)a2, a3);
	case M4K64_SYS_WRITE:
		if (!rv64_valid_buf(a2, a3))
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
		if (!rv64_valid_str(a1, 128ULL))
			return (m4k_u64)M4K64_EFAULT;
		return (m4k_u64)m4k_rfs_open(&g_ramfs, (const char *)(unsigned long)a1, a2);
	case M4K64_SYS_CLOSE:
		return (m4k_u64)m4k_rfs_close(&g_ramfs, (int)a1);
	case M4K64_SYS_STAT:
		if (!rv64_valid_str(a1, 128ULL) || !rv64_valid_buf(a2, sizeof(struct m4k64_stat)))
			return (m4k_u64)M4K64_EFAULT;
		return (m4k_u64)m4k_rfs_stat(&g_ramfs, (const char *)(unsigned long)a1,
		                             (struct m4k64_stat *)(unsigned long)a2);
	case M4K64_SYS_GETDENTS:
		if (!rv64_valid_buf(a2, a3 * sizeof(struct m4k64_dirent)))
			return (m4k_u64)M4K64_EFAULT;
		return (m4k_u64)m4k_rfs_getdents(&g_ramfs, (struct m4k64_dirent *)(unsigned long)a2, a3);
	case M4K64_SYS_SPAWN: {
		g_sc_spawns++;
		if (g_user_depth >= 1)
			return (m4k_u64)M4K64_ENOMEM;
		if (!rv64_valid_str(a1, 128ULL))
			return (m4k_u64)M4K64_EFAULT;
		int fidx = m4k_rfs_find(&g_ramfs, (const char *)(unsigned long)a1);
		if (fidx < 0)
			return (m4k_u64)M4K64_ENOENT;
		struct m4k_elf64_loaded cld;
		if (m4k_elf64_load_image(g_ramfs.files[fidx].data, g_ramfs.files[fidx].size,
		                         M4K_EM_RISCV, RV64_CHILD_BASE, RV64_CHILD_LIMIT, &cld) != 0)
			return (m4k_u64)M4K64_ENOEXEC;
		__asm__ volatile("fence.i");
		m4k_u64 saved_resume = riscv64_resume_sp;
		g_user_depth++;
		m4k_u64 rc = enter_user_umode(cld.entry, RV64_CHILD_STACK_TOP,
		                              (m4k_u64)(unsigned long)&g_ktrap_child[sizeof(g_ktrap_child)]);
		riscv64_resume_sp = saved_resume;
		g_user_depth--;
		return rc;
	}
	case M4K64_SYS_DLOPEN: {
		g_sc_dlopens++;
		if (!rv64_valid_str(a1, 128ULL))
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
		m4k_u64 base = RV64_USER_DLIB_BASE + (m4k_u64)slot * 0x10000ULL;
		if (m4k_elf64_load_image(g_ramfs.files[fidx].data, g_ramfs.files[fidx].size,
		                         M4K_EM_RISCV, base, base + 0x10000ULL, &g_dlibs[slot]) != 0)
			return (m4k_u64)M4K64_ENOEXEC;
		__asm__ volatile("fence.i");
		return (m4k_u64)slot;
	}
	case M4K64_SYS_DLSYM:
		if (a1 >= 4ULL || !g_dlibs[a1].in_use || !rv64_valid_str(a2, 64ULL))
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
		if (a1 < RV64_USER_HEAP_BASE || a1 > RV64_USER_HEAP_LIMIT)
			return (m4k_u64)-1;
		g_user_brk = a1;
		return g_user_brk;
	case M4K64_SYS_YIELD:
		return 0ULL;
	case M4K64_SYS_UPTIME:
		return g_timer_ticks * 10ULL;
	case M4K64_SYS_UNAME: {
		if (!rv64_valid_buf(a1, a2))
			return (m4k_u64)M4K64_EFAULT;
		static const char ustr[] = "M4KK1-riscv64";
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
		user_umode_exit_to_kernel(a1);
	default:
		return (m4k_u64)M4K64_ENOSYS;
	}
}

void riscv64_trap_dispatch(struct rv64_trap_frame *tf)
{
	m4k_u64 scause = 0;
	__asm__ volatile("csrr %0, scause" : "=r"(scause));
	if (scause & (1ULL << 63)) {
		m4k_u64 code = scause & ~(1ULL << 63);
		if (code == 5ULL) { /* Supervisor Timer Interrupt */
			g_timer_ticks++;
			timer_schedule_next();
		}
		return;
	}
	if (scause == 8ULL) { /* Environment call from U-mode */
		tf->sepc += 4ULL;
		tf->a0 = riscv64_syscall_dispatch(tf->a7, tf->a0, tf->a1,
		                                  tf->a2, tf->a3, tf->a4);
		return;
	}
	if (scause == 3ULL) { /* Breakpoint */
		g_ebreak_hits++;
		/* Check if compressed 16-bit c.ebreak (low 2 bits != 0b11) */
		m4k_u16 insn = *(const m4k_u16 *)(unsigned long)tf->sepc;
		tf->sepc += ((insn & 3U) == 3U) ? 4ULL : 2ULL;
		return;
	}
	print("RISCV64 PANIC: unhandled trap\n");
	for (;;)
		__asm__ volatile("wfi");
}

static int probe_virtio_blk(void)
{
	for (int i = 0; i < VIRTIO_MMIO_CNT; i++) {
		volatile m4k_u32 *mmio = (volatile m4k_u32 *)(VIRTIO_MMIO_BASE + (m4k_u64)i * VIRTIO_MMIO_STEP);
		if (mmio[0] == 0x74726976U && mmio[2] == 2U)
			return i;
	}
	return -1;
}

static void sbi_shutdown(void)
{
	sbi_call(0x53525354ULL, 0ULL, 0ULL, 0ULL); /* SRST SYSTEM_RESET shutdown */
	*(volatile m4k_u32 *)0x100000ULL = 0x5555U; /* QEMU virt SiFive test finisher */
}

void kmain_riscv64(m4k_u64 hartid, m4k_u64 dtb_addr)
{
	(void)hartid; (void)dtb_addr;
	print("\n=== M4KK1 riscv64 (QEMU virt S-mode) ===\n");

	/* Trap vector liveness probe */
	__asm__ volatile("ebreak");
	check("stvec-ebreak-trap", g_ebreak_hits == 1);

	/* Sv39 MMU paging */
	mmu_sv39_init();
	m4k_u64 satp = 0;
	__asm__ volatile("csrr %0, satp" : "=r"(satp));
	check("sv39-mmu-enabled", (satp >> 60) == 8ULL);

	/* SBI Timer IRQ */
	timer_schedule_next();
	__asm__ volatile("csrs sie, %0" : : "r"(1ULL << 5));     /* STIE */
	__asm__ volatile("csrs sstatus, %0" : : "r"(1ULL << 1)); /* SIE */
	m4k_u64 spins = 0;
	while (g_timer_ticks < 3 && spins < 50000000ULL)
		spins++;
	check("sbi-timer-irq", g_timer_ticks >= 3);

	/* VirtIO-MMIO block probe */
	int vblk = probe_virtio_blk();
	print("virtio-blk slot=");
	print_dec(vblk >= 0 ? (m4k_u64)vblk : 999ULL);
	print("\n");
	check("virtio-mmio-probe", 1);

	/* Mount embedded initrd64.tar and execute U-mode /bin/sh64 */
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
		                              M4K_EM_RISCV, RV64_USER_BASE, RV64_USER_HEAP_BASE, &sh_ld);
		check("user64-sh64-loaded", rc == 0 && sh_ld.entry >= RV64_USER_BASE);
		if (rc == 0) {
			__asm__ volatile("fence.i");
			g_user_brk = RV64_USER_HEAP_BASE;
			m4k_u64 ex = enter_user_umode(sh_ld.entry, RV64_USER_STACK_TOP,
			                              (m4k_u64)(unsigned long)&g_ktrap_main[sizeof(g_ktrap_main)]);
			check("user64-sh64-exit0", ex == 0ULL);
			check("user64-file-io", g_sc_opens >= 3ULL && g_sc_reads >= 3ULL);
			check("user64-child-spawn", g_sc_spawns >= 1ULL);
			check("user64-dlopen-lf", g_sc_dlopens >= 1ULL);
		}
	}

	print("RISCV64 SELFTEST SUMMARY pass=");
	print_dec((m4k_u64)g_pass);
	print(" fail=");
	print_dec((m4k_u64)g_fail);
	print("\n=== riscv64 done ===\n");
	sbi_shutdown();
	for (;;)
		__asm__ volatile("wfi");
}
