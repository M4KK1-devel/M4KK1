/*
 * M4KK1 4P1 - usr/src/sprach/sp_init.c
 * Description: Sprach session startup (2026-12-29).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "sprach_int.h"

/* Move every pixel buffer out of .bss into the surface arena so the
 * compositor (a separate address space) can read it.  One slot per
 * buffer; taskbar + menubar share a slot so the chrome pool that
 * spans them stays contiguous.  Returns 0, or -1 with a serial
 * diagnostic if the arena is exhausted (the caller exits). */
static int sprach_alloc_surfaces(void)
{
	sp_chrome_slot = m4k_surface_pixels(SCREEN_W, TASKBAR_H + MENUBAR_H);
	if (sp_chrome_slot) {
		taskbar_buf = sp_chrome_slot;
		menubar_buf = sp_chrome_slot + SCREEN_W * TASKBAR_H;
	} else {
		taskbar_buf = NULL;
		menubar_buf = NULL;
	}
	mbmenu_buf = m4k_surface_pixels(MBMENU_W,
									MBMENU_PAD * 2 + MBMENU_ITEM_H * MBMENU_MAX_ITEMS);
	clock_popup_buf = m4k_surface_pixels(CLOCK_POP_W, ABOUT_POP_H);
	toast_buf = m4k_surface_pixels(TOAST_W, TOAST_H);
	app_menu_buf = m4k_surface_pixels(APP_MENU_W, APP_MENU_H);
	app_panel_buf = m4k_surface_pixels(APP_PANEL_W, APP_PANEL_H);
	lp_buf = m4k_surface_pixels(LP_W, LP_H);
	desk_buf = m4k_surface_pixels(SCREEN_W, WORK_AREA_H);
	wmenu_buf = m4k_surface_pixels(WMENU_W, WMENU_H);

	if (!sp_aqua_alloc_cache() || !taskbar_buf || !menubar_buf || !mbmenu_buf || !clock_popup_buf
		|| !toast_buf || !app_menu_buf || !app_panel_buf || !lp_buf
		|| !desk_buf || !wmenu_buf)
		goto fail;
	return 0;
fail:
	ser_puts("[SPRACH] surface arena allocation failed\n");
	return -1;
}


/** Nonzero defaults for the single zero-initialized session. */
static void sp_session_defaults(struct sprach_ctx *ctx) {
	ctx->dir = 1;
	ctx->taskbar_slot = -1;
	ctx->menubar_slot = -1;
	ctx->mouse_x = SCREEN_W / 2;
	ctx->mouse_y = SCREEN_H / 2;
	ctx->resize_win = -1;
	ctx->last_title_win = -1;
	ctx->term_slot = -1;
	ctx->term_pid = -1;
	ctx->last_tbar_active = -999;
	ctx->last_tbar_win = 0xFFFFFFFFu;
	ctx->menu_last_second = -1;
	ctx->clock_slot = -1;
	ctx->clock_y = MENUBAR_H;
	ctx->clock_last_sec = -1;
	ctx->vol_level = 70;
	/* Notification centre: the toast surface is created lazily by the
	 * first sprach_notify() (there is nothing to say during WM init). */
	ctx->toast_slot = -1;
	ctx->menu_slot = -1;
	ctx->mbmenu_slot = -1;
	ctx->mbmenu_hover = -1;
	ctx->panel_slot = -1;
	ctx->lp_slot = -1;
	ctx->overlay_mode = OVERLAY_NONE;
	ctx->brightness = 67;
	ctx->focus_mb_painted = -999;
	ctx->ap_radius = 8;
	ctx->ap_gaps_in = 4;
	ctx->ap_gaps_out = 8;
	ctx->ap_dyn_opacity = 1;
	ctx->ap_blur_passes = 2;
	ctx->ap_blur_size = 4;
	ctx->ap_active_border = 0x000A84FFu;
	ctx->ap_inactive_border = 0x008A929Eu;
	ctx->mb_hover_zone = -1;
	ctx->fm_pid = -1;
	for (int wi = 0; wi < SPRACH_WINDOW_COUNT; wi++) {
		ctx->wins[wi].slot = -1;
	}
	ctx->dock_hover = -1;
	ctx->dock_hover_painted = -2;
	ctx->menu_hover_painted = -2;
	ctx->alt_sel = -1;
	for (int ci = 0; ci < SPRACH_CLIENT_MAX; ci++) {
		ctx->clients[ci].slot = -1;
		ctx->clients[ci].nx = ctx->clients[ci].ny = 0;
		ctx->clients[ci].nw = ctx->clients[ci].nh = 0;
		ctx->clients[ci].app = -1;
	}
	sprach_ga_bind_reset();
	ctx->rmenu_sel_icon = -1;
	ctx->rmenu_win = -1;
	ctx->rmenu_hover = -1;
	ctx->rmenu_sel = -1;
	ctx->wmenu_slot = -1;
	ctx->drag_win = -1;
	ctx->client_drag_slot = -1;
	ctx->client_resize_slot = -1;
	ctx->last_ui_theme = shm_ui_theme();

	for (int i = 0; i < SPRACH_ANIM_MAX; i++)
		ctx->anims[i].win = -1;

	struct m4k_session_info sessions[4];
	if (m4k_get_session_list(sessions, 4) <= 0)
		m4k_register_session("tty0", (uint32_t)musr_sc_getpid(), "makk1");
	sprach_cfg_load(ctx);
	sprach_mode_init(ctx);
}

/** Bind protocol chrome before creating the legacy overlay layers. */
static void sp_create_layers(struct sprach_ctx *ctx) {
	sp_proto_ready = (sprach_proto_connect() == 0);
	if (sp_proto_ready)
		ser_puts("[SPRACH] WM identity claimed (new protocol)\n");
	else
		ser_puts("[SPRACH] new protocol unavailable, legacy surfaces\n");
	if (sp_proto_ready) {
		/* Chrome on the new protocol: menubar (top) then taskbar
		 * (bottom; created last → higher z in the legacy pass too,
		 * irrelevant here since these live outside the shm slots). */
		if (sprach_proto_chrome(&sp_id_mb_surf, &sp_id_mb_buf,
								(uint32_t)(uintptr_t)menubar_buf,
								0, 0, SCREEN_W, MENUBAR_H) == 0
			&& sprach_proto_chrome(&sp_id_tb_surf, &sp_id_tb_buf,
								   (uint32_t)(uintptr_t)taskbar_buf,
								   0, SCREEN_H - TASKBAR_H,
								   SCREEN_W, TASKBAR_H) == 0) {
			ctx->menubar_slot = -2;   /* sentinel: proto-backed */
			ctx->taskbar_slot = -2;
		} else {
			sp_proto_ready = 0;
			ser_puts("[SPRACH] chrome surface creation failed,"
					 " legacy fallback\n");
		}
	}
	if (!sp_proto_ready) {
		if (sprach_create_taskbar(ctx) != 0)
			ser_puts("[SPRACH] warning: taskbar creation failed\n");
		if (sprach_create_menubar(ctx) != 0)
			ser_puts("[SPRACH] warning: menubar creation failed\n");
	}
	/* Desktop icon layer FIRST: the legacy compositor paints in slot
	 * order, so the lowest slot (created first) is the bottom-most
	 * surface — windows opened later always composite above it. */
	if (sprach_desktop_create(ctx) != 0)
		ser_puts("[SPRACH] warning: desktop icon layer creation failed\n");
	else
		ser_puts("[SPRACH] desktop icon layer ready\n");
	if (sprach_create_clock_popup(ctx) != 0)
		ser_puts("[SPRACH] warning: clock popup creation failed\n");
	if (sprach_create_app_menu(ctx) != 0)
		ser_puts("[SPRACH] warning: app menu creation failed\n");
	if (sprach_create_wmenu(ctx) != 0)
		ser_puts("[SPRACH] warning: window menu creation failed\n");
	if (sprach_create_launchpad(ctx) != 0)
		ser_puts("[SPRACH] warning: launchpad creation failed\n");

	sprach_app_catalog_check();
	sprach_appearance_sync(ctx);
	sprach_lock_load_users(ctx);
}

/** The first commit binds the protocol surfaces. Publish their pixels afterwards. */
static void sp_first_frame(struct sprach_ctx *ctx) {
	/* Initial full draw + composite */
	{
		int live = 0;
		for (int i = 0; i < SPRACH_WINDOW_COUNT; i++)
			if (ctx->wins[i].slot >= 0 && !ctx->wins[i].hidden)
				live++;
		ser_puts("[SPRACH] painting initial scene (");
		print_u32((uint32_t)live);
		ser_puts(" windows)\n");
	}
	for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
		if (ctx->wins[i].slot >= 0 && !ctx->wins[i].hidden)
			sprach_paint_window(ctx, &ctx->wins[i]);
	}
	ser_puts("[SPRACH] Dock init OK (taskbar painted, proto=");
	ser_puts(sp_proto_ready ? "1" : "0");
	ser_puts(", slot=");
	print_u32((uint32_t)ctx->taskbar_slot);
	ser_puts(")\n");
	sprach_draw_taskbar(ctx);
	ser_puts("[SPRACH] Bar init OK (menubar painted, slot=");
	print_u32((uint32_t)ctx->menubar_slot);
	ser_puts(")\n");
	sprach_draw_menubar(ctx);
	sprach_commit_layout(ctx);
	sprach_draw_taskbar(ctx);
	sprach_draw_menubar(ctx);
	sprach_commit_layout(ctx);
	ctx->shm->dirty = 1;
}

/** Send a notification after the first frame has been published. */
static void sp_ready_notice(struct sprach_ctx *ctx) {
	char up[24] = "RAM: ";
	int k = 5;
	struct sysinfo si;
	uint32_t mb = 0;
	if (musr_sc_sysinfo(&si) == 0)
		mb = si.total_ram / (1024u * 1024u);
	k = pop_dec(up, k, 20, mb);
	up[k++] = ' ';
	up[k++] = 'M';
	up[k++] = 'B';
	up[k] = 0;
	sprach_notify(ctx, "M4KK1 4P1 desktop ready", up);
}

/** Start a desktop without draining login input while waiting for Copland. */
int sp_start_session(struct sprach_ctx *ctx) {
	if (sprach_alloc_surfaces() != 0)
		return -1;
	/* Read foreign clients' pixels (terminal, fm, guiapp): see every
	 * live surface slot. */
	m4k_surface_attach_all();
	icons_init();
	ser_puts("[SPRACH] ================================\n");
	ser_puts("[SPRACH] Window manager starting (mode: ");
	ser_puts(sprach_mode_name());
	ser_puts(")...\n");

	ctx->shm = copland_shm_get();
	for (int guard = 0; !ctx->shm->ready; guard++) {
		if (guard >= 2000000) {
			ser_puts("[SPRACH] timeout waiting for Copland\n");
			return -1;
		}
		m4k_yield();
	}
	sp_session_defaults(ctx);
	sp_create_layers(ctx);
	if (m4k_display_route(M4K_DISPLAY_QUERY, 0) > 0)
		sp_sl_dock(ctx);
	sp_first_frame(ctx);
	ser_puts("[SPRACH] mode '");
	ser_puts(sprach_mode_name());
	ser_puts("' initialized\n");
#ifdef SPRACH_FPS_DIAG
	ser_puts("[SPRACH] ready ms=");
	print_u32(musr_sc_uptime());
	ser_puts("\n");
#endif
	ser_puts("[SPRACH] Entering main loop\n");
	sp_ready_notice(ctx);
	return 0;
}
