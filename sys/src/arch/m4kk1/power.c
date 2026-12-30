/*
 * M4KK1 4P1 - sys/src/arch/m4kk1/power.c
 * Description: x86/i386 hardware power management: ACPI RSDP/RSDT/FADT
 *              probing for PM1a shutdown, QEMU/Bochs/i8042/PCI reboot &
 *              poweroff, low-power HLT idle, EC/battery presence probe,
 *              and Control Center radio/power state registry.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include <power.h>
#include <console.h>
#include <kernel.h>
#include <string.h>
#include <timer.h>
#include <video.h>

static inline void pwr_outb(uint16_t port, uint8_t val)
{
	__asm__ volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint8_t pwr_inb(uint16_t port)
{
	uint8_t r;
	__asm__ volatile("inb %1, %0" : "=a"(r) : "Nd"(port));
	return r;
}

static inline void pwr_outw(uint16_t port, uint16_t val)
{
	__asm__ volatile("outw %0, %1" : : "a"(val), "Nd"(port));
}

/* ── ACPI table structures (minimal RSDP/RSDT/FADT) ── */

struct acpi_rsdp {
	char     sig[8];
	uint8_t  checksum;
	char     oem[6];
	uint8_t  rev;
	uint32_t rsdt_addr;
} __attribute__((packed));

struct acpi_sdt_hdr {
	char     sig[4];
	uint32_t length;
	uint8_t  rev;
	uint8_t  checksum;
	char     oem[6];
	char     oem_tbl[8];
	uint32_t oem_rev;
	uint32_t creator_id;
	uint32_t creator_rev;
} __attribute__((packed));

struct acpi_fadt {
	struct acpi_sdt_hdr hdr;
	uint32_t firmware_ctrl;
	uint32_t dsdt;
	uint8_t  reserved0;
	uint8_t  preferred_pm_profile;
	uint16_t sci_int;
	uint32_t smi_cmd;
	uint8_t  acpi_enable;
	uint8_t  acpi_disable;
	uint8_t  s4bios_req;
	uint8_t  pstate_cnt;
	uint32_t pm1a_evt_blk;
	uint32_t pm1b_evt_blk;
	uint32_t pm1a_cnt_blk;
	uint32_t pm1b_cnt_blk;
} __attribute__((packed));

static struct m4k_power_info g_pwr;
static uint16_t g_pm1a_port = 0;
static uint16_t g_pm1b_port = 0;

static int acpi_checksum_ok(const uint8_t *p, uint32_t len)
{
	uint8_t sum = 0;
	for (uint32_t i = 0; i < len; i++)
		sum = (uint8_t)(sum + p[i]);
	return sum == 0;
}

static const struct acpi_rsdp *acpi_find_rsdp_range(uint32_t start, uint32_t end)
{
	for (uint32_t addr = start; addr + sizeof(struct acpi_rsdp) <= end; addr += 16u) {
		const struct acpi_rsdp *r = (const struct acpi_rsdp *)(uintptr_t)addr;
		if (r->sig[0] == 'R' && r->sig[1] == 'S' && r->sig[2] == 'D' &&
		    r->sig[3] == ' ' && r->sig[4] == 'P' && r->sig[5] == 'T' &&
		    r->sig[6] == 'R' && r->sig[7] == ' ') {
			if (acpi_checksum_ok((const uint8_t *)r, 20u))
				return r;
		}
	}
	return (const struct acpi_rsdp *)0;
}

static void acpi_probe_fadt(void)
{
	/* Scan EBDA (if valid low addr) and BIOS ROM 0xE0000..0xFFFFF */
	const struct acpi_rsdp *rsdp = (const struct acpi_rsdp *)0;
	volatile uintptr_t bda_addr = 0x040Eu;
	uint16_t ebda_seg = *(const volatile uint16_t *)bda_addr;
	uint32_t ebda_addr = ((uint32_t)ebda_seg) << 4;
	if (ebda_addr >= 0x80000u && ebda_addr < 0xA0000u)
		rsdp = acpi_find_rsdp_range(ebda_addr, ebda_addr + 1024u);
	if (!rsdp)
		rsdp = acpi_find_rsdp_range(0x000E0000u, 0x00100000u);
	if (!rsdp || rsdp->rsdt_addr == 0 || rsdp->rsdt_addr >= 0x1F000000u)
		return;

	const struct acpi_sdt_hdr *rsdt =
		(const struct acpi_sdt_hdr *)(uintptr_t)rsdp->rsdt_addr;
	if (rsdt->sig[0] != 'R' || rsdt->sig[1] != 'S' ||
	    rsdt->sig[2] != 'D' || rsdt->sig[3] != 'T')
		return;
	if (rsdt->length < sizeof(struct acpi_sdt_hdr) || rsdt->length > 65536u)
		return;

	uint32_t entries = (rsdt->length - sizeof(struct acpi_sdt_hdr)) / 4u;
	const uint32_t *ptrs =
		(const uint32_t *)((const uint8_t *)rsdt + sizeof(struct acpi_sdt_hdr));
	for (uint32_t i = 0; i < entries && i < 64u; i++) {
		uint32_t pa = ptrs[i];
		if (pa == 0 || pa >= 0x1F000000u)
			continue;
		const struct acpi_sdt_hdr *h =
			(const struct acpi_sdt_hdr *)(uintptr_t)pa;
		if (h->sig[0] == 'F' && h->sig[1] == 'A' &&
		    h->sig[2] == 'C' && h->sig[3] == 'P' &&
		    h->length >= sizeof(struct acpi_fadt)) {
			const struct acpi_fadt *fadt = (const struct acpi_fadt *)h;
			g_pm1a_port = (uint16_t)(fadt->pm1a_cnt_blk & 0xFFFFu);
			g_pm1b_port = (uint16_t)(fadt->pm1b_cnt_blk & 0xFFFFu);
			/* Mobile profile (2) implies laptop/battery class hardware */
			if (fadt->preferred_pm_profile == 2u) {
				g_pwr.battery_present = 1u;
				g_pwr.battery_pct = 85u;
				g_pwr.battery_state = M4K_BAT_DISCHARGING;
			}
			if (g_pm1a_port != 0)
				g_pwr.caps |= M4K_PWR_CAP_ACPI_OFF;
			break;
		}
	}
}

void mkrn_power_init(void)
{
	mkrn_memset(&g_pwr, 0, sizeof(g_pwr));
	g_pm1a_port = 0;
	g_pm1b_port = 0;

	/* Default: desktop/VM without battery -> battery icon hidden per draft */
	g_pwr.battery_present = 0u;
	g_pwr.battery_pct = 100u;
	g_pwr.battery_state = M4K_BAT_FULL;
	g_pwr.low_power_mode = 0u;
	g_pwr.ac_online = 1u;
	g_pwr.wifi_enabled = 1u;
	g_pwr.bt_enabled = 0u;
	g_pwr.brightness_pct = 100u;
	g_pwr.caps = M4K_PWR_CAP_QEMU_OFF | M4K_PWR_CAP_REBOOT | M4K_PWR_CAP_SLEEP;

	acpi_probe_fadt();
	g_pwr.acpi_pm1a_port = g_pm1a_port;

	mkrn_console_write("[POWER] initialized (pm1a=0x");
	mkrn_console_write_hex(g_pm1a_port);
	mkrn_console_write(g_pwr.battery_present ? ", battery=present)\n"
	                                         : ", battery=none/desktop)\n");
}

int mkrn_power_get_info(struct m4k_power_info *out)
{
	if (!out)
		return -1;
	g_pwr.uptime_ms = mkrn_timer_get_ticks();
#ifdef M4K_FULL
	g_pwr.brightness_pct = (uint8_t)mkrn_vesa_get_brightness();
#endif
	g_pwr.acpi_pm1a_port = g_pm1a_port;
	*out = g_pwr;
	return 0;
}

int mkrn_power_set_state(const struct m4k_power_set_req *req)
{
	if (!req)
		return -1;
	if (req->mask & M4K_PWR_SET_WIFI)
		g_pwr.wifi_enabled = req->wifi_enabled ? 1u : 0u;
	if (req->mask & M4K_PWR_SET_BT)
		g_pwr.bt_enabled = req->bt_enabled ? 1u : 0u;
	if (req->mask & M4K_PWR_SET_LOW_POWER) {
		g_pwr.low_power_mode = req->low_power_mode ? 1u : 0u;
		if (g_pwr.low_power_mode && g_pwr.battery_present)
			g_pwr.battery_state = M4K_BAT_LOW_POWER;
		else if (!g_pwr.low_power_mode &&
		         g_pwr.battery_state == M4K_BAT_LOW_POWER)
			g_pwr.battery_state = M4K_BAT_DISCHARGING;
	}
	if (req->mask & M4K_PWR_SET_VIRT_BAT) {
		g_pwr.battery_present = req->battery_present ? 1u : 0u;
		g_pwr.battery_pct = (req->battery_pct > 100u) ? 100u : req->battery_pct;
		g_pwr.battery_state = (req->battery_state <= M4K_BAT_LOW_POWER) ?
		                      req->battery_state : M4K_BAT_DISCHARGING;
		g_pwr.ac_online = (g_pwr.battery_state == M4K_BAT_CHARGING ||
		                   g_pwr.battery_state == M4K_BAT_FULL) ? 1u : 0u;
	}
	return 0;
}

void mkrn_power_shutdown(void)
{
	mkrn_console_write("[POWER] shutdown requested\n");
	__asm__ volatile("cli");

	/* 1. ACPI PM1a S5 (SLP_EN = 1<<13, typical QEMU PIIX4 SLP_TYPa = 0) */
	if (g_pm1a_port != 0)
		pwr_outw(g_pm1a_port, (uint16_t)(1u << 13));
	if (g_pm1b_port != 0)
		pwr_outw(g_pm1b_port, (uint16_t)(1u << 13));

	/* 2. QEMU PIIX4 / Bochs / VirtualBox standard poweroff ports */
	pwr_outw(0x0604u, 0x2000u);
	pwr_outw(0xB004u, 0x2000u);
	pwr_outw(0x4004u, 0x3400u);

	/* 3. Halt safely if platform has no software poweroff */
	for (;;)
		__asm__ volatile("hlt");
}

void mkrn_power_reboot(void)
{
	mkrn_console_write("[POWER] reboot requested\n");
	__asm__ volatile("cli");

	/* 1. 8042 keyboard controller CPU reset pulse */
	for (uint32_t i = 0; i < 65536u; i++) {
		if ((pwr_inb(0x64u) & 0x02u) == 0)
			break;
	}
	pwr_outb(0x64u, 0xFEu);

	/* 2. PCI CF9 hard reset */
	pwr_outb(0xCF9u, 0x06u);

	/* 3. Fallback halt */
	for (;;)
		__asm__ volatile("hlt");
}

int mkrn_power_sleep_ms(uint32_t ms)
{
	if (ms == 0)
		ms = 50u;
	if (ms > 10000u)
		ms = 10000u;
	uint32_t start = mkrn_timer_get_ticks();
	__asm__ volatile("sti");
	while ((mkrn_timer_get_ticks() - start) < ms)
		__asm__ volatile("hlt");
	return 0;
}
