/*
 * M4KK1 4P1 - usr/src/sprach/sp_desktop.c
 * Description: Sprach window manager module (sp_desktop.c).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "sprach_int.h"
#include "../lib/sl_catalog.h"

static void sprach_draw_rmenu(struct sprach_ctx *ctx);

/* ==== DESKTOP ICONS ===================================================
 * A single surface covering the work area, painted with the active
 * wallpaper theme gradient as its background (the legacy compositor
 * has no per-pixel alpha, so the icon layer "pretends" to be part of
 * the wallpaper).  Icons are laid out in a grid on the left; a click
 * on an icon spawns the app, exactly like Launchpad entries.  The
 * layer always stays at the BOTTOM of the z-order (excluded from
 * raise swaps). */

/* Exact 2026-12 manuscript desktop layout (05376D93):
 * Left column: Turing, Files.
 * Top-right column: ATA 0, RAM 0 (mounted drives, clicking opens Files). */
#define DESK_ICON_MAX   4
#define DESK_CELL_W     72
#define DESK_CELL_H     74
#define DESK_GRID_X     16
#define DESK_GRID_Y     (MENUBAR_H + 14)

struct desk_shortcut {
    const char *label;
    const char *path;
    int x;      /* work-area relative X */
    int y;      /* work-area relative Y */
    int icon_k; /* 0=turing, 1=files, 2=drive */
};

static const struct desk_shortcut desk_items[DESK_ICON_MAX] = {
    { "Turing", "/bin/turing", 16,             14, 0 },
    { "Files",  "/bin/fm",     16,             92, 1 },
    { "ATA 0",  "/bin/fm",     SCREEN_W - 88,  14, 2 },
    { "RAM 0",  "/bin/fm",     SCREEN_W - 88,  92, 2 },
};

uint32_t *desk_buf;
int desk_slot = -1;
static int desk_count = DESK_ICON_MAX;
static int desk_sel = -1;
static uint32_t last_rclick_ms = 0;
static int last_rclick_icon = -1;

/* ── M4KK1 Mobile Shell Home Screen (4-column touch grid + 4-icon dock) ── */
#define MOB_GRID_COUNT  12
#define MOB_DOCK_COUNT   4
struct mob_home_app {
    const char *label;
    const char *path;
    uint32_t *icon;
};

static struct sl_app phone_apps[SL_LIMIT];
static int phone_count, phone_page;

/** Refresh at install or display change, never on each frame. */
void sp_sl_refresh(void) {
	phone_count = sl_scan(phone_apps, 1);
	if (phone_count < 0)
		phone_count = 0;
	phone_page = 0;
}

/** Page zero holds built-ins, following pages hold universal packages. */
static int phone_pages(void) {
	return 1 + (phone_count + MOB_GRID_COUNT - 1) / MOB_GRID_COUNT;
}

static void mob_home_entries(struct mob_home_app grid[MOB_GRID_COUNT],
                             struct mob_home_app dock[MOB_DOCK_COUNT])
{
    grid[0].label  = "Files";    grid[0].path  = "/bin/fm";         grid[0].icon  = icon_folder;
    grid[1].label  = "Turing";   grid[1].path  = "/bin/turing";     grid[1].icon  = icon_turing;
    grid[2].label  = "Player";   grid[2].path  = "/bin/mpl4yer";    grid[2].icon  = icon_media;
    grid[3].label  = "Calendar"; grid[3].path  = "/bin/cal";        grid[3].icon  = icon_cal;
    grid[4].label  = "Calc";     grid[4].path  = "/bin/calcg";      grid[4].icon  = icon_calc;
    grid[5].label  = "Office";   grid[5].path  = "/bin/office";     grid[5].icon  = icon_write;
    grid[6].label  = "Todo";     grid[6].path  = "/bin/todog";      grid[6].icon  = icon_todo;
    grid[7].label  = "Mail";     grid[7].path  = "/bin/mail";       grid[7].icon  = icon_mail;
    grid[8].label  = "Vioxide";  grid[8].path  = "/bin/altr";       grid[8].icon  = icon_editor;
    grid[9].label  = "Diff";     grid[9].path  = "/bin/diff_gui";   grid[9].icon  = icon_code;
    grid[10].label = "Disk";     grid[10].path = "/bin/disk";       grid[10].icon = icon_disk;
    grid[11].label = "Saves";    grid[11].path = "/bin/saves";      grid[11].icon = icon_stacks;

    dock[0].label  = "Files";    dock[0].path  = "/bin/fm";         dock[0].icon  = icon_folder;
    dock[1].label  = "Turing";   dock[1].path  = "/bin/turing";     dock[1].icon  = icon_turing;
    dock[2].label  = "Term";     dock[2].path  = "/bin/terminal";   dock[2].icon  = icon_terminal;
    dock[3].label  = "Settings"; dock[3].path  = "/bin/pref";       dock[3].icon  = icon_gear;
	if (phone_page > 0) {
		for (int i = 0; i < MOB_GRID_COUNT; i++) {
			int n = (phone_page - 1) * MOB_GRID_COUNT + i;
			grid[i].label = n < phone_count ? phone_apps[n].name : 0;
			grid[i].path = n < phone_count ? phone_apps[n].path : 0;
			grid[i].icon = icon_file;
		}
	}
}

static void sp_home_draw(uint32_t *target, int docked)
{
    int height = docked ? SCREEN_H - MENUBAR_H : WORK_AREA_H;
    int dark = (int)ua_theme_id();
    struct mob_home_app grid[MOB_GRID_COUNT];
    struct mob_home_app dock[MOB_DOCK_COUNT];
    mob_home_entries(grid, dock);

    /* Deep Nordic slate studio surround outside the 390px phone chassis */
    ua_vgrad_rect(target, SCREEN_W, height, 0, 0, SCREEN_W, height,
                  0x000A101Au, 0x00131E30u);

    sp_draw_str_bold(target, SCREEN_W, height, 24, 38, docked ? "External display" : "M4KK1 Mobile", 0x00E2E8F0u);
    sp_draw_str(target, SCREEN_W, height, 24, 58,
                docked ? "Connected" : "Phone", 0x007DD3FCu);
    sp_draw_str(target, SCREEN_W, height, 24, 84,
                docked ? "Keyboard and mouse" : "Sys+R : Touch Apps", 0x0094A3B8u);
    sp_draw_str(target, SCREEN_W, height, 24, 100,
                docked ? "control the desktop" : "Sys+N : Control Ctr", 0x0094A3B8u);
    sp_draw_str(target, SCREEN_W, height, 24, 128,
                docked ? "Sys+M : Use phone" : "Sys+M : Switch view", 0x0094A3B8u);

    /* Multi-layer ambient phone drop shadow + brushed metallic chassis bezel */
    ua_fill_round_a(target, SCREEN_W, height,
                    MOB_VIEW_X - 8, MOB_VIEW_Y + 4, MOB_VIEW_W + 16, MOB_VIEW_H + 6,
                    24, 0x00000000u, 96);
    ua_fill_round_grad(target, SCREEN_W, height,
                       MOB_VIEW_X - 5, MOB_VIEW_Y - 5, MOB_VIEW_W + 10, MOB_VIEW_H + 10,
                       22, 0x00334155u, 0x001E293Bu, 0x00475569u, 60);

    /* Inner portrait screen frosted aurora wallpaper */
    ua_fill_round_grad(target, SCREEN_W, height,
                       MOB_VIEW_X, MOB_VIEW_Y, MOB_VIEW_W, MOB_VIEW_H,
                       18, dark ? 0x000F2436u : 0x00123A52u,
                       dark ? 0x00091420u : 0x000B2234u, 0x0038BDF8u, 44);
    /* Soft aurora crest inside mobile viewport */
    ua_fill_round_a(target, SCREEN_W, height,
                    MOB_VIEW_X + 24, MOB_VIEW_Y + 96, MOB_VIEW_W - 48, 92,
                    44, 0x0014B8A6u, 36);
    ua_fill_round_a(target, SCREEN_W, height,
                    MOB_VIEW_X + 44, MOB_VIEW_Y + 210, MOB_VIEW_W - 88, 110,
                    50, 0x000EA5E9u, 34);

    /* Search belongs to the phone only when its input seat is active. */
    if (docked) {
        sp_draw_str_bold(target, SCREEN_W, height, MOB_VIEW_X + 36,
                         MOB_VIEW_Y + 27, "M4KK1 Mobile", 0x00F8FAFCu);
    } else {
        int sx = MOB_VIEW_X + 22, sy = MOB_VIEW_Y + 18, sw = MOB_VIEW_W - 44;
        ua_fill_round_a(target, SCREEN_W, height, sx, sy, sw, 26, 13, 0x000F172Au, 115);
        ua_stroke_round(target, SCREEN_W, height, sx, sy, sw, 26, 13, 0x00475569u);
        sf_draw(target, SCREEN_W, height, sx + 10, sy + 6, SF_SEARCH, 0x007DD3FCu);
        sp_draw_str(target, SCREEN_W, height, sx + 30, sy + 9,
                    "Search apps", 0x00CBD5E1u);
    }

	sp_draw_str_bold(target, SCREEN_W, height, MOB_VIEW_X + MOB_VIEW_W - 116,
			 MOB_VIEW_Y + 27, docked ? "Senseless" : "Senseless  >", 0x007DD3FCu);

    /* 4-column touch Home Screen app grid (3 rows x 4 cols = 12 apps) */
    {
        int gx0 = MOB_VIEW_X + 19;
        int gy0 = MOB_VIEW_Y + 62;
        int cw = 88, ch = 104;
        for (int i = 0; i < MOB_GRID_COUNT; i++) {
            if (!grid[i].label) continue;
            int col = i % 4, row = i / 4;
            int cx = gx0 + col * cw;
            int cy = gy0 + row * ch;
            int tx = cx + (cw - 48) / 2;
            int ty = cy + 6;
            sp_app_glass(target, SCREEN_W, height, tx+4, ty+4, grid[i].label);
            int nl = 0;
            while (grid[i].label[nl]) nl++;
            int lx = cx + (cw - nl * 6) / 2;
            sp_draw_str(target, SCREEN_W, height, lx + 1, ty + 55,
                        grid[i].label, 0x00000000u);
            sp_draw_str(target, SCREEN_W, height, lx, ty + 54,
                        grid[i].label, 0x00F8FAFCu);
        }
    }

    /* Pagination dots above mobile dock */
    for (int p = 0; p < phone_pages(); p++)
        sp_disc(target, SCREEN_W, height,
                MOB_VIEW_X + MOB_VIEW_W / 2 + (2*p + 1 - phone_pages()) * 16,
                MOB_VIEW_Y + MOB_VIEW_H - 96, 3,
                p == phone_page ? 0x00FFFFFFu : 0x0064748Bu,
                p == phone_page ? 0x00FFFFFFu : 0x0064748Bu);

    /* Translucent 4-icon bottom mobile dock + home gesture indicator */
    {
        int dx = MOB_VIEW_X + 18;
        int dy = MOB_VIEW_Y + MOB_VIEW_H - 80;
        int dw = MOB_VIEW_W - 36, dh = 62;
        ua_fill_round_a(target, SCREEN_W, height, dx, dy, dw, dh, 18, 0x000F172Au, 138);
        ua_stroke_round(target, SCREEN_W, height, dx, dy, dw, dh, 18, 0x00475569u);
        int pitch = dw / MOB_DOCK_COUNT;
        for (int i = 0; i < MOB_DOCK_COUNT; i++) {
            int tx = dx + i * pitch + (pitch - 44) / 2;
            int ty = dy + 9;
            sp_app_glass(target, SCREEN_W, height, tx+2, ty+2, dock[i].label);
        }
        /* Home gesture pill */
        ua_fill_round_a(target, SCREEN_W, height,
                        MOB_VIEW_X + (MOB_VIEW_W - 110) / 2,
                        MOB_VIEW_Y + MOB_VIEW_H - 10, 110, 4, 2, 0x00F1F5F9u, 220);
    }

}

/** Draw the phone into a private full-height surface, never the desktop layer. */
void sp_sl_home(uint32_t *frame) {
	ua_vgrad_rect(frame, SCREEN_W, MENUBAR_H, 0, 0, SCREEN_W, MENUBAR_H,
		      0x000A101Au, 0x000A101Au);
	sp_home_draw(frame + SCREEN_W * MENUBAR_H, 1);
}

static void sprach_mobile_home_paint(struct sprach_ctx *ctx) {
    sp_home_draw(desk_buf, 0);
    ctx->shm->surfaces[desk_slot].dmg_x = 0;
    ctx->shm->surfaces[desk_slot].dmg_y = WORK_AREA_Y;
    ctx->shm->surfaces[desk_slot].dmg_w = SCREEN_W;
    ctx->shm->surfaces[desk_slot].dmg_h = WORK_AREA_H;
    ctx->shm->dirty = 1;
}

void sprach_desktop_paint(struct sprach_ctx *ctx)
{
    if (desk_slot < 0)
        return;
    if (ctx->mobile_mode) {
        sprach_mobile_home_paint(ctx);
        return;
    }
    /* Background: Prism (theme 0), static gradient (1..5),
     * or dynamic wallpaper engine (6+). */
    {
        uint32_t wpt = shm_wallpaper_theme();
        if (wpt >= 6) {
            sp_wall_dyn_paint(desk_buf, SCREEN_W, WORK_AREA_H, wpt,
                              sp_dyn_phase);
        } else if (wpt == 0) {
            sp_prism_paint(desk_buf, SCREEN_W, WORK_AREA_H,
                                         WORK_AREA_Y);
        } else {
            for (int y = 0; y < WORK_AREA_H; y++) {
                uint32_t c = sp_wall_at(WORK_AREA_Y + y);
                musr_fill32(&desk_buf[y * SCREEN_W], (size_t)SCREEN_W, c);
            }
        }
    }

    /* Exact 4 manuscript desktop icons (Turing, Files on left; ATA 0, RAM 0 on right)
     * backed by crisp Nordic frosted glass squircle tiles. */
    {
        int dark = (int)ua_theme_id();
        uint32_t wpt = shm_wallpaper_theme();
        for (int a = 0; a < DESK_ICON_MAX; a++) {
            int cx = desk_items[a].x;
            int cy = desk_items[a].y;
            int sel = (a == desk_sel);
            int k = desk_items[a].icon_k;
            int tx = cx + (DESK_CELL_W - 44) / 2;
            int ty = cy + 2;
            if (sel) sp_icon_glass_tile(desk_buf, SCREEN_W, WORK_AREA_H,
                               tx, ty, 44, 11, sel, dark);
            sp_app_glass(desk_buf, SCREEN_W, WORK_AREA_H, tx + 2, ty + 2,
                         k == 0 ? "Turing" : k == 1 ? "Files" : "Disk");
            const char *label = desk_items[a].label;
            int width = sp_text_width(label, 1);
            int lx = cx + (DESK_CELL_W - width) / 2;
            if (sel)
                sp_aqua_draw_menu_sel(desk_buf, SCREEN_W, WORK_AREA_H,
                                      lx - 6, cy + 47, width + 12, 18);
            sp_draw_str_bold(desk_buf, SCREEN_W, WORK_AREA_H, lx, cy + 52,
                             label, sel || dark || wpt != 0 ? 0xffffffu : 0x111e3cu);
        }
    }
    ctx->shm->surfaces[desk_slot].dmg_x = 0;
    ctx->shm->surfaces[desk_slot].dmg_y = WORK_AREA_Y;
    ctx->shm->surfaces[desk_slot].dmg_w = SCREEN_W;
    ctx->shm->surfaces[desk_slot].dmg_h = WORK_AREA_H;
    ctx->shm->dirty = 1;
    /* Context-menu overlay paints LAST so it floats above icons. */
    sprach_draw_rmenu(ctx);
}

int sprach_desktop_create(struct sprach_ctx *ctx)
{
    if (desk_slot >= 0)
        return 0;
    lp_scan(ctx->mobile_mode);
    desk_count = DESK_ICON_MAX;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (!ctx->shm->surfaces[i].in_use) {
            struct copland_surface *s = &ctx->shm->surfaces[i];
            s->x = 0;
            s->y = WORK_AREA_Y;
            s->w = SCREEN_W;
            s->h = WORK_AREA_H;
            s->color = 0x00000044;
            s->flags = COPLAND_SURF_VISIBLE | COPLAND_SURF_CHROME;
            s->dmg_w = 0;
            s->buffer_ptr = (uint32_t)(uintptr_t)desk_buf;
            s->in_use = 1;
            desk_slot = i;
            sprach_desktop_paint(ctx);
            return 0;
        }
    }
    return -1;
}

/* ── Motion interpolation (open/close window glide) ──
 *
 * One animated window at a time, driven by the main-loop tick
 * (sprach_anim_tick, ~5 ms cadence).  Minimize glides the surface to
 * its dock icon and hides it on the final frame -- the MODEL is
 * already hidden (hit-tests use w->hidden / term_hidden), so the
 * gliding window is inert.  Restore glides it back out.  Drag and
 * resize tracking write surface positions directly, so anim_tick
 * yields the moment the user grabs the animated window.
 *
 * Move-only by design: the surface keeps its size, so the blit path
 * (stride contract) is untouched and tearing stays prevented by the
 * existing vblank-bound flip. */
#define SPRACH_ANIM_DUR 60   /* main-loop ticks.  The loop runs at
 * m4k_sleep(5) ~= 5 ms/tick, so 60 ticks ~= 300 ms glide: visible to
 * a human, yet short enough that probe click trains (which settle
 * for ~0.3 s after each click) stay deterministic.  The original 20
 * (~100 ms) was indistinguishable from a teleport -- the anim_probe
 * mid-flight pixel sample caught it (samples all 0 red px). */

static int sprach_dock_icon_cx(int entry)
{
    return DOCK_PAD + DOCK_ICON_PITCH * (entry + 1)
           + DOCK_ICON_SIZE / 2;
}

static int sprach_dock_icon_cy(void)
{
    return SCREEN_H - TASKBAR_H + (TASKBAR_H - DOCK_ICON_SIZE) / 2
           + DOCK_ICON_SIZE / 2;
}

static int sprach_dock_entry_for_win(struct sprach_ctx *ctx, int idx)
{
    int e = 0;
    int i;
    for (i = 0; i < SPRACH_WINDOW_COUNT; i++) {
        if (ctx->wins[i].slot < 0)
            continue;
        if (i == idx)
            return e;
        e++;
    }
    return -1;
}

static int sprach_dock_entry_for_term(struct sprach_ctx *ctx)
{
    int e = 0;
    int i;
    for (i = 0; i < SPRACH_WINDOW_COUNT; i++)
        if (ctx->wins[i].slot >= 0)
            e++;
    return e;   /* terminal icon sits right after the window icons */
}

static void sprach_anim_start(struct sprach_ctx *ctx, int win, int kind,
                              int to_x, int to_y);

/* The pool entry gliding `win` (-2 = the terminal), or NULL. */
static struct sprach_anim *sprach_anim_find(struct sprach_ctx *ctx, int win)
{
    int a;
    for (a = 0; a < SPRACH_ANIM_MAX; a++)
        if (ctx->anims[a].win == win)
            return &ctx->anims[a];
    return 0;
}

int sprach_anim_active(struct sprach_ctx *ctx, int win)
{
    return sprach_anim_find(ctx, win) != 0;
}

/* Finish one glide NOW.  A half-hidden window hides immediately; a
 * half-shown one is simply left where it is (the next composite snaps
 * it back to the model position). */
static void sprach_anim_cancel_win(struct sprach_ctx *ctx, int win)
{
    struct sprach_anim *an = sprach_anim_find(ctx, win);
    int slot;
    if (!an)
        return;
    slot = (an->win == -2) ? ctx->term_slot : ctx->wins[an->win].slot;
    if (slot >= 0 && slot < COPLAND_MAX_SURFACES && an->fade)
        ctx->shm->surfaces[slot].opacity = 0u;
    if (an->kind == 1 && slot >= 0 && slot < COPLAND_MAX_SURFACES)
        ctx->shm->surfaces[slot].flags &= ~COPLAND_SURF_VISIBLE;
    /* A cancelled hide still knows where the terminal lived, and the
     * restore glide needs that; only a cancelled show consumes it. */
    if (an->win == -2 && an->kind == 2)
        ctx->term_home_valid = 0;
    an->win = -1;
    ctx->shm->dirty = 1;
    ser_puts("[SPRACH] ANIM CANCEL\n");
}

static void sprach_anim_start_delayed(struct sprach_ctx *ctx, int win,
                                      int kind, int to_x, int to_y,
                                      uint32_t delay)
{
    struct sprach_anim *an;
    int slot, a, free = -1;
    slot = (win == -2) ? ctx->term_slot : ctx->wins[win].slot;
    if (slot < 0 || slot >= COPLAND_MAX_SURFACES)
        return;
    /* Re-aim an in-flight glide of the same surface. */
    if (sprach_anim_find(ctx, win))
        sprach_anim_cancel_win(ctx, win);
    /* nothing to glide (already at the target) */
    if (ctx->shm->surfaces[slot].x == to_x &&
        ctx->shm->surfaces[slot].y == to_y)
        return;
    if (win == -2 && kind == 1) {
        /* remember where the terminal lived: its surface IS its
         * only position store, and the glide overwrites it */
        ctx->term_home_x = ctx->shm->surfaces[slot].x;
        ctx->term_home_y = ctx->shm->surfaces[slot].y;
        ctx->term_home_valid = 1;
    }
    for (a = 0; a < SPRACH_ANIM_MAX; a++)
        if (ctx->anims[a].win == -1) {
            free = a;
            break;
        }
    if (free < 0) {
        /* Every slot is busy.  Apply the destination at once rather
         * than strand this surface at its start position -- a
         * minimize that never hid would leave a ghost on the Dock. */
        if (kind == 1)
            ctx->shm->surfaces[slot].flags &= ~COPLAND_SURF_VISIBLE;
        else {
            ctx->shm->surfaces[slot].x = to_x;
            ctx->shm->surfaces[slot].y = to_y;
        }
        ctx->shm->dirty = 1;
        return;
    }
    an = &ctx->anims[free];
    an->win = win;
    an->kind = kind;
    an->start = ctx->tick + delay;
    an->from_x = ctx->shm->surfaces[slot].x;
    an->from_y = ctx->shm->surfaces[slot].y;
    an->to_x = to_x;
    an->to_y = to_y;
    /* Show springs in (out_back), hide accelerates away (in_quad).
     * A show also fades the surface in; 0 is the legacy "opaque"
     * sentinel, so the fade ends by restoring 0. */
    an->ease = (kind == 2) ? UA_EASE_OUT_BACK : UA_EASE_IN_QUAD;
    an->fade = (kind == 2) ? 1 : 0;
    if (an->fade)
        ctx->shm->surfaces[slot].opacity = 1u;
    ctx->shm->dirty = 1;
    ser_puts(kind == 1 ? "[SPRACH] ANIM MIN " : "[SPRACH] ANIM SHOW ");
    if (win == -2)
        ser_puts("TERM\n");
    else {
        print_u32((uint32_t)win);
        ser_puts("\n");
    }
}

static void sprach_anim_start(struct sprach_ctx *ctx, int win, int kind,
                              int to_x, int to_y)
{
    sprach_anim_start_delayed(ctx, win, kind, to_x, to_y, 0);
}

/* Glide a window in from its Dock icon to its model position.  The
 * initial open and a restore share this path, so a window never just
 * pops into existence; `delay` staggers a batch (the boot windows). */
void sprach_anim_fly_in(struct sprach_ctx *ctx, int idx, uint32_t delay)
{
    struct sprach_window *w = &ctx->wins[idx];
    int entry = sprach_dock_entry_for_win(ctx, idx);
    if (w->slot < 0 || entry < 0)
        return;
    ctx->shm->surfaces[w->slot].x = sprach_dock_icon_cx(entry) - w->w / 2;
    ctx->shm->surfaces[w->slot].y = sprach_dock_icon_cy() - w->h / 2;
    sprach_anim_start_delayed(ctx, idx, 2, w->x, w->y, delay);
}

/* Restore glide for a demo window: Dock icon -> model position. */
static void sprach_anim_restore_win(struct sprach_ctx *ctx, int i)
{
    sprach_anim_fly_in(ctx, i, 0);
}

/* Restore glide for the terminal: Dock icon -> recorded home (where it
 * lived before minimize).  Without a recorded home (Super+D bulk hide)
 * the surface never moved, so the no-op check in start skips. */
static void sprach_anim_restore_term(struct sprach_ctx *ctx)
{
    struct copland_surface *ts;
    int entry, hx, hy;
    if (ctx->term_slot < 0)
        return;
    ts = &ctx->shm->surfaces[ctx->term_slot];
    hx = ts->x;
    hy = ts->y;
    if (ctx->term_home_valid && !sprach_anim_active(ctx, -2)) {
        hx = ctx->term_home_x;
        hy = ctx->term_home_y;
    }
    entry = sprach_dock_entry_for_term(ctx);
    ts->x = sprach_dock_icon_cx(entry) - ts->w / 2;
    ts->y = sprach_dock_icon_cy() - ts->h / 2;
    sprach_anim_start(ctx, -2, 2, hx, hy);
}

/* Advance every glide one frame.  Called once per main-loop tick. */
void sprach_anim_tick(struct sprach_ctx *ctx)
{
    int a;
    for (a = 0; a < SPRACH_ANIM_MAX; a++) {
        struct sprach_anim *an = &ctx->anims[a];
        struct copland_surface *s;
        uint32_t k, d, e;
        int slot, nx, ny;
        if (an->win == -1)
            continue;
        if (ctx->tick < an->start)
            continue;   /* staggered: not due yet */
        slot = (an->win == -2) ? ctx->term_slot
                               : ctx->wins[an->win].slot;
        if (slot < 0 || slot >= COPLAND_MAX_SURFACES ||
            !ctx->shm->surfaces[slot].in_use) {
            an->win = -1;   /* surface vanished mid-flight */
            continue;
        }
        /* The user grabbed the animated window: the drag/resize
         * tracking that runs in sprach_handle_mouse owns the geometry
         * from here on -- stop animating before the two writers
         * fight. */
        if ((an->win >= 0 &&
             (ctx->drag_win == an->win ||
              ctx->resize_win == an->win)) ||
            (an->win == -2 && ctx->term_drag)) {
            sprach_anim_cancel_win(ctx, an->win);
            continue;
        }
        s = &ctx->shm->surfaces[slot];
        d = SPRACH_ANIM_DUR;
        k = ctx->tick - an->start;
        if (k >= d) {
            /* final frame: arrive, then finish */
            if (an->kind == 1)
                s->flags &= ~COPLAND_SURF_VISIBLE;
            else {
                s->x = an->to_x;
                s->y = an->to_y;
            }
            if (an->fade)
                s->opacity = 0u;    /* restore legacy opaque sentinel */
            /* A completed terminal show consumes the recorded home;
             * a hide keeps it, because the surface itself now sits
             * at the Dock. */
            if (an->win == -2 && an->kind == 2)
                ctx->term_home_valid = 0;
            an->win = -1;
            ctx->shm->dirty = 1;
            ser_puts("[SPRACH] ANIM END\n");
            continue;
        }
        /* Easing is caller-selectable (ui_motion.h): show springs in,
         * hide accelerates away, and a show simultaneously fades the
         * surface from ~transparent to fully opaque. */
        {
            int ev = ua_ease(an->ease, (int)((k * 256u) / d));
            if (ev < 0) ev = 0;
            e = (uint32_t)ev;
        }
        nx = an->from_x + ((an->to_x - an->from_x) * (int)e) / 256;
        ny = an->from_y + ((an->to_y - an->from_y) * (int)e) / 256;
        s->x = nx;
        s->y = ny;
        if (an->fade) {
            int op = 1 + (254 * (int)e) / 256;
            if (op > 255) op = 255;
            if (op < 1) op = 1;
            s->opacity = (uint32_t)op;
        }
        ctx->shm->dirty = 1;
    }
}

/* ── Unified window actions ──
 * One code path per action, shared by the title-bar buttons AND the
 * right-click window menu (rmenu mode 4).  Extracted verbatim from
 * the button handlers so the two entry points can never drift apart
 * (that drift — close/min/max behaving differently depending on how
 * you reach them — was the reason this framework exists). */

void sprach_win_close(struct sprach_ctx *ctx, int i)
{
    struct sprach_window *w = &ctx->wins[i];
    if (w->slot < 0)
        return;
    /* Drop interaction state that still points at this window: an
     * in-flight glide must finish NOW (its slot is about to be
     * released), and a held drag/resize grip must not keep driving a
     * surface that no longer exists. */
    sprach_anim_cancel_win(ctx, i);
    if (ctx->drag_win == i)
        ctx->drag_win = -1;
    if (ctx->resize_win == i)
        ctx->resize_win = -1;
    w->btn_clicked = 1;
    w->click_tick = ctx->tick;
    ctx->shm->surfaces[w->slot].in_use = 0;
    if (ctx->shm->surface_count > 0)
        ctx->shm->surface_count--;
    ctx->shm->dirty = 1;
    w->slot = -1;
    ser_puts("[SPRACH] CLOSE ");
    print_u32((uint32_t)i);
    ser_puts("\n");
    if (ctx->active == i)
        sprach_focus_fallback(ctx);
}

/* Move a window to the next virtual desktop (see the terminal
 * equivalent above).  w->desktop is the only thing that changes, so
 * the geometry the user arranged on each desktop survives the trip. */
static void sprach_win_move_desktop(struct sprach_ctx *ctx, int i)
{
    struct sprach_window *w = &ctx->wins[i];
    if (w->slot < 0)
        return;
    w->desktop = (w->desktop + 1) % SPRACH_DESKTOPS;
    if (w->desktop == ctx->desktop_idx && !w->hidden)
        ctx->shm->surfaces[w->slot].flags |= COPLAND_SURF_VISIBLE;
    else
        ctx->shm->surfaces[w->slot].flags &= ~COPLAND_SURF_VISIBLE;
    if (ctx->active == i)
        sprach_focus_fallback(ctx);
    ctx->last_tbar_active = -999;
    ctx->shm->dirty = 1;
    ser_puts("[SPRACH] MOVE DESKTOP ");
    print_u32((uint32_t)i);
    ser_puts(" -> ");
    print_u32((uint32_t)(w->desktop + 1));
    ser_puts("\n");
}

void sprach_win_minimize(struct sprach_ctx *ctx, int i)
{
    struct sprach_window *w = &ctx->wins[i];
    if (w->slot < 0)
        return;
    w->btn_clicked = 2;
    w->click_tick = ctx->tick;
    w->hidden = 1;
    {
        /* Motion interpolation: keep the surface VISIBLE while it
         * glides into its dock icon (the model is already hidden, so
         * hit-tests ignore it); the final anim frame hides it.  A
         * running drag must never leave a half-animated window:
         * sprach_anim_start cancels any in-flight glide first, and a
         * glide whose window the user grabs self-cancels. */
        int entry = sprach_dock_entry_for_win(ctx, i);
        if (entry >= 0) {
            sprach_anim_start(ctx, i, 1,
                              sprach_dock_icon_cx(entry) - w->w / 2,
                              sprach_dock_icon_cy() - w->h / 2);
        } else {
            ctx->shm->surfaces[w->slot].flags &=
                ~COPLAND_SURF_VISIBLE;
        }
    }
    ctx->shm->dirty = 1;
    ser_puts("[SPRACH] MIN ");
    print_u32((uint32_t)i);
    ser_puts("\n");
    /* Focus-policy fix (2026-09-19): minimizing the ACTIVE window
     * must hand the focus to the next visible window — same rule as
     * CLOSE, which already did this. */
    if (ctx->active == i)
        sprach_focus_fallback(ctx);
}

void sprach_win_toggle_max(struct sprach_ctx *ctx, int i)
{
    struct sprach_window *w = &ctx->wins[i];
    if (w->slot < 0)
        return;
    w->btn_clicked = 3;
    w->click_tick = ctx->tick;
    if (w->maximized) {
        /* If the user resized beyond the static 256×192 backing
         * store, keep painting in the full-screen buffer (restore
         * must never point w->buf at a smaller array than
         * w->w * w->h needs). */
        w->buf = (w->normal_w <= SPRACH_WIN_W &&
                  w->normal_h <= SPRACH_WIN_H)
                     ? sprach_bufs[i]
                     : maximize_bufs[i];
        w->w = w->normal_w;
        w->h = w->normal_h;
        w->x = w->normal_x;
        w->y = w->normal_y;
        w->maximized = 0;
        ser_puts("[SPRACH] RESTORE ");
        print_u32((uint32_t)i);
        ser_puts("\n");
    } else {
        w->normal_x = w->x;
        w->normal_y = w->y;
        w->normal_w = w->w;
        w->normal_h = w->h;
        w->buf = maximize_bufs[i];
        w->w = SCREEN_W;
        w->h = WORK_AREA_H;
        w->x = 0;
        w->y = WORK_AREA_Y;
        w->maximized = 1;
        ser_puts("[SPRACH] MAX ");
        print_u32((uint32_t)i);
        ser_puts("\n");
    }
    /* Keep the surface in sync: Copland blits from buffer_ptr with
     * the surface geometry.  Paint into the (possibly brand-new)
     * buffer NOW so a composite can never read unpainted memory. */
    ctx->shm->surfaces[w->slot].buffer_ptr =
        (uint32_t)(uintptr_t)w->buf;
    ctx->shm->surfaces[w->slot].x = w->x;
    ctx->shm->surfaces[w->slot].y = w->y;
    ctx->shm->surfaces[w->slot].w = w->w;
    ctx->shm->surfaces[w->slot].h = w->h;
    sprach_paint_window(ctx, w);
    ctx->shm->dirty = 1;
}

/* Terminal-window equivalents (the terminal is a Copland-surface
 * client, not a ctx->wins entry — hence separate helpers, but the
 * SAME unified action semantics as sprach windows). */

void sprach_term_close(struct sprach_ctx *ctx)
{
    if (ctx->term_slot < 0)
        return;
    ser_puts("[SPRACH] TERMINAL CLOSE\n");
    ctx->shm->surfaces[ctx->term_slot].in_use = 0;
    if (ctx->shm->surface_count > 0)
        ctx->shm->surface_count--;
    ctx->shm->dirty = 1;
    if (ctx->term_pid > 0)
        m4k_kill(ctx->term_pid, 2 /* SIGKILL */);
    ctx->term_slot = -1;
    ctx->term_buf = 0;
    ctx->term_pid = -1;
    sprach_focus_fallback(ctx);
}

/* Move the terminal to the next virtual desktop.  Only the desktop
 * tag changes; the visibility rule is re-applied so the window leaves
 * the screen when it moves away from the current desktop (and comes
 * back when that desktop is entered again). */
static void sprach_term_move_desktop(struct sprach_ctx *ctx)
{
    if (ctx->term_slot < 0)
        return;
    ctx->term_desktop = (ctx->term_desktop + 1) % SPRACH_DESKTOPS;
    if (ctx->term_desktop == ctx->desktop_idx && !ctx->term_hidden)
        ctx->shm->surfaces[ctx->term_slot].flags |= COPLAND_SURF_VISIBLE;
    else
        ctx->shm->surfaces[ctx->term_slot].flags &= ~COPLAND_SURF_VISIBLE;
    if (ctx->active < 0)
        sprach_focus_fallback(ctx);
    ctx->last_tbar_active = -999;
    ctx->shm->dirty = 1;
    ser_puts("[SPRACH] TERMINAL MOVE DESKTOP -> ");
    print_u32((uint32_t)(ctx->term_desktop + 1));
    ser_puts("\n");
}

void sprach_term_minimize(struct sprach_ctx *ctx)
{
    if (ctx->term_slot < 0)
        return;
    ser_puts("[SPRACH] TERMINAL MIN\n");
    ctx->term_hidden = 1;
    {
        int entry = sprach_dock_entry_for_term(ctx);
        if (entry >= 0) {
            struct copland_surface *ts =
                &ctx->shm->surfaces[ctx->term_slot];
            sprach_anim_start(ctx, -2, 1,
                              sprach_dock_icon_cx(entry) - ts->w / 2,
                              sprach_dock_icon_cy() - ts->h / 2);
        } else {
            ctx->shm->surfaces[ctx->term_slot].flags &=
                ~COPLAND_SURF_VISIBLE;
        }
    }
    ctx->shm->dirty = 1;
    if (ctx->active < 0)
        sprach_focus_fallback(ctx);
}

void sprach_term_toggle_max(struct sprach_ctx *ctx)
{
    if (ctx->term_slot < 0)
        return;
    struct copland_surface *ts = &ctx->shm->surfaces[ctx->term_slot];
    if (ctx->term_maximized) {
        ts->x = ctx->term_normal_x;
        ts->y = ctx->term_normal_y;
        ts->w = ctx->term_normal_w;
        ts->h = ctx->term_normal_h;
        ctx->term_maximized = 0;
        ser_puts("[SPRACH] TERMINAL RESTORE\n");
    } else {
        ctx->term_normal_x = ts->x;
        ctx->term_normal_y = ts->y;
        ctx->term_normal_w = ts->w;
        ctx->term_normal_h = ts->h;
        ts->x = 0;
        ts->y = WORK_AREA_Y;
        ts->w = SCREEN_W;
        ts->h = WORK_AREA_H;
        ctx->term_maximized = 1;
        ser_puts("[SPRACH] TERMINAL MAX\n");
    }
    ctx->shm->dirty = 1;
}

/* ── Conditional context menu (right-click) ──
 *
 * Menus depending on WHERE the right-click landed:
 *   - on a desktop icon cell  → "Open" / "Properties" (mode 2)
 *   - on the bare wallpaper   → "New Terminal" / "Change Wallpaper" /
 *                               "Launchpad"          (mode 1)
 *   - on a window title bar   → "Minimize" / "Maximize|Restore" /
 *                               "Close"              (mode 4)
 * Modes 1-3 are painted as an overlay at the END of
 * sprach_desktop_paint(), so any desktop repaint refreshes them, and
 * hitting an item re-enters the normal sprach_handle_click path.
 * Mode 4 lives on the dedicated wmenu_slot surface so it floats
 * ABOVE the very window it acts on. */

static void sprach_draw_rmenu(struct sprach_ctx *ctx);


static const char *const rmenu_desktop_labels[3] = {
    "New Terminal", "Change Wallpaper", "Launchpad",
};
static const char *const rmenu_icon_labels[2] = {
    "Open", "Properties",
};
/* mode 3 = wallpaper theme submenu: one item per gui_wallpapers[]
 * entry (indices must stay in sync with libgui.c). */
static const char *const rmenu_theme_labels[6] = {
    "Classic Blue", "Ocean", "Twilight",
    "Graphite", "Desert", "Forest",
};
/* mode 4 = window title-bar menu (sprach windows and the terminal
 * alike).  Item 1's label is swapped to "Restore" at draw time when
 * the target window is already maximized. */
static const char *const rmenu_win_labels[4] = {
    "Minimize", "Maximize", "Close", "Move to Desktop",
};
static const char rmenu_win_restore[] = "Restore";

/* Floating menu surface for mode 4 (window menus): RMENU_W x
 * (3*RMENU_ITEM_H + 2*RMENU_PAD) backing store, sized for the
 * largest menu it ever shows. */
uint32_t *wmenu_buf;


int sprach_create_wmenu(struct sprach_ctx *ctx)
{
    if (ctx->wmenu_slot >= 0)
        return 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (!ctx->shm->surfaces[i].in_use) {
            struct copland_surface *s =
                &ctx->shm->surfaces[i];
            s->x = 0;
            s->y = MENUBAR_H;
            s->w = WMENU_W;
            s->h = WMENU_H;
            s->color = 0x00E8E8E8;
            s->flags = COPLAND_SURF_CHROME /* hidden at first */;
            s->dmg_w = 0;
            s->buffer_ptr = (uint32_t)(uintptr_t)wmenu_buf;
            s->radius = UA_R_MENU;
            s->opacity = UA_OP_MENU;
            s->blur = UA_BLUR_MENU;
            s->shadow = 4;
            s->in_use = 1;      /* publish LAST (same reason as
                                 * sprach_create_app_menu) */
            ctx->wmenu_slot = i;
            return 0;
        }
    }
    return -1;
}

/** Dismiss the dynamic taskbar switcher. */
void sprach_alt_close(struct sprach_ctx *ctx)
{
    if (!ctx->alt_open)
        return;
    ctx->alt_open = 0;
    ctx->alt_n = 0;
    /* Hide the dynamic Alt+Tab bottom pill bar (restores clean wallpaper). */
    sprach_draw_taskbar(ctx);
    ctx->shm->dirty = 1;
}

void sprach_alt_tick(struct sprach_ctx *ctx)
{
    if (!ctx->alt_open)
        return;
    /* Wall clock, not ctx->tick: the main loop spins thousands of
     * iterations per second while idle, so a tick-based deadline
     * expired before the first frame could even composite. */
    if (musr_sc_uptime() - ctx->alt_tick > 1600)
        sprach_alt_close(ctx);
}

/* Build the entry list: every registered client on any desktop, then
 * the terminal.  Returns the count; `slots[]` receives -1 for the
 * terminal and the compositor slot for everything else. */
int sprach_alt_entries(struct sprach_ctx *ctx, int *slots, int max)
{
    int n = 0;

    for (int i = 0; i < SPRACH_CLIENT_MAX && n < max; i++) {
        struct sprach_client *c = &ctx->clients[i];
        if (c->slot < 0)
            continue;
        slots[n] = c->slot;
        n++;
    }
    if (ctx->term_slot >= 0 && n < max) {
        slots[n] = -1;
        n++;
    }
    return n;
}

void sprach_alt_tab(struct sprach_ctx *ctx, int backward)
{
    int *slots = ctx->alt_slot;
    int n, cur = -1, next;

    /* Publish the snapshot before raising an entry so slot relocation
     * updates the same list used for drawing and hit testing. */
    n = sprach_alt_entries(ctx, slots, SP_PILL_LIMIT);
    ctx->alt_n = n;
    if (n == 0) {
        ser_puts("[SPRACH] Alt+Tab: no windows\n");
        return;
    }

    /* Which entry holds the focus right now?  focus_fg_slot is the
     * foreign surface the WM last focused; -1 means the terminal. */
    for (int i = 0; i < n; i++)
        if (slots[i] == focus_fg_slot) {
            cur = i;
            break;
        }

    next = (cur + (backward ? -1 : 1) + n * 2) % n;

    if (slots[next] == -1) {
        if (ctx->term_hidden) {
            ctx->term_hidden = 0;
            ctx->shm->surfaces[ctx->term_slot].flags |=
                COPLAND_SURF_VISIBLE;
        }
        if (ctx->term_desktop != ctx->desktop_idx)
            sprach_switch_desktop(ctx, ctx->term_desktop);
        ctx->active = -1;
        sprach_raise_surface(ctx, ctx->term_slot);
        focus_fg_slot = -1;
    } else {
        struct sprach_client *c = sprach_client_by_slot(ctx, slots[next]);
        if (c) {
            sprach_client_restore(ctx, c);
            ctx->active = -1;
            focus_fg_slot = c->slot;
        }
    }

    ctx->alt_open = 1;
    ctx->alt_tick = musr_sc_uptime();
    ctx->alt_sel = next;
    /* 2026-12-04 manuscript: Alt+Tab uses the expanding bottom pill bar
     * (replacing the deleted permanent Dock; hidden when no apps/fullscreen). */
    sprach_draw_taskbar(ctx);
    ctx->shm->dirty = 1;
    ser_puts("[SPRACH] Alt+Tab (bottom pill): entry ");
    print_u32((uint32_t)next);
    ser_puts("/");
    print_u32((uint32_t)n);
    ser_puts("\n");
}

/* Show/hide the floating window-menu surface.  Show positions it at
 * rmenu_x/rmenu_y (clamped inside the work area), raises it above
 * every client window and paints the items. */
void sprach_wmenu_toggle(struct sprach_ctx *ctx, int open)
{
    if (ctx->wmenu_slot < 0)
        return;
    if (open) {
        ctx->rmenu_hover = -1;
        ctx->rmenu_sel = -1;
        int h = WMENU_H;
        int x = ctx->rmenu_x, y = ctx->rmenu_y;
        if (x < 0)
            x = 0;
        if (x + WMENU_W > SCREEN_W)
            x = SCREEN_W - WMENU_W;
        if (y < MENUBAR_H)
            y = MENUBAR_H;
        if (y + h > SCREEN_H - TASKBAR_H)
            y = SCREEN_H - TASKBAR_H - h;
        struct copland_surface *s =
            &ctx->shm->surfaces[ctx->wmenu_slot];
        s->x = x;
        s->y = y;
        s->flags |= COPLAND_SURF_VISIBLE;
        sprach_raise_surface(ctx, ctx->wmenu_slot);
        sprach_draw_wmenu(ctx);
        ctx->shm->dirty = 1;
    } else {
        ctx->shm->surfaces[ctx->wmenu_slot].flags &=
            ~COPLAND_SURF_VISIBLE;
        ctx->shm->dirty = 1;
    }
}

/* Paint the mode-4 menu into the floating surface buffer.  Same
 * visual language as the desktop overlay menu (panel, hover
 * highlight, dark labels) so all right-click menus look native. */
void sprach_draw_wmenu(struct sprach_ctx *ctx)
{
    if (ctx->wmenu_slot < 0 || ctx->rmenu_mode != 4)
        return;
    struct copland_surface *s = &ctx->shm->surfaces[ctx->wmenu_slot];
    sp_aqua_draw_menu_bg(wmenu_buf, WMENU_W, WMENU_H);
    int maximized = ctx->rmenu_is_term ? ctx->term_maximized
        : (ctx->rmenu_win >= 0 && ctx->rmenu_win < SPRACH_WINDOW_COUNT
               ? ctx->wins[ctx->rmenu_win].maximized : 0);
    for (int i = 0; i < 4; i++) {
        int iy = RMENU_PAD + i * RMENU_ITEM_H;
        int hov = (ctx->mouse_y >= (int)s->y + iy &&
                   ctx->mouse_y < (int)s->y + iy + RMENU_ITEM_H &&
                   ctx->mouse_x >= (int)s->x &&
                   ctx->mouse_x < (int)s->x + WMENU_W);
        if (hov)
            sp_aqua_draw_menu_sel(wmenu_buf, WMENU_W, WMENU_H,
                                  3, iy, WMENU_W - 6, RMENU_ITEM_H - 1);
        if (i == ctx->rmenu_sel)
            sp_frame(wmenu_buf, WMENU_W, WMENU_H, 2, iy,
                     WMENU_W - 4, RMENU_ITEM_H, UA_AQUA_BOT);
        const char *lbl = (i == 1 && maximized)
            ? rmenu_win_restore : rmenu_win_labels[i];
        sp_draw_str(wmenu_buf, WMENU_W, WMENU_H,
                    10, iy + (RMENU_ITEM_H - 8) / 2,
                    lbl, hov ? UA_LABEL_ON_BLUE : UA_LABEL);
    }
    s->dmg_x = 0;
    s->dmg_y = 0;
    s->dmg_w = WMENU_W;
    s->dmg_h = WMENU_H;
    ctx->shm->dirty = 1;
}

/* Floating local New Bypass action ring (7.jpg, mode 5) geometry */
#define BYPASS_RING_W      184
#define BYPASS_RING_H      136
#define BYPASS_TILE_W       82
#define BYPASS_TILE_H       44
#define BYPASS_TILE_GAP      6

static void sp_bypass_ring_rect(struct sprach_ctx *ctx, int *rx, int *ry)
{
    int x = ctx->rmenu_x - BYPASS_RING_W / 2;
    int y = (ctx->rmenu_y - MENUBAR_H) - BYPASS_RING_H / 2;
    if (x < 4) x = 4;
    if (x + BYPASS_RING_W > SCREEN_W - 4)
        x = SCREEN_W - 4 - BYPASS_RING_W;
    if (y < 4) y = 4;
    if (y + BYPASS_RING_H > WORK_AREA_H - 4)
        y = WORK_AREA_H - 4 - BYPASS_RING_H;
    *rx = x;
    *ry = y;
}

static void sp_bypass_append_todo(const char *label)
{
    char buf[1800];
    int len = 0;
    int fd = musr_sc_open("/etc/todo.db", O_RDONLY);
    if (fd >= 0) {
        int n = musr_sc_read(fd, buf, (int)sizeof(buf) - 64);
        musr_sc_close(fd);
        if (n > 0) len = n;
    }
    if (len > 0 && buf[len - 1] != '\n' && len < (int)sizeof(buf) - 48)
        buf[len++] = '\n';
    const char *pre = "[ ] ";
    while (*pre && len < (int)sizeof(buf) - 4)
        buf[len++] = *pre++;
    while (label && *label && len < (int)sizeof(buf) - 2)
        buf[len++] = *label++;
    buf[len++] = '\n';

    (void)musr_sc_unlink("/etc/todo.db");
    fd = musr_sc_open("/etc/todo.db", 0x102); /* O_CREAT | O_WRONLY (no O_TRUNC on YAFS) */
    if (fd < 0)
        fd = musr_sc_open("/etc/todo.db", 0x01);
    if (fd >= 0) {
        (void)musr_sc_write(fd, buf, len);
        musr_sc_close(fd);
    }
}

/* Paint the open context menu into the desktop overlay buffer. */
static void sprach_draw_rmenu(struct sprach_ctx *ctx)
{
    if (!ctx->rmenu_mode || ctx->rmenu_mode == 4 || desk_slot < 0)
        return;   /* closed, or mode 4 lives on the floating surface */

    /* Mode 5: Global New Bypass floating local action ring on desktop icon (7.jpg) */
    if (ctx->rmenu_mode == 5) {
        static const char *const bp_lbl[4] = {
            "Terminal", "Archive", "Add Todo", "Info"
        };
        static const int bp_sf[4] = {
            SF_DESKTOP, SF_SHARE, SF_CHECKMARK, SF_DOCUMENT
        };
        int rx, ry;
        sp_bypass_ring_rect(ctx, &rx, &ry);
        int rad = (ctx->ap_radius >= 6 && ctx->ap_radius <= 14)
                      ? ctx->ap_radius : 12;
        uint32_t rim = ctx->ap_active_border ? ctx->ap_active_border : 0x005AC8FAu;
        const char *iname = (ctx->rmenu_sel_icon >= 0 &&
                             ctx->rmenu_sel_icon < DESK_ICON_MAX)
                                ? desk_items[ctx->rmenu_sel_icon].label
                                : "Item";

        ua_fill_round_a(desk_buf, SCREEN_W, WORK_AREA_H,
                        rx + 3, ry + 4, BYPASS_RING_W, BYPASS_RING_H,
                        rad, 0x00000000u, 110);
        ua_fill_round_grad(desk_buf, SCREEN_W, WORK_AREA_H,
                           rx, ry, BYPASS_RING_W, BYPASS_RING_H, rad,
                           0x00243144u, 0x00141C28u, rim, 72);
        sf_draw(desk_buf, SCREEN_W, WORK_AREA_H, rx + 10, ry + 8,
                SF_SHARE, 0x005AC8FAu);
        {
            char hdr[28];
            int k = 0;
            const char *p = "Bypass: ";
            while (*p && k < 26) hdr[k++] = *p++;
            while (*iname && k < 26) hdr[k++] = *iname++;
            hdr[k] = '\0';
            sp_draw_str_bold(desk_buf, SCREEN_W, WORK_AREA_H,
                             rx + 28, ry + 11, hdr, 0x00F4F8FCu);
        }
        ua_hline(desk_buf, SCREEN_W, WORK_AREA_H,
                 rx + 8, ry + 26, BYPASS_RING_W - 16, 0x003E5066u);

        int mx = ctx->mouse_x;
        int my = ctx->mouse_y - MENUBAR_H;
        for (int t = 0; t < 4; t++) {
            int col = t % 2, row = t / 2;
            int tx = rx + 7 + col * (BYPASS_TILE_W + BYPASS_TILE_GAP);
            int ty = ry + 32 + row * (BYPASS_TILE_H + BYPASS_TILE_GAP);
            int hov = (mx >= tx && mx < tx + BYPASS_TILE_W &&
                       my >= ty && my < ty + BYPASS_TILE_H) ||
                      (t == ctx->rmenu_sel);
            ua_fill_round_grad(desk_buf, SCREEN_W, WORK_AREA_H,
                               tx, ty, BYPASS_TILE_W, BYPASS_TILE_H, 8,
                               hov ? 0x003E7EC8u : 0x002B3A4Eu,
                               hov ? 0x0024589Au : 0x001E2938u,
                               hov ? 0x007EC8FAu : 0x004A5E76u, 60);
            sf_draw(desk_buf, SCREEN_W, WORK_AREA_H,
                    tx + (BYPASS_TILE_W - 12) / 2, ty + 8,
                    bp_sf[t], hov ? 0x00FFFFFFu : 0x009AD4FAu);
            int nl = 0;
            while (bp_lbl[t][nl]) nl++;
            sp_draw_str(desk_buf, SCREEN_W, WORK_AREA_H,
                        tx + (BYPASS_TILE_W - nl * 6) / 2, ty + 27,
                        bp_lbl[t], 0x00FFFFFFu);
        }
        ctx->shm->surfaces[desk_slot].dmg_x = 0;
        ctx->shm->surfaces[desk_slot].dmg_y = WORK_AREA_Y;
        ctx->shm->surfaces[desk_slot].dmg_w = SCREEN_W;
        ctx->shm->surfaces[desk_slot].dmg_h = WORK_AREA_H;
        ctx->shm->dirty = 1;
        return;
    }

    const char *const *labels = ctx->rmenu_mode == 2
        ? rmenu_icon_labels
        : (ctx->rmenu_mode == 3 ? rmenu_theme_labels
                                : rmenu_desktop_labels);
    int cur = (ctx->rmenu_mode == 3) ? gui_wallpaper_get_theme() : -1;
    int n = ctx->rmenu_items;
    int h = n * RMENU_ITEM_H + RMENU_PAD * 2;
    int w = RMENU_ITEM_W;
    /* work-area-local coords: desk_buf covers y >= MENUBAR_H only */
    int x = ctx->rmenu_x;
    int y = ctx->rmenu_y - MENUBAR_H;
    if (x < 0)
        x = 0;
    if (x + w > SCREEN_W)
        x = SCREEN_W - w;
    if (y < 0)
        y = 0;
    if (y + h > WORK_AREA_H)
        y = WORK_AREA_H - h;
    /* panel */
    sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x, y, w, h, 0x00E8E8EC);
    sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x, y, w, 1, 0x00FFFFFF);
    sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x, y, 1, h, 0x00FFFFFF);
    sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x + w - 1, y, 1, h,
            0x00909098);
    sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x, y + h - 1, w, 1,
            0x00909098);
    /* hover highlight + label */
    for (int i = 0; i < n; i++) {
        int iy = y + RMENU_PAD + i * RMENU_ITEM_H;
        if (ctx->mouse_y >= iy + MENUBAR_H &&
            ctx->mouse_y < iy + MENUBAR_H + RMENU_ITEM_H &&
            ctx->mouse_x >= x && ctx->mouse_x < x + w)
            sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x + 1, iy,
                    w - 2, RMENU_ITEM_H, 0x00347BC2);
        /* keyboard selection (Tab) paints a persistent outline so
         * hover and kbd selection stay visually distinguishable */
        if (i == ctx->rmenu_sel) {
            sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x + 1, iy,
                    w - 2, 1, 0x001A5276);
            sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x + 1,
                    iy + RMENU_ITEM_H - 1, w - 2, 1, 0x001A5276);
            sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x + 1, iy, 1,
                    RMENU_ITEM_H, 0x001A5276);
            sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x + w - 2, iy,
                    1, RMENU_ITEM_H, 0x001A5276);
        }
        /* theme submenu: prefix the active theme with a marker so
         * the current selection is visible at a glance */
        if (i == cur)
            sp_draw_str(desk_buf, SCREEN_W, WORK_AREA_H,
                        x + 3, iy + (RMENU_ITEM_H - 8) / 2,
                        "*", 0x00347BC2);
        sp_draw_str(desk_buf, SCREEN_W, WORK_AREA_H,
                    x + 10, iy + (RMENU_ITEM_H - 8) / 2,
                    labels[i], 0x001A1A1A);
    }
    ctx->shm->surfaces[desk_slot].dmg_x = 0;
    ctx->shm->surfaces[desk_slot].dmg_y = WORK_AREA_Y;
    ctx->shm->surfaces[desk_slot].dmg_w = SCREEN_W;
    ctx->shm->surfaces[desk_slot].dmg_h = WORK_AREA_H;
    ctx->shm->dirty = 1;
}

/* Keyboard navigation for the open context menu (all modes).
 *   - 0x06 (kernel-translated Shift+Tab chord): cycle the kbd
 *     selection backward with wrap-around
 *   - Tab ('\t'): cycle forward with wrap-around
 *   - Enter ('\n'): activate ctx->rmenu_sel through the SAME
 *     mouse-position-based action path a click takes (the cursor
 *     is parked on the item centre for the duration of the call,
 *     then restored — the action helpers read ctx->mouse_x/y)
 *   - Esc (0x1B): close the menu (modes 1-3 too — Esc used to be
 *     mode-4-only by accident)
 * Returns 1 if the key was consumed.  Arrows never arrive
 * (scancodes without ASCII are dropped by the keymap). */
static void sprach_desktop_launch(struct sprach_ctx *ctx, int a);

int sprach_rmenu_key_nav(struct sprach_ctx *ctx, char ch)
{
    if (!ctx->rmenu_mode)
        return ch == 0x06;   /* orphan chord: swallow, never leak */
    int n = ctx->rmenu_items;
    if (n <= 0)
        return 0;
    if (ch == 0x06 || ch == '\t') {
        int sel = ctx->rmenu_sel;
        if (ch == '\t')
            sel = (sel + 1) % n;
        else
            sel = sel <= 0 ? n - 1 : sel - 1;
        ctx->rmenu_sel = sel;
        if (ctx->rmenu_mode == 4)
            sprach_draw_wmenu(ctx);
        else
            sprach_desktop_paint(ctx);
        ser_puts("[SPRACH] rmenu ksel ");
        ser_putc('0' + (char)sel);
        ser_puts("\n");
        return 1;
    }
    if (ch == '\n') {
        int item = ctx->rmenu_sel;
        if (item < 0 || item >= n)
            return 1;   /* Enter without a selection: swallow */
        /* Park the cursor on the item centre so the shared
         * mouse-geometry action path picks exactly this item. */
        int omx = ctx->mouse_x, omy = ctx->mouse_y;
        if (ctx->rmenu_mode == 4 && ctx->wmenu_slot >= 0) {
            struct copland_surface *s =
                &ctx->shm->surfaces[ctx->wmenu_slot];
            ctx->mouse_x = (int)s->x + WMENU_W / 2;
            ctx->mouse_y = (int)s->y + RMENU_PAD
                           + item * RMENU_ITEM_H + RMENU_ITEM_H / 2;
        } else if (ctx->rmenu_mode == 5) {
            int rx, ry;
            sp_bypass_ring_rect(ctx, &rx, &ry);
            int col = item % 2, row = item / 2;
            ctx->mouse_x = rx + 7 + col * (BYPASS_TILE_W + BYPASS_TILE_GAP)
                           + BYPASS_TILE_W / 2;
            ctx->mouse_y = MENUBAR_H + ry + 32
                           + row * (BYPASS_TILE_H + BYPASS_TILE_GAP)
                           + BYPASS_TILE_H / 2;
        } else {
            int x = ctx->rmenu_x, y = ctx->rmenu_y - MENUBAR_H;
            int w = RMENU_ITEM_W;
            int h = n * RMENU_ITEM_H + RMENU_PAD * 2;
            if (x + w > SCREEN_W)
                x = SCREEN_W - w;
            if (y + h > WORK_AREA_H)
                y = WORK_AREA_H - h;
            if (x < 0)
                x = 0;
            if (y < 0)
                y = 0;
            ctx->mouse_x = x + w / 2;
            ctx->mouse_y = y + MENUBAR_H + RMENU_PAD
                           + item * RMENU_ITEM_H + RMENU_ITEM_H / 2;
        }
        ctx->rmenu_sel = -1;
        ser_puts("[SPRACH] rmenu kact ");
        ser_putc('0' + (char)item);
        ser_puts("\n");
        sprach_rmenu_activate(ctx);
        ctx->mouse_x = omx;
        ctx->mouse_y = omy;
        return 1;
    }
    if (ch == 0x1B) {
        ctx->rmenu_sel = -1;
        if (ctx->rmenu_mode == 4) {
            sprach_wmenu_toggle(ctx, 0);
            ctx->rmenu_mode = 0;
            ctx->rmenu_win = -1;
            ctx->rmenu_is_term = 0;
        } else {
            ctx->rmenu_mode = 0;
            ctx->rmenu_sel_icon = -1;
            sprach_desktop_paint(ctx);
        }
        ser_puts("[SPRACH] rmenu kbd close\n");
        return 1;
    }
    return 0;
}

/* Opening a context menu suspends any in-flight geometry
 * interaction (title-bar drag / corner resize / terminal drag).
 * The button that started the interaction is typically still held
 * (L+R chord), and the drag/resize tracking blocks run AFTER the
 * event loop in sprach_handle_mouse — without this, the very
 * frame that opens the menu would also apply one more geometry
 * update underneath it, so the geometry the menu was opened
 * against silently changes.  The interaction is gone for good,
 * not paused: the next left press is consumed by the menu itself,
 * so there is no "resume" path to protect. */
static void sprach_rmenu_suspend_geometry(struct sprach_ctx *ctx)
{
	if (ctx->drag_win >= 0) {
		ctx->drag_win = -1;
		ser_puts("[SPRACH] DRAG SUSPEND (menu open)\n");
	}
	if (ctx->resize_win >= 0) {
		ctx->resize_win = -1;
		ser_puts("[SPRACH] RESIZE SUSPEND (menu open)\n");
	}
	if (ctx->term_drag) {
		ctx->term_drag = 0;
		ser_puts("[SPRACH] TERM DRAG SUSPEND (menu open)\n");
	}
}

/* ── #6 Real Screenshot Capture (M4K_SYS_FB_READ -> 24-bit BMP) ── */
static uint32_t sp_shot_seq = 1u;

static void sp_put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void sp_put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

void sprach_take_screenshot(struct sprach_ctx *ctx)
{
    static uint32_t row_argb[SCREEN_W];
    static uint8_t  row_bgr[SCREEN_W * 3];

    musr_sc_mkdir("/export");
    musr_sc_mkdir("/export/pictures");

    char path[64];
    uint32_t seq = sp_shot_seq++;
    musr_strncpy(path, "/export/pictures/shot_0000.bmp", sizeof(path) - 1);
    path[sizeof(path) - 1] = '\0';
    path[22] = (char)('0' + (seq / 1000u) % 10u);
    path[23] = (char)('0' + (seq / 100u) % 10u);
    path[24] = (char)('0' + (seq / 10u) % 10u);
    path[25] = (char)('0' + (seq % 10u));

    int fd = musr_sc_open(path, O_CREAT | O_WRONLY | O_TRUNC);
    if (fd < 0) {
        sprach_notify(ctx, "Screenshot failed", "Cannot open /export/pictures");
        return;
    }

    uint32_t row_bytes = (uint32_t)SCREEN_W * 3u;
    uint32_t img_bytes = row_bytes * (uint32_t)SCREEN_H;
    uint8_t hdr[54];
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B'; hdr[1] = 'M';
    sp_put_le32(hdr + 2, 54u + img_bytes);
    sp_put_le32(hdr + 10, 54u);
    sp_put_le32(hdr + 14, 40u);
    sp_put_le32(hdr + 18, (uint32_t)SCREEN_W);
    sp_put_le32(hdr + 22, (uint32_t)SCREEN_H);
    sp_put_le16(hdr + 26, 1u);
    sp_put_le16(hdr + 28, 24u);
    sp_put_le32(hdr + 34, img_bytes);
    (void)musr_sc_write(fd, hdr, sizeof(hdr));

    /* BMP rows are stored bottom-to-top */
    for (int y = SCREEN_H - 1; y >= 0; y--) {
        if (m4k_fb_read(0, y, SCREEN_W, 1, row_argb) < 0)
            memset(row_argb, 0, sizeof(row_argb));
        for (int x = 0; x < SCREEN_W; x++) {
            uint32_t px = row_argb[x];
            row_bgr[x * 3 + 0] = (uint8_t)(px & 0xFFu);
            row_bgr[x * 3 + 1] = (uint8_t)((px >> 8) & 0xFFu);
            row_bgr[x * 3 + 2] = (uint8_t)((px >> 16) & 0xFFu);
        }
        (void)musr_sc_write(fd, row_bgr, (int)row_bytes);
    }
    musr_sc_close(fd);

    int lfd = musr_sc_open("/export/pictures/latest.txt",
                           O_CREAT | O_WRONLY | O_TRUNC);
    if (lfd >= 0) {
        int pl = 0;
        while (path[pl]) pl++;
        (void)musr_sc_write(lfd, path, pl);
        (void)musr_sc_write(lfd, "\n", 1);
        musr_sc_close(lfd);
    }
    sprach_notify(ctx, "Screenshot Saved", path);
    ser_puts("[SPRACH] screenshot saved: ");
    ser_puts(path);
    ser_puts("\n");
}

/* ── #6 Developer "View Source" Hook (Ctrl+Shift+Right-Click -> Altr) ── */

void sprach_view_source_at(struct sprach_ctx *ctx, int mx, int my)
{
    const char *src_file = "usr/src/sprach/sprach.c";
    uint32_t src_line = 1u;

    /* Walk surfaces top-to-bottom to inspect the exact clicked window */
    for (int i = COPLAND_MAX_SURFACES - 1; i >= 0; i--) {
        struct copland_surface *sf = &ctx->shm->surfaces[i];
        if (!sf->in_use || !(sf->flags & COPLAND_SURF_VISIBLE))
            continue;
        if (sf->flags & COPLAND_SURF_CHROME)
            continue;
        if (mx >= sf->x && mx < sf->x + sf->w &&
            my >= sf->y && my < sf->y + sf->h) {
            if (sf->src_file[0]) {
                src_file = sf->src_file;
                src_line = sf->src_line ? sf->src_line : 1u;
            } else if (i == ctx->term_slot) {
                src_file = "usr/src/cmd/terminal.c";
                src_line = 1u;
            } else {
                struct sprach_client *c = sprach_client_by_slot(ctx, i);
                if (c && c->app >= 0 && c->app < sp_catalog_n) {
                    const char *bn = sp_catalog[c->app].path;
                    if (sp_name_is(bn + 5, "fm")) src_file = "usr/src/cmd/fm/main.c";
                    else if (sp_name_is(bn + 5, "altr")) src_file = "usr/src/cmd/altr/main.c";
                    else if (sp_name_is(bn + 5, "pref")) src_file = "usr/src/cmd/pref_gui/main.c";
                    else if (sp_name_is(bn + 5, "mpl4yer")) src_file = "usr/src/cmd/mpl4yer.c";
                    else if (sp_name_is(bn + 5, "autonomous")) src_file = "usr/src/cmd/autonomous_gui.c";
                    else if (sp_name_is(bn + 5, "saves")) src_file = "usr/src/cmd/saves_gui.c";
                    else if (sp_name_is(bn + 5, "stacks")) src_file = "usr/src/cmd/stacks_gui/main.c";
                    else if (sp_name_is(bn + 5, "office")) src_file = "usr/src/cmd/office_gui/main.c";
                    else if (sp_name_is(bn + 5, "turing")) src_file = "usr/src/cmd/turing_gui.c";
                    else if (sp_name_is(bn + 5, "diff_gui")) src_file = "usr/src/cmd/diff_gui.c";
                }
            }
            break;
        }
    }

    char spec[96];
    int o = 0;
    while (src_file[o] && o < 76) { spec[o] = src_file[o]; o++; }
    spec[o++] = ':';
    o = pop_dec(spec, o, 90, src_line);
    spec[o++] = '\n';
    spec[o] = '\0';

    musr_sc_mkdir("/tmp");
    int fd = musr_sc_open("/tmp/.m4_altr_open", O_CREAT | O_WRONLY | O_TRUNC);
    if (fd >= 0) {
        (void)musr_sc_write(fd, spec, o);
        musr_sc_close(fd);
    }
    sprach_notify(ctx, "View Source", src_file);
    ser_puts("[SPRACH] View Source -> Altr: ");
    ser_puts(spec);
    sprach_launch_app(ctx, 2); /* catalog 2 = /bin/altr */
}

/* Right-button press: dispatch to the menu matching the click
 * target, ONE unified entry: window title bar (mode 4) → desktop
 * icon cell (mode 2) → bare wallpaper (mode 1).  Falls through
 * silently outside the work area (menubar/dock keep their own
 * behaviour).  Title-bar targets are probed in the same top-most
 * first order as sprach_handle_click so right- and left-click
 * always agree on which window was hit. */
void sprach_handle_rclick(struct sprach_ctx *ctx)
{
    if (ctx->mouse_y < MENUBAR_H ||
        ctx->mouse_y >= SCREEN_H - TASKBAR_H)
        return;
    int prev_mode = ctx->rmenu_mode;
    int prev_icon = ctx->rmenu_sel_icon;
    /* An already-open menu gets re-targeted by the new right-click
     * (both overlay and floating variants close first). */
    if (ctx->rmenu_mode == 4)
        sprach_wmenu_toggle(ctx, 0);
    ctx->rmenu_mode = 0;
    ctx->rmenu_sel = -1;
    ctx->rmenu_sel_icon = -1;
    ctx->rmenu_win = -1;
    ctx->rmenu_is_term = 0;
    /* window title bar?  terminal first (it is typically raised
     * topmost), then sprach windows top-most first — mirroring
     * sprach_handle_click's hit-test order. */
    if (ctx->term_slot >= 0 && !ctx->term_hidden) {
        struct copland_surface *ts =
            &ctx->shm->surfaces[ctx->term_slot];
        if (ctx->mouse_x >= ts->x &&
            ctx->mouse_x < ts->x + ts->w &&
            ctx->mouse_y >= ts->y &&
            ctx->mouse_y < ts->y + TERM_TITLE_H) {
            ctx->rmenu_mode = 4;
            ctx->rmenu_items = 4;
            ctx->rmenu_is_term = 1;
            ctx->rmenu_x = ctx->mouse_x;
            ctx->rmenu_y = ctx->mouse_y;
            sprach_rmenu_suspend_geometry(ctx);
            sprach_wmenu_toggle(ctx, 1);
            ser_puts("[SPRACH] rmenu: term window menu\n");
            return;
        }
    }
    for (int i = SPRACH_WINDOW_COUNT - 1; i >= 0; i--) {
        struct sprach_window *w = &ctx->wins[i];
        if (w->slot < 0 || w->hidden)
            continue;
        int cw = w->maximized ? SCREEN_W : w->w;
        if (ctx->mouse_x >= w->x && ctx->mouse_x < w->x + cw &&
            ctx->mouse_y >= w->y &&
            ctx->mouse_y < w->y + SPRACH_TITLE_H) {
            ctx->rmenu_mode = 4;
            ctx->rmenu_items = 4;
            ctx->rmenu_win = i;
            ctx->rmenu_x = ctx->mouse_x;
            ctx->rmenu_y = ctx->mouse_y;
            sprach_rmenu_suspend_geometry(ctx);
            sprach_wmenu_toggle(ctx, 1);
            ser_puts("[SPRACH] rmenu: window menu\n");
            return;
        }
    }
    /* Right-click on a window CLIENT area (anything below the title
     * bar) opens nothing: the menu would be painted on the desktop
     * layer and hidden underneath the very window — and an open but
     * invisible menu would then swallow the next left click.  Right
     * buttons inside a client belong to the client, not the WM. */
    if (ctx->term_slot >= 0 && !ctx->term_hidden) {
        struct copland_surface *ts =
            &ctx->shm->surfaces[ctx->term_slot];
        if (ctx->mouse_x >= ts->x &&
            ctx->mouse_x < ts->x + ts->w &&
            ctx->mouse_y >= ts->y + TERM_TITLE_H &&
            ctx->mouse_y < ts->y + ts->h)
            return;
    }
    for (int i = SPRACH_WINDOW_COUNT - 1; i >= 0; i--) {
        struct sprach_window *w = &ctx->wins[i];
        if (w->slot < 0 || w->hidden)
            continue;
        int cw = w->maximized ? SCREEN_W : w->w;
        int ch = w->maximized ? WORK_AREA_H : w->h;
        if (ctx->mouse_x >= w->x && ctx->mouse_x < w->x + cw &&
            ctx->mouse_y >= w->y + SPRACH_TITLE_H &&
            ctx->mouse_y < w->y + ch)
            return;
    }
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (!ctx->shm->surfaces[i].in_use ||
            sprach_slot_is_ours(ctx, i))
            continue;
        struct copland_surface *fs = &ctx->shm->surfaces[i];
        if (fs->w < 50 || fs->h < 50)
            continue;   /* transient half-created surface */
        if (fs->flags & COPLAND_SURF_VISIBLE &&
            ctx->mouse_x >= (int)fs->x &&
            ctx->mouse_x < (int)fs->x + (int)fs->w &&
            ctx->mouse_y >= (int)fs->y &&
            ctx->mouse_y < (int)fs->y + (int)fs->h) {
            ser_puts("[SPRACH] rmenu: foreign window swallowed\n");
            return;
        }
    }
    /* icon cell? Double-right-click (or 2nd right-click on open icon menu)
     * opens the Global New Bypass local action ring (7.jpg, mode 5). */
    for (int a = 0; a < DESK_ICON_MAX; a++) {
        int cx = desk_items[a].x;
        int cy = MENUBAR_H + desk_items[a].y;
        if (ctx->mouse_x >= cx && ctx->mouse_x < cx + DESK_CELL_W &&
            ctx->mouse_y >= cy && ctx->mouse_y < cy + DESK_CELL_H) {
            uint32_t now_ms = musr_sc_uptime();
            int dbl_r = (last_rclick_icon == a &&
                         (now_ms - last_rclick_ms) <= 650u) ||
                        (prev_mode == 2 && prev_icon == a);
            last_rclick_ms = now_ms;
            last_rclick_icon = a;
            if (dbl_r) {
                ctx->rmenu_mode = 5;
                ctx->rmenu_items = 4;
                ctx->rmenu_sel_icon = a;
                ctx->rmenu_x = cx + DESK_CELL_W / 2;
                ctx->rmenu_y = cy + DESK_CELL_H / 2;
                sprach_rmenu_suspend_geometry(ctx);
                sprach_desktop_paint(ctx);
                ser_puts("[SPRACH] rmenu: New Bypass ring -> ");
                ser_puts(desk_items[a].label);
                ser_puts("\n");
                return;
            }
            ctx->rmenu_mode = 2;
            ctx->rmenu_items = 2;
            ctx->rmenu_sel_icon = a;
            ctx->rmenu_x = ctx->mouse_x;
            ctx->rmenu_y = ctx->mouse_y;
            sprach_rmenu_suspend_geometry(ctx);
            sprach_desktop_paint(ctx);   /* repaint incl. menu overlay */
            ser_puts("[SPRACH] rmenu: icon menu\n");
            return;
        }
    }
    /* bare wallpaper */
    ctx->rmenu_mode = 1;
    ctx->rmenu_items = 3;
    ctx->rmenu_x = ctx->mouse_x;
    ctx->rmenu_y = ctx->mouse_y;
    sprach_rmenu_suspend_geometry(ctx);
    sprach_desktop_paint(ctx);
    ser_puts("[SPRACH] rmenu: desktop menu\n");
}

/* Left-click while a context menu is open: run the hovered item or
 * close on any miss.  Returns 1 when the click was consumed. */
int sprach_rmenu_activate(struct sprach_ctx *ctx)
{
    if (!ctx->rmenu_mode)
        return 0;
    int mode = ctx->rmenu_mode;
    int item = -1;
    if (mode == 4) {
        /* Floating surface: hit-test against the surface's ACTUAL
         * on-screen rect (clamped position, screen coords). */
        if (ctx->wmenu_slot >= 0) {
            struct copland_surface *s =
                &ctx->shm->surfaces[ctx->wmenu_slot];
            if (ctx->mouse_x >= (int)s->x &&
                ctx->mouse_x < (int)s->x + WMENU_W &&
                ctx->mouse_y >= (int)s->y &&
                ctx->mouse_y < (int)s->y + WMENU_H)
                item = (ctx->mouse_y - (int)s->y - RMENU_PAD)
                       / RMENU_ITEM_H;
        }
        int rwin = ctx->rmenu_win;
        int rterm = ctx->rmenu_is_term;
        sprach_wmenu_toggle(ctx, 0);
        ctx->rmenu_mode = 0;
        ctx->rmenu_win = -1;
        ctx->rmenu_is_term = 0;
        if (item < 0 || item >= 4)
            return 1;   /* miss = close, swallow */
        /* Unified window actions — the same helpers the title-bar
         * buttons call, so menu and buttons can never drift. */
        if (rterm) {
            if (item == 0)
                sprach_term_minimize(ctx);
            else if (item == 1)
                sprach_term_toggle_max(ctx);
            else if (item == 2)
                sprach_term_close(ctx);
            else
                sprach_term_move_desktop(ctx);
        } else if (rwin >= 0 && rwin < SPRACH_WINDOW_COUNT &&
                   ctx->wins[rwin].slot >= 0) {
            if (item == 0)
                sprach_win_minimize(ctx, rwin);
            else if (item == 1)
                sprach_win_toggle_max(ctx, rwin);
            else if (item == 2)
                sprach_win_close(ctx, rwin);
            else
                sprach_win_move_desktop(ctx, rwin);
        }
        return 1;
    }
    if (mode == 5) {
        /* Mode 5: Global New Bypass floating local action ring (7.jpg) */
        int rx, ry;
        sp_bypass_ring_rect(ctx, &rx, &ry);
        int mx = ctx->mouse_x;
        int my = ctx->mouse_y - MENUBAR_H;
        for (int t = 0; t < 4; t++) {
            int col = t % 2, row = t / 2;
            int tx = rx + 7 + col * (BYPASS_TILE_W + BYPASS_TILE_GAP);
            int ty = ry + 32 + row * (BYPASS_TILE_H + BYPASS_TILE_GAP);
            if (mx >= tx && mx < tx + BYPASS_TILE_W &&
                my >= ty && my < ty + BYPASS_TILE_H) {
                item = t;
                break;
            }
        }
        int icon = ctx->rmenu_sel_icon;
        ctx->rmenu_mode = 0;
        ctx->rmenu_sel_icon = -1;
        sprach_desktop_paint(ctx);
        if (item < 0 || item >= 4 || icon < 0 || icon >= DESK_ICON_MAX)
            return 1;
        if (item == 0) {
            ser_puts("[SPRACH] Bypass ring -> Terminal\n");
            sprach_spawn_terminal(ctx);
        } else if (item == 1) {
            struct m4k_bus_bypass_item req;
            memset(&req, 0, sizeof(req));
            req.action = M4K_BYPASS_ACT_COPY;
            musr_strncpy(req.src_path, desk_items[icon].path,
                         sizeof(req.src_path) - 1);
            musr_strncpy(req.mime, "application/octet-stream",
                         sizeof(req.mime) - 1);
            (void)m4k_bypass_stage(&req);
            sprach_notify(ctx, "Bypass Archive", desk_items[icon].label);
            ser_puts("[SPRACH] Bypass ring -> Archive ");
            ser_puts(desk_items[icon].path);
            ser_puts("\n");
        } else if (item == 2) {
            sp_bypass_append_todo(desk_items[icon].label);
            sprach_notify(ctx, "Bypass Add Todo", desk_items[icon].label);
            ser_puts("[SPRACH] Bypass ring -> Add Todo ");
            ser_puts(desk_items[icon].label);
            ser_puts("\n");
        } else {
            sprach_notify(ctx, "Bypass Info", desk_items[icon].path);
            sprach_launch_app(ctx, 8); /* /bin/info */
            ser_puts("[SPRACH] Bypass ring -> Info ");
            ser_puts(desk_items[icon].path);
            ser_puts("\n");
        }
        return 1;
    }
    int x = ctx->rmenu_x, y = ctx->rmenu_y - MENUBAR_H;
    int w = RMENU_ITEM_W;
    int h = ctx->rmenu_items * RMENU_ITEM_H + RMENU_PAD * 2;
    if (x + w > SCREEN_W)
        x = SCREEN_W - w;
    if (y + h > WORK_AREA_H)
        y = WORK_AREA_H - h;
    if (ctx->mouse_x >= x && ctx->mouse_x < x + w &&
        ctx->mouse_y - MENUBAR_H >= y &&
        ctx->mouse_y - MENUBAR_H < y + h)
        item = (ctx->mouse_y - MENUBAR_H - y - RMENU_PAD)
               / RMENU_ITEM_H;
    int icon = ctx->rmenu_sel_icon;
    ctx->rmenu_mode = 0;
    ctx->rmenu_sel_icon = -1;
    sprach_desktop_paint(ctx);   /* menu overlay off */
    if (item < 0 || item >= (mode == 2 ? 2 : (mode == 3 ? 6 : 3)))
        return 1;   /* miss = close, swallow */
    if (mode == 2) {
        if (item == 0) {
            /* Open = same path as a normal icon click.  Aim at the
             * rmenu_sel_icon CELL centre, not the menu-item cursor
             * position: the menu is 150px wide but a desktop cell
             * only 76px, so a click near the item's right edge (and
             * every keyboard activation) would otherwise miss the
             * icon hit-test. */
            if (icon >= 0 && icon < desk_count) {
                /* Launch directly: sprach_desktop_click would only
                 * SELECT the icon now that selection and activation
                 * are separate gestures. */
                sprach_desktop_launch(ctx, icon);
                sprach_desktop_paint(ctx);
                ser_puts("[SPRACH] rmenu: open\n");
            }
        } else {
            ser_puts("[SPRACH] rmenu: properties -> ");
            if (icon >= 0 && icon < DESK_ICON_MAX)
                ser_puts(desk_items[icon].path);
            ser_puts("\n");
        }
    } else if (mode == 3) {
        /* theme submenu pick: apply live + persist to /etc/wallpaper */
        gui_wallpaper_set_theme(item);
        sprach_cfg_save(ctx);
        sprach_wallpaper_save();
        sprach_desktop_paint(ctx);
        ser_puts("[SPRACH] rmenu: theme ");
        print_u32((uint32_t)item);
        ser_puts("\n");
    } else {
        if (item == 0) {
            sprach_spawn_terminal(ctx);
        } else if (item == 1) {
            /* Change Wallpaper: open the 6-theme submenu (mode 3)
             * instead of blind-cycling. */
            ctx->rmenu_mode = 3;
            ctx->rmenu_items = 6;
            ctx->rmenu_sel = -1;
            ctx->rmenu_x = ctx->mouse_x;
            ctx->rmenu_y = ctx->mouse_y;
            sprach_desktop_paint(ctx);
            ser_puts("[SPRACH] rmenu: theme menu\n");
        } else {
            sprach_launchpad_toggle(ctx, 1);
        }
    }
    return 1;
}

/* Launch desktop icon a directly.  Shared by the double-click path,
 * the click-on-selected path and the right-click menu's "Open". */
static void sprach_desktop_launch(struct sprach_ctx *ctx, int a)
{
    if (a < 0 || a >= DESK_ICON_MAX)
        return;
    (void)ctx;
    ser_puts("[SPRACH] desktop icon: launching ");
    ser_puts(desk_items[a].label);
    ser_puts(" (");
    ser_puts(desk_items[a].path);
    ser_puts(")\n");
    int pid = musr_sc_fork();
    if (pid == 0) {
        m4k_spawn(desk_items[a].path, 0);
        m4k_exit(1);
    }
    desk_sel = -1;
}

int sprach_desktop_click(struct sprach_ctx *ctx)
{
    if (desk_slot < 0)
        return 0;

    /* Mobile Shell touch semantics: single tap launches Home grid / Dock apps,
     * tapping top search pill opens Touch Launchpad, tapping bottom gesture pill
     * opens Coverflow App Switcher. */
    if (ctx->mobile_mode) {
        int mx = ctx->mouse_x;
        int my = ctx->mouse_y - MENUBAR_H;
        struct mob_home_app grid[MOB_GRID_COUNT];
        struct mob_home_app dock[MOB_DOCK_COUNT];
        mob_home_entries(grid, dock);

		for (int p = 0; p < phone_pages(); p++) {
			int center = MOB_VIEW_X + MOB_VIEW_W / 2 + (2*p + 1 - phone_pages()) * 16;
			if (mx >= center-16 && mx < center+16 &&
			    my >= MOB_VIEW_Y+MOB_VIEW_H-112 && my < MOB_VIEW_Y+MOB_VIEW_H-80) {
				phone_page = p;
				sprach_desktop_paint(ctx);
				return 1;
			}
		}
		if (mx >= MOB_VIEW_X + MOB_VIEW_W - 132 && mx < MOB_VIEW_X + MOB_VIEW_W - 22 &&
		    my >= MOB_VIEW_Y + 18 && my < MOB_VIEW_Y + 44) {
			sp_sl_dock(ctx);
			return 1;
		}
        /* Top search pill -> Touch Launchpad */
        if (mx >= MOB_VIEW_X + 22 && mx < MOB_VIEW_X + MOB_VIEW_W - 22 &&
            my >= MOB_VIEW_Y + 18 && my < MOB_VIEW_Y + 44) {
            sprach_overlay_open(ctx, OVERLAY_LAUNCHPAD);
            return 1;
        }
        /* 4-column Home Screen grid */
        {
            int gx0 = MOB_VIEW_X + 19, gy0 = MOB_VIEW_Y + 62;
            int cw = 88, ch = 104;
            for (int i = 0; i < MOB_GRID_COUNT; i++) {
                int cx = gx0 + (i % 4) * cw;
                int cy = gy0 + (i / 4) * ch;
                if (mx >= cx && mx < cx + cw && my >= cy && my < cy + ch) {
                    if (!grid[i].path) return 1;
                    ser_puts("[SPRACH] mobile tap: ");
                    ser_puts(grid[i].label);
                    ser_puts("\n");
                    int pid = musr_sc_fork();
                    if (pid == 0) {
                        m4k_spawn(grid[i].path, 0);
                        m4k_exit(1);
                    }
                    return 1;
                }
            }
        }
        /* 4-icon bottom mobile dock */
        {
            int dx = MOB_VIEW_X + 18;
            int dy = MOB_VIEW_Y + MOB_VIEW_H - 80;
            int dw = MOB_VIEW_W - 36, dh = 62;
            if (mx >= dx && mx < dx + dw && my >= dy && my < dy + dh) {
                int idx = (mx - dx) * MOB_DOCK_COUNT / dw;
                if (idx >= 0 && idx < MOB_DOCK_COUNT) {
                    ser_puts("[SPRACH] mobile dock tap: ");
                    ser_puts(dock[idx].label);
                    ser_puts("\n");
                    if (sp_name_is(dock[idx].path, "/bin/terminal")) {
                        if (ctx->term_slot >= 0) {
                            ctx->term_hidden = 0;
                            sprach_focus_foreign(ctx, ctx->term_slot);
                        } else
                            sprach_spawn_terminal(ctx);
                    } else {
                        int pid = musr_sc_fork();
                        if (pid == 0) {
                            m4k_spawn(dock[idx].path, 0);
                            m4k_exit(1);
                        }
                    }
                    return 1;
                }
            }
        }
        /* Bottom home gesture bar -> Coverflow App Switcher (or Launchpad) */
        if (mx >= MOB_VIEW_X && mx < MOB_VIEW_X + MOB_VIEW_W &&
            my >= MOB_VIEW_Y + MOB_VIEW_H - 18 && my <= MOB_VIEW_Y + MOB_VIEW_H + 4) {
            int slots[SPRACH_CLIENT_MAX + 1];
            int n = sprach_alt_entries(ctx, slots, SPRACH_CLIENT_MAX + 1);
            sprach_overlay_open(ctx, n > 0 ? OVERLAY_COVERFLOW : OVERLAY_LAUNCHPAD);
            return 1;
        }
        return 0;
    }

    for (int a = 0; a < DESK_ICON_MAX; a++) {
        int cx = desk_items[a].x;
        int cy = MENUBAR_H + desk_items[a].y;
        if (ctx->mouse_x >= cx && ctx->mouse_x < cx + DESK_CELL_W &&
            ctx->mouse_y >= cy && ctx->mouse_y < cy + DESK_CELL_H) {
            static uint32_t last_tick;
            static int last_a = -1, last_x = -99, last_y = -99;
            int dbl = (ctx->tick - last_tick <= 25) && a == last_a &&
                      ctx->mouse_x > last_x - 6 &&
                      ctx->mouse_x < last_x + 6 &&
                      ctx->mouse_y > last_y - 6 &&
                      ctx->mouse_y < last_y + 6;
            last_tick = ctx->tick;
            last_a = a;
            last_x = ctx->mouse_x;
            last_y = ctx->mouse_y;
            if (!dbl && a != desk_sel) {
                desk_sel = a;
                ser_puts("[SPRACH] desktop icon: selected ");
                ser_puts(desk_items[a].label);
                ser_puts("\n");
                sprach_desktop_paint(ctx);
                return 1;
            }
            sprach_desktop_launch(ctx, a);
            sprach_desktop_paint(ctx);   /* clear the selection ring */
            return 1;
        }
    }
    if (desk_sel >= 0) {
        desk_sel = -1;
        sprach_desktop_paint(ctx);
    }
    return 0;
}
