#include <stdint.h>
#include <stdbool.h>
#include <console.h>
#include <kernel.h>
#include <memory.h>
#include <paging.h>
#include <video.h>
#include <mouse.h>
#include <process.h>
#include <surface.h>
#include <m4k_syscall.h>

/* Surface arena range validation (defined in sys/src/mm/surface.c).
 * Checked before kernel-side blit reads user pixel buffers so an
 * asynchronously exiting client never causes [PF] EFAULT in vesa.c. */
extern int mkrn_surface_range_valid(uint32_t va, uint32_t bytes);

/* Fast bit-exact (x / 255) for all x in [0..65535] (zero DIV). */
static inline uint32_t vesa_div255(uint32_t x)
{
    return (x + 1u + (x >> 8)) >> 8;
}

/* SWAR 2-channel + G alpha blend, bit-exact with (s*a + d*(255-a))/255. */
static inline uint32_t vesa_blend_pixel(uint32_t sp, uint32_t dp,
                                        uint32_t a, uint32_t ia)
{
    uint32_t rb = (sp & 0x00FF00FFu) * a + (dp & 0x00FF00FFu) * ia;
    rb = (rb + 0x00010001u + ((rb >> 8) & 0x00FF00FFu)) >> 8;
    uint32_t g = ((sp >> 8) & 0xFFu) * a + ((dp >> 8) & 0xFFu) * ia;
    g = (g + 1u + (g >> 8)) >> 8;
    return (rb & 0x00FF00FFu) | (g << 8);
}

/* ── Static framebuffer info ── */
static struct {
    uint32_t phys_addr;
    uint32_t width;
    uint32_t height;
    uint32_t bpp;
    uint32_t pitch;
    bool     initialized;
} fb_info;

/* Keep the internal LFB ABI stable. Only the compositor scanout moves. */
static uint32_t external_lfb, display_owner;

static uint32_t *vesa_scanout(void) {
	return (uint32_t *)(display_owner ? external_lfb : fb_info.phys_addr);
}

/* ── Back buffer for double buffering ── */
static uint32_t *back_buffer = NULL;
static uint32_t  back_buffer_size = 0;
static uint32_t  vesa_brightness_pct = 100u;

#include "../../../../include/m4k/pixel_span.h"

static inline void vesa_copy_lfb_pixels(uint32_t *dst, const uint32_t *src,
                                        uint32_t pixels)
{
    if (vesa_brightness_pct >= 100u) {
        m4k_copy_pixel_span(dst, src, pixels);
        return;
    }
    uint32_t s = (vesa_brightness_pct * 256u) / 100u;
    uint32_t i = 0;
    for (; i + 4u <= pixels; i += 4u) {
        uint32_t p0 = src[i];
        uint32_t p1 = src[i + 1u];
        uint32_t p2 = src[i + 2u];
        uint32_t p3 = src[i + 3u];
        dst[i]      = ((((p0 & 0x00FF00FFu) * s) >> 8) & 0x00FF00FFu) |
                      (((((p0 >> 8) & 0xFFu) * s) >> 8) << 8);
        dst[i + 1u] = ((((p1 & 0x00FF00FFu) * s) >> 8) & 0x00FF00FFu) |
                      (((((p1 >> 8) & 0xFFu) * s) >> 8) << 8);
        dst[i + 2u] = ((((p2 & 0x00FF00FFu) * s) >> 8) & 0x00FF00FFu) |
                      (((((p2 >> 8) & 0xFFu) * s) >> 8) << 8);
        dst[i + 3u] = ((((p3 & 0x00FF00FFu) * s) >> 8) & 0x00FF00FFu) |
                      (((((p3 >> 8) & 0xFFu) * s) >> 8) << 8);
    }
    for (; i < pixels; i++) {
        uint32_t p = src[i];
        uint32_t rb = (((p & 0x00FF00FFu) * s) >> 8) & 0x00FF00FFu;
        uint32_t g  = ((((p >> 8) & 0xFFu) * s) >> 8) & 0xFFu;
        dst[i] = rb | (g << 8);
    }
}

uint32_t mkrn_vesa_get_brightness(void)
{
    return vesa_brightness_pct;
}

int mkrn_vesa_set_brightness(uint32_t pct)
{
    if (pct < 10u) pct = 10u;
    if (pct > 100u) pct = 100u;
    if (vesa_brightness_pct == pct)
        return (int)vesa_brightness_pct;
    vesa_brightness_pct = pct;
    if (fb_info.initialized && back_buffer) {
        uint32_t *lfb = vesa_scanout();
        uint32_t pixels = fb_info.width * fb_info.height;
        vesa_copy_lfb_pixels(lfb, back_buffer, pixels);
    }
    return (int)vesa_brightness_pct;
}

/* ── Font data ── */
#include "font_8x16.c"

/* ── Cursor overlay (save/restore software sprite) ── */
#define CURSOR_W 16
#define CURSOR_H 16

/* 8x supersampled arrow. High nibble is silhouette coverage,
 * low nibble is the dark interior. The white rim stays visible on ink. */
static const uint8_t cursor_coverage[CURSOR_H][CURSOR_W] = {
	{144,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
	{240,192,32,0,0,0,0,0,0,0,0,0,0,0,0,0},
	{240,249,224,64,0,0,0,0,0,0,0,0,0,0,0,0},
	{240,255,252,241,112,0,0,0,0,0,0,0,0,0,0,0},
	{240,255,255,254,243,160,16,0,0,0,0,0,0,0,0,0},
	{240,255,255,255,255,246,192,32,0,0,0,0,0,0,0,0},
	{240,255,255,255,255,255,249,224,64,0,0,0,0,0,0,0},
	{240,255,255,255,255,255,255,252,241,128,0,0,0,0,0,0},
	{240,255,255,255,255,255,255,255,254,243,176,16,0,0,0,0},
	{240,255,255,255,254,255,255,253,252,250,242,208,48,0,0,0},
	{240,255,255,249,241,254,250,240,224,208,176,160,128,0,0,0},
	{240,255,247,224,192,248,255,243,64,0,0,0,0,0,0,0},
	{240,244,208,32,48,241,255,250,176,0,0,0,0,0,0,0},
	{240,176,16,0,0,176,249,255,243,64,0,0,0,0,0,0},
	{144,0,0,0,0,64,242,250,243,176,0,0,0,0,0,0},
	{0,0,0,0,0,0,176,176,96,32,0,0,0,0,0,0},
};

static int32_t cursor_x = 400;
static int32_t cursor_y = 300;
static int32_t cursor_old_x = -1;
static int32_t cursor_old_y = -1;
static uint32_t cursor_bg[CURSOR_W * CURSOR_H];
static bool    cursor_enabled = false;

void mkrn_vesa_set_cursor_pos(int32_t x, int32_t y)
{
    if (x < 0) x = 0;
    if (x >= (int32_t)fb_info.width) x = (int32_t)fb_info.width - 1;
    if (y < 0) y = 0;
    if (y >= (int32_t)fb_info.height) y = (int32_t)fb_info.height - 1;
    cursor_x = x;
    cursor_y = y;
}

void mkrn_vesa_cursor_enable(int enable)
{
    cursor_enabled = !!enable;
}

/* Blend over the clean background saved before each cursor update. */
static void cursor_paint_on_backbuf(int sx, int sy)
{
    if (!back_buffer) return;
    int w = (int)fb_info.width;
    int h = (int)fb_info.height;
    for (int row = 0; row < CURSOR_H; row++) {
        int py = sy + row;
        if (py < 0 || py >= h) continue;
        for (int col = 0; col < CURSOR_W; col++) {
            int px = sx + col;
            if (px < 0 || px >= w) continue;
            unsigned sample = cursor_coverage[row][col];
            if (!sample) continue;
            unsigned bg = 15 - (sample >> 4), ink = sample & 15;
            unsigned white = (15-bg-ink)*255;
            uint32_t old = back_buffer[py*w+px];
            unsigned r = (((old>>16)&255)*bg + white + ink*17)/15;
            unsigned g = (((old>>8)&255)*bg + white + ink*24)/15;
            unsigned b = ((old&255)*bg + white + ink*39)/15;
            back_buffer[py*w+px] = (r<<16) | (g<<8) | b;
        }
    }
}

/* Save a CURSOR_W x CURSOR_H rect from back_buffer into cursor_bg */
static void cursor_save_bg(int sx, int sy)
{
    if (!back_buffer) return;
    int w = (int)fb_info.width;
    int h = (int)fb_info.height;
    for (int row = 0; row < CURSOR_H; row++) {
        int py = sy + row;
        if (py < 0 || py >= h) {
            mkrn_memset(&cursor_bg[row * CURSOR_W], 0, CURSOR_W * 4);
            continue;
        }
        for (int col = 0; col < CURSOR_W; col++) {
            int px = sx + col;
            if (px < 0 || px >= w)
                cursor_bg[row * CURSOR_W + col] = 0;
            else
                cursor_bg[row * CURSOR_W + col] = back_buffer[py * w + px];
        }
    }
}

/* Restore cursor_bg pixels onto back_buffer (erase cursor) */
static void cursor_restore_bg(int sx, int sy)
{
    if (!back_buffer) return;
    int w = (int)fb_info.width;
    int h = (int)fb_info.height;
    for (int row = 0; row < CURSOR_H; row++) {
        int py = sy + row;
        if (py < 0 || py >= h) continue;
        for (int col = 0; col < CURSOR_W; col++) {
            int px = sx + col;
            if (px < 0 || px >= w) continue;
            back_buffer[py * w + px] = cursor_bg[row * CURSOR_W + col];
        }
    }
}

/* ── Full cursor cycle: restore old, save new, draw new ── */
void mkrn_vesa_update_cursor(void)
{
    if (!cursor_enabled || !back_buffer || !fb_info.initialized)
        return;

    /* Single source of truth: the mouse driver's accumulated absolute
     * position (already clamped to the screen and carrying the 2x
     * ballistics).  Syncing here (not only in mkrn_vesa_flip) means
     * mid-frame cursor moves stay aligned with hit-testing no matter
     * when the WM asks for an update. */
    if (mkrn_mouse_is_initialized()) {
        int32_t mx, my;
        mkrn_mouse_get_position(&mx, &my);
        cursor_x = mx;
        cursor_y = my;
    }

    int nx = cursor_x;
    int ny = cursor_y;

    if (nx >= (int)fb_info.width)  nx = (int)fb_info.width - 1;
    if (ny >= (int)fb_info.height) ny = (int)fb_info.height - 1;
    if (nx < 0) nx = 0;
    if (ny < 0) ny = 0;

    if (nx == cursor_old_x && ny == cursor_old_y)
        return;

    /* Restore old cursor position from saved background */
    if (cursor_old_x >= 0 && cursor_old_y >= 0)
        cursor_restore_bg(cursor_old_x, cursor_old_y);

    /* Save new position background and draw */
    cursor_save_bg(nx, ny);
    cursor_paint_on_backbuf(nx, ny);

    /* Flip both rects: old (restored) and new (with cursor) */
    if (cursor_old_x >= 0 && cursor_old_y >= 0)
        mkrn_vesa_flip_rect(cursor_old_x, cursor_old_y, CURSOR_W, CURSOR_H);
    mkrn_vesa_flip_rect(nx, ny, CURSOR_W, CURSOR_H);

    cursor_old_x = nx;
    cursor_old_y = ny;
}

/* ── VBLANK sync (defined after the inb helper below) ── */
static void mkrn_vesa_wait_vblank(void);

/* ── Partial flip: copy a rect from back_buffer to LFB ── */
void mkrn_vesa_flip_rect(int x, int y, int w, int h)
{
    if (!fb_info.initialized || !back_buffer)
        return;
    if (w <= 0 || h <= 0) return;

    int scr_w = (int)fb_info.width;
    int scr_h = (int)fb_info.height;

    /* Clip to screen */
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > scr_w) w = scr_w - x;
    if (y + h > scr_h) h = scr_h - y;
    if (w <= 0 || h <= 0) return;

    uint32_t *lfb = vesa_scanout();
    uint32_t *src = back_buffer + y * scr_w + x;
    uint32_t *dst = lfb + y * scr_w + x;

    mkrn_vesa_wait_vblank();

#ifdef M4K_FLIP_DEBUG
    {
        static int nflips;
        if (nflips++ < 16) {
            extern void mkrn_console_write(const char *);
            extern void mkrn_console_write_hex(uint32_t);
            mkrn_console_write("[FLIP] rect ");
            mkrn_console_write_hex((uint32_t)x);
            mkrn_console_write(",");
            mkrn_console_write_hex((uint32_t)y);
            mkrn_console_write(" ");
            mkrn_console_write_hex((uint32_t)w);
            mkrn_console_write("x");
            mkrn_console_write_hex((uint32_t)h);
            mkrn_console_write(" bb_px=");
            mkrn_console_write_hex(src[0]);
            mkrn_console_write(" lfb_px_before=");
            mkrn_console_write_hex(dst[0]);
            mkrn_console_write("\n");
        }
    }
#endif

    if (x == 0 && w == scr_w) {
        uint32_t pixels = (uint32_t)w * (uint32_t)h;
        vesa_copy_lfb_pixels(dst, src, pixels);
        return;
    }

    for (int row = 0; row < h; row++) {
        uint32_t pixels = (uint32_t)w;
        uint32_t *s = src + row * scr_w;
        uint32_t *d = dst + row * scr_w;
        vesa_copy_lfb_pixels(d, s, pixels);
    }
}

/* ── I/O port helpers ── */
static inline void outb(uint16_t port, uint8_t val)
{
    __asm__ volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint8_t inb(uint16_t port)
{
    uint8_t ret;
    __asm__ volatile("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

/* ── VBLANK sync ──
 * Bochs VBE linear framebuffer (-vga std) is double-buffered by the
 * display backend rather than racing a CRT beam on legacy VGA port
 * 0x3DA.  Busy-polling inb(0x3DA) up to 300 times per flip (and 600
 * times per cursor move) caused hundreds of slow I/O traps per frame
 * under QEMU TCG and dragged desktop FPS down to ~30 FPS without
 * preventing tearing.  Keep this hook as a fast no-op on Bochs VBE. */
static void mkrn_vesa_wait_vblank(void)
{
}

static inline void outw(uint16_t port, uint16_t val)
{
    __asm__ volatile("outw %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint16_t inw(uint16_t port)
{
    uint16_t ret;
    __asm__ volatile("inw %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void outl(uint16_t port, uint32_t val)
{
    __asm__ volatile("outl %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint32_t inl(uint16_t port)
{
    uint32_t ret;
    __asm__ volatile("inl %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

/* ── Bochs VBE helpers ── */
static void vbe_write(uint16_t index, uint16_t value)
{
    outw(VBE_DISPI_IOPORT_INDEX, index);
    outw(VBE_DISPI_IOPORT_DATA, value);
}

static uint16_t vbe_read(uint16_t index)
{
    outw(VBE_DISPI_IOPORT_INDEX, index);
    return inw(VBE_DISPI_IOPORT_DATA);
}

/* ── PCI config read/write ── */
static uint32_t pci_config_read(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset)
{
    uint32_t address = 0x80000000
        | ((uint32_t)bus   << 16)
        | ((uint32_t)slot  << 11)
        | ((uint32_t)func  << 8)
        | (offset & 0xFC);
    outl(0xCF8, address);
    return inl(0xCFC);
}

static void pci_config_write(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset, uint32_t val)
{
    uint32_t address = 0x80000000
        | ((uint32_t)bus   << 16)
        | ((uint32_t)slot  << 11)
        | ((uint32_t)func  << 8)
        | (offset & 0xFC);
    outl(0xCF8, address);
    outl(0xCFC, val);
}

/* ── PCI device dump ── */
static void pci_dump_all(void)
{
    M4K_LOG_INFO("vesa: PCI device dump:\n");
    for (uint32_t bus = 0; bus < 256; bus++) {
        for (uint32_t slot = 0; slot < 32; slot++) {
            uint32_t vendor = pci_config_read((uint8_t)bus, (uint8_t)slot, 0, 0);
            if (vendor == 0xFFFFFFFF || vendor == 0)
                continue;
            uint32_t dev_id = vendor >> 16;
            uint32_t ven_id = vendor & 0xFFFF;
            uint32_t class_rev = pci_config_read((uint8_t)bus, (uint8_t)slot, 0, 8);
            uint8_t class_code = (uint8_t)((class_rev >> 24) & 0xFF);
            uint8_t subclass   = (uint8_t)((class_rev >> 16) & 0xFF);
            mkrn_console_write("  ");
            mkrn_console_write_hex(bus);
            mkrn_console_write(":");
            mkrn_console_write_hex(slot);
            mkrn_console_write(".0  ven=");
            mkrn_console_write_hex(ven_id);
            mkrn_console_write(" dev=");
            mkrn_console_write_hex(dev_id);
            mkrn_console_write(" class=");
            mkrn_console_write_hex(class_code);
            mkrn_console_write(" sub=");
            mkrn_console_write_hex(subclass);
            mkrn_console_write("  BARs:");
            for (int bar = 0; bar < 6; bar++) {
                uint32_t b = pci_config_read((uint8_t)bus, (uint8_t)slot, 0, 0x10 + bar * 4);
                mkrn_console_write(" ");
                mkrn_console_write_hex(b);
            }
            mkrn_console_write("\n");
        }
    }
}

/* ── Find VGA controller BAR0 ── */
static uint32_t pci_find_vga_lfb(void)
{
    for (uint32_t bus = 0; bus < 256; bus++) {
        for (uint32_t slot = 0; slot < 32; slot++) {
            uint32_t vendor = pci_config_read((uint8_t)bus, (uint8_t)slot, 0, 0);
            if (vendor == 0xFFFFFFFF || vendor == 0)
                continue;
            uint32_t dev_id = vendor >> 16;
            uint32_t ven_id = vendor & 0xFFFF;
            uint32_t class_rev = pci_config_read((uint8_t)bus, (uint8_t)slot, 0, 8);
            uint8_t class_code = (uint8_t)((class_rev >> 24) & 0xFF);
            if (class_code != 0x03 || ((class_rev >> 16) & 255) != 0)
                continue;
            /* VGA controller found - dump all BARs */
            M4K_LOG_INFO("vesa: VGA at PCI ");
            mkrn_console_write_hex(bus);
            mkrn_console_write(":");
            mkrn_console_write_hex(slot);
            mkrn_console_write(".0 (");
            mkrn_console_write_hex(ven_id);
            mkrn_console_write(":");
            mkrn_console_write_hex(dev_id);
            mkrn_console_write(")\n");
            for (int bar = 0; bar < 6; bar++) {
                uint32_t b = pci_config_read((uint8_t)bus, (uint8_t)slot, 0, 0x10 + bar * 4);
                uint32_t addr;
                if (b & 1) {
                    addr = b & 0xFFFFFFFC;
                    mkrn_console_write("  BAR");
                    mkrn_console_write_dec(bar);
                    mkrn_console_write(": I/O 0x");
                } else {
                    addr = b & 0xFFFFFFF0;
                    mkrn_console_write("  BAR");
                    mkrn_console_write_dec(bar);
                    mkrn_console_write(": MEM 0x");
                }
                mkrn_console_write_hex(addr);
                mkrn_console_write(" (raw=0x");
                mkrn_console_write_hex(b);
                mkrn_console_write(")\n");
            }
            /* Find the largest memory BAR >= 1MB - that's our LFB */
            uint32_t lfb = 0;
            uint32_t lfb_size = 0;
            for (int bar = 0; bar < 6; bar++) {
                uint32_t b = pci_config_read((uint8_t)bus, (uint8_t)slot, 0, 0x10 + bar * 4);
                if (b & 1) continue; /* skip I/O BARs */
                uint32_t addr = b & 0xFFFFFFF0;
                if (addr == 0) continue;
                /* Get BAR size by writing all 1s */
                pci_config_write((uint8_t)bus, (uint8_t)slot, 0, 0x10 + bar * 4, 0xFFFFFFFF);
                uint32_t size_raw = pci_config_read((uint8_t)bus, (uint8_t)slot, 0, 0x10 + bar * 4);
                pci_config_write((uint8_t)bus, (uint8_t)slot, 0, 0x10 + bar * 4, b); /* restore */
                uint32_t size = (~(size_raw & 0xFFFFFFF0)) + 1;
                if (size > lfb_size) {
                    lfb = addr;
                    lfb_size = size;
                }
            }
            if (lfb) {
                M4K_LOG_INFO("vesa: found LFB at 0x");
                mkrn_console_write_hex(lfb);
                mkrn_console_write(" (size=");
                mkrn_console_write_dec(lfb_size);
                mkrn_console_write(")\n");
            }
            return lfb;
        }
    }
    M4K_LOG_WARN("vesa: no VGA controller found via PCI scan\n");
    return 0;
}

/** Configure QEMU secondary-vga via its own BAR2 DISPI registers.
 * Port I/O addresses only the primary VGA adapter. Both heads use the
 * same mode so the compositor can move without changing client geometry. */
static void vesa_probe_external(void) {
	for (int slot = 0; slot < 32; slot++) {
		if (pci_config_read(0, slot, 0, 0) != 0x11111234u ||
		    (pci_config_read(0, slot, 0, 8) >> 16) != 0x0380u)
			continue;
		uint32_t fb = pci_config_read(0, slot, 0, 0x10);
		uint32_t mmio = pci_config_read(0, slot, 0, 0x18);
		if ((fb & 7u) || (mmio & 7u))
			continue;
		fb &= ~15u;
		mmio &= ~15u;
		if (!fb || !mmio || fb == fb_info.phys_addr ||
		    (fb & 0xfffu) || (mmio & 0xfffu) ||
		    fb > 0xfffff000u - back_buffer_size || mmio > 0xffffe000u)
			continue;
		if (mkrn_paging_map_device(mmio, 4096, 0) ||
		    mkrn_paging_map_device(fb, back_buffer_size, 0))
			continue;
		uint32_t command = pci_config_read(0, slot, 0, 4);
		if (!(command & 2u))
			pci_config_write(0, slot, 0, 4, (command & 0xffffu) | 2u);
		volatile uint16_t *reg = (volatile uint16_t *)(mmio + 0x500);
		if ((reg[VBE_DISPI_INDEX_ID] & 0xfff0) != 0xb0c0)
			continue;
		reg[VBE_DISPI_INDEX_ENABLE] = VBE_DISPI_DISABLED;
		reg[VBE_DISPI_INDEX_XRES] = fb_info.width;
		reg[VBE_DISPI_INDEX_YRES] = fb_info.height;
		reg[VBE_DISPI_INDEX_BPP] = 32;
		reg[VBE_DISPI_INDEX_ENABLE] = VBE_DISPI_ENABLED | VBE_DISPI_LFB_ENABLED;
		if (reg[VBE_DISPI_INDEX_XRES] != fb_info.width ||
		    reg[VBE_DISPI_INDEX_YRES] != fb_info.height ||
		    reg[VBE_DISPI_INDEX_BPP] != 32 || !(reg[VBE_DISPI_INDEX_ENABLE] & 1))
			continue;
		/* A secondary adapter has no VGA BIOS to unblank the attribute
		 * controller. Reset the index latch, then enable video output. */
		volatile uint8_t *vga = (volatile uint8_t *)(mmio + 0x400);
		(void)vga[0x1a];
		vga[0] = 0x20;
		external_lfb = fb;
		mkrn_memset((void *)fb, 0, back_buffer_size);
		mkrn_console_write("[DISPLAY] external ready at ");
		mkrn_console_write_hex(fb);
		mkrn_console_write("\n");
		return;
	}
}

/** Stop all writes to the external screen and erase the last desktop. */
void mkrn_display_owner_exit(uint32_t pid) {
	if (pid && pid == display_owner) {
		display_owner = 0;
		mkrn_memset((void *)external_lfb, 0, back_buffer_size);
		mkrn_memset((void *)fb_info.phys_addr, 0, back_buffer_size);
	}
}

/** Query returns absent, available or active. Frame arguments must belong
 * to the calling window manager and cover a complete screen. */
uint32_t m4k_syscall_display_route_impl(uint32_t op, uint32_t pixels,
		uint32_t c, uint32_t d, uint32_t e) {
	(void)c; (void)d; (void)e;
	if (op == M4K_DISPLAY_QUERY)
		return display_owner ? 2 : (external_lfb != 0);
	mkrn_process_t *proc = mkrn_process_get_current();
	if (!proc || !proc->pid || !proc->as || !proc->as->arena_all ||
	    !external_lfb || mkrn_process_get_uid() ||
	    (display_owner && display_owner != proc->pid))
		return (uint32_t)-1;
	if (op == M4K_DISPLAY_UNDOCK) {
		mkrn_display_owner_exit(proc->pid);
		return 0;
	}
	if (op != M4K_DISPLAY_DOCK && !(op == M4K_DISPLAY_PHONE_FRAME && display_owner))
		return (uint32_t)-1;
	if (pixels < M4K_LAYOUT_ARENA_LO || pixels >= M4K_LAYOUT_ARENA_HI ||
	    (pixels - M4K_LAYOUT_ARENA_LO) % M4K_SURFACE_BYTES ||
	    mkrn_surface_owner(pixels) != (int)proc->pid ||
	    mkrn_surface_owner(pixels + back_buffer_size - 1) != (int)proc->pid ||
	    !mkrn_surface_range_valid(pixels, back_buffer_size))
		return (uint32_t)-1;
	display_owner = proc->pid;
	vesa_copy_lfb_pixels((uint32_t *)fb_info.phys_addr, (uint32_t *)pixels,
			    back_buffer_size / 4);
	return 0;
}

/* ── Initialize Bochs VBE framebuffer ── */
void mkrn_vesa_init(void)
{
    M4K_LOG_INFO("vesa: initializing Bochs VBE\n");

    pci_dump_all();

    uint16_t id = vbe_read(VBE_DISPI_INDEX_ID);
    if (id < 0xB0C0) {
        M4K_LOG_ERROR("vesa: Bochs VBE not available (ID=");
        mkrn_console_write_hex(id);
        mkrn_console_write(")\n");
        return;
    }

    vbe_write(VBE_DISPI_INDEX_ENABLE, VBE_DISPI_DISABLED);
    vbe_write(VBE_DISPI_INDEX_XRES, VBE_DEFAULT_WIDTH);
    vbe_write(VBE_DISPI_INDEX_YRES, VBE_DEFAULT_HEIGHT);
    vbe_write(VBE_DISPI_INDEX_BPP, VBE_DEFAULT_BPP);
    vbe_write(VBE_DISPI_INDEX_ENABLE,
        VBE_DISPI_ENABLED | VBE_DISPI_LFB_ENABLED);

    uint32_t lfb = pci_find_vga_lfb();
    if (lfb == 0)
        lfb = 0xE0000000;

    fb_info.phys_addr   = lfb;
    fb_info.width       = VBE_DEFAULT_WIDTH;
    fb_info.height      = VBE_DEFAULT_HEIGHT;
    fb_info.bpp         = VBE_DEFAULT_BPP;
    fb_info.pitch       = VBE_DEFAULT_WIDTH * (VBE_DEFAULT_BPP / 8);
    fb_info.initialized = true;

    /* The linear framebuffer lives above the 512 MiB identity limit,
     * so it needs an explicit mapping.  User-accessible: Copland and
     * the gfx test clients write pixels straight into it.  16 MiB is
     * the QEMU stdvga BAR (and the top 4 GiB of PCI space ends at
     * 0xFFFFFFFF, so a 64 MiB span at 0xFD000000 would wrap). */
    if (mkrn_paging_map_device(lfb, 0x01000000u, 1) != 0) {
        M4K_LOG_ERROR("vesa: cannot map LFB\n");
        return;
    }

    /* Allocate back buffer */
    back_buffer_size = fb_info.width * fb_info.height * (fb_info.bpp / 8);
    /* The kernel linker heap (0x29c000..0x69c000, 4MB) cannot hold a
     * 1.9MB frame buffer plus every other allocation: a first-fit
     * block near the heap tail silently ran past __heap_end and the
     * full-screen gradient fill overwrote the fixed user-ELF window
     * at 0x600000+ (killing init/MDM — the "MDM GPF" of commit
     * 8374944).  Large buffers belong to the buddy zone above the
     * ramdisk (0x3000000+), page-aligned, far from every fixed
     * window.  Pages: size rounded up to 4KB. */
    {
        size_t pages = (back_buffer_size + 0xFFF) >> 12;
        back_buffer = (uint32_t *)mkrn_memory_alloc_page(pages);
    }
    if (!back_buffer) {
        M4K_LOG_ERROR("vesa: failed to allocate back buffer\n");
        return;
    }
    /* zero the fresh pages so the first flip does not flash garbage */
    mkrn_memset(back_buffer, 0, back_buffer_size);

    mkrn_console_write("[INFO] vesa: framebuffer at 0x");
    mkrn_console_write_hex(fb_info.phys_addr);
    mkrn_console_write(", ");
    mkrn_console_write_dec(fb_info.width);
    mkrn_console_write("x");
    mkrn_console_write_dec(fb_info.height);
    mkrn_console_write("x");
    mkrn_console_write_dec(fb_info.bpp);
    mkrn_console_write(", pitch=");
    mkrn_console_write_dec(fb_info.pitch);
    mkrn_console_write("\n");

    cursor_enabled = true;

    /* Clear to black */
    mkrn_vesa_clear(VESA_COLOR_BLACK);

    vesa_probe_external();

    /* Quick self-test: write to LFB and verify readback */
    {
        uint32_t *lfb_test = (uint32_t *)fb_info.phys_addr;
        lfb_test[0] = 0x00FF0000;
        lfb_test[1] = 0x0000FF00;
        if (lfb_test[0] == 0x00FF0000 && lfb_test[1] == 0x0000FF00)
            M4K_LOG_INFO("vesa: LFB readback OK\n");
        else
            M4K_LOG_WARN("vesa: LFB readback FAILED\n");
    }
}

/* ── Phase 1: Double buffering ── */

void mkrn_vesa_flip(void)
{
    if (!fb_info.initialized || !back_buffer)
        return;

    if (mkrn_mouse_is_initialized()) {
        int32_t mx, my;
        mkrn_mouse_get_position(&mx, &my);
        mkrn_vesa_set_cursor_pos(mx, my);
    }

    /* Draw cursor onto fresh back_buffer (composite just wrote the scene) */
    if (cursor_enabled) {
        cursor_save_bg(cursor_x, cursor_y);
        cursor_paint_on_backbuf(cursor_x, cursor_y);
    }

    uint32_t *lfb = vesa_scanout();
    const uint32_t *src = back_buffer;
    uint32_t pixels = fb_info.width * fb_info.height;

    mkrn_vesa_wait_vblank();

    vesa_copy_lfb_pixels(lfb, src, pixels);

    /* Track cursor position for mid-frame cursor_update save/restore */
    cursor_old_x = cursor_x;
    cursor_old_y = cursor_y;
}

void mkrn_vesa_clear(uint32_t color)
{
    if (!back_buffer)
        return;

    /* rep stosl fill: 1024x600x4 = 2.4MB per clear — the per-pixel
     * C loop dominated boot and window-drag redraw paths.
     * NOTE: the fill pointer is a LOCAL copy — with "+D"(back_buffer)
     * the advanced post-rep EDI was written back into the global,
     * so every clear started 1.9MB further up, walking the fill
     * straight over buddy free-list nodes stored in free pages
     * (phase-3 fork double-issue root cause). */
    uint32_t pixels = fb_info.width * fb_info.height;
    uint32_t *dst = back_buffer;
    __asm__ volatile("cld; rep stosl"
        : "+c"(pixels), "+D"(dst)
        : "a"(color)
        : "memory");
    (void)dst;
}

/* ── Phase 2: Drawing primitives ── */

void mkrn_vesa_put_pixel(int x, int y, uint32_t color)
{
    if (!back_buffer)
        return;
    if (x < 0 || x >= (int)fb_info.width || y < 0 || y >= (int)fb_info.height)
        return;
    back_buffer[y * fb_info.width + x] = color;
}

void mkrn_vesa_draw_line(int x1, int y1, int x2, int y2, uint32_t color)
{
    int dx = x2 - x1;
    int dy = y2 - y1;
    int stepx = (dx > 0) ? 1 : (dx < 0) ? -1 : 0; if (dx < 0) dx = -dx;
    int stepy = (dy > 0) ? 1 : (dy < 0) ? -1 : 0; if (dy < 0) dy = -dy;

    int err = dx - dy;
    int x = x1, y = y1;

    while (1) {
        mkrn_vesa_put_pixel(x, y, color);
        if (x == x2 && y == y2) break;
        int e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x += stepx; }
        if (e2 < dx)  { err += dx; y += stepy; }
    }
}

void mkrn_vesa_draw_rect(int x, int y, int w, int h, uint32_t color, int fill)
{
    if (fill) {
        if (!back_buffer)
            return;
        /* Clip once, then write through a row pointer — the old
         * per-pixel put_pixel re-ran full bounds checks for every
         * pixel of every filled rect (the hottest GUI primitive). */
        int x2 = x + w;
        int y2 = y + h;
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        if (x2 > (int)fb_info.width)  x2 = (int)fb_info.width;
        if (y2 > (int)fb_info.height) y2 = (int)fb_info.height;
        if (x >= x2 || y >= y2)
            return;
        for (int row = y; row < y2; row++) {
            uint32_t *prow =
                back_buffer + (uint32_t)row * fb_info.width
                + (uint32_t)x;
            uint32_t cnt = (uint32_t)(x2 - x);
            /* rep stosl — the same win flip_rect/gfx_blit already get
             * from rep movsl; store-fill skips the load of every pixel. */
            __asm__ volatile("cld; rep stosl"
                : "+c"(cnt), "+D"(prow)
                : "a"(color)
                : "memory");
        }
    } else {
        mkrn_vesa_draw_line(x, y, x + w - 1, y, color);
        mkrn_vesa_draw_line(x, y, x, y + h - 1, color);
        mkrn_vesa_draw_line(x + w - 1, y, x + w - 1, y + h - 1, color);
        mkrn_vesa_draw_line(x, y + h - 1, x + w - 1, y + h - 1, color);
    }
}

void mkrn_vesa_put_char(int x, int y, char c, uint32_t fg, uint32_t bg)
{
    int idx = (int)(unsigned char)c - FONT_8X16_FIRST;
    if (idx < 0 || idx >= FONT_8X16_CHARS)
        return;

    const unsigned char *glyph = font_8x16 + idx * FONT_8X16_HEIGHT;
    /* Clip once per glyph instead of bounds-checking every pixel via
     * put_pixel — text rendering is the hottest per-pixel path after
     * rect fill.  Write through row pointers like draw_rect does. */
    int x0 = x > 0 ? x : 0;
    int x_end = x + FONT_8X16_WIDTH;
    if (x_end > (int)fb_info.width)
        x_end = (int)fb_info.width;
    int y0 = y > 0 ? y : 0;
    int y_end = y + FONT_8X16_HEIGHT;
    if (y_end > (int)fb_info.height)
        y_end = (int)fb_info.height;
    if (x0 >= x_end || y0 >= y_end)
        return;

    for (int row = y0; row < y_end; row++) {
        unsigned char bits = glyph[row - y];
        uint32_t *prow =
            back_buffer + (uint32_t)row * fb_info.width;
        for (int col = x0; col < x_end; col++)
            prow[col] =
                (bits & (0x80 >> (col - x))) ? fg : bg;
    }
}

void mkrn_vesa_put_string(int x, int y, const char *s, uint32_t fg, uint32_t bg)
{
    int cx = x;
    while (*s) {
        if (*s == '\n') {
            cx = x;
            y += FONT_8X16_HEIGHT + 2;
        } else {
            mkrn_vesa_put_char(cx, y, *s, fg, bg);
            cx += FONT_8X16_WIDTH + 1;
        }
        s++;
    }
}

int mkrn_vesa_is_initialized(void)
{
    return (fb_info.initialized && back_buffer != NULL) ? 1 : 0;
}

void mkrn_vesa_put_string_2x(int x, int y, const char *s, uint32_t fg, uint32_t bg)
{
    if (!back_buffer || !s)
        return;
    int cx = x;
    int scr_w = (int)fb_info.width;
    int scr_h = (int)fb_info.height;
    while (*s) {
        if (*s == '\n') {
            cx = x;
            y += FONT_8X16_HEIGHT * 2 + 4;
            s++;
            continue;
        }
        int idx = (int)(unsigned char)(*s) - FONT_8X16_FIRST;
        if (idx >= 0 && idx < FONT_8X16_CHARS) {
            const unsigned char *glyph = font_8x16 + idx * FONT_8X16_HEIGHT;
            for (int row = 0; row < FONT_8X16_HEIGHT; row++) {
                unsigned char bits = glyph[row];
                for (int dy = 0; dy < 2; dy++) {
                    int py = y + row * 2 + dy;
                    if (py < 0 || py >= scr_h)
                        continue;
                    uint32_t *prow = back_buffer + (uint32_t)py * (uint32_t)scr_w;
                    for (int col = 0; col < FONT_8X16_WIDTH; col++) {
                        uint32_t c = (bits & (0x80 >> col)) ? fg : bg;
                        int px = cx + col * 2;
                        if (px >= 0 && px < scr_w)
                            prow[px] = c;
                        if (px + 1 >= 0 && px + 1 < scr_w)
                            prow[px + 1] = c;
                    }
                }
            }
        }
        cx += (FONT_8X16_WIDTH + 1) * 2;
        s++;
    }
}

/* ── Draw test pattern (for userspace trigger) ── */
void mkrn_vesa_draw_test_pattern(void)
{
    if (!fb_info.initialized || !back_buffer)
        return;

    int w = (int)fb_info.width;
    int h = (int)fb_info.height;

    mkrn_vesa_clear(VESA_COLOR_BLACK);

    /* Rainbow stripes */
    int bar_h = h / 6;
    uint32_t colors[] = {
        VESA_COLOR_RED, VESA_COLOR_ORANGE, VESA_COLOR_YELLOW,
        VESA_COLOR_GREEN, VESA_COLOR_BLUE, VESA_COLOR_MAGENTA
    };
    for (int i = 0; i < 6; i++)
        mkrn_vesa_draw_rect(0, i * bar_h, w, bar_h, colors[i], 1);

    /* White border */
    mkrn_vesa_draw_rect(4, 4, w - 8, h - 8, VESA_COLOR_WHITE, 0);

    /* Centered text */
    const char *line1 = "M4KK1 Graphics Test";
    const char *line2 = "Framebuffer ready";
    int l1 = 0; while (line1[l1]) l1++;
    int l2 = 0; while (line2[l2]) l2++;
    int cx1 = (w - l1 * (FONT_8X16_WIDTH + 1)) / 2;
    int cx2 = (w - l2 * (FONT_8X16_WIDTH + 1)) / 2;
    int cy = h / 2;

    mkrn_vesa_put_string(cx1, cy - 20, line1, VESA_COLOR_WHITE, VESA_COLOR_BLACK);
    mkrn_vesa_put_string(cx2, cy + 4, line2, VESA_COLOR_YELLOW, VESA_COLOR_BLACK);

    mkrn_vesa_flip();
}

/* ── Syscall: draw test pattern ── */
uint32_t m4k_syscall_draw_test_pattern_impl(
    uint32_t arg1, uint32_t arg2, uint32_t arg3,
    uint32_t arg4, uint32_t arg5)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4; (void)arg5;
    mkrn_vesa_draw_test_pattern();
    return 0;
}

/* ── Syscall: flip (update display + cursor) ── */
uint32_t m4k_syscall_flip_impl(
    uint32_t arg1, uint32_t arg2, uint32_t arg3,
    uint32_t arg4, uint32_t arg5)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4; (void)arg5;
    mkrn_vesa_flip();
    return 0;
}

/* ── Syscall: return framebuffer info to userspace ── */
uint32_t m4k_syscall_get_framebuffer_info_impl(
    uint32_t buf_ptr, uint32_t arg2, uint32_t arg3,
    uint32_t arg4, uint32_t arg5)
{
    (void)arg2; (void)arg3; (void)arg4; (void)arg5;

    if (!fb_info.initialized)
        return (uint32_t)-1;

    struct m4k_framebuffer_info *ufb = (struct m4k_framebuffer_info *)buf_ptr;
    if (!ufb)
        return (uint32_t)-1;

    ufb->phys_addr = fb_info.phys_addr;
    ufb->width     = fb_info.width;
    ufb->height    = fb_info.height;
    ufb->bpp       = fb_info.bpp;
    ufb->pitch     = fb_info.pitch;

    return 0;
}

/* ── Syscall: draw rectangle ── */
uint32_t m4k_syscall_draw_rect_impl(
    uint32_t arg1, uint32_t arg2, uint32_t arg3,
    uint32_t arg4, uint32_t arg5)
{
    int x = (int)arg1;
    int y = (int)arg2;
    int w = (int)arg3;
    int h = (int)arg4;
    uint32_t color = arg5;

    if (!fb_info.initialized || !back_buffer)
        return (uint32_t)-1;

    mkrn_vesa_draw_rect(x, y, w, h, color, 1);

    return 0;
}

/* ── Syscall: draw text string ── */
uint32_t m4k_syscall_draw_text_impl(
    uint32_t arg1, uint32_t arg2, uint32_t arg3,
    uint32_t arg4, uint32_t arg5)
{
    int x = (int)arg1;
    int y = (int)arg2;
    const char *str = (const char *)arg3;
    uint32_t fg = arg4;
    uint32_t bg = arg5;

    if (!fb_info.initialized || !back_buffer || !str)
        return (uint32_t)-1;

    mkrn_vesa_put_string(x, y, str, fg, bg);
    return 0;
}

/* ── Syscall: blit a client pixel buffer into the back buffer ── */
/* Shared blit core: copies a w*h pixel block from src into the back
 * buffer at (x, y) with an explicit source row stride (in pixels),
 * clipped to the screen.  stride == w gives the legacy
 * m4k_gfx_blit semantics. */
static uint32_t vesa_blit_core(
    int x, int y, int w, int h,
    const uint32_t *src, int stride)
{
    if (!fb_info.initialized || !back_buffer || !src)
        return (uint32_t)-1;
    if (w <= 0 || h <= 0)
        return 0;
    if (stride < w)
        stride = w;      /* defensive: never sample past a row */

    int scr_w = (int)fb_info.width;
    int scr_h = (int)fb_info.height;

    /* Clip source/dest to the visible region */
    if (x < 0) { w += x; src += (uint32_t)(-x); x = 0; }
    if (y < 0) { h += y; src += (uint32_t)(-y) * (uint32_t)stride; y = 0; }
    if (x + w > scr_w) w = scr_w - x;
    if (y + h > scr_h) h = scr_h - y;
    if (w <= 0 || h <= 0)
        return 0;
    if (w > 4096 || h > 4096 || stride > 4096)
        return (uint32_t)-1;
    {
        uint32_t span = ((uint32_t)(h - 1) * (uint32_t)stride
                         + (uint32_t)w) * 4u;
        if (!mkrn_surface_range_valid((uint32_t)(uintptr_t)src, span))
            return (uint32_t)-1;
    }

    uint32_t *dst = back_buffer + (uint32_t)y * (uint32_t)scr_w + (uint32_t)x;

    if (w == scr_w && stride == scr_w) {
        uint32_t cnt = (uint32_t)w * (uint32_t)h;
        const uint32_t *s = src;
        uint32_t *d = dst;
        m4k_copy_pixel_span(d, s, cnt);
        return 0;
    }

    for (int row = 0; row < h; row++) {
        const uint32_t *s = src + (uint32_t)row * (uint32_t)stride;
        uint32_t *d = dst + (uint32_t)row * (uint32_t)scr_w;
        uint32_t cnt = (uint32_t)w;
        m4k_copy_pixel_span(d, s, cnt);
    }
    return 0;
}

/* ── Alpha blit core (design language: materials + rounded corners) ──
 *
 * Copland's legacy path used to blit every surface opaque, so chrome
 * could only be "translucent" by pre-blending against the wallpaper —
 * which is wrong the moment a menu overlaps a window.  This core does
 * the blend against what is ALREADY in the back buffer (i.e. the real
 * backdrop, wallpaper or window, whichever is underneath), and clips
 * to a rounded rectangle at the same time so window corners can show
 * the desktop through them.
 *
 * `radius` is a corner radius in pixels (0 = square).  Corner edges
 * are anti-aliased with a one-pixel coverage term; the cost is one
 * square root per boundary pixel per row, which is nothing next to the
 * per-pixel blend it sits inside.
 *
 * opacity == 255 and radius == 0 short-circuits to the memcpy path so
 * plain windows pay nothing new.
 */
static uint32_t vesa_blit_alpha_core(
    int x, int y, int w, int h,
    const uint32_t *src, int stride, int opacity, int radius,
    int full_w, int full_h, int off_x, int off_y)
{
    if (!fb_info.initialized || !back_buffer || !src)
        return (uint32_t)-1;
    if (w <= 0 || h <= 0)
        return 0;
    if (stride < w)
        stride = w;
    if (opacity <= 0)
        return 0;
    if (opacity > 255)
        opacity = 255;
    if (full_w <= 0) full_w = w;
    if (full_h <= 0) full_h = h;

    /* Clip.  Track how much of the source was clipped so the rounded
     * corner maths still refers to the ORIGINAL rectangle. */
    if (x < 0) { w += x; src += (uint32_t)(-x); off_x -= x; x = 0; }
    if (y < 0) { h += y; src += (uint32_t)(-y) * (uint32_t)stride;
                 off_y -= y; y = 0; }
    int scr_w = (int)fb_info.width;
    int scr_h = (int)fb_info.height;
    if (x + w > scr_w) w = scr_w - x;
    if (y + h > scr_h) h = scr_h - y;
    if (w <= 0 || h <= 0)
        return 0;
    if (w > 4096 || h > 4096 || stride > 4096)
        return (uint32_t)-1;
    {
        uint32_t span = ((uint32_t)(h - 1) * (uint32_t)stride
                         + (uint32_t)w) * 4u;
        if (!mkrn_surface_range_valid((uint32_t)(uintptr_t)src, span))
            return (uint32_t)-1;
    }

    if (radius > full_w / 2) radius = full_w / 2;
    if (radius > full_h / 2) radius = full_h / 2;
    if (radius < 0) radius = 0;

    if (opacity == 255 && radius == 0) {
        uint32_t *dst = back_buffer + (uint32_t)y * (uint32_t)scr_w
                      + (uint32_t)x;
        for (int row = 0; row < h; row++) {
            const uint32_t *s = src + (uint32_t)row * (uint32_t)stride;
            uint32_t *d = dst + (uint32_t)row * (uint32_t)scr_w;
            uint32_t cnt = (uint32_t)w;
            m4k_copy_pixel_span(d, s, cnt);
        }
        return 0;
    }

    uint32_t op_u = (uint32_t)opacity;
    uint32_t ia_u = 255u - op_u;

    for (int row = 0; row < h; row++) {
        int fy = off_y + row;              /* row inside FULL rect */
        const uint32_t *s = src + (uint32_t)row * (uint32_t)stride;
        uint32_t *d = back_buffer + (uint32_t)(y + row) * (uint32_t)scr_w
                    + (uint32_t)x;

        /* Fast path for straight rows (no rounded corner clipping). */
        if (radius == 0 || (fy >= radius && fy < full_h - radius)) {
            if (opacity == 255) {
                uint32_t cnt = (uint32_t)w;
                const uint32_t *sp = s;
                uint32_t *dp = d;
                m4k_copy_pixel_span(dp, sp, cnt);
            } else {
                for (int col = 0; col < w; col++)
                    d[col] = vesa_blend_pixel(s[col], d[col], op_u, ia_u);
            }
            continue;
        }

        /* Corner row: compute horizontal inset from the circle equation. */
        int dy = (fy < radius) ? (radius - fy)
                               : (fy - (full_h - radius) + 1);
        int t = radius * radius - dy * dy;
        int sq = (t > 0) ? t : 0, n;
        if (sq > 0) {
            for (;;) { n = (sq + t / sq) / 2; if (n >= sq) break; sq = n; }
        } else {
            sq = 0;
        }
        int inset = radius - sq;

        int c0 = inset - off_x;
        int c1 = (full_w - inset) - off_x;
        if (c0 < 0) c0 = 0;
        if (c1 > w) c1 = w;
        if (c0 >= c1)
            continue;

        int r2 = radius * radius;
        /* Left AA edge pixel if visible */
        int left_edge = inset - off_x;
        if (left_edge >= c0 && left_edge < c1) {
            int dx = radius - inset;
            int d2 = dx * dx + dy * dy;
            if (d2 < r2 + radius) {
                int a = opacity;
                if (d2 > r2 - radius) {
                    int over = d2 - (r2 - radius);
                    a = (int)vesa_div255((uint32_t)a *
                        (uint32_t)(255 - (over * 255) / (2 * radius)));
                }
                if (a >= 255)
                    d[left_edge] = s[left_edge];
                else if (a > 0)
                    d[left_edge] = vesa_blend_pixel(s[left_edge], d[left_edge],
                                                    (uint32_t)a,
                                                    (uint32_t)(255 - a));
            }
            c0 = left_edge + 1;
        }

        /* Right AA edge pixel if visible */
        int right_edge = (full_w - inset - 1) - off_x;
        if (right_edge >= c0 && right_edge < c1) {
            int dx = radius - inset;
            int d2 = dx * dx + dy * dy;
            if (d2 < r2 + radius) {
                int a = opacity;
                if (d2 > r2 - radius) {
                    int over = d2 - (r2 - radius);
                    a = (int)vesa_div255((uint32_t)a *
                        (uint32_t)(255 - (over * 255) / (2 * radius)));
                }
                if (a >= 255)
                    d[right_edge] = s[right_edge];
                else if (a > 0)
                    d[right_edge] = vesa_blend_pixel(s[right_edge],
                                                     d[right_edge],
                                                     (uint32_t)a,
                                                     (uint32_t)(255 - a));
            }
            c1 = right_edge;
        }

        /* Solid interior span between left and right corner edges. */
        if (c0 < c1) {
            if (opacity == 255) {
                uint32_t cnt = (uint32_t)(c1 - c0);
                const uint32_t *sp = s + c0;
                uint32_t *dp = d + c0;
                m4k_copy_pixel_span(dp, sp, cnt);
            } else {
                for (int col = c0; col < c1; col++)
                    d[col] = vesa_blend_pixel(s[col], d[col], op_u, ia_u);
            }
        }
    }
    return 0;
}

uint32_t m4k_syscall_gfx_blit_alpha_impl(
    uint32_t arg1, uint32_t arg2, uint32_t arg3,
    uint32_t arg4, uint32_t arg5)
{
    struct m4k_blit_alpha_params {
        const uint32_t *src;
        uint32_t stride;     /* source row stride in pixels */
        uint32_t opacity;    /* 0..255 */
        uint32_t radius;     /* corner radius in pixels */
        /* The blit may cover only a sub-rectangle of a rounded
         * surface (Copland's damage path composites the intersection
         * only, so translucent layers are not blended twice).  The
         * offsets say where this sub-rect sits inside the full
         * rounded rect; 0/0/0/0 means "this IS the full rect". */
        uint32_t full_w, full_h;
        uint32_t off_x, off_y;
    };
    const struct m4k_blit_alpha_params *bp =
        (const struct m4k_blit_alpha_params *)arg5;

    if (!bp)
        return (uint32_t)-1;
    return vesa_blit_alpha_core((int)arg1, (int)arg2, (int)arg3,
                                (int)arg4, bp->src, (int)bp->stride,
                                (int)bp->opacity, (int)bp->radius,
                                (int)bp->full_w, (int)bp->full_h,
                                (int)bp->off_x, (int)bp->off_y);
}

/* Solid rounded rectangle, alpha-blended into the back buffer.  Used
 * for window drop shadows: several nested calls with decreasing alpha
 * give the soft falloff, and the corner radius keeps the shadow's
 * shape matched to the window's. */
uint32_t m4k_syscall_fill_alpha_impl(
    uint32_t arg1, uint32_t arg2, uint32_t arg3,
    uint32_t arg4, uint32_t arg5)
{
    struct m4k_fill_alpha_params {
        uint32_t color;      /* 0x00RRGGBB */
        uint32_t opacity;    /* 0..255 */
        uint32_t radius;     /* corner radius in pixels */
    };
    const struct m4k_fill_alpha_params *fp =
        (const struct m4k_fill_alpha_params *)arg5;

    int x = (int)arg1, y = (int)arg2, w = (int)arg3, h = (int)arg4;

    if (!fb_info.initialized || !back_buffer || !fp)
        return (uint32_t)-1;
    if (w <= 0 || h <= 0 || fp->opacity == 0)
        return 0;

    int opacity = (int)fp->opacity;
    if (opacity > 255) opacity = 255;
    uint32_t op_u = (uint32_t)opacity;
    uint32_t ia_u = 255u - op_u;
    uint32_t srb = (fp->color & 0x00FF00FFu) * op_u;
    uint32_t sg_a = ((fp->color >> 8) & 0xFFu) * op_u;

    int scr_w = (int)fb_info.width;
    int scr_h = (int)fb_info.height;
    /* Preserve unclipped top/height for rounded corner math while
     * keeping back_buffer indexing strictly within [0..scr_h). */
    int oy = y;
    int oh = h;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > scr_w) w = scr_w - x;
    if (y + h > scr_h) h = scr_h - y;
    if (w <= 0 || h <= 0)
        return 0;

    int radius = (int)fp->radius;
    if (radius > w / 2) radius = w / 2;
    if (radius > oh / 2) radius = oh / 2;
    if (radius < 0) radius = 0;

    for (int row = 0; row < h; row++) {
        int sy = y + row;
        int fy = sy - oy;
        int inset = 0;
        if (radius > 0 && (fy < radius || fy >= oh - radius)) {
            int dy = (fy < radius) ? (radius - fy)
                                   : (fy - (oh - radius) + 1);
            int t = radius * radius - dy * dy;
            int s = (t > 0) ? t : 0, n;
            if (s > 0) {
                for (;;) { n = (s + t / s) / 2; if (n >= s) break; s = n; }
            } else {
                s = 0;
            }
            inset = radius - s;
        }
        if (inset > w / 2) inset = w / 2;
        uint32_t *d = back_buffer + (uint32_t)sy * (uint32_t)scr_w
                    + (uint32_t)x;
        int end = w - inset;
        if (opacity == 255) {
            uint32_t cnt = (uint32_t)(end - inset);
            uint32_t *dp = d + inset;
            __asm__ volatile("cld; rep stosl"
                : "+c"(cnt), "+D"(dp)
                : "a"(fp->color)
                : "memory");
        } else {
            for (int col = inset; col < end; col++) {
                uint32_t dp = d[col];
                uint32_t rb = srb + (dp & 0x00FF00FFu) * ia_u;
                rb = (rb + 0x00010001u + ((rb >> 8) & 0x00FF00FFu)) >> 8;
                uint32_t g = sg_a + ((dp >> 8) & 0xFFu) * ia_u;
                g = (g + 1u + (g >> 8)) >> 8;
                d[col] = (rb & 0x00FF00FFu) | (g << 8);
            }
        }
    }
    return 0;
}

/* ── Frosted glass: backdrop blur syscall ──
 *
 * The compositor calls this immediately before blending a translucent
 * chrome surface (menubar, dock, menus, popups).  Without it an 82 %
 * bar over readable window text leaked ghost glyphs; with it only
 * colour and light survive underneath.
 *
 * The algorithm lives in gfx_blur_core.h — the SAME source compiled by
 * the host white-box tests (tools/testing/ui3_blur_test.c).  This file
 * owns only the kernel-side concerns: framebuffer clipping, radius caps
 * and the static scratch buffers (200 KiB plane + three column sums).
 * Syscalls are synchronous and the compositor is single-threaded, so
 * one shared scratch set is safe. */
#include <gfx_blur_core.h>

#define M4K_BLUR_MAX_R  8
#define M4K_BLUR_MAX_W  VBE_DEFAULT_WIDTH
#define M4K_BLUR_MAX_H  64
static uint32_t m4k_blur_plane[M4K_BLUR_MAX_H][M4K_BLUR_MAX_W];
static uint32_t m4k_blur_mid[M4K_BLUR_MAX_W];
static uint32_t m4k_blur_sr[M4K_BLUR_MAX_W];
static uint32_t m4k_blur_sg[M4K_BLUR_MAX_W];
static uint32_t m4k_blur_sb[M4K_BLUR_MAX_W];

uint32_t m4k_syscall_gfx_backdrop_blur_impl(
    uint32_t arg1, uint32_t arg2, uint32_t arg3,
    uint32_t arg4, uint32_t arg5)
{
    int x = (int)arg1, y = (int)arg2;
    int w = (int)arg3, h = (int)arg4;
    int r = (int)arg5;
    int scr_w, scr_h;

    if (!fb_info.initialized || !back_buffer)
        return (uint32_t)-1;
    if (w <= 0 || h <= 0 || r <= 0)
        return 0;
    if (r > M4K_BLUR_MAX_R)
        r = M4K_BLUR_MAX_R;
    scr_w = (int)fb_info.width;
    scr_h = (int)fb_info.height;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > scr_w) w = scr_w - x;
    if (y + h > scr_h) h = scr_h - y;
    if (w <= 0 || h <= 0)
        return 0;
    if (w > M4K_BLUR_MAX_W) w = M4K_BLUR_MAX_W;
    if (h > M4K_BLUR_MAX_H) h = M4K_BLUR_MAX_H;

    m4k_blur_core(back_buffer + (uint32_t)y * (uint32_t)scr_w
                  + (uint32_t)x, scr_w, w, h, r,
                  (uint32_t *)m4k_blur_plane, m4k_blur_mid,
                  m4k_blur_sr, m4k_blur_sg, m4k_blur_sb);
    return 0;
}

uint32_t m4k_syscall_gfx_blit_impl(
    uint32_t arg1, uint32_t arg2, uint32_t arg3,
    uint32_t arg4, uint32_t arg5)
{
    int x = (int)arg1;
    int y = (int)arg2;
    int w = (int)arg3;
    int h = (int)arg4;
    const uint32_t *src = (const uint32_t *)arg5;

    /* The client's source buffer has one row of w pixels; clipping
     * shrinks the copied width but the row stride stays w. */
    return vesa_blit_core(x, y, w, h, src, w);
}

uint32_t m4k_syscall_gfx_blit_stride_impl(
    uint32_t arg1, uint32_t arg2, uint32_t arg3,
    uint32_t arg4, uint32_t arg5)
{
    struct m4k_blit_stride_params {
        const uint32_t *src;
        uint32_t stride;        /* source row stride in pixels */
    };
    const struct m4k_blit_stride_params *bp =
        (const struct m4k_blit_stride_params *)arg5;

    if (!bp)
        return (uint32_t)-1;
    return vesa_blit_core((int)arg1, (int)arg2, (int)arg3,
                          (int)arg4, bp->src, (int)bp->stride);
}

/* ── Syscall: fill a rect with a vertical gradient ──
 * The wallpaper repaint used to issue one m4k_draw_rect syscall per
 * scanline (600 syscalls + scheduler yields per full-screen fill, h
 * per damage region).  Do the whole gradient in one kernel-side pass:
 * compute the row color here, then rep stosl the row.  Gradient span
 * (top color at y=0, bottom at screen height-1) matches the
 * user-space gui_draw_gradient/copland_wallpaper_rect math. */
uint32_t m4k_syscall_fill_gradient_impl(
    uint32_t arg1, uint32_t arg2, uint32_t arg3,
    uint32_t arg4, uint32_t arg5)
{
    struct m4k_gradient_params {
        uint32_t top;
        uint32_t bottom;
    };
    const struct m4k_gradient_params *gp =
        (const struct m4k_gradient_params *)arg5;

    int x = (int)arg1;
    int y = (int)arg2;
    int w = (int)arg3;
    int h = (int)arg4;

    if (!fb_info.initialized || !back_buffer || !gp)
        return (uint32_t)-1;
    if (w <= 0 || h <= 0)
        return 0;

    int scr_w = (int)fb_info.width;
    int scr_h = (int)fb_info.height;

    /* Clip to screen */
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > scr_w) w = scr_w - x;
    if (y + h > scr_h) h = scr_h - y;
    if (w <= 0 || h <= 0)
        return 0;

    /* Gradient coefficients: color(y) = c0 + (c1-c0)*y/(scr_h-1).
     * Precompute the per-channel steps in 16.16 fixed point so the
     * row loop needs no divides.  Signed steps: downward gradients
     * (e.g. 0xFF->0x00) would underflow unsigned subtraction. */
    uint32_t fh = (uint32_t)(scr_h > 1 ? scr_h - 1 : 1);
    uint32_t r0 = (gp->top    >> 16) & 0xFF;
    uint32_t g0 = (gp->top    >>  8) & 0xFF;
    uint32_t b0 =  gp->top          & 0xFF;
    uint32_t r1 = (gp->bottom >> 16) & 0xFF;
    uint32_t g1 = (gp->bottom >>  8) & 0xFF;
    uint32_t b1 =  gp->bottom       & 0xFF;
    int32_t rstep = ((int32_t)(r1 - r0) << 16) / (int32_t)fh;
    int32_t gstep = ((int32_t)(g1 - g0) << 16) / (int32_t)fh;
    int32_t bstep = ((int32_t)(b1 - b0) << 16) / (int32_t)fh;
    int32_t racc = (int32_t)(r0 << 16);
    int32_t gacc = (int32_t)(g0 << 16);
    int32_t bacc = (int32_t)(b0 << 16);
    /* Advance to the first destination row */
    for (int i = 0; i < y; i++) {
        racc += rstep; gacc += gstep; bacc += bstep;
    }

    uint32_t *dst = back_buffer + (uint32_t)y * (uint32_t)scr_w
                  + (uint32_t)x;
    for (int row = 0; row < h; row++) {
        uint32_t color = (((uint32_t)(racc >> 16) & 0xFFu) << 16)
                       | (((uint32_t)(gacc >> 16) & 0xFFu) <<  8)
                       | ( (uint32_t)(bacc >> 16) & 0xFFu);
        uint32_t *d = dst + (uint32_t)row * (uint32_t)scr_w;
        uint32_t cnt = (uint32_t)w;
        __asm__ volatile("cld; rep stosl"
            : "+c"(cnt), "+D"(d)
            : "a"(color)
            : "memory");
        racc += rstep; gacc += gstep; bacc += bstep;
    }
    return 0;
}

/* ── Syscall: flip a partial region of back_buffer to LFB ── */
uint32_t m4k_syscall_flip_rect_impl(
    uint32_t arg1, uint32_t arg2, uint32_t arg3,
    uint32_t arg4, uint32_t arg5)
{
    (void)arg5;
    mkrn_vesa_flip_rect((int)arg1, (int)arg2, (int)arg3, (int)arg4);
    return 0;
}

/* ── Syscall: update cursor position (save/restore + draw + flip rects) ── */
uint32_t m4k_syscall_update_cursor_impl(
    uint32_t arg1, uint32_t arg2, uint32_t arg3,
    uint32_t arg4, uint32_t arg5)
{
    (void)arg1; (void)arg2; (void)arg3; (void)arg4; (void)arg5;
    mkrn_vesa_update_cursor();
    return 0;
}

/* ── Syscall: display brightness (op=0 get, op=1 set 10..100%) ── */
uint32_t m4k_syscall_brightness_impl(
    uint32_t op, uint32_t val, uint32_t arg3,
    uint32_t arg4, uint32_t arg5)
{
    (void)arg3; (void)arg4; (void)arg5;
    if (op == 0u)
        return mkrn_vesa_get_brightness();
    if (op == 1u)
        return (uint32_t)mkrn_vesa_set_brightness(val);
    return (uint32_t)-1;
}

/* ── Syscall: read back a rect from back_buffer (Screenshot capture) ── */
uint32_t m4k_syscall_fb_read_impl(
    uint32_t ux, uint32_t uy, uint32_t uw,
    uint32_t uh, uint32_t dst_ptr)
{
    int x = (int)ux;
    int y = (int)uy;
    int w = (int)uw;
    int h = (int)uh;
    uint32_t *dst = (uint32_t *)(uintptr_t)dst_ptr;

    if (!fb_info.initialized || !back_buffer || !dst)
        return (uint32_t)-1;
    if (w <= 0 || h <= 0)
        return 0;

    int scr_w = (int)fb_info.width;
    int scr_h = (int)fb_info.height;
    if (x < 0 || y < 0 || x + w > scr_w || y + h > scr_h)
        return (uint32_t)-1;

    /* Temporarily hide software cursor so screenshots stay clean */
    int had_cursor = (cursor_enabled && cursor_old_x >= 0 && cursor_old_y >= 0);
    if (had_cursor)
        cursor_restore_bg(cursor_old_x, cursor_old_y);

    for (int row = 0; row < h; row++) {
        const uint32_t *s = back_buffer + (uint32_t)(y + row) * (uint32_t)scr_w + (uint32_t)x;
        uint32_t *d = dst + (uint32_t)row * (uint32_t)w;
        mkrn_memcpy(d, s, (uint32_t)w * 4u);
    }

    if (had_cursor)
        cursor_paint_on_backbuf(cursor_old_x, cursor_old_y);

    return (uint32_t)w * (uint32_t)h * 4u;
}

/* ── Syscall: scaled surface blit (live thumbnails for Sys+Space / Coverflow) ── */
uint32_t m4k_syscall_gfx_blit_scaled_impl(
    uint32_t udx, uint32_t udy, uint32_t udw,
    uint32_t udh, uint32_t params_ptr)
{
    struct m4k_blit_scaled_params {
        const uint32_t *src;
        uint32_t src_w;
        uint32_t src_h;
        uint32_t src_stride;
        uint32_t *dst;          /* NULL = write into back_buffer */
        uint32_t dst_stride;    /* pixels (ignored when dst == NULL) */
        uint32_t dst_w;         /* clip bounds for user dst */
        uint32_t dst_h;
        uint32_t opacity;       /* 0 or 255 = opaque, 1..254 = blend */
    };
    const struct m4k_blit_scaled_params *bp =
        (const struct m4k_blit_scaled_params *)(uintptr_t)params_ptr;
    int dx = (int)udx;
    int dy = (int)udy;
    int dw = (int)udw;
    int dh = (int)udh;

    if (!bp || !bp->src || bp->src_w == 0 || bp->src_h == 0)
        return (uint32_t)-1;
    if (dw <= 0 || dh <= 0 || dw > 2048 || dh > 2048)
        return 0;

    uint32_t sstride = bp->src_stride ? bp->src_stride : bp->src_w;
    if (sstride < bp->src_w || sstride > 4096u || bp->src_h > 4096u)
        return (uint32_t)-1;

    /* Guard against asynchronously exiting clients (zero-EFAULT contract) */
    {
        uint32_t span = ((bp->src_h - 1u) * sstride + bp->src_w) * 4u;
        if (!mkrn_surface_range_valid((uint32_t)(uintptr_t)bp->src, span))
            return (uint32_t)-1;
    }

    uint32_t *target;
    int target_w, target_h, target_stride;
    if (bp->dst) {
        if (bp->dst_stride == 0 || bp->dst_w == 0 || bp->dst_h == 0)
            return (uint32_t)-1;
        target = bp->dst;
        target_stride = (int)bp->dst_stride;
        target_w = (int)bp->dst_w;
        target_h = (int)bp->dst_h;
    } else {
        if (!fb_info.initialized || !back_buffer)
            return (uint32_t)-1;
        target = back_buffer;
        target_stride = (int)fb_info.width;
        target_w = (int)fb_info.width;
        target_h = (int)fb_info.height;
    }

    uint32_t op = (bp->opacity == 0 || bp->opacity >= 255u) ? 255u : bp->opacity;
    uint32_t inv = 255u - op;
    int use_box2 = (bp->src_w >= (uint32_t)dw * 2u && bp->src_h >= (uint32_t)dh * 2u);

    for (int ry = 0; ry < dh; ry++) {
        int ty = dy + ry;
        if (ty < 0 || ty >= target_h)
            continue;
        uint32_t sy = ((uint32_t)ry * bp->src_h) / (uint32_t)dh;
        if (sy >= bp->src_h) sy = bp->src_h - 1u;
        uint32_t sy1 = (sy + 1u < bp->src_h) ? sy + 1u : sy;
        const uint32_t *srow0 = bp->src + sy * sstride;
        const uint32_t *srow1 = bp->src + sy1 * sstride;
        uint32_t *drow = target + (uint32_t)ty * (uint32_t)target_stride;

        for (int rx = 0; rx < dw; rx++) {
            int tx = dx + rx;
            if (tx < 0 || tx >= target_w)
                continue;
            uint32_t sx = ((uint32_t)rx * bp->src_w) / (uint32_t)dw;
            if (sx >= bp->src_w) sx = bp->src_w - 1u;
            uint32_t sp;
            if (use_box2) {
                uint32_t sx1 = (sx + 1u < bp->src_w) ? sx + 1u : sx;
                uint32_t p00 = srow0[sx];
                uint32_t p01 = srow0[sx1];
                uint32_t p10 = srow1[sx];
                uint32_t p11 = srow1[sx1];
                uint32_t rb = ((p00 & 0x00FF00FFu) + (p01 & 0x00FF00FFu)
                             + (p10 & 0x00FF00FFu) + (p11 & 0x00FF00FFu)) >> 2;
                uint32_t g  = (((p00 >> 8) & 0xFFu) + ((p01 >> 8) & 0xFFu)
                             + ((p10 >> 8) & 0xFFu) + ((p11 >> 8) & 0xFFu)) >> 2;
                sp = (rb & 0x00FF00FFu) | (g << 8);
            } else {
                sp = srow0[sx];
            }
            if (op == 255u)
                drow[tx] = sp;
            else
                drow[tx] = vesa_blend_pixel(sp, drow[tx], op, inv);
        }
    }
    return 0;
}
