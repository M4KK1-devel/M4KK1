/*
 * M4KK1 4P1 - usr/src/sprach/sp_frame.c
 * Description: Desktop invalidation and frame publication (2026-12-29).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "sprach_int.h"

/* Merge a screen-space dirty rect into shm->surfaces[slot] without clobbering
 * any existing pending damage on that surface. */
void sp_damage_union(struct copland_shm *shm, int slot,
							int x, int y, int w, int h)
{
	if (!shm || slot < 0 || slot >= COPLAND_MAX_SURFACES || w <= 0 || h <= 0)
		return;
	struct copland_surface *s = &shm->surfaces[slot];
	if (s->dmg_w > 0 && s->dmg_h > 0) {
		int x0 = s->dmg_x < x ? s->dmg_x : x;
		int y0 = s->dmg_y < y ? s->dmg_y : y;
		int x1 = (s->dmg_x + s->dmg_w) > (x + w) ? (s->dmg_x + s->dmg_w) : (x + w);
		int y1 = (s->dmg_y + s->dmg_h) > (y + h) ? (s->dmg_y + s->dmg_h) : (y + h);
		s->dmg_x = x0;
		s->dmg_y = y0;
		s->dmg_w = x1 - x0;
		s->dmg_h = y1 - y0;
	} else {
		s->dmg_x = x;
		s->dmg_y = y;
		s->dmg_w = w;
		s->dmg_h = h;
	}
}


/** Sample the RTC periodically and interpolate using monotonic uptime. */
static int sp_second(uint32_t now_ms) {
	static int rtc_base_epoch = -1;
	static uint32_t rtc_base_ms = 0;
	if (rtc_base_epoch < 0 || (now_ms - rtc_base_ms) >= 30000u) {
		rtc_base_epoch = musr_sc_time();
		if (rtc_base_epoch < 0)
			rtc_base_epoch = 0;
		rtc_base_ms = now_ms;
	}
	return (rtc_base_epoch + (int)((now_ms - rtc_base_ms) / 1000u)) % 86400;
}

/** Coalesce appearance and wallpaper changes into one background paint. */
static int sp_background(struct sprach_ctx *ctx, uint32_t now, int busy, int theme_changed) {
	static uint32_t last_sync, last_dynamic, wallpaper = 0xffffffffu;
	uint32_t period = ctx->ap_conf_loaded ? 5000u : 30000u;
	if (theme_changed || (!busy && now - last_sync >= period)) {
		last_sync = now;
		sprach_appearance_sync(ctx);
	}
	uint32_t current = shm_wallpaper_theme();
	if (current != wallpaper || theme_changed) {
		if (current != wallpaper && current >= 9) {
			sprach_pref_wallpaper_read();
			sp_m4v_load(sp_dyn_m4v_path);
		}
		wallpaper = current;
		last_dynamic = now;
		sprach_desktop_paint(ctx);
		return 1;
	}
	if (current >= 6 && !busy && !ctx->lp_open && !ctx->term_maximized &&
	    now - last_dynamic >= 160u) {
		sp_dyn_phase++;
		last_dynamic = now;
		sprach_desktop_paint(ctx);
	}
	return 0;
}

/** Paint internal windows only when their layout or content changes. */
static int sp_windows(struct sprach_ctx *ctx, int repaint) {
	int visible = 0;
	for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
		struct sprach_window *w = &ctx->wins[i];
		if (w->slot < 0 || w->hidden)
			continue;
		visible = 1;
		if (repaint)
			SP_TIMED(SP_PAINT, sprach_paint_window(ctx, w));
	}
	return visible;
}

/** Protocol bars use the desktop as a carrier for screen-space damage. */
static void sp_bar_damage(struct sprach_ctx *ctx, int slot, int y, int height) {
	if (slot < 0)
		slot = desk_slot;
	if (slot < 0)
		ctx->shm->dirty = 1;
	else
		sp_damage_union(ctx->shm, slot, 0, y, SCREEN_W, height);
}

/** Update layout and publish damage. Return whether a mode needs continuous ticks. */
int sp_render_frame(struct sprach_ctx *ctx, uint32_t now, int busy) {
	int old_active = ctx->active;
	int old_offs   = ctx->offs;
	int old_dir    = ctx->dir;
	sprach_mode_tick(ctx);
	int layout_changed = (ctx->active != old_active ||
						  ctx->offs   != old_offs   ||
						  ctx->dir    != old_dir);

	uint32_t theme = shm_ui_theme();
	int changed = theme != ctx->last_ui_theme;
	ctx->last_ui_theme = theme;
	int background = sp_background(ctx, now, busy, changed);
	int second = sp_second(now);
	int tick = second != ctx->menu_last_second;
	int animate = ctx->tick % SPRACH_ANIM_TICKS == 0;
	int visible = sp_windows(ctx, layout_changed || tick || animate || changed);

	int bottom = sprach_taskbar_dirty(ctx) || background;
	int top = tick || background || sprach_menubar_hover_dirty(ctx);
	if (bottom)
		SP_TIMED(SP_TASKBAR, sprach_draw_taskbar(ctx));
	if (top) {
		ctx->menu_last_second = second;
		SP_TIMED(SP_MENUBAR, sprach_draw_menubar(ctx));
	}
	if (ctx->clock_open && ctx->clock_slot >= 0 && (changed || tick)) {
		sprach_draw_clock_popup(ctx);
		ctx->clock_last_sec = second;
	}
	if (ctx->lp_open && (changed || (tick && ctx->overlay_mode == OVERLAY_LOCK)))
		sprach_draw_launchpad(ctx);
	if (changed && ctx->panel_open)
		sprach_draw_app_panel(ctx);
	if (changed && ctx->menu_open)
		sprach_draw_app_menu(ctx);

	if (layout_changed)
		sprach_commit_layout(ctx);
	if (layout_changed || background || (visible && (tick || animate)) ||
	    (top && bottom) || ((top || bottom) && (ctx->clock_open || ctx->lp_open)))
		ctx->shm->dirty = 1;
	else if (top)
		sp_bar_damage(ctx, ctx->menubar_slot, 0, MENUBAR_H);
	else if (bottom)
		sp_bar_damage(ctx, ctx->taskbar_slot, SCREEN_H - TASKBAR_H, TASKBAR_H);
	return visible;
}
