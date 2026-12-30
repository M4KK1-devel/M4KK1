/*
 * M4KK1 4P1 - usr/src/sprach/sp_input.c
 * Description: Single-owner keyboard dispatch (2026-12-29).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "sprach_int.h"


/** Normalize letters without changing printable client input. */
static unsigned char sp_lower(unsigned char key) {
	return key >= 'A' && key <= 'Z' ? key + ('a' - 'A') : key;
}

/** Handle Sys chords. Unknown Sys keys are reserved for the shell. */
static void sp_super_key(struct sprach_ctx *ctx, unsigned char key, unsigned mods) {
	switch (sp_lower(key)) {
#ifdef SPRACH_FPS_DIAG
	case 'u':
		if (!ctx->lp_open && (mods & M4K_MOD_SHIFT))
			shm_set_ui_theme(!shm_ui_theme());
		break;
#endif
	case 's':
		if (mods & M4K_MOD_SHIFT)
			sp_sl_debug(ctx);
		break;
	case 'l':
		sprach_overlay_open(ctx, OVERLAY_LOCK);
		ser_puts("[SPRACH] Sys+L: lock screen\n");
		break;
	case 'n':
		if (ctx->clock_open && ctx->tray_mode == 1)
			sprach_clock_popup_close(ctx);
		else
			sprach_clock_popup_open(ctx, 1, SCREEN_W - CLOCK_POP_W - 8);
		ser_puts("[SPRACH] Sys+N: unified quick control + notifications\n");
		break;
	case 'r':
		if (ctx->lp_open && ctx->overlay_mode == OVERLAY_LAUNCHPAD)
			sprach_overlay_close(ctx);
		else
			sprach_overlay_open(ctx, OVERLAY_LAUNCHPAD);
		ser_puts("[SPRACH] Sys+R: launchpad (7x4)\n");
		break;
	case 'm':
		sprach_set_mobile_mode(ctx, !ctx->mobile_mode);
		break;
	case 'h':
		if ((mods & M4K_MOD_SHIFT) || key == 'H')
			sprach_headless_duress_terminal(ctx);
		break;
	case 'z':
		if (ctx->lp_open && ctx->overlay_mode == OVERLAY_BYPASS)
			sprach_overlay_close(ctx);
		else
			sprach_overlay_open(ctx, OVERLAY_BYPASS);
		ser_puts("[SPRACH] Sys+Z: Bypass overlay\n");
		break;
	}
}

/** Kernel chord codes precede printable letters and Ctrl translation. */
static int sp_shortcut(struct sprach_ctx *ctx, unsigned char key, unsigned mods) {
	switch (key) {
	case 0x03:
		sprach_alt_tab(ctx, 0);
		return 1;
	case 0x04:
		sprach_show_desktop(ctx);
		return 1;
	case 0x07:
		ctx->preview_desktop_mode = !ctx->preview_desktop_mode;
		sprach_show_desktop(ctx);
		ser_puts("[SPRACH] Sys+Shift+D: preview desktop\n");
		return 1;
	case 0x05:
		sprach_launch_fm(ctx);
		return 1;
	case 0x0E:
		if (ctx->lp_open && ctx->overlay_mode == OVERLAY_COVERFLOW)
			sprach_launchpad_key(ctx, '\t');
		else {
			ctx->cf_sel = 0;
			sprach_overlay_open(ctx, OVERLAY_COVERFLOW);
			ser_puts("[SPRACH] Sys+Tab: Coverflow open\n");
		}
		return 1;
	case 0x0F:
		if (!ctx->lp_open || (ctx->overlay_mode != OVERLAY_MISSION &&
							 ctx->overlay_mode != OVERLAY_VDESKS)) {
			sprach_overlay_open(ctx, OVERLAY_MISSION);
			ser_puts("[SPRACH] Sys+Space (1): desktop overview\n");
		} else if (ctx->overlay_mode == OVERLAY_MISSION) {
			sprach_overlay_open(ctx, OVERLAY_VDESKS);
			ser_puts("[SPRACH] Sys+Space (2): virtual desktops\n");
		} else {
			sprach_overlay_close(ctx);
		}
		return 1;
	}
	if (mods & M4K_MOD_SUPER) {
		sp_super_key(ctx, key, mods);
		return 1;
	}
	if (!(mods & M4K_MOD_ALT))
		return 0;
	if ((mods & M4K_MOD_CTRL) && sp_lower(key) == 't') {
		sprach_spawn_terminal(ctx);
		return 1;
	}
	if (mods & M4K_MOD_SHIFT) {
		for (int i = 0; i < 4; i++) {
			if (key == '1' + i || key == "!@#$"[i]) {
				sprach_switch_desktop(ctx, i);
				return 1;
			}
		}
	} else if (key >= '1' && key <= '9') {
		sprach_dock_activate(ctx, key - '1');
		return 1;
	}
	return 0;
}

/** Return true only if an open layer consumed Escape. */
static int sp_dismiss(struct sprach_ctx *ctx) {
	if (ctx->mbmenu_open)
		sprach_mbmenu_close(ctx);
	else if (ctx->menu_open)
		sprach_app_menu_toggle(ctx, 0);
	else if (ctx->rmenu_mode == 4) {
		sprach_wmenu_toggle(ctx, 0);
		ctx->rmenu_mode = 0;
		ctx->rmenu_win = -1;
		ctx->rmenu_is_term = 0;
	} else if (ctx->panel_open)
		sprach_app_panel_toggle(ctx, 0, 0);
	else if (ctx->clock_open)
		sprach_clock_popup_close(ctx);
	else
		return 0;
	return 1;
}

/** Route a single key to the locked session, shell, or focused client. */
static void sp_dispatch_key(struct sprach_ctx *ctx, unsigned char key, unsigned mods) {
	const unsigned ctrl_alt = M4K_MOD_CTRL | M4K_MOD_ALT;
	if (!key)
		return;
	if (ctx->lp_open && ctx->overlay_mode == OVERLAY_LOCK) {
		if (!(mods & (M4K_MOD_SUPER | ctrl_alt)))
			sprach_launchpad_key(ctx, key);
		return;
	}
	if (sp_shortcut(ctx, key, mods))
		return;
	if (ctx->lp_open) {
		sprach_launchpad_key(ctx, key);
		return;
	}
	if (key >= 0xF4 && key <= 0xF7)
		return;
	if (sprach_rmenu_key_nav(ctx, key) || (key == 0x1B && sp_dismiss(ctx)))
		return;
	if ((mods & ctrl_alt) == ctrl_alt && sp_lower(key) == 'q') {
		ser_puts("[SPRACH] quitting (Ctrl+Alt+Q)\n");
		m4k_exit(0);
		return;
	}
	if (key == 0x1C || key == 0x1D) {
		sprach_fm_key(ctx, key);
		return;
	}
	if (sprach_ga_key(ctx, key, mods))
		return;

	unsigned char code = key;
	if ((mods & M4K_MOD_CTRL) && sp_lower(key) >= 'a' && sp_lower(key) <= 'z')
		code = sp_lower(key) - 'a' + 1;
	int slot = ctx->term_slot;
	if (ctx->active < 0 && focus_fg_slot < 0 && !ctx->term_hidden &&
	    ctx->term_desktop == ctx->desktop_idx && slot >= 0 &&
	    sp_front_window(ctx) == slot) {
		if ((mods & M4K_MOD_CTRL) && key == ' ')
			code = 0;
		if ((mods & M4K_MOD_CTRL) && key == '[')
			code = 0x1B;
		sprach_terminal_key(ctx, code);
		return;
	}
	if (!sprach_fm_key(ctx, code))
		sprach_mode_key(ctx, key);
}

/** Bound each drain so a key repeat stream cannot starve mouse events. */
int sp_poll_keys(struct sprach_ctx *ctx) {
	struct m4k_keyboard_event event;
	int n = 0;
	while (n < 32 && m4k_get_keyboard_event(&event)) {
		sp_dispatch_key(ctx, event.ascii_char, event.modifiers);
		n++;
	}
	return n;
}
