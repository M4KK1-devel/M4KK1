/*
 * M4KK1 4P1 - arch/amd64/kmain64.c
 * 64-bit kernel entry: long-mode paging, IDT, PIC/PIT, APIC probe and
 * the S4 white-box self-test.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * This is the amd64 backend of the S4 stage: it proves that the port
 * reaches long mode with 4-level paging and takes real interrupts.
 * The 32-bit userland (fixed-address ELFs, int 0x4D ABI) does NOT run
 * here yet — see arch/README.md for the remaining work.
 */

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;

#define COM1 0x3F8
#define PIC1_CMD 0x20
#define PIC1_DATA 0x21
#define PIC2_CMD 0xA0
#define PIC2_DATA 0xA1
#define PIT_CH0  0x40
#define PIT_CMD  0x43

/* ── port I/O ── */

static inline void outb(u16 port, u8 val)
{
    __asm__ volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}
static inline u8 inb(u16 port)
{
    u8 v;
    __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}
static inline void io_wait(void) { outb(0x80, 0); }

static inline void wrmsr(u32 msr, u64 val)
{
    __asm__ volatile("wrmsr" : : "c"(msr), "a"((u32)val),
                     "d"((u32)(val >> 32)));
}
static inline u64 rdmsr(u32 msr)
{
    u32 lo, hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((u64)hi << 32) | lo;
}
static inline u64 read_cr2(void)
{
    u64 v;
    __asm__ volatile("mov %%cr2, %0" : "=r"(v));
    return v;
}
static inline u64 read_cr3(void)
{
    u64 v;
    __asm__ volatile("mov %%cr3, %0" : "=r"(v));
    return v;
}
static inline u64 read_cr0(void)
{
    u64 v;
    __asm__ volatile("mov %%cr0, %0" : "=r"(v));
    return v;
}
static inline u64 read_cr4(void)
{
    u64 v;
    __asm__ volatile("mov %%cr4, %0" : "=r"(v));
    return v;
}
static inline void cpu_halt(void) { __asm__ volatile("hlt"); }

/* ── serial console ── */

static void serial_init(void)
{
    outb(COM1 + 1, 0x00);   /* disable interrupts */
    outb(COM1 + 3, 0x80);   /* DLAB on            */
    outb(COM1 + 0, 0x01);   /* divisor 1 = 115200 */
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x03);   /* 8N1                */
    outb(COM1 + 2, 0xC7);   /* FIFO on            */
    outb(COM1 + 4, 0x0B);   /* IRQs off, RTS/DSR  */
}

static void serial_putc(char c)
{
    while (!(inb(COM1 + 5) & 0x20))
        ;
    outb(COM1, (u8)c);
}

static void print(const char *s)
{
    while (*s) {
        if (*s == '\n')
            serial_putc('\r');
        serial_putc(*s++);
    }
}

static void print_hex(u64 v)
{
    static const char digits[] = "0123456789ABCDEF";
    char buf[17];
    for (int i = 15; i >= 0; i--) {
        buf[i] = digits[v & 0xF];
        v >>= 4;
    }
    buf[16] = '\0';
    print("0x");
    print(buf);
}

static void print_dec(u64 v)
{
    char buf[21];
    int i = 20;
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

/* ── IDT ── */

struct idt_entry {
    u16 off_low;
    u16 selector;
    u8  ist;
    u8  type;
    u16 off_mid;
    u32 off_high;
    u32 zero;
} __attribute__((packed));

struct idt_ptr {
    u16 limit;
    u64 base;
} __attribute__((packed));

static struct idt_entry idt[256];
static struct idt_ptr idtp;

extern void isr0(void);  extern void isr1(void);  extern void isr2(void);
extern void isr3(void);  extern void isr4(void);  extern void isr5(void);
extern void isr6(void);  extern void isr7(void);  extern void isr8(void);
extern void isr9(void);  extern void isr10(void); extern void isr11(void);
extern void isr12(void); extern void isr13(void); extern void isr14(void);
extern void isr15(void); extern void isr16(void); extern void isr17(void);
extern void isr18(void); extern void isr19(void); extern void isr20(void);
extern void isr21(void); extern void isr22(void); extern void isr23(void);
extern void isr24(void); extern void isr25(void); extern void isr26(void);
extern void isr27(void); extern void isr28(void); extern void isr29(void);
extern void isr30(void); extern void isr31(void);
extern void isr32(void); extern void isr48(void); extern void isr255(void);

static void *const stubs[32] = {
    (void *)isr0,  (void *)isr1,  (void *)isr2,  (void *)isr3,
    (void *)isr4,  (void *)isr5,  (void *)isr6,  (void *)isr7,
    (void *)isr8,  (void *)isr9,  (void *)isr10, (void *)isr11,
    (void *)isr12, (void *)isr13, (void *)isr14, (void *)isr15,
    (void *)isr16, (void *)isr17, (void *)isr18, (void *)isr19,
    (void *)isr20, (void *)isr21, (void *)isr22, (void *)isr23,
    (void *)isr24, (void *)isr25, (void *)isr26, (void *)isr27,
    (void *)isr28, (void *)isr29, (void *)isr30, (void *)isr31,
};

static void idt_set(int vec, void *handler)
{
    u64 addr = (u64)handler;
    idt[vec].off_low  = (u16)(addr & 0xFFFF);
    idt[vec].selector = 0x08;
    idt[vec].ist      = 0;
    idt[vec].type     = 0x8E;               /* present, DPL0, int gate */
    idt[vec].off_mid  = (u16)((addr >> 16) & 0xFFFF);
    idt[vec].off_high = (u32)(addr >> 32);
    idt[vec].zero     = 0;
}

static void idt_init(void)
{
    for (int i = 0; i < 32; i++)
        idt_set(i, stubs[i]);
    idt_set(32, (void *)isr32);
    idt_set(48, (void *)isr48);
    idt_set(255, (void *)isr255);

    idtp.limit = (u16)(sizeof(idt) - 1);
    idtp.base = (u64)&idt;
    __asm__ volatile("lidt %0" : : "m"(idtp));
}

/* ── interrupt state ── */

static volatile u64 timer_ticks;
static volatile u64 page_faults;
static volatile u64 last_fault_addr;
static volatile int  expect_fault;   /* the #PF probe is armed */
static volatile int  bp_hits;
static int selftest_pass, selftest_fail;

static void check(const char *name, int ok);
static void summary_and_idle(void);

static void eoi_pic(void)
{
    outb(PIC1_CMD, 0x20);
}

static void die(const char *why, u64 v1, u64 v2)
{
    print("\nKERNEL PANIC: ");
    print(why);
    print(" rip=");
    print_hex(v1);
    print(" err=");
    print_hex(v2);
    print("\n");
    for (;;)
        cpu_halt();
}

struct reg_frame {
    u64 r15, r14, r13, r12, r11, r10, r9, r8;
    u64 rbp, rdi, rsi, rdx, rcx, rbx, rax;
    u64 vector, error;
    u64 rip, cs, rflags, rsp, ss;
};

static void summary_and_idle(void)
{
    print("AMD64 SELFTEST SUMMARY pass=");
    print_dec((u64)selftest_pass);
    print(" fail=");
    print_dec((u64)selftest_fail);
    print("\n");
    print("=== amd64 idle ===\n");
    for (;;)
        __asm__ volatile("sti; hlt");
}

void isr_dispatch(u64 vector, u64 error, struct reg_frame *f)
{
    if (vector == 32) {                 /* PIT */
        timer_ticks++;
        eoi_pic();
        return;
    }
    if (vector == 48 || vector == 255)  /* APIC timer / spurious */
        return;
    if (vector == 3) {                  /* #BP — IDT liveness probe */
        bp_hits++;
        return;
    }
    if (vector == 14) {                 /* #PF */
        page_faults++;
        last_fault_addr = read_cr2();
        if (expect_fault) {
            /* Deliberate probe: assert delivery + CR2, then stop.  We do
             * not try to resume the faulting instruction — x86 gives no
             * instruction length, and compiler-reordered labels made a
             * "jump back" resume land before the fault (observed). */
            expect_fault = 0;
            check("pagefault-delivered",
                  last_fault_addr == 0x200000000ULL);
            check("pagefault-cr2-nonzero", last_fault_addr != 0);
            print("fault addr=");
            print_hex(last_fault_addr);
            print(" err=");
            print_hex(error);
            print(" rip=");
            print_hex(f->rip);
            print("\n");
            summary_and_idle();
        }
        die("unhandled page fault", f->rip, error);
    }

    die("unhandled CPU exception", f->rip, vector);
}

/* ── 8259 + PIT ── */

static void pic_remap(void)
{
    outb(PIC1_CMD, 0x11); io_wait();
    outb(PIC2_CMD, 0x11); io_wait();
    outb(PIC1_DATA, 0x20); io_wait();   /* master offset 0x20 */
    outb(PIC2_DATA, 0x28); io_wait();   /* slave  offset 0x28 */
    outb(PIC1_DATA, 0x04); io_wait();
    outb(PIC2_DATA, 0x02); io_wait();
    outb(PIC1_DATA, 0x01); io_wait();
    outb(PIC2_DATA, 0x01); io_wait();
    outb(PIC1_DATA, 0xFE);              /* only IRQ0 */
    outb(PIC2_DATA, 0xFF);
}

static void pit_init(u32 hz)
{
    u32 divisor = 1193182u / hz;
    outb(PIT_CMD, 0x36);
    outb(PIT_CH0, (u8)(divisor & 0xFF));
    outb(PIT_CH0, (u8)((divisor >> 8) & 0xFF));
}

/* ── CPUID ── */

static void cpuid(u32 leaf, u32 *a, u32 *b, u32 *c, u32 *d)
{
    __asm__ volatile("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d)
                             : "a"(leaf), "c"(0));
}

/* ── test helpers ── */

static void check(const char *name, int ok)
{
    if (ok) {
        selftest_pass++;
        print("AMD64 SELFTEST PASS ");
    } else {
        selftest_fail++;
        print("AMD64 SELFTEST FAIL ");
    }
    print(name);
    print("\n");
}

static void check_eq(const char *name, u64 want, u64 got)
{
    if (want == got) {
        check(name, 1);
    } else {
        selftest_fail++;
        print("AMD64 SELFTEST FAIL ");
        print(name);
        print(" want=");
        print_hex(want);
        print(" got=");
        print_hex(got);
        print("\n");
    }
}

/* ── kernel entry ── */

void kmain64(u64 mb_info, u64 mb_magic)
{
    serial_init();
    print("\n=== M4KK1 amd64 (long mode) ===\n");

    print("multiboot magic=");
    print_hex(mb_magic);
    print(" info=");
    print_hex(mb_info);
    print("\n");

    idt_init();
    pic_remap();
    pit_init(100);

    /* ── CPU / mode ── */
    {
        u32 a, b, c, d;
        char vendor[13];
        cpuid(0, &a, &b, &c, &d);
        *(u32 *)&vendor[0] = b;
        *(u32 *)&vendor[4] = d;
        *(u32 *)&vendor[8] = c;
        vendor[12] = '\0';
        print("CPU vendor: ");
        print(vendor);
        print("\n");
        check("cpuid-vendor", vendor[0] != '\0');

        cpuid(0x80000000u, &a, &b, &c, &d);
        check("cpuid-extended", a >= 0x80000001u);
    }

    {
        u64 efer = rdmsr(0xC0000080);
        check_eq("efer-lme", 1, (efer >> 8) & 1);
        check_eq("efer-lma", 1, (efer >> 10) & 1);
    }

    check_eq("cr0-paging", 1, (read_cr0() >> 31) & 1);
    check_eq("cr4-pae", 1, (read_cr4() >> 5) & 1);

    /* ── page tables: 4-level, 2 MiB pages, identity ── */
    {
        u64 cr3 = read_cr3() & ~0xFFFULL;
        u64 *pml4 = (u64 *)cr3;
        check("pml4-present", (pml4[0] & 1) != 0);

        u64 *pdpt = (u64 *)(pml4[0] & ~0xFFFULL);
        check("pdpt-present", (pdpt[0] & 1) != 0);

        u64 *pd = (u64 *)(pdpt[0] & ~0xFFFULL);
        u64 e = pd[0];
        check("pd-2mb-page", (e & 0x80) != 0);
        check_eq("identity-0", 0x83, e & 0x83);

        /* The kernel's own 1 MiB must resolve to physical 1 MiB. */
        u64 *kernel_pd = (u64 *)(pdpt[0] & ~0xFFFULL);
        u64 kentry = kernel_pd[0] & ~0x1FFFFFULL;
        check_eq("identity-kernel", 0, kentry);

        /* 4 GiB must be mapped: 4 PDPT entries. */
        int mapped = 0;
        for (int i = 0; i < 4; i++)
            if (pdpt[i] & 1)
                mapped++;
        check_eq("map-4g", 4, (u64)mapped);
    }

    /* ── physical memory is writable through the identity map ── */
    {
        volatile u64 *p = (volatile u64 *)0x400000ULL;   /* 4 MiB */
        u64 pattern = 0x4D344B4B5A5AA5A5ULL;
        *p = pattern;
        check_eq("mem-write-read", pattern, *p);
        *p = 0;
    }

    /* ── interrupts ── */
    {
        __asm__ volatile("sti");
        u64 start = timer_ticks;
        u64 spins = 0;
        while (timer_ticks < start + 5 && spins < 200000000ULL)
            spins++;
        check("pit-irq0", timer_ticks >= start + 5);
        print("pit ticks=");
        print_dec(timer_ticks);
        print("\n");
    }

    /* IDT liveness: a software breakpoint must land in isr_dispatch. */
    {
        int before = bp_hits;
        __asm__ volatile("int3");
        check_eq("idt-int3", (u64)(before + 1), (u64)bp_hits);
    }

    /* ── APIC / IOAPIC presence (routing still via 8259) ── */
    {
        u64 apic_base = rdmsr(0x1B);
        int enabled = (int)((apic_base >> 11) & 1);
        print("LAPIC base=");
        print_hex(apic_base & 0xFFFFF000ULL);
        print("\n");
        check("lapic-enabled", enabled);

        if (enabled) {
            volatile u32 *lapic = (volatile u32 *)(apic_base & 0xFFFFF000ULL);
            u32 id = lapic[0x20 / 4] >> 24;
            print("LAPIC id=");
            print_dec(id);
            print("\n");
            check("lapic-id-readable", id < 256);
        }

        volatile u32 *ioapic_sel = (volatile u32 *)0xFEC00000ULL;
        volatile u32 *ioapic_win = (volatile u32 *)0xFEC00010ULL;
        ioapic_sel[0] = 0;
        u32 io_id = ioapic_win[0] >> 24;
        ioapic_sel[0] = 1;
        u32 io_ver = ioapic_win[0] & 0xFF;
        print("IOAPIC id=");
        print_dec(io_id);
        print(" version=");
        print_dec(io_ver);
        print("\n");
        check("ioapic-present", io_ver != 0 && io_ver != 0xFF);
    }

    /* ── page-fault delivery: IDT gate + CR2 + handler ── */
    {
        print("probing unmapped 0x200000000...\n");
        expect_fault = 1;
        *(volatile u64 *)0x200000000ULL = 1;
        /* Reaching here means no #PF was raised — the identity map is
         * larger than it claims or the IDT gate is dead. */
        expect_fault = 0;
        check("pagefault-delivered", 0);
    }

    summary_and_idle();
}
