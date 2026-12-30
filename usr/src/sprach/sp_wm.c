/*
 * M4KK1 4P1 - usr/src/sprach/sp_wm.c
 * Description: Sprach window manager module (sp_wm.c).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "sprach_int.h"

/* ==== VIRTUAL DESKTOPS ================================================
 * SPRACH_DESKTOPS workspaces.  Each window (and the terminal) carries
 * the desktop it was opened on; switching only toggles surface
 * visibility — nothing is destroyed. */

/* Toggle helpers used by keyboard (Esc) and click handlers. */
void sprach_app_menu_toggle(struct sprach_ctx *ctx, int open)
{
    if (ctx->menu_slot < 0)
        return;
    ctx->menu_open = open;
    if (open) {
        sprach_dismiss_popups(ctx, POP_KEEP_APPMENU);
        ctx->shm->surfaces[ctx->menu_slot].flags |=
            COPLAND_SURF_VISIBLE;
        /* Raise above client windows (low slot would hide it). */
        sprach_raise_surface(ctx, ctx->menu_slot);
        sprach_draw_app_menu(ctx);
        ser_puts("[SPRACH] app menu open\n");
    } else {
        ctx->shm->surfaces[ctx->menu_slot].flags &=
            ~COPLAND_SURF_VISIBLE;
        ser_puts("[SPRACH] app menu closed\n");
    }
    ctx->shm->dirty = 1;
}

void sprach_launchpad_toggle(struct sprach_ctx *ctx, int open)
{
    if (ctx->lp_slot < 0)
        return;
    if (open) {
        sprach_overlay_open(ctx, OVERLAY_LAUNCHPAD);
        ser_puts("[SPRACH] launchpad open (7x4)\n");
    } else {
        sprach_overlay_close(ctx);
        ser_puts("[SPRACH] launchpad closed\n");
    }
}

/* Week 3 (1.jpg): One-key Headless / Duress Terminal (Sys+Shift+H or |V| menu).
 * Cleanly drops all active overlays, popups, and context menus, isolates the
 * workspace by hiding other windows, and brings up a clean terminal session. */
void sprach_headless_duress_terminal(struct sprach_ctx *ctx)
{
    if (ctx->lp_open)
        sprach_overlay_close(ctx);
    sprach_dismiss_popups(ctx, POP_KEEP_NONE);
    if (ctx->alt_open)
        sprach_alt_close(ctx);
    if (ctx->rmenu_mode == 4)
        sprach_wmenu_toggle(ctx, 0);
    ctx->rmenu_mode = 0;
    ctx->rmenu_sel = -1;
    ctx->rmenu_sel_icon = -1;
    ctx->rmenu_win = -1;
    ctx->rmenu_is_term = 0;

    /* Hide demo windows and non-terminal client surfaces for clean isolation */
    for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
        if (ctx->wins[i].slot >= 0 && !ctx->wins[i].hidden) {
            ctx->wins[i].hidden = 1;
            ctx->shm->surfaces[ctx->wins[i].slot].flags &= ~COPLAND_SURF_VISIBLE;
        }
    }
    for (int i = 0; i < SPRACH_CLIENT_MAX; i++) {
        struct sprach_client *c = &ctx->clients[i];
        if (c->slot >= 0 && !c->hidden) {
            c->hidden = 1;
            ctx->shm->surfaces[c->slot].flags &= ~COPLAND_SURF_VISIBLE;
        }
    }

    ser_puts("[SPRACH] headless duress terminal activated\n");

    if (ctx->term_slot >= 0 && ctx->term_slot < COPLAND_MAX_SURFACES &&
        ctx->shm->surfaces[ctx->term_slot].in_use) {
        ctx->term_hidden = 0;
        ctx->term_desktop = ctx->desktop_idx;
        ctx->shm->surfaces[ctx->term_slot].flags |= COPLAND_SURF_VISIBLE;
        sprach_raise_surface(ctx, ctx->term_slot);
    } else {
        sprach_spawn_terminal(ctx);
    }

    ctx->active = -1;
    focus_fg_slot = -1;
    ctx->last_tbar_active = -999;
    sprach_desktop_paint(ctx);
    sprach_draw_menubar(ctx);
    sprach_draw_taskbar(ctx);
    ctx->shm->dirty = 1;
}

/* Keyboard handler while any full-screen overlay (lp_slot) is open. */
int sprach_launchpad_key(struct sprach_ctx *ctx, char ch)
{
    if (!ctx->lp_open)
        return 0;

    /* Week 2 Lock Screen -> Frosted-Glass Card-Flip Login (5.jpg) */
    if (ctx->overlay_mode == OVERLAY_LOCK) {
        if (ch == 0x1B) {
            ctx->lock_stage = 0;
            ctx->lock_pw_len = 0;
            memset(ctx->lock_pw, 0, sizeof(ctx->lock_pw));
            ctx->lock_err_msg[0] = 0;
            sprach_draw_launchpad(ctx);
            return 1;
        }
        if (ctx->lock_stage == 0) {
            ctx->lock_stage = 1;
            ctx->lock_pw_len = 0;
            ctx->lock_pw[0] = '\0';
            ctx->lock_err_msg[0] = '\0';
            sprach_draw_launchpad(ctx);
            return 1;
        }
        if (ch == '\b') {
            if (ctx->lock_pw_len > 0) {
                ctx->lock_pw_len--;
                ctx->lock_pw[ctx->lock_pw_len] = '\0';
                ctx->lock_err_msg[0] = '\0';
                sprach_draw_launchpad(ctx);
            }
            return 1;
        }
        if (ch == '\r' || ch == '\n') {
            sprach_lock_try_unlock(ctx);
            return 1;
        }
        if (ch >= 0x20 && ch < 0x7F && ctx->lock_pw_len < (int)sizeof(ctx->lock_pw)-1) {
            ctx->lock_pw[ctx->lock_pw_len++] = ch;
            ctx->lock_pw[ctx->lock_pw_len] = '\0';
            ctx->lock_err_msg[0] = '\0';
            sprach_draw_launchpad(ctx);
            return 1;
        }
        return 1;
    }

    /* Coverflow (Sys+Tab): Tab/l/Space cycles, Shift+Tab/h back, Enter focuses */
    if (ctx->overlay_mode == OVERLAY_COVERFLOW) {
        int slots[SPRACH_CLIENT_MAX + 1];
        int n = sprach_alt_entries(ctx, slots, SPRACH_CLIENT_MAX + 1);
        if (ch == 0x1B || n <= 0) {
            sprach_overlay_close(ctx);
            return 1;
        }
        if (ch == '\t' || ch == 'l' || ch == ' ') {
            ctx->cf_sel = (ctx->cf_sel + 1) % n;
            sprach_draw_launchpad(ctx);
            return 1;
        }
        if (ch == 0x06 || ch == 'h') {
            ctx->cf_sel = (ctx->cf_sel + n - 1) % n;
            sprach_draw_launchpad(ctx);
            return 1;
        }
        if (ch == '\r' || ch == '\n') {
            sprach_overlay_focus_slot(ctx, slots[ctx->cf_sel]);
            return 1;
        }
        return 1;
    }

    /* Virtual Desktops 2x2 grid: 1..4 switches workspace, Esc closes */
    if (ctx->overlay_mode == OVERLAY_VDESKS) {
        if (ch == 0x1B) {
            sprach_overlay_close(ctx);
            return 1;
        }
        if (ch >= '1' && ch <= '4') {
            int d = ch - '1';
            sprach_overlay_close(ctx);
            sprach_switch_desktop(ctx, d);
            return 1;
        }
        return 1;
    }

    if (ctx->overlay_mode == OVERLAY_MISSION || ctx->overlay_mode == OVERLAY_BYPASS) {
        if (ch == 0x1B || ch == '\r' || ch == '\n')
            sprach_overlay_close(ctx);
        return 1;
    }

    int cells = ctx->mobile_mode ? 16 : LP_MAX_CELLS;
    int cols = ctx->mobile_mode ? 4 : 7;
    int first = ctx->lp_page * cells;
    unsigned char arrow = (unsigned char)ch;
    if (arrow >= 0xF4 && arrow <= 0xF7) {
        if (!lp_vis_count) return 1;
        int delta = arrow == 0xF4 ? -1 : arrow == 0xF5 ? 1 : arrow == 0xF6 ? -cols : cols;
        if (lp_sel < first || lp_sel >= first + cells) lp_sel = first;
        else if (lp_sel + delta >= 0 && lp_sel + delta < lp_vis_count) lp_sel += delta;
        ctx->lp_page = lp_sel / cells;
        sprach_draw_launchpad(ctx);
        return 1;
    }
    /* Launchpad 7x4: page navigation with '[' / ']' or PageUp/PageDown */
    if (ch == 0x01 || ch == '[') {
        if (ctx->lp_page > 0) {
            ctx->lp_page--;
            lp_sel = ctx->lp_page * cells;
            sprach_draw_launchpad(ctx);
        }
        return 1;
    }
    if (ch == 0x02 || ch == ']') {
        int per_page = ctx->mobile_mode ? 16 : LP_MAX_CELLS;
        int pages = (lp_vis_count + per_page - 1) / per_page;
        if (ctx->lp_page + 1 < pages) {
            ctx->lp_page++;
            lp_sel = ctx->lp_page * cells;
            sprach_draw_launchpad(ctx);
        }
        return 1;
    }
    if (ch == '\n') {
        int vc = lp_sel >= first && lp_sel < first + cells ? lp_sel : (lp_vis_count > first ? first : -1);
        if (vc < 0)
            return 1;
        ser_puts("[SPRACH] launchpad: enter at cell ");
        {
            char d[4];
            int p = 0, v = vc;
            do { d[p++] = '0' + (char)(v % 10); v /= 10; } while (v > 0);
            while (p > 0)
                ser_putc(d[--p]);
        }
        ser_puts("\n");
        lp_activate_index(ctx, vc);
        return 1;
    }
    if (ch == 0x1B) {   /* Esc: clear query, else close */
        if (lp_query_len > 0) {
            lp_query[0] = '\0';
            lp_query_len = 0;
            lp_sel = -1;
            ctx->lp_page = 0;
            lp_rebuild_visible();
            sprach_draw_launchpad(ctx);
            ser_puts("[SPRACH] launchpad: filter cleared\n");
        } else {
            sprach_launchpad_toggle(ctx, 0);
        }
        return 1;
    }
    if (ch == '\b') {
        if (lp_query_len > 0) {
            lp_query_len--;
            lp_query[lp_query_len] = '\0';
            lp_sel = -1;
            ctx->lp_page = 0;
            lp_rebuild_visible();
            sprach_draw_launchpad(ctx);
        }
        return 1;
    }
    if (ch == '\t') {   /* Tab: next match, wrap around */
        if (lp_vis_count == 0)
            return 1;
        if (lp_sel < first || lp_sel >= first+cells) lp_sel = first;
        else lp_sel = (lp_sel+1) % lp_vis_count;
        ctx->lp_page = lp_sel / cells;
        sprach_draw_launchpad(ctx);
        return 1;
    }
    /* printable ASCII (no modifiers beyond shift, which the keymap
     * already baked into the char) -> filter query */
    if (ch >= 0x20 && ch < 0x7F) {
        if (lp_query_len < LP_QUERY_MAX) {
            lp_query[lp_query_len++] = ch;
            lp_query[lp_query_len] = '\0';
            lp_sel = -1;
            ctx->lp_page = 0;
            lp_rebuild_visible();
            sprach_draw_launchpad(ctx);
        }
        return 1;
    }
    return 1;   /* overlay open: swallow everything else */
}

/* Activate the Nth dock entry.  Shared by mouse clicks (through
 * sprach_dock_hit) and by Alt+N, so both follow the same layout the
 * painter uses. */
void sprach_dock_activate(struct sprach_ctx *ctx, int idx)
{
    struct dock_entry e[DOCK_MAX_ENTRIES];
    struct dock_entry *en;
    int n = sprach_dock_entries(ctx, e, DOCK_MAX_ENTRIES);

    if (idx < 0 || idx >= n) {
        ser_puts("[SPRACH] dock: no such entry\n");
        return;
    }
    en = &e[idx];

    if (en->kind == DOCK_LP) {
        sprach_launchpad_toggle(ctx, !ctx->lp_open);
        return;
    }

    if (en->kind == DOCK_PIN) {
        int cat = en->cat;

        if (sp_catalog[cat].w == TERM_WIN_W) {
            if (ctx->term_slot < 0) {
                sprach_spawn_terminal(ctx);
                return;
            }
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
            ctx->shm->dirty = 1;
            ser_puts("[SPRACH] dock: terminal focused\n");
            return;
        }
        /* Already running?  Bring it forward instead of starting a
         * second copy (a second calculator is never what was meant). */
        for (int i = 0; i < SPRACH_CLIENT_MAX; i++) {
            struct sprach_client *c = &ctx->clients[i];
            if (c->slot < 0 || c->app != cat)
                continue;
            sprach_client_restore(ctx, c);
            focus_fg_slot = c->slot;
            ctx->active = -1;
            ser_puts("[SPRACH] dock: app focused (");
            ser_puts(sp_catalog[cat].name);
            ser_puts(")\n");
            return;
        }
        sprach_launch_app(ctx, cat);
        return;
    }

    /* DOCK_WIN: an unpinned running window. */
    {
        struct sprach_client *c = &ctx->clients[en->client];
        if (!c || c->slot < 0)
            return;
        sprach_client_restore(ctx, c);
        focus_fg_slot = c->slot;
        ctx->active = -1;
    }
}

/* Spawn a catalog app.  The child exits immediately after the spawn
 * request, exactly like the Super+E path. */
void sprach_launch_app(struct sprach_ctx *ctx, int cat_idx)
{
    int pid;

    if (cat_idx < 0 || cat_idx >= sp_catalog_n)
        return;
    if (sp_catalog[cat_idx].w == TERM_WIN_W) {
        sprach_spawn_terminal(ctx);
        return;
    }
    if (sp_catalog[cat_idx].w == FM_SURF_W) {
        sprach_launch_fm(ctx);
        return;
    }
    ser_puts("[SPRACH] dock launch: ");
    ser_puts(sp_catalog[cat_idx].path);
    ser_puts("\n");
    pid = musr_sc_fork();
    if (pid == 0) {
        int r = m4k_spawn(sp_catalog[cat_idx].path, 0);
        ser_puts("[SPRACH] launch failed (ret=");
        print_u32((uint32_t)r);
        ser_puts(")\n");
        m4k_exit(1);
    }
    if (pid < 0)
        ser_puts("[SPRACH] launch fork failed\n");
}
void sprach_switch_desktop(struct sprach_ctx *ctx, int desk)
{
    if (desk < 0 || desk >= SPRACH_DESKTOPS || desk == ctx->desktop_idx)
        return;
    ctx->desktop_idx = desk;
    for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
        if (ctx->wins[i].slot < 0)
            continue;
        int vis = (ctx->wins[i].desktop == desk) && !ctx->wins[i].hidden;
        if (vis)
            ctx->shm->surfaces[ctx->wins[i].slot].flags |=
                COPLAND_SURF_VISIBLE;
        else
            ctx->shm->surfaces[ctx->wins[i].slot].flags &=
                ~COPLAND_SURF_VISIBLE;
        /* Show-desktop stays in force across the switch.  The toggle
         * only walked the desktop it was pressed on, so a window on
         * the desktop being entered would otherwise pop up in the
         * middle of "show desktop".  Hide it here too and record it,
         * so the eventual restore brings it back with the rest. */
        if (ctx->show_desktop_mode && vis) {
            ctx->wins[i].hidden = 1;
            ctx->shm->surfaces[ctx->wins[i].slot].flags &=
                ~COPLAND_SURF_VISIBLE;
            ctx->sd_hid_mask |= 1u << i;
        }
    }
    if (ctx->term_slot >= 0) {
        int vis = (ctx->term_desktop == desk) && !ctx->term_hidden;
        if (vis)
            ctx->shm->surfaces[ctx->term_slot].flags |=
                COPLAND_SURF_VISIBLE;
        else
            ctx->shm->surfaces[ctx->term_slot].flags &=
                ~COPLAND_SURF_VISIBLE;
        if (ctx->show_desktop_mode && vis) {
            ctx->term_hidden = 1;
            ctx->shm->surfaces[ctx->term_slot].flags &=
                ~COPLAND_SURF_VISIBLE;
            ctx->sd_hid_mask |= 1u << SPRACH_WINDOW_COUNT;
        }
    }
    /* Client windows: a workspace switch has to take their surfaces
     * with it, otherwise every app stays visible on every desktop and
     * the whole concept is decorative. */
    for (int i = 0; i < SPRACH_CLIENT_MAX; i++) {
        struct sprach_client *c = &ctx->clients[i];
        int vis;
        if (c->slot < 0)
            continue;
        vis = (c->desktop == desk) && !c->hidden;
        if (vis)
            ctx->shm->surfaces[c->slot].flags |= COPLAND_SURF_VISIBLE;
        else
            ctx->shm->surfaces[c->slot].flags &= ~COPLAND_SURF_VISIBLE;
        if (ctx->show_desktop_mode && vis) {
            c->hidden = 1;
            ctx->shm->surfaces[c->slot].flags &=
                ~COPLAND_SURF_VISIBLE;
            ctx->sd_surf_mask |= 1u << c->slot;
        }
    }
    sprach_focus_fallback(ctx);
    sprach_draw_menubar(ctx);
    ctx->shm->dirty = 1;

    /* Workspace switch notice.  Without it the desktop simply becomes
     * empty: the only other cue is a 6-px dot in the menubar, and a
     * window that "disappeared" with no explanation reads as a crash.
     * Say which desktop and how much is on it — both are facts the WM
     * already has. */
    {
        char t[24];
        char b[44];
        int k = 0, nwin = 0, i;

        t[k++] = 'D'; t[k++] = 'e'; t[k++] = 's'; t[k++] = 'k';
        t[k++] = 't'; t[k++] = 'o'; t[k++] = 'p'; t[k++] = ' ';
        t[k++] = (char)('1' + desk);
        t[k] = '\0';

        for (i = 0; i < SPRACH_WINDOW_COUNT; i++)
            if (ctx->wins[i].slot >= 0 && ctx->wins[i].desktop == desk)
                nwin++;
        if (ctx->term_slot >= 0 && ctx->term_desktop == desk)
            nwin++;
        for (i = 0; i < SPRACH_CLIENT_MAX; i++)
            if (ctx->clients[i].slot >= 0 && ctx->clients[i].desktop == desk)
                nwin++;

        k = 0;
        b[k++] = '0' + (char)(nwin % 10);
        b[k++] = ' ';
        b[k++] = 'w'; b[k++] = 'i'; b[k++] = 'n'; b[k++] = 'd';
        b[k++] = 'o'; b[k++] = 'w';
        if (nwin != 1)
            b[k++] = 's';
        b[k] = '\0';
        if (nwin >= 10) {              /* two digits: rebuild */
            k = 0;
            b[k++] = '0' + (char)(nwin / 10);
            b[k++] = '0' + (char)(nwin % 10);
            b[k++] = ' ';
            b[k++] = 'w'; b[k++] = 'i'; b[k++] = 'n'; b[k++] = 'd';
            b[k++] = 'o'; b[k++] = 'w'; b[k++] = 's';
            b[k] = '\0';
        }
        sprach_notify(ctx, t, b);
    }

    ser_puts("[SPRACH] desktop ");
    print_u32((uint32_t)(desk + 1));
    ser_puts("\n");
}


void sprach_raise_window(struct sprach_ctx *ctx, int idx)
{
    struct sprach_window *w = &ctx->wins[idx];
    if (w->slot < 0)
        return;
    if (w->slot >= COPLAND_MAX_SURFACES)
        return;
    /* raise_surface now re-points w->slot itself (move-to-free-slot
     * strategy; the old mirror-fix duplicated that bookkeeping). */
    sprach_raise_surface(ctx, w->slot);
}

/* ── Focus policy helpers ──
 * Uniform activate+raise for every focus change, each with a serial
 * log the QEMU probes assert on ("[SPRACH] FOCUS ...").  "Foreign"
 * below = a Copland client surface the WM does not own (terminal,
 * fm, guiapp clients, altr2). */

/* Focus a foreign client surface: make it visible, raise it to the
 * top of the z-order and deactivate our demo windows. */
void sprach_focus_foreign(struct sprach_ctx *ctx, int slot)
{
    if (slot < 0 || slot >= COPLAND_MAX_SURFACES)
        return;
    if (!ctx->shm->surfaces[slot].in_use)
        return;
    ctx->shm->surfaces[slot].flags |= COPLAND_SURF_VISIBLE;
    focus_fg_slot = slot == ctx->term_slot ? -1 : slot;
    sprach_raise_surface(ctx, slot);
    ctx->active = -1;
    ctx->last_tbar_active = -999;
    ctx->shm->dirty = 1;
}

/** Recover focus without changing the order of the remaining windows. */
void sprach_focus_fallback(struct sprach_ctx *ctx) {
	int top = sp_front_window(ctx);
	ctx->active = -1;
	focus_fg_slot = -1;
	ctx->last_tbar_active = -999;
	ctx->shm->dirty = 1;
	if (top < 0) {
		ser_puts("[SPRACH] FOCUS FALLBACK none\n");
		return;
	}
	if (top == ctx->term_slot) {
		ser_puts("[SPRACH] FOCUS FALLBACK terminal\n");
		return;
	}
	for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
		if (ctx->wins[i].slot == top) {
			ctx->active = i;
			ser_puts("[SPRACH] FOCUS FALLBACK window ");
			print_u32((uint32_t)i);
			ser_puts("\n");
			return;
		}
	}
	focus_fg_slot = top;
	ser_puts("[SPRACH] FOCUS FALLBACK app ");
	print_u32((uint32_t)ctx->shm->surfaces[top].w);
	ser_puts("x");
	print_u32((uint32_t)ctx->shm->surfaces[top].h);
	ser_puts("\n");
}

/* ── Mouse input ── *
 *
 * Cursor-only moves: call m4k_update_cursor() (kernel-level hardware
 * cursor, NO flip needed).  Button actions: set shm->dirty = 1
 * individually to trigger exactly one Copland composite. */

void sprach_handle_mouse(struct sprach_ctx *ctx)
{
    struct m4k_mouse_event ev;
    int cursor_moved = 0;
    int wheel_total = 0;
    uint32_t wheel_mods = 0;
    uint32_t last_buttons = 0;
    int got_any = 0;

    /* Drain ALL pending mouse/wheel events in one pass before painting a
     * single frame — eliminates cursor/drag/wheel lag completely. */
    while (m4k_get_mouse_event(&ev)) {
        if (ctx->lp_open && ctx->overlay_mode == OVERLAY_LOCK) {
            if ((ev.buttons & 1) && !ctx->btn_was_down) {
                m4k_get_mouse_pos(&ctx->mouse_x, &ctx->mouse_y);
                if (ctx->mouse_y >= MENUBAR_H) sprach_launchpad_activate(ctx);
            }
            ctx->btn_was_down = ev.buttons & 1;
            continue;
        }
        got_any = 1;
        last_buttons = ev.buttons;
        if (ev.dx || ev.dy)
            cursor_moved = 1;

        /* Right button: conditional context menu (icon vs wallpaper),
         * same edge-trigger discipline as the left button. */
        if (ev.buttons & 2) {
            if (!ctx->btn2_was_down) {
                m4k_get_mouse_pos(&ctx->mouse_x, &ctx->mouse_y);
                /* Ctrl+Shift+Right-Click -> Developer "View Source" (#6) */
                if ((ev.buttons & 0x30u) == 0x30u)
                    sprach_view_source_at(ctx, ctx->mouse_x, ctx->mouse_y);
                else
                    sprach_handle_rclick(ctx);
            }
            ctx->btn2_was_down = 1;
        } else {
            ctx->btn2_was_down = 0;
        }

        if ((ev.buttons & 1) && !(ev.buttons & 2)) {
            if (!ctx->btn_was_down) {
                m4k_get_mouse_pos(&ctx->mouse_x, &ctx->mouse_y);
                if (sprach_rmenu_activate(ctx)) {
                    ctx->btn_was_down = 1;
                    continue;
                }
                sprach_handle_click(ctx);
            }
            ctx->btn_was_down = 1;
        } else {
            ctx->btn_was_down = 0;
        }

        /* Accumulate wheel deltas across the drained batch so rapid
         * wheel ticks trigger ONE smooth repaint instead of N redraws. */
        if (ev.dz) {
            int8_t d = (int8_t)ev.dz;
            wheel_total += (int)d;
            wheel_mods |= ev.buttons;
        }

        /* Immediate button-edge delivery to focused client/terminal so
         * fast click+release within a single tick never gets lost. */
        {
            static uint32_t ga_lb;
            uint32_t lb = (uint32_t)(ev.buttons & 3u);
            if (lb != ga_lb) {
                struct sprach_client *gc =
                    sprach_client_by_slot(ctx, focus_fg_slot);
                m4k_get_mouse_pos(&ctx->mouse_x, &ctx->mouse_y);
                if (gc && gc->slot >= 0 && !gc->hidden &&
                    gc->slot < COPLAND_MAX_SURFACES) {
                    struct copland_surface *cs =
                        &ctx->shm->surfaces[gc->slot];
                    int clx = ctx->mouse_x - (int)cs->x;
                    int cly = ctx->mouse_y - (int)cs->y;
                    if ((clx >= 0 && clx < (int)cs->w &&
                         cly >= 0 && cly < (int)cs->h) || (ga_lb && !lb))
                        sprach_ga_mouse_post(clx, cly, lb);
                } else if (ctx->active < 0 && ctx->term_slot >= 0) {
                    struct copland_surface *ts =
                        &ctx->shm->surfaces[ctx->term_slot];
                    if (ts->in_use) {
                        int tlx = ctx->mouse_x - (int)ts->x;
                        int tly = ctx->mouse_y - (int)ts->y;
                        if ((tlx >= 0 && tlx < (int)ts->w &&
                             tly >= 0 && tly < (int)ts->h) || (ga_lb && !lb))
                            sprach_ga_mouse_post(tlx, tly, lb & 1u);
                    }
                }
                ga_lb = lb;
            }
        }
    }

    /* Keep the cached absolute position fresh once per drained batch. */
    if (cursor_moved || wheel_total || got_any)
        m4k_get_mouse_pos(&ctx->mouse_x, &ctx->mouse_y);

    /* Coalesced pointer drag delivery (once per drained batch while held). */
    if (cursor_moved && (last_buttons & 3u)) {
        uint32_t lb = (uint32_t)(last_buttons & 3u);
        struct sprach_client *gc =
            sprach_client_by_slot(ctx, focus_fg_slot);
        if (gc && gc->slot >= 0 && !gc->hidden &&
            gc->slot < COPLAND_MAX_SURFACES) {
            struct copland_surface *cs = &ctx->shm->surfaces[gc->slot];
            int clx = ctx->mouse_x - (int)cs->x;
            int cly = ctx->mouse_y - (int)cs->y;
            if (clx >= 0 && clx < (int)cs->w &&
                cly >= 0 && cly < (int)cs->h)
                sprach_ga_mouse_post(clx, cly, lb);
        } else if (ctx->active < 0 && ctx->term_slot >= 0 && (lb & 1u)) {
            struct copland_surface *ts = &ctx->shm->surfaces[ctx->term_slot];
            if (ts->in_use) {
                int tlx = ctx->mouse_x - (int)ts->x;
                int tly = ctx->mouse_y - (int)ts->y;
                if (tlx >= 0 && tlx < (int)ts->w &&
                    tly >= 0 && tly < (int)ts->h)
                    sprach_ga_mouse_post(tlx, tly, 1u);
            }
        }
    }

    /* ── Unified Mouse Wheel Dispatch (coalesced across the drained batch) ── */
    if (wheel_total != 0) {
        int step = (wheel_total > 0) ? 1 : -1;
        if ((wheel_mods & 0x20u) ||
            (ctx->mouse_y < MENUBAR_H && ctx->mouse_x >= 350 && ctx->mouse_x <= 450)) {
            /* Ctrl+Wheel or wheel on menubar dots -> switch virtual desktop */
            int nd = (ctx->desktop_idx + step + SPRACH_DESKTOPS) %
                     SPRACH_DESKTOPS;
            sprach_switch_desktop(ctx, nd);
            ser_puts("[SPRACH] Wheel -> Desktop ");
            print_u32((uint32_t)(nd + 1));
            ser_puts("\n");
        } else if (ctx->lp_open) {
            if (ctx->overlay_mode == OVERLAY_LOCK) {
                if (ctx->lock_stage == 0) {
                    ctx->lock_stage = 1;
                    ctx->lock_pw_len = 0;
                    ctx->lock_pw[0] = '\0';
                    ctx->lock_err_msg[0] = '\0';
                } else {
                    sprach_lock_cycle_user(ctx, step);
                }
                sprach_draw_launchpad(ctx);
            } else if (ctx->overlay_mode == OVERLAY_LAUNCHPAD) {
                int per_page = ctx->mobile_mode ? 16 : LP_MAX_CELLS;
                int pages = (lp_vis_count + per_page - 1) / per_page;
                if (pages < 1) pages = 1;
                int np = ctx->lp_page + step;
                if (np < 0) np = 0;
                if (np >= pages) np = pages - 1;
                ser_puts("[SPRACH] launchpad wheel dz=");
                ser_putc(wheel_total > 0 ? '+' : '-');
                print_u32((uint32_t)(wheel_total > 0 ? wheel_total : -wheel_total));
                ser_puts(" page=");
                print_u32((uint32_t)np);
                ser_puts("\n");
                if (np != ctx->lp_page) {
                    ctx->lp_page = np;
                    sprach_draw_launchpad(ctx);
                }
            } else if (ctx->overlay_mode == OVERLAY_COVERFLOW) {
                int slots[SPRACH_CLIENT_MAX + 1];
                int n = sprach_alt_entries(ctx, slots, SPRACH_CLIENT_MAX + 1);
                if (n > 0) {
                    ctx->cf_sel = (ctx->cf_sel + step + n) % n;
                    sprach_draw_launchpad(ctx);
                }
            } else if (ctx->overlay_mode == OVERLAY_VDESKS) {
                int nd = (ctx->desktop_idx + step + SPRACH_DESKTOPS) %
                         SPRACH_DESKTOPS;
                sprach_switch_desktop(ctx, nd);
                sprach_draw_launchpad(ctx);
            }
        } else if (ctx->clock_open &&
                   (ctx->tray_mode == 1 || ctx->tray_mode == 4)) {
            /* Unified Quick Control + Notification panel card scrolling */
            ctx->notify_scroll += wheel_total;
            if (ctx->notify_scroll < 0)
                ctx->notify_scroll = 0;
            {
                struct m4k_bus_notification bl[M4K_NOTIFY_MAX];
                int bn = m4k_notify_list(bl, M4K_NOTIFY_MAX);
                int total = (bn > ctx->notify_n) ? bn : ctx->notify_n;
                if (total < 4) total = 4;
                if (ctx->notify_scroll > total - 4)
                    ctx->notify_scroll = total - 4;
            }
            sprach_draw_clock_popup(ctx);
        } else {
            /* Route wheel to hovered visible client, else focused client,
             * else focused terminal (scroll-under-pointer + focus fallback). */
            struct sprach_client *target_c = 0;
            for (int si = COPLAND_MAX_SURFACES - 1; si >= 0; si--) {
                struct copland_surface *s = &ctx->shm->surfaces[si];
                if (!s->in_use || !(s->flags & COPLAND_SURF_VISIBLE))
                    continue;
                if (ctx->mouse_x < (int)s->x || ctx->mouse_x >= (int)s->x + (int)s->w ||
                    ctx->mouse_y < (int)s->y || ctx->mouse_y >= (int)s->y + (int)s->h)
                    continue;
                struct sprach_client *c = sprach_client_by_slot(ctx, si);
                if (c && !c->hidden) {
                    target_c = c;
                    break;
                }
                if (si == ctx->term_slot && !ctx->term_hidden) {
                    target_c = 0;
                    break;
                }
            }
            if (!target_c)
                target_c = sprach_client_by_slot(ctx, focus_fg_slot);

            if (target_c && target_c->slot >= 0 && !target_c->hidden &&
                target_c->slot < COPLAND_MAX_SURFACES) {
                struct copland_surface *cs = &ctx->shm->surfaces[target_c->slot];
                int clx = ctx->mouse_x - (int)cs->x;
                int cly = ctx->mouse_y - (int)cs->y;
                sprach_ga_wheel_post(clx, cly, wheel_total, cs->buffer_ptr);
            } else if (ctx->active < 0 && ctx->term_slot >= 0 && !ctx->term_hidden) {
                int steps = wheel_total < 0 ? -wheel_total : wheel_total;
                unsigned char key = (wheel_total < 0) ? 0x01 : 0x02;
                struct copland_surface *ts = &ctx->shm->surfaces[ctx->term_slot];
                if (steps > 6) steps = 6;
                for (int k = 0; k < steps; k++)
                    sprach_terminal_key(ctx, key);
                if (ts->in_use)
                    sprach_ga_wheel_post(ctx->mouse_x - (int)ts->x,
                                         ctx->mouse_y - (int)ts->y,
                                         wheel_total, ts->buffer_ptr);
            }
        }
    }

    /* Dock hover tracking (taskbar-hover-preview): hit-test the fresh
     * absolute cursor position against the dock icons every time the
     * cursor moved.  sprach_taskbar_dirty() picks up the change and
     * schedules a taskbar repaint (highlight plate + title tooltip). */
    /* While a context menu is open the hover highlight must track
     * the cursor live (menus used to paint the hovered item only
     * once at open, so moving the mouse never refreshed it).  Both
     * variants repaint on cursor move while open: mode 4 via its
     * floating surface, 1-3 via the desktop overlay. */
    if (cursor_moved && ctx->rmenu_mode == 4 &&
        ctx->wmenu_slot >= 0) {
        struct copland_surface *ms =
            &ctx->shm->surfaces[ctx->wmenu_slot];
        int hv = -1;
        if (ctx->mouse_x >= (int)ms->x &&
            ctx->mouse_x < (int)ms->x + WMENU_W &&
            ctx->mouse_y >= (int)ms->y &&
            ctx->mouse_y < (int)ms->y + WMENU_H)
            hv = (ctx->mouse_y - (int)ms->y - RMENU_PAD)
                 / RMENU_ITEM_H;
        if (hv >= 3)
            hv = -1;
        if (hv != ctx->rmenu_hover) {
            ctx->rmenu_hover = hv;
            sprach_draw_wmenu(ctx);
            ser_puts("[SPRACH] wmenu hover ");
            if (hv < 0) {
                ser_puts("none\n");
            } else {
                ser_putc('0' + (char)hv);
                ser_puts("\n");
            }
        }
    } else if (cursor_moved && ctx->rmenu_mode) {
        sprach_desktop_paint(ctx);
    }

    if (cursor_moved && ctx->mbmenu_open >= 1 &&
        ctx->mbmenu_slot >= 0) {
        /* Menubar dropdown hover: the highlight used to be painted once
         * at open time and never moved, so the bar of blue sat on the
         * first item no matter where the cursor was. */
        struct copland_surface *ms =
            &ctx->shm->surfaces[ctx->mbmenu_slot];
        int hv = -1;
        if (ctx->mouse_x >= (int)ms->x &&
            ctx->mouse_x < (int)ms->x + MBMENU_W &&
            ctx->mouse_y >= (int)ms->y &&
            ctx->mouse_y < (int)ms->y + (int)ms->h)
            hv = (ctx->mouse_y - (int)ms->y - MBMENU_PAD)
                 / MBMENU_ITEM_H;
        if (hv >= ctx->mbmenu_n)
            hv = -1;
        if (hv >= 0 && !sprach_mb_item_enabled(ctx, ctx->mbmenu_open, hv))
            hv = -1;                  /* disabled rows never highlight */
        if (hv != ctx->mbmenu_hover) {
            ctx->mbmenu_hover = hv;
            sprach_draw_mbmenu(ctx);
        }
    }

    if (cursor_moved) {
        int hv = sprach_dock_hit(ctx, ctx->mouse_x, ctx->mouse_y);
        if (hv != ctx->dock_hover) {
            ctx->dock_hover = hv;
            /* Eased lift: the hovered icon rises over ~120 ms instead
             * of jumping 4 px in one frame. */
            ua_motion_begin(&ctx->dock_lift, ctx->dock_lift_value,
                            hv >= 0 ? 4 : 0,
                            musr_sc_uptime(), 120, UA_EASE_OUT_CUBIC);
            ser_puts("[SPRACH] dock hover ");
            if (hv < 0) {
                ser_puts("none\n");
            } else {
                char d[4];
                int p = 0, v = hv;
                do { d[p++] = '0' + (char)(v % 10); v /= 10; } while (v > 0);
                while (p > 0)
                    ser_putc(d[--p]);
                ser_puts("\n");
            }
        }
    }

    /* Title-bar drag: while the left button is held on a window's
     * title bar, every cursor move re-positions that window so the
     * grab offset stays constant.  The surface follows directly
     * (x/y only — buffer and size don't change) plus a MOVE command
     * so Copland recomposites.  Skipped while a context menu is
     * open (sprach_rmenu_suspend_geometry already killed the
     * interaction; this belt-and-braces check keeps geometry frozen
     * even if a future menu path forgets to call it). */
    if (cursor_moved && !ctx->rmenu_mode && ctx->drag_win >= 0) {
        struct sprach_window *dw = &ctx->wins[ctx->drag_win];
        if (dw->slot >= 0 && !dw->hidden) {
            int nx = ctx->mouse_x - ctx->drag_dx;
            int ny = ctx->mouse_y - ctx->drag_dy;
            /* clamp: keep the title bar reachable inside the work
             * area — the user must always be able to grab it again */
            if (nx < -dw->w + 40)
                nx = -dw->w + 40;
            if (nx > SCREEN_W - 40)
                nx = SCREEN_W - 40;
            if (ny < WORK_AREA_Y)
                ny = WORK_AREA_Y;
            if (ny > SCREEN_H - TASKBAR_H - SPRACH_TITLE_H)
                ny = SCREEN_H - TASKBAR_H - SPRACH_TITLE_H;
            if (nx != dw->x || ny != dw->y) {
                dw->x = nx;
                dw->y = ny;
                ctx->shm->surfaces[dw->slot].x = nx;
                ctx->shm->surfaces[dw->slot].y = ny;
                copland_cmd_push(ctx->shm,
                                 COPLAND_CMD_MOVE_SURFACE,
                                 dw->slot, nx, ny, 0, 0, 0);
                ctx->shm->dirty = 1;
            }
        } else {
            ctx->drag_win = -1;
        }
    }

    /* Button release ends the drag (leave the window where it is). */
    if (!ctx->btn_was_down && ctx->drag_win >= 0)
        ctx->drag_win = -1;
    if (!ctx->btn_was_down && ctx->term_drag) {
        ctx->term_drag = 0;
        ser_puts("[SPRACH] TERM DRAG END\n");
    }
    if (!ctx->btn_was_down && ctx->client_drag_slot >= 0) {
        ctx->client_drag_slot = -1;
        ser_puts("[SPRACH] CLIENT DRAG END\n");
    }
    if (!ctx->btn_was_down && ctx->client_resize_slot >= 0) {
        ctx->client_resize_slot = -1;
        ser_puts("[SPRACH] CLIENT RESIZE END\n");
    }

    /* ── Corner-drag resize: while the left button is held in the
     * bottom-right grip zone, every cursor move re-sizes the
     * window so the corner tracks the cursor.  The paint code
     * writes through w->w/w->h strides, so a fresh paint after
     * each geometry change keeps the buffer consistent (the
     * maximize backing store is full-screen sized, so any
     * user-reachable geometry fits). */
    if (cursor_moved && !ctx->rmenu_mode && ctx->resize_win >= 0) {
        struct sprach_window *rw = &ctx->wins[ctx->resize_win];
        if (rw->slot >= 0 && !rw->hidden && !rw->maximized) {
            int ax = ctx->resize_axis;
            /* Start from the live rect and move only the edges the
             * grab selected; the opposite edges stay pinned, which is
             * what lets a left/top drag move the origin while the
             * window grows away from the cursor. */
            int nx = rw->x, ny = rw->y, nw = rw->w, nh = rw->h;
            int fixed_r = rw->x + rw->w;
            int fixed_b = rw->y + rw->h;
            if (ax == 0 || ax == 1 || ax == 6)
                nw = ctx->mouse_x - rw->x + ctx->resize_dw;
            if (ax == 0 || ax == 2 || ax == 7)
                nh = ctx->mouse_y - rw->y + ctx->resize_dh;
            if (ax == 3 || ax == 5 || ax == 7) {
                nx = ctx->mouse_x - ctx->resize_dl;
                nw = fixed_r - nx;
            }
            if (ax == 4 || ax == 5 || ax == 6) {
                ny = ctx->mouse_y - ctx->resize_dt;
                nh = fixed_b - ny;
            }
            /* Clip the rect to the work area first, then apply the
             * minimums (the 3 title buttons must always fit).  The
             * floors win when less room remains, exactly as before. */
            int area_r = SCREEN_W;
            int area_b = WORK_AREA_Y + WORK_AREA_H;
            if (nx < 0) {
                nw += nx;
                nx = 0;
            }
            if (ny < WORK_AREA_Y) {
                nh += ny - WORK_AREA_Y;
                ny = WORK_AREA_Y;
            }
            if (nx + nw > area_r)
                nw = area_r - nx;
            if (ny + nh > area_b)
                nh = area_b - ny;
            if (nw < 120) nw = 120;
            if (nh < SPRACH_TITLE_H + 40)
                nh = SPRACH_TITLE_H + 40;
            if (nx != rw->x || ny != rw->y ||
                nw != rw->w || nh != rw->h) {
                int idx = (int)(rw - ctx->wins);
                struct copland_surface *s =
                    &ctx->shm->surfaces[rw->slot];
                rw->buf = maximize_bufs[idx];
                rw->x = nx;
                rw->y = ny;
                rw->w = nw;
                rw->h = nh;
                s->x = nx;
                s->y = ny;
                s->w = nw;
                s->h = nh;
                s->buffer_ptr = (uint32_t)(uintptr_t)rw->buf;
                sprach_paint_window(ctx, rw);
                copland_cmd_push(ctx->shm,
                                 COPLAND_CMD_RESIZE_SURFACE,
                                 rw->slot, nw, nh, 0, 0, 0);
                copland_cmd_push(ctx->shm,
                                 COPLAND_CMD_MOVE_SURFACE,
                                 rw->slot, nx, ny, 0, 0, 0);
                ctx->shm->dirty = 1;
            }
        } else {
            ctx->resize_win = -1;
        }
    }
    if (!ctx->btn_was_down && ctx->resize_win >= 0) {
        ctx->resize_win = -1;
        ser_puts("[SPRACH] RESIZE END\n");
    }

    /* Terminal drag: same tracking, but on the Copland surface. */
    if (cursor_moved && !ctx->rmenu_mode && ctx->term_drag &&
        ctx->term_slot >= 0) {
        struct copland_surface *ts =
            &ctx->shm->surfaces[ctx->term_slot];
        if (ts->in_use && !ctx->term_maximized) {
            int nx = ctx->mouse_x - ctx->term_drag_dx;
            int ny = ctx->mouse_y - ctx->term_drag_dy;
            if (nx < -ts->w + 40)
                nx = -ts->w + 40;
            if (nx > SCREEN_W - 40)
                nx = SCREEN_W - 40;
            if (ny < WORK_AREA_Y)
                ny = WORK_AREA_Y;
            if (ny > SCREEN_H - TASKBAR_H - SPRACH_TITLE_H)
                ny = SCREEN_H - TASKBAR_H - SPRACH_TITLE_H;
            if (nx != (int)ts->x || ny != (int)ts->y) {
                ts->x = nx;
                ts->y = ny;
                copland_cmd_push(ctx->shm,
                                 COPLAND_CMD_MOVE_SURFACE,
                                 ctx->term_slot, nx, ny, 0, 0, 0);
                ctx->shm->dirty = 1;
            }
        } else {
            ctx->term_drag = 0;
        }
    }

    /* Client-surface drag (every foreign window that is not the
     * terminal): same 1:1 tracking, clamped so the title bar always
     * stays grabbable on screen. */
    if (cursor_moved && !ctx->rmenu_mode && ctx->client_drag_slot >= 0) {
        int cs = ctx->client_drag_slot;
        if (cs < COPLAND_MAX_SURFACES &&
            ctx->shm->surfaces[cs].in_use) {
            struct copland_surface *csf = &ctx->shm->surfaces[cs];
            int nx = ctx->mouse_x - ctx->client_drag_dx;
            int ny = ctx->mouse_y - ctx->client_drag_dy;
            if (nx < -(int)csf->w + 40)
                nx = -(int)csf->w + 40;
            if (nx > SCREEN_W - 40)
                nx = SCREEN_W - 40;
            if (ny < WORK_AREA_Y)
                ny = WORK_AREA_Y;
            if (ny > SCREEN_H - TASKBAR_H - SPRACH_TITLE_H)
                ny = SCREEN_H - TASKBAR_H - SPRACH_TITLE_H;
            if (nx != (int)csf->x || ny != (int)csf->y) {
                int pad = csf->shadow * 2 + 1;
                int ox = csf->x, oy = csf->y;
                csf->x = nx;
                csf->y = ny;
                /* Shared coordinates are authoritative. Publish both
                 * bounds together, including the lower shadow offset. */
                int left = nx < ox ? nx : ox;
                int top = ny < oy ? ny : oy;
                int right = (nx > ox ? nx : ox) + csf->w;
                int bottom = (ny > oy ? ny : oy) + csf->h;
                sp_damage_union(ctx->shm, cs, left-pad, top-pad,
                                right-left+2*pad, bottom-top+2*pad);
            }
        } else {
            ctx->client_drag_slot = -1;
        }
    }

    /* M2: Client-surface & terminal corner-drag resize (14x14 bottom-right grip). */
    if (cursor_moved && !ctx->rmenu_mode && ctx->client_resize_slot >= 0) {
        int rs = ctx->client_resize_slot;
        if (rs < COPLAND_MAX_SURFACES && ctx->shm->surfaces[rs].in_use) {
            struct copland_surface *rsf = &ctx->shm->surfaces[rs];
            int min_w = rsf->min_w > 0 ? rsf->min_w : 160;
            int min_h = rsf->min_h > 0 ? rsf->min_h : 100;
            int max_w = rsf->max_w > 0 ? rsf->max_w : (int)rsf->buffer_stride;
            int max_h = rsf->max_h > 0 ? rsf->max_h : WORK_AREA_H;
            if (max_w < min_w) max_w = (int)rsf->w;
            if (max_h < min_h) max_h = (int)rsf->h;
            int nw = ctx->mouse_x - (int)rsf->x + ctx->client_resize_dw;
            int nh = ctx->mouse_y - (int)rsf->y + ctx->client_resize_dh;
            if ((int)rsf->x + nw > SCREEN_W) nw = SCREEN_W - (int)rsf->x;
            if ((int)rsf->y + nh > WORK_AREA_Y + WORK_AREA_H)
                nh = WORK_AREA_Y + WORK_AREA_H - (int)rsf->y;
            if (nw < min_w) nw = min_w;
            if (nh < min_h) nh = min_h;
            if (nw > max_w) nw = max_w;
            if (nh > max_h) nh = max_h;
            if (nw != (int)rsf->w || nh != (int)rsf->h) {
                rsf->w = nw;
                rsf->h = nh;
                rsf->flags |= COPLAND_SURF_RESIZED;
                copland_cmd_push(ctx->shm, COPLAND_CMD_RESIZE_SURFACE,
                                 rs, nw, nh, 0, 0, 0);
                ctx->shm->dirty = 1;
            }
        } else {
            ctx->client_resize_slot = -1;
        }
    }

    /* Advance the open/close glide (every call = every main-loop
     * tick, ~5 ms; self-cancels if the user grabbed the window). */
    sprach_anim_tick(ctx);

    /* Eased dock lift: drive the hover elevation to its target and
     * mark the bar dirty for every frame it is still moving. */
    if (ctx->dock_lift.active) {
        int nv = ua_motion_value(&ctx->dock_lift, musr_sc_uptime());
        if (nv != ctx->dock_lift_value) {
            ctx->dock_lift_value = nv;
            ctx->shm->dirty = 1;
        }
        if (ua_motion_done(&ctx->dock_lift, musr_sc_uptime()))
            ctx->dock_lift.active = 0;
    }

    if (cursor_moved)
        m4k_update_cursor();
}
