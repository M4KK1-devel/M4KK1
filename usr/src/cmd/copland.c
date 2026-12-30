/*
 * M4KK1 4P1 - copland.c
 * Description: Copland display server - window surface manager
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * Copland is the graphics hardware abstraction layer.  It owns the
 * framebuffer and maintains the shared window-surface table (see
 * libcopland.h) that clients such as the Sprach desktop shell drive
 * through the fixed shared-memory region at 0x04000000.
 *
 * Note (4P1): the kernel's m4k_spawn() has no argv support, so the
 * `copland --status` verification is emulated: when the daemon is
 * installed as /usr/bin/copland_status, it reports its readiness with
 * a "Copland ready" line; in all cases it prints "Copland ready" once
 * the shared region and compositor are up.
 */

#include "../lib/libgui.h"
#include "../lib/ui_cache.h"
#define M4K_UI_HEADING
#include "../lib/ui_adwaita.h"
#include "../lib/ui_atlas.h"
#include "../lib/libcopland.h"
#include "../lib/mkrn_damage.h"
#include "../../../sys/src/copland/compositor.h"

/* Global variables required by m4sh.h functions */
int out_fd = 1;
char cwd[256] = "/";

/* Cached framebuffer dimensions (queried once at startup). */
static int copland_fb_w = 800;
static int copland_fb_h = 600;
static int copland_fb_ready = 0;

/* Pending incremental damage from new-protocol surfaces (avoids escalating
 * menubar/chrome updates to a full-screen shm->dirty composite). */
static int copland_proto_dmg_pending = 0;
static struct mkrn_rect copland_proto_dmg_rect;

#ifdef SPRACH_FPS_DIAG
static uint32_t g_comp_full = 0;
static uint32_t g_comp_incr = 0;
static uint32_t g_comp_px = 0;
static uint32_t g_comp_blits = 0;
static uint32_t g_comp_last_ms = 0;
#endif

/* Border / chrome colors */
#define COPLAND_COLOR_WHITE  0x00FFFFFF
#define COPLAND_COLOR_DARK   0x00404040
#define COPLAND_COLOR_TITLE  0x00303080

static int copland_streq(const char *a, const char *b)
{
    while (*a && *b && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

/* The kernel spawn ABI carries no argv; detect `--status` by the
 * process name the kernel derived from the spawn path. */
static int copland_status_mode(void)
{
    struct procinfo pi[8];
    int n = musr_sc_getprocs(pi, 8);
    if (n > 0 && copland_streq(pi[0].name, "copland_status"))
        return 1;
    return 0;
}

static void copland_init_shm(struct copland_shm *shm)
{
    memset(shm, 0, sizeof(*shm));
    shm->magic = COPLAND_SHM_MAGIC;
    shm->version = COPLAND_VERSION;
    /* Cache is writable shared RAM. Consumers only use it as bounded
     * 4-bit coverage samples and keep all dimensions in their own ELF. */
    struct musr_ui_cache *cache = MUSR_UI_CACHE;
    typedef char han_fits[sizeof(ui_wide) <= sizeof(cache->wide) ? 1 : -1];
    memcpy(cache->body, ui_body, sizeof(ui_body));
    memcpy(cache->strong, ui_strong, sizeof(ui_strong));
    memcpy(cache->heading, ui_heading, sizeof(ui_heading));
    memcpy(cache->wide, ui_wide, sizeof(ui_wide));
    shm->ready = 1;
    ser_puts("[COPLAND] shared region at 0x");
    print_u32((uint32_t)shm);
    ser_puts(" ready\n");
}

/* A fully opaque window hides the centre of its shadow. Clip four
 * non-overlapping strips so a drag does not blend the entire window
 * once per shadow level. Preserve the original path for translucency. */
static void shadow_strip(int x, int y, int w, int h, int alpha,
                         const struct mkrn_rect *clip) {
	int right = x+w, bottom = y+h;
	if (clip) {
		if (x < clip->left) x = clip->left;
		if (y < clip->top) y = clip->top;
		if (right > clip->right) right = clip->right;
		if (bottom > clip->bottom) bottom = clip->bottom;
	}
	if (right > x && bottom > y)
		m4k_gfx_fill_alpha(x, y, right-x, bottom-y, 0, alpha, 0);
}

/* Translucent surfaces use nested rings of decreasing alpha, expanding by
 * `spread`.  Drawing outward-in means the alpha accumulates as the
 * ring approaches the window, which is the falloff a blur would give —
 * without a blur pass we cannot afford in a software compositor.
 *
 * Rings are drawn through m4k_gfx_fill_alpha so they blend with what is
 * underneath instead of painting a solid grey halo.  When `clip` is
 * non-NULL (incremental path) each ring is intersected with it, so a
 * partial repaint never re-darkens a shadow that is already there. */
static void copland_surface_shadow(const struct copland_surface *s,
                                   const struct mkrn_rect *clip)
{
    int spread = (int)s->shadow;
    int level;

    if (spread <= 0)
        return;

    if ((!s->opacity || s->opacity == 255) && s->w > spread && s->h > spread) {
        int x = s->x, y = s->y, w = s->w, h = s->h;
        /* Disjoint bands. Each damaged pixel is blended at most once.
         * Shift the falloff downward without extending the damage bounds. */
        int n = spread < 10 ? spread : 10;
        for (level = 1; level <= n; level++) {
            int d = level*spread/n, prev = (level-1)*spread/n;
            int t = (d+1)/2, b = d+d/2, pt = (prev+1)/2, pb = prev+prev/2;
            int strength = 2 + 54*(n+1-level)*(n+1-level)/(n*n);
            int side = d-prev;
            int rim = s->radius;
            if (rim > w/4) rim = w/4;
            if (rim > h/4) rim = h/4;
            int pad = rim ? rim/2 + d/2 : -d;
            shadow_strip(x+pad, y-t, w-2*pad, t-pt, strength*2/3, clip);
            shadow_strip(x+pad, y+h+pb, w-2*pad, b-pb, strength, clip);
            int cut = rim ? rim/2 + d/2 : 0;
            shadow_strip(x-d, y+cut, side, h-2*cut, strength*4/5, clip);
            shadow_strip(x+w+prev, y+cut, side, h-2*cut, strength*4/5, clip);
        }
        return;
    }
    for (level = spread; level >= 1; level--) {
        int x = (int)s->x - level;
        int y = (int)s->y - level + level / 2;   /* light comes from above */
        int w = (int)s->w + level * 2;
        int h = (int)s->h + level * 2;
        int alpha = 26 - (level * 3);
        int r;

        if (alpha < 4)
            alpha = 4;
        if (clip) {
            int l = x, t = y, rr = x + w, bb = y + h;
            if (l < clip->left) l = clip->left;
            if (t < clip->top) t = clip->top;
            if (rr > clip->right) rr = clip->right;
            if (bb > clip->bottom) bb = clip->bottom;
            if (rr <= l || bb <= t)
                continue;
            r = 0;
            m4k_gfx_fill_alpha(l, t, rr - l, bb - t, 0x00000000,
                               (uint32_t)alpha, (uint32_t)r);
        } else {
            r = (int)s->radius + level;
            m4k_gfx_fill_alpha(x, y, w, h, 0x00000000,
                               (uint32_t)alpha, (uint32_t)r);
        }
    }
}

static void copland_render_surface(const struct copland_surface *s)
{
    if (!(s->flags & COPLAND_SURF_VISIBLE))
        return;
    /* Snapshot geometry ONCE: a concurrent MOVE/RESIZE landing
     * between the blit and the border draws would otherwise mix
     * two different w/h values (torn frame) — and in the worst
     * case blit with a stale-bigger w against a fresh buffer. */
    const int sw = s->w;
    const int sh = s->h;
    if (sw <= 0 || sh <= 0)
        return;

    /* Client-rendered window content (Sprach model): blit the
     * surface's pixel buffer.  Otherwise fall back to a flat fill.
     * buffer_stride (terminal: 800-px store under a 680-px window)
     * selects the stride-aware blit — see the incremental path.
     *
     * opacity 0 means "client predates the material fields" → opaque.
     * radius/shadow default to 0 → square, no shadow. */
    uint32_t op = s->opacity ? s->opacity : 255u;

    copland_surface_shadow(s, 0);

    /* Frosted glass: defocus the REAL backdrop just before blending.
     * Only translucent surfaces with a blur radius pay for the kernel
     * pass; opaque windows and legacy clients keep the old fast path. */
    if (s->blur && op < 255u)
        m4k_gfx_backdrop_blur(s->x, s->y, sw, sh, s->blur);

    if (s->buffer_ptr) {
        if (s->radius || op != 255u)
            m4k_gfx_blit_alpha(s->x, s->y, sw, sh,
                (const void *)(uintptr_t)s->buffer_ptr,
                s->buffer_stride ? s->buffer_stride : (uint32_t)sw,
                op, s->radius);
        else if (s->buffer_stride && s->buffer_stride != (uint32_t)sw)
            m4k_gfx_blit_stride(s->x, s->y, sw, sh,
                (const void *)(uintptr_t)s->buffer_ptr,
                s->buffer_stride);
        else
            m4k_gfx_blit(s->x, s->y, sw, sh,
                         (const void *)(uintptr_t)s->buffer_ptr);
    } else if (s->radius || op != 255u)
        m4k_gfx_fill_alpha(s->x, s->y, sw, sh, s->color, op, s->radius);
    else
        gui_draw_rect(s->x, s->y, sw, sh, s->color);

    /* No 3-D bevel.  The old white-top / dark-bottom border on every
     * surface was the single most dated thing on screen (it made the
     * menubar, the dock and every window read as 1995 chrome), and it
     * ignored rounded corners anyway.  Surfaces now own their own
     * hairline, and depth comes from the drop shadow above. */
}

/* Wallpaper gradient fill clipped to a region (incremental path).
 * One kernel fill_gradient syscall paints the clipped rect with the
 * same full-screen gradient math (top at y=0, bottom at fb height-1)
 * the boot composite uses.  Colors come from the active theme in
 * copland_shm->wallpaper_theme so both composite paths and the WM's
 * Settings panel agree on one palette. */
static const struct { uint32_t top, bottom; } copland_wallpapers[] = {
    { 0x000A1D2Bu, 0x0010485Fu }, /* 0: Sequoia — matches UA_WALLPAPER_TABLE */
    { 0x00222C3Eu, 0x00596884u }, /* 1: Horizon — slate                 */
    { 0x00291F36u, 0x0058446Bu }, /* 2: Twilight — muted plum           */
    { 0x00202022u, 0x00434549u }, /* 3: Graphite — neutral              */
    { 0x00302619u, 0x0070603Fu }, /* 4: Sand — warm, low contrast       */
    { 0x001A2A20u, 0x003C5F48u }, /* 5: Forest — desaturated green      */
};
#define COPLAND_WALLPAPER_THEMES 6

static int copland_has_visible_shm(const struct copland_shm *shm)
{
    if (!shm)
        return 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (shm->surfaces[i].in_use &&
            (shm->surfaces[i].flags & COPLAND_SURF_VISIBLE))
            return 1;
    }
    return 0;
}

static int copland_has_full_desk(const struct copland_shm *shm)
{
    if (!shm)
        return 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        const struct copland_surface *s = &shm->surfaces[i];
        if (s->in_use && (s->flags & COPLAND_SURF_VISIBLE) &&
            s->w >= 800 && s->h >= 500)
            return 1;
    }
    return 0;
}

static void copland_wallpaper_rect(int x, int y, int w, int h)
{
    if (!copland_fb_ready) {
        struct m4k_framebuffer_info fb;
        if (m4k_get_framebuffer_info(&fb) != 0 || fb.height <= 1)
            return;
        copland_fb_w = (int)fb.width;
        copland_fb_h = (int)fb.height;
        copland_fb_ready = 1;
    }
    if (copland_has_full_desk(copland_shm_get()))
        return;
    uint32_t theme = shm_wallpaper_theme();
    if (theme >= COPLAND_WALLPAPER_THEMES)
        theme = 0;
    m4k_fill_gradient(x, y, w, h,
                      copland_wallpapers[theme].top,
                      copland_wallpapers[theme].bottom);
}

/* Forward decl: defined next to copland_render_surface below; the
 * incremental compositor needs it first (PCC is single-pass). */
static void copland_surface_shadow(const struct copland_surface *s,
                                   const struct mkrn_rect *clip);

static void copland_composite_region(struct copland_shm *shm,
                                     const struct mkrn_rect *r)
{
    int i;
    int rx = r->left, ry = r->top;
    int rw = r->right - r->left, rh = r->bottom - r->top;

    /* Occlusion culling: if an opaque rectangular surface completely covers
     * the damaged region `r`, skip wallpaper and every surface underneath it. */
    int start_i = 0;
    for (i = COPLAND_MAX_SURFACES - 1; i >= 0; i--) {
        const struct copland_surface *s = &shm->surfaces[i];
        if (!s->in_use || !(s->flags & COPLAND_SURF_VISIBLE))
            continue;
        if (s->w <= 0 || s->h <= 0)
            continue;
        uint32_t op = s->opacity ? s->opacity : 255u;
        if (op == 255u && s->radius == 0 &&
            s->x <= r->left && s->y <= r->top &&
            s->x + s->w >= r->right && s->y + s->h >= r->bottom) {
            start_i = i;
            break;
        }
    }

    if (start_i == 0)
        copland_wallpaper_rect(rx, ry, rw, rh);

    for (i = start_i; i < COPLAND_MAX_SURFACES; i++) {
        const struct copland_surface *s = &shm->surfaces[i];
        if (!s->in_use || !(s->flags & COPLAND_SURF_VISIBLE))
            continue;
        if (s->w <= 0 || s->h <= 0)
            continue;
        /* intersect surface rect with the damage region
         * (mkrn_rect_intersect semantics) */
        struct mkrn_rect isect;
        isect.left = s->x;
        isect.top = s->y;
        isect.right = s->x + s->w;
        isect.bottom = s->y + s->h;
        mkrn_rect_intersect(&isect, r);
        if (isect.right <= isect.left || isect.bottom <= isect.top) {
            /* A sparse repair may touch just the outer shadow. */
            if (s->buffer_ptr && s->shadow)
                copland_surface_shadow(s, r);
            continue;
        }
        int iw = isect.right - isect.left;
        int ih = isect.bottom - isect.top;
        if (s->buffer_ptr) {
            uint32_t op = s->opacity ? s->opacity : 255u;
            uint32_t stride = s->buffer_stride ? s->buffer_stride
                                               : (uint32_t)s->w;
            const uint32_t *base =
                (const uint32_t *)(uintptr_t)s->buffer_ptr;
            int dx = isect.left - (int)s->x;
            int dy = isect.top - (int)s->y;
            int fully_inside = (s->x <= r->left && s->y <= r->top &&
                                s->x + s->w >= r->right &&
                                s->y + s->h >= r->bottom);
            /* Skip shadow alpha passes when damage is strictly inside an
             * opaque rectangular surface (interior overwrites all shadow px). */
            if (!(fully_inside && op == 255u && s->radius == 0))
                copland_surface_shadow(s, r);
            if (s->blur && op != 255u)
                m4k_gfx_backdrop_blur(isect.left, isect.top, iw, ih, s->blur);
            if (s->radius || op != 255u) {
                m4k_gfx_blit_alpha_sub(isect.left, isect.top, iw, ih,
                    base + (uint32_t)dy * stride + (uint32_t)dx, stride,
                    op, s->radius, (uint32_t)s->w, (uint32_t)s->h,
                    (uint32_t)dx, (uint32_t)dy);
            } else if (dx == 0 && dy == 0 && iw == s->w && ih == s->h &&
                       stride == (uint32_t)s->w) {
                m4k_gfx_blit(s->x, s->y, s->w, s->h,
                             (const void *)(uintptr_t)s->buffer_ptr);
            } else {
                /* Dirty-rect clipped opaque blit: only transfer the damaged
                 * sub-rectangle using the surface's true source pixel stride. */
                m4k_gfx_blit_stride(isect.left, isect.top, iw, ih,
                    base + (uint32_t)dy * stride + (uint32_t)dx, stride);
            }
#ifdef SPRACH_FPS_DIAG
            g_comp_px += (uint32_t)(iw * ih);
            g_comp_blits++;
#endif
        } else {
            gui_draw_rect(isect.left, isect.top, iw, ih, s->color);
#ifdef SPRACH_FPS_DIAG
            g_comp_px += (uint32_t)(iw * ih);
            g_comp_blits++;
#endif
        }
    }

    /* New-protocol surfaces ride on top of the legacy pass only when
     * at least one mapped protocol surface overlaps the damaged rect. */
    {
        int proto_overlap = 0;
        for (int zi = 0; zi < (int)cp_comp.zcount; zi++) {
            const struct cp_surface_state *ps =
                &cp_comp.surfaces[cp_comp.zlist[zi]];
            if (ps->obj_id == 0 || !ps->mapped || !ps->visible)
                continue;
            if (ps->x + ps->w > r->left && ps->x < r->right &&
                ps->y + ps->h > r->top  && ps->y < r->bottom) {
                proto_overlap = 1;
                break;
            }
        }
        if (proto_overlap) {
            extern void cp_compositor_paint_rect(struct cp_compositor *c,
                                                 int rx, int ry,
                                                 int rw, int rh);
            cp_compositor_paint_rect(&cp_comp, rx, ry, rw, rh);
        }
    }

    m4k_flip_rect(rx, ry, rw, rh);
#ifdef SPRACH_FPS_DIAG
    g_comp_incr++;
#endif
}

/* Diagnostics: dump the surface table once, a second after the
 * compositor starts, so "which surface is that black rectangle" can be
 * answered from the serial log instead of guessed at.  Enabled only in
 * self-test images; the dump is a few lines. */
#ifdef M4K_SELFTEST
static void copland_dump_surfaces(struct copland_shm *shm)
{
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        const struct copland_surface *s = &shm->surfaces[i];
        if (!s->in_use)
            continue;
        ser_puts("[SURF] id=");
        print_u32((uint32_t)i);
        ser_puts(" x=");
        print_u32((uint32_t)s->x);
        ser_puts(" y=");
        print_u32((uint32_t)s->y);
        ser_puts(" w=");
        print_u32((uint32_t)s->w);
        ser_puts(" h=");
        print_u32((uint32_t)s->h);
        ser_puts(" flags=");
        print_u32(s->flags);
        ser_puts(" buf=");
        print_u32(s->buffer_ptr);
        ser_puts("\n");
    }
}
#endif

static void copland_composite(struct copland_shm *shm)
{
    int i;

#ifdef M4K_SELFTEST
    {
        /* Periodic table dump (self-test images only): what is visible
         * and where.  Used to answer "which surface is that rectangle"
         * and "did the WM actually map the popup". */
        static uint32_t dump_t0;
        uint32_t now = musr_sc_uptime();
        if (!dump_t0)
            dump_t0 = now;
        else if (now - dump_t0 > 10000) {
            dump_t0 = now;
            ser_puts("[SURF] --- surface table ---\n");
            copland_dump_surfaces(shm);
            ser_puts("[SURF] --- end ---\n");
        }
    }
#endif

    if (!copland_has_full_desk(shm))
        gui_draw_wallpaper();

    /* All live surfaces, back to front */
    for (i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (shm->surfaces[i].in_use)
            copland_render_surface(&shm->surfaces[i]);
    }

    /* New-protocol surfaces layer on top of the legacy pass so they
     * survive the legacy full-screen wallpaper redraw (phase 2). */
    cp_compositor_paint(&cp_comp);

    gui_flip();
#ifdef SPRACH_FPS_DIAG
    g_comp_full++;
    g_comp_px += (uint32_t)(copland_fb_w * copland_fb_h);
    g_comp_blits++;
#endif
}

static void copland_handle_commands(struct copland_shm *shm)
{
    struct copland_command c;

    while (copland_cmd_pop(shm, &c)) {
        switch (c.cmd) {
        case COPLAND_CMD_CREATE_SURFACE: {
            int id = copland_surface_alloc(shm);
            if (id >= 0) {
                struct copland_surface *s = &shm->surfaces[id];
                s->x = c.args[0];
                s->y = c.args[1];
                s->w = c.args[2];
                s->h = c.args[3];
                s->color = (uint32_t)c.args[4];
                /* Honor the caller's flags verbatim.  This used to OR in
                 * COPLAND_SURF_VISIBLE unconditionally, which silently
                 * turned every "create hidden" request into a visible
                 * one: sprach's clock popover is created with flags=0 and
                 * painted only when opened, so it showed up as a
                 * permanent 168x66 black rectangle on the desktop.
                 * Every client that wants a visible surface already
                 * passes COPLAND_SURF_VISIBLE explicitly. */
                s->flags = (uint32_t)c.args[5];
                s->buffer_ptr = 0;
                shm->surface_count++;
                ser_puts("[COPLAND] created surface id=");
                print_u32((uint32_t)id);
                ser_puts("\n");
            }
            break;
        }
        case COPLAND_CMD_MOVE_SURFACE:
            if (c.args[0] >= 0 &&
                c.args[0] < COPLAND_MAX_SURFACES &&
                shm->surfaces[c.args[0]].in_use) {
                shm->surfaces[c.args[0]].x = c.args[1];
                shm->surfaces[c.args[0]].y = c.args[2];
            }
            break;
        case COPLAND_CMD_RESIZE_SURFACE:
            if (c.args[0] >= 0 &&
                c.args[0] < COPLAND_MAX_SURFACES &&
                shm->surfaces[c.args[0]].in_use) {
                shm->surfaces[c.args[0]].w = c.args[1];
                shm->surfaces[c.args[0]].h = c.args[2];
            }
            break;
        case COPLAND_CMD_REDRAW_SURFACE:
            if (c.args[0] >= 0 &&
                c.args[0] < COPLAND_MAX_SURFACES &&
                shm->surfaces[c.args[0]].in_use) {
                shm->surfaces[c.args[0]].color = (uint32_t)c.args[1];
            }
            break;
        case COPLAND_CMD_DESTROY_SURFACE:
            if (c.args[0] >= 0 &&
                c.args[0] < COPLAND_MAX_SURFACES &&
                shm->surfaces[c.args[0]].in_use) {
                /* Zero the WHOLE slot before releasing it.  A stale
                 * in_use=1 window between destroy and the next
                 * create lets the compositor blit a dead client's
                 * buffer_ptr (the EIP-into-lp_buf crash class). */
                struct copland_surface *d =
                    &shm->surfaces[c.args[0]];
                d->buffer_ptr = 0;
                d->flags = 0;
                d->w = 0;
                d->h = 0;
                d->x = 0;
                d->y = 0;
                d->color = 0;
                d->dmg_w = 0;
                d->in_use = 0;      /* publish last */
                if (shm->surface_count > 0)
                    shm->surface_count--;
                ser_puts("[COPLAND] destroyed surface id=");
                print_u32((uint32_t)c.args[0]);
                ser_puts("\n");
            }
            break;
        case COPLAND_CMD_STATUS:
        case COPLAND_CMD_NONE:
        default:
            break;
        }
    }
}

/* ── New-protocol backend hooks (phase 2) ── */

static void cp_daemon_blit(int x, int y, int w, int h,
			   const uint8_t *src, uint32_t stride)
{
#ifdef COPLAND_FRAME_DEBUG
    {
        static int nblit;
        if (nblit++ < 12) {
            ser_puts("[COPLAND] blit ");
            print_u32((uint32_t)x); ser_puts(",");
            print_u32((uint32_t)y); ser_puts(" ");
            print_u32((uint32_t)w); ser_puts("x");
            print_u32((uint32_t)h); ser_puts(" src=0x");
            print_u32((uint32_t)(uintptr_t)src); ser_puts("\n");
        }
    }
#endif
    /* Use stride-aware single-syscall blit whenever stride is pixel-
     * aligned (all xrgb8888 buffers); fall back to row-by-row only for
     * unaligned byte strides. */
    if (stride == (uint32_t)(w * 4)) {
        m4k_gfx_blit(x, y, w, h, src);
        return;
    }
    if ((stride & 3u) == 0 && stride >= (uint32_t)(w * 4)) {
        m4k_gfx_blit_stride(x, y, w, h, src, stride >> 2);
        return;
    }
    {
        int row;
        for (row = 0; row < h; row++) {
            const uint8_t *r = src + (uint32_t)row * stride;
            m4k_gfx_blit(x, y + row, w, 1, r);
        }
    }
}

static void cp_daemon_fill(int x, int y, int w, int h, uint32_t argb)
{
    gui_draw_rect(x, y, w, h, argb);
}

static void cp_daemon_wallpaper(int x, int y, int w, int h)
{
    if (copland_has_visible_shm(copland_shm_get()))
        return;
    copland_wallpaper_rect(x, y, w, h);
}

static const struct cp_backend cp_daemon_backend = {
    cp_daemon_blit, cp_daemon_fill, cp_daemon_wallpaper
};

#ifdef CP_PAINT_DEBUG_BRIDGE
/* bridge: called from compositor.c under CP_PAINT_DEBUG */
void cp_debug_blit(uint32_t surf, uint32_t client, uint32_t buf,
                   uint32_t pool, uint32_t paddr, uint32_t poff,
                   uint32_t src)
{
    ser_puts("[PAINT] surf=");  print_u32(surf);
    ser_puts(" cl=");          print_u32(client);
    ser_puts(" buf=");         print_u32(buf);
    ser_puts(" pool=");        print_u32(pool);
    ser_puts(" addr=0x");      print_u32(paddr);
    ser_puts(" off=");         print_u32(poff);
    ser_puts(" => src=0x");    print_u32(src);
    ser_puts("\n");
}
#endif

/* Tear down one protocol client completely: detach surfaces (accumulating
 * damage so wallpaper repaints over them), free pools/buffers/callbacks/
 * regions, clear the conn-table slot, and acknowledge disconnect. */
static void copland_teardown_client(struct cp_client *cl)
{
    struct cp_conn_table *ct =
        (struct cp_conn_table *)COPLAND_CONN_BASE;
    struct cp_conn *conn = cl->conn;

    for (int s = 0; s < CP_MAX_SURFACES; s++) {
        struct cp_surface_state *ss = &cp_comp.surfaces[s];
        if (ss->obj_id == 0 || ss->client_id != cl->client_id)
            continue;
        if (ss->w > 0 && ss->h > 0) {
            if (!cp_comp.frame_dirty) {
                cp_comp.frame_dmg_x = ss->x;
                cp_comp.frame_dmg_y = ss->y;
                cp_comp.frame_dmg_w = ss->w;
                cp_comp.frame_dmg_h = ss->h;
                cp_comp.frame_dirty = 1;
            } else {
                int x2 = cp_comp.frame_dmg_x + cp_comp.frame_dmg_w;
                int y2 = cp_comp.frame_dmg_y + cp_comp.frame_dmg_h;
                if (ss->x < cp_comp.frame_dmg_x)
                    cp_comp.frame_dmg_x = ss->x;
                if (ss->y < cp_comp.frame_dmg_y)
                    cp_comp.frame_dmg_y = ss->y;
                if (ss->x + ss->w > x2) x2 = ss->x + ss->w;
                if (ss->y + ss->h > y2) y2 = ss->y + ss->h;
                cp_comp.frame_dmg_w = x2 - cp_comp.frame_dmg_x;
                cp_comp.frame_dmg_h = y2 - cp_comp.frame_dmg_y;
            }
        }
        /* remove from zlist (compact) */
        for (int z = 0; z < (int)cp_comp.zcount; z++) {
            if (cp_comp.zlist[z] == (uint8_t)s) {
                for (int zz = z; zz < (int)cp_comp.zcount - 1; zz++)
                    cp_comp.zlist[zz] = cp_comp.zlist[zz + 1];
                cp_comp.zcount--;
                break;
            }
        }
        ss->mapped = 0;
        ss->visible = 0;
        ss->buffer_obj = 0;
        ss->pending_buffer = 0;
        ss->dmg_w = 0;
        ss->dmg_h = 0;
        ss->pdmg_w = 0;
        ss->pdmg_h = 0;
        ss->obj_id = 0;
    }
    for (int p = 0; p < CP_MAX_POOLS; p++)
        if (cp_comp.pools[p].obj_id != 0 &&
            cp_comp.pools[p].client_id == cl->client_id)
            cp_comp.pools[p].obj_id = 0;
    for (int b = 0; b < CP_MAX_BUFFERS; b++)
        if (cp_comp.buffers[b].obj_id != 0 &&
            cp_comp.buffers[b].client_id == cl->client_id)
            cp_comp.buffers[b].obj_id = 0;
    for (int cb = 0; cb < CP_MAX_CALLBACKS; cb++)
        if (cp_comp.callbacks[cb].obj_id != 0 &&
            cp_comp.callbacks[cb].client_id == cl->client_id)
            cp_comp.callbacks[cb].obj_id = 0;
    for (int r = 0; r < CP_MAX_REGIONS; r++)
        if (cp_comp.regions[r].obj_id != 0 &&
            cp_comp.regions[r].client_id == cl->client_id)
            cp_comp.regions[r].obj_id = 0;

    if (cp_comp.wm_client_id == cl->client_id)
        cp_comp.wm_client_id = 0;

    if (ct->magic == COPLAND_CONN_MAGIC) {
        uint32_t caddr = (uint32_t)(uintptr_t)conn;
        for (int t = 0; t < (int)CP_CONN_SLOTS; t++) {
            if (!ct->slots[t].in_use)
                continue;
            if ((caddr != 0 && ct->slots[t].conn_addr == caddr) ||
                (cl->conn_pid != 0 &&
                 ct->slots[t].client_pid == cl->conn_pid)) {
                ct->slots[t].in_use = 0;
                ct->slots[t].client_pid = 0;
                ct->slots[t].conn_addr = 0;
                break;
            }
        }
    }

    if (conn) {
        conn->client_id = 0;
        *(volatile uint32_t *)&conn->disconnect = 2;
    }
    cl->conn = 0;
    cl->active = 0;
    cl->client_id = 0;
    cl->conn_pid = 0;
    cl->protocol_errors = 0;
}

/* ── Dead-client reaping ──
 * Poll attached clients against the process table (every ~30 ticks or
 * immediately when forced) and tear down any exited/zombie process
 * BEFORE the paint pass touches its unmapped surface arena slot. */
static void copland_reap_dead_clients(int force)
{
    static uint32_t reap_tick;
    if (!force && ++reap_tick < 30)
        return;
    reap_tick = 0;

    int have_pid_client = 0;
    for (int i = 0; i < (int)CP_MAX_CLIENTS; i++) {
        if (cp_comp.clients[i].active &&
            cp_comp.clients[i].conn_pid != 0) {
            have_pid_client = 1;
            break;
        }
    }
    if (!have_pid_client)
        return;

    static struct procinfo pi[64];
    int n = musr_sc_getprocs(pi, 64);
    if (n <= 0)
        return;

    for (int i = 0; i < (int)CP_MAX_CLIENTS; i++) {
        struct cp_client *cl = &cp_comp.clients[i];
        if (!cl->active || cl->conn_pid == 0)
            continue;

        int alive = 0;
        for (int k = 0; k < n; k++) {
            if (pi[k].pid == cl->conn_pid) {
                /* state 3 = M4K_ZOMBIE: already exited */
                if (pi[k].state != 3)
                    alive = 1;
                break;
            }
        }
        if (alive)
            continue;

        ser_puts("[COPLAND] client #");
        print_u32(cl->client_id);
        ser_puts(" (pid ");
        print_u32(cl->conn_pid);
        ser_puts(") gone, reaping\n");
        copland_teardown_client(cl);
    }
}

/* One round of new-protocol service: adopt new connections, drain
 * queued requests, tear down disconnecting/dead clients BEFORE
 * painting, and run one frame cycle.  Returns 1 if a frame was painted. */
static int copland_protocol_tick(int force_reap)
{
    struct cp_conn *adopted[CP_CONN_SLOTS];
    int n, i;
    int did_frame = 0;

    n = cp_conn_table_poll(adopted, CP_CONN_SLOTS);
    for (i = 0; i < n; i++) {
        int ci = cp_compositor_attach_client(&cp_comp, adopted[i]);
        ser_puts("[COPLAND] new protocol client #");
        print_u32(adopted[i]->client_id);
        ser_puts(ci >= 0 ? " attached\n" : " REJECTED\n");
    }
    for (i = 0; i < (int)CP_MAX_CLIENTS; i++) {
        struct cp_client *cl = &cp_comp.clients[i];
        if (!cl->active)
            continue;
        /* Drain queued messages (bounded to prevent livelock) so
         * multi-message batches including DESTROY complete atomically. */
        for (int msg = 0; msg < 32; msg++) {
            if (cp_compositor_dispatch(&cp_comp, cl) <= 0)
                break;
        }
        if (cl->conn &&
            *(volatile uint32_t *)&cl->conn->disconnect == 1) {
            ser_puts("[COPLAND] client #");
            print_u32(cl->client_id);
            ser_puts(" disconnected, tearing down\n");
            copland_teardown_client(cl);
        }
    }
    copland_reap_dead_clients(force_reap);

    if (cp_comp.frame_dirty) {
        int fx = cp_comp.frame_dmg_x, fy = cp_comp.frame_dmg_y;
        int fw = cp_comp.frame_dmg_w, fh = cp_comp.frame_dmg_h;
        struct copland_shm *shm = copland_shm_get();
        if (copland_has_visible_shm(shm)) {
            /* Convert protocol surface damage (e.g. 1 Hz menubar clock) into
             * an incremental region composite instead of escalating to a full-
             * screen shm->dirty redraw. */
            cp_comp.frame_dirty = 0;
            cp_compositor_frame(&cp_comp);
            if (fw > 0 && fh > 0) {
                struct mkrn_rect pr;
                pr.left = fx; pr.top = fy;
                pr.right = fx + fw; pr.bottom = fy + fh;
                if (!copland_proto_dmg_pending) {
                    copland_proto_dmg_rect = pr;
                    copland_proto_dmg_pending = 1;
                } else {
                    mkrn_rect_union(&copland_proto_dmg_rect, &pr);
                }
            }
            did_frame = 1;
        } else {
            cp_compositor_frame(&cp_comp);
            /* present the damaged region (frame() blits into the
             * back buffer; the legacy path flips full-screen) */
            m4k_flip_rect(fx, fy, fw, fh);
            did_frame = 1;
        }
#ifdef COPLAND_FRAME_DEBUG
        {
            static int ndbg;
            if (ndbg++ < 8) {
                ser_puts("[COPLAND] frame dmg=");
                print_u32((uint32_t)fx); ser_puts(",");
                print_u32((uint32_t)fy); ser_puts(" ");
                print_u32((uint32_t)fw); ser_puts("x");
                print_u32((uint32_t)fh); ser_puts("\n");
            }
        }
#endif
    }
    return did_frame;
}

/* ── Sprach watchdog (phase 3) ── */

#define COPLAND_SIGKILL 2  /* M4K_SIGKILL (signal.h); kernel-internal value */

/* Fork a Copland-protocol smoke client (phase 2 verification).
 * Returns the child pid, or -1.  The child execs /bin/cptest which
 * runs the full protocol handshake and then parks with its surface
 * composited on screen (no argv ABI: behaviour fixed by the binary). */
static int copland_spawn_cptest(void)
{
    /* Parent-side beacon: fork+spawn ATTEMPT issued (column x=640,
     * y=410).  If this pixel is missing the spawn path never ran. */
    {
        struct m4k_framebuffer_info fb;
        if (m4k_get_framebuffer_info(&fb) == 0) {
            uint32_t *px = (uint32_t *)(uintptr_t)fb.phys_addr;
            px[410 * fb.width + 640] = 0xFF0000FFu;
        }
    }
    int pid = musr_sc_fork();
    if (pid == 0) {
        int r = m4k_spawn("/bin/cptest", 0);
        /* Serial is dead by this point in the boot chain; paint the
         * failure code on the framebuffer so headless smoke tests
         * can see it.  Column x=640, y=400..: one red px per
         * failure kind (r==-1 open/elf: 1px; else 2px). */
        {
            struct m4k_framebuffer_info fb;
            if (m4k_get_framebuffer_info(&fb) == 0) {
                uint32_t *px =
                    (uint32_t *)(uintptr_t)fb.phys_addr;
                px[400 * fb.width + 640] = 0xFFFF0000u;
                if (r != (int)0xFFFF0000u && r != -1)
                    px[401 * fb.width + 640] = 0xFF00FF00u;
            }
        }
        ser_puts("[COPLAND] cptest spawn failed (ret=");
        print_u32((uint32_t)r);
        ser_puts(")\n");
        m4k_exit(1);
    }
    if (pid < 0)
        return -1;
    ser_puts("[COPLAND] cptest client started (pid=");
    print_u32((uint32_t)pid);
    ser_puts(")\n");
    return (int)pid;
}

/* Fork a Sprach window-manager child.  Returns the child pid on
 * success, -1 on failure.  The child execs /bin/sprach (which never
 * returns on success). */
static int copland_spawn_wm(struct copland_shm *shm)
{
    int pid = musr_sc_fork();
    if (pid == 0) {
        /* Child: become the window manager */
        int r = m4k_spawn("/bin/sprach", 0);
        ser_puts("[COPLAND] WM spawn failed (ret=");
        print_u32((uint32_t)r);
        ser_puts(")\n");
        m4k_exit(1);
    }
    if (pid < 0) {
        ser_puts("[COPLAND] fork failed\n");
        return -1;
    }
    ser_puts("[COPLAND] Sprach WM started (pid=");
    print_u32((uint32_t)pid);
    ser_puts(")\n");
    shm->heartbeat = 0;
    return (int)pid;
}

void _start(void)
{
    /* Every client pixel pool lives in the surface arena now; the
     * compositor needs to see all of them across address spaces. */
    m4k_surface_attach_all();
    ser_puts("[COPLAND] ================================\n");
#ifdef SPRACH_FPS_DIAG
    ser_puts("[COPLAND] start ms=");
    print_u32(musr_sc_uptime());
    ser_puts("\n");
#endif
    ser_puts("[COPLAND] Display server starting...\n");
    ser_puts("[COPLAND] ================================\n");

    struct copland_shm *shm = copland_shm_get();

    copland_init_shm(shm);
    copland_composite(shm);

    /* New protocol stack (phase 1-2): connection table + compositor */
    cp_conn_table_init();
    cp_compositor_init(&cp_comp);
    cp_compositor_set_backend(&cp_comp, &cp_daemon_backend);
    ser_puts("[COPLAND] protocol compositor up (conn table 0x4020000)\n");

    if (copland_status_mode()) {
        /* Verification mode: report readiness and stay up */
        ser_puts("[COPLAND] status: Copland ready\n");
        for (;;) {
            copland_handle_commands(shm);
            for (volatile int i = 0; i < 150000; i++);
        }
    }
#ifdef SPRACH_FPS_DIAG
    ser_puts("[COPLAND] ready ms=");
    print_u32(musr_sc_uptime());
    ser_puts("\n");
#endif
    ser_puts("[COPLAND] Copland ready\n");

    /* Bring up the Sprach window manager */
    uint32_t last_beat = 0;
    uint32_t warm_t0 = musr_sc_uptime();
    uint32_t warm_last = 0;
    int warm_settled = 0;
    int wm_pid = copland_spawn_wm(shm);
    /* Pin the layout privilege to the WM process BEFORE any client
     * (including our own smoke client below) can claim it by racing
     * the bind. */
    cp_compositor_set_wm_pid(&cp_comp, (uint32_t)wm_pid);

    /* Phase 2 verification: also start the protocol smoke client.
     * It connects through the new connection table, runs the full
     * handshake, and parks with its surface on screen. */
#ifdef M4K_SELFTEST
    int cptest_pid = copland_spawn_cptest();
#endif

    /* Server loop: consume IPC commands and recompose the screen
     * only when the dirty flag is set.  Cursor updates are handled
     * separately by the kernel (m4k_update_cursor) and do not need
     * a full composite+flip. */
    for (;;) {
        /* Session shutdown request from the WM (menu Lock/Shut Down):
         * tear everything down and exit — MDM is waiting on our pid
         * and will redraw the login screen. */
        if (shm->shutdown) {
            ser_puts("[COPLAND] shutdown requested, exiting...\n");
            if (wm_pid > 0)
                m4k_kill(wm_pid, COPLAND_SIGKILL);
            /* "Shut Down" menu action: the WM set shm->reboot —
             * issue the magic-gated reboot syscall (int 0x80 nr 0x6D,
             * magic1=0x01234567 magic2=0x89ABCDEF) before exiting.
             * QEMU std i386 warm-resets the machine. */
            if (shm->reboot) {
                uint32_t ret;
                ser_puts("[COPLAND] rebooting machine...\n");
                __asm__ volatile(
                    "int $0x80"
                    : "=a"(ret)
                    : "a"(0x6Du), "b"(0x01234567u),
                      "c"(0x89ABCDEFu), "d"(1u)
                    : "memory");
                (void)ret;   /* never returns on success */
            }
            m4k_exit(0);
        }

        int force_reap = 0;
#ifdef M4K_SELFTEST
        if (cptest_pid > 0) {
            int wst = 0;
            if (m4k_waitpid(cptest_pid, &wst, 1 /* WNOHANG */) > 0) {
                cptest_pid = -1;
                force_reap = 1;
            }
        }
#endif

        int had_commands = 0;
        {
            uint32_t saved_r = shm->cmd_read_idx;
            copland_handle_commands(shm);
            had_commands = (shm->cmd_read_idx != saved_r);
        }
        int did_proto = copland_protocol_tick(force_reap);

        /* Proto-frame telemetry: one line per ~60 s of frames. */
        {
            static uint32_t tel_frames;
            if (++tel_frames >= 1800) {
                tel_frames = 0;
                int ncl = 0, nmap = 0;
                for (int i = 0; i < (int)CP_MAX_CLIENTS; i++)
                    if (cp_comp.clients[i].active)
                        ncl++;
                for (int i = 0; i < (int)CP_MAX_SURFACES; i++)
                    if (cp_comp.surfaces[i].mapped)
                        nmap++;
                ser_puts("[COPLAND] tel serial=");
                print_u32(cp_comp.serial);
                ser_puts(" clients=");
                print_u32((uint32_t)ncl);
                ser_puts(" mapped=");
                print_u32((uint32_t)nmap);
                ser_puts(" fdirty=");
                ser_puts(cp_comp.frame_dirty ? "1" : "0");
                ser_puts("\n");
            }
        }

        uint32_t now_ms = musr_sc_uptime();

        /* Cold-start consistency: while Sprach is still initializing
         * (heartbeat < 4, bounded to 4 s), trigger a paced warmup
         * composite every 100 ms plus one final settle composite when
         * Sprach enters its main loop.  Once settled, stop forcing
         * full-screen redraws so idle desktop runs at >= 60 FPS. */
        if (!warm_settled) {
            if (shm->heartbeat >= 4 || now_ms - warm_t0 >= 4000) {
                shm->dirty = 1;
                warm_settled = 1;
            } else if (now_ms - warm_last >= 100) {
                shm->dirty = 1;
                warm_last = now_ms;
            }
        }

        int did_full = 0;
        int did_incr = 0;
        if (shm->dirty || had_commands) {
            shm->dirty = 0;
            copland_proto_dmg_pending = 0;
            /* full-frame composite consumed all pending damage */
            for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
                shm->surfaces[i].dmg_w = 0;
            copland_composite(shm);
            did_full = 1;
        } else {
            /* Snapshot all slots before the first syscall. Updates made
             * during painting belong to the next frame. */
            struct mkrn_damage damage;
            damage.count = 0;
            if (copland_proto_dmg_pending) {
                mkrn_damage_add(&damage, copland_proto_dmg_rect, copland_fb_w, copland_fb_h);
                copland_proto_dmg_pending = 0;
            }
            for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
                struct copland_surface *s = &shm->surfaces[i];
                if (s->dmg_w > 0 && s->dmg_h > 0) {
                    struct mkrn_rect r = {s->dmg_x, s->dmg_y,
                        s->dmg_x + s->dmg_w, s->dmg_y + s->dmg_h};
                    s->dmg_w = 0;
                    mkrn_damage_add(&damage, r, copland_fb_w, copland_fb_h);
                }
            }
            for (unsigned i = 0; i < damage.count; i++) {
                copland_composite_region(shm, &damage.rects[i]);
                did_incr = 1;
            }
        }
#ifdef SPRACH_FPS_DIAG
        if (did_full || did_incr) {
            uint32_t done = musr_sc_uptime();
            ser_puts("[PRESENT] ");
            print_u32(done);
            ser_puts(" compose_ms=");
            print_u32(done - now_ms);
            ser_puts(" full=");
            print_u32(did_full);
            ser_puts("\n");
        }
        if (now_ms - g_comp_last_ms >= 1000u) {
            ser_puts("[COMP] full=");
            print_u32(g_comp_full);
            ser_puts(" incr=");
            print_u32(g_comp_incr);
            ser_puts(" px=");
            print_u32(g_comp_px);
            ser_puts(" blits=");
            print_u32(g_comp_blits);
            ser_puts("\n");
            g_comp_full = 0;
            g_comp_incr = 0;
            g_comp_px = 0;
            g_comp_blits = 0;
            g_comp_last_ms = now_ms;
        }
#endif

        /* WM watchdog (time-based): no beat change for 3 s = hung WM. */
        {
            static uint32_t last_beat_time;
            static int have_beat_time;
            if (shm->heartbeat != last_beat) {
                last_beat = shm->heartbeat;
                last_beat_time = now_ms;
                have_beat_time = 1;
            } else if (have_beat_time &&
                       now_ms - last_beat_time > 3000) {
                ser_puts("[COPLAND] WM heartbeat stalled (hb=");
                print_u32(shm->heartbeat);
                ser_puts("), restarting Sprach...\n");
                if (wm_pid > 0)
                    m4k_kill(wm_pid, COPLAND_SIGKILL);
                for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
                    if (shm->surfaces[i].in_use)
                        shm->surfaces[i].in_use = 0;
                }
                shm->surface_count = 0;
                shm->dirty = 1;
                warm_settled = 0;
                warm_t0 = now_ms;
                warm_last = 0;
                wm_pid = copland_spawn_wm(shm);
                cp_compositor_set_wm_pid(&cp_comp, (uint32_t)wm_pid);
                last_beat = shm->heartbeat;
                last_beat_time = now_ms;
            }
        }

        /* Single cooperative pace per iteration: yield immediately after
         * active compositing; sleep 5 ms when idle so Sprach & client apps
         * are never starved in QEMU TCG (sustains >= 250 FPS). */
        if (did_full || did_incr || did_proto || had_commands)
            m4k_yield();
        else
            m4k_sleep(5);
    }
}
