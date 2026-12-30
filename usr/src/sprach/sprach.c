/*
 * M4KK1 4P1 - usr/src/sprach/sprach.c
 * Description: Sprach window manager module (sprach.c).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "sprach_int.h"

/* Globals required by the m4sh.h ABI */
int out_fd = 1;
char cwd[256] = "/";


/** Reconcile live clients before focus, layout and keyboard routing. */
static void sp_poll_session(struct sprach_ctx *ctx) {
	ctx->tick++;
	sprach_toast_poll(ctx);
	sprach_poll_terminal(ctx);
	sprach_poll_new_clients(ctx);
	sprach_clients_sync(ctx);
	sprach_alt_tick(ctx);
	if ((ctx->tick & 15u) == 0) {
		int status;
		while (m4k_waitpid(-1, &status, 1 /* WNOHANG */) > 0) {
			/* Release exited children before reopening an application. */
		}
	}
}

/** Keep the interactive cadence for 400 ms after the latest input. */
static int sp_busy(struct sprach_ctx *ctx, uint32_t now, uint32_t last_input) {
	return ctx->drag_win >= 0 || ctx->resize_win >= 0 || ctx->term_drag ||
		ctx->client_drag_slot >= 0 || ctx->client_resize_slot >= 0 ||
		ctx->btn_was_down || ctx->btn2_was_down || now - last_input < 400u;
}

/** Yield on live scenes and park briefly when nothing is animating. */
static void sp_pace(struct sprach_ctx *ctx, int active) {
	if (!active && !ctx->alt_open && !ctx->lp_open && !ctx->menu_open &&
	    !ctx->clock_open && !ctx->shm->dirty && shm_wallpaper_theme() < 6) {
		for (int i = 0; i < SPRACH_ANIM_MAX; i++)
			active |= ctx->anims[i].win != -1;
		if (!active) {
			m4k_sleep(4);
			return;
		}
	}
	m4k_yield();
}

/** A process owns one zero-initialized session for its entire lifetime. */
void _start(void) {
	static struct sprach_ctx session;
	struct sprach_ctx *ctx = &session;
	if (sp_start_session(ctx) != 0)
		m4k_exit(1);

	uint32_t last_input = musr_sc_uptime();
	for (;;) {
		sp_poll_session(ctx);
#ifdef SPRACH_DIAG
		if ((ctx->tick % 100) == 0) {
			struct sysinfo si;
			uint32_t t0 = (uint32_t)musr_sc_time();
			musr_sc_sysinfo(&si);
			ser_puts("[DIAG] tick=");
			print_u32(ctx->tick);
			ser_puts(" t=");
			print_u32(t0);
			ser_puts(" used=");
			print_u32(si.used_ram / 1024);
			ser_puts("K proc=");
			print_u32(si.process_count);
			ser_puts(" hb=");
			print_u32(ctx->shm->heartbeat);
			ser_puts("\n");
		}
#endif
		uint32_t now = musr_sc_uptime();
		sp_sl_poll(ctx, now);
		int busy = sp_busy(ctx, now, last_input);
		int live = sp_render_frame(ctx, now, busy);
		ctx->shm->heartbeat++;

		int keys, x = ctx->mouse_x, y = ctx->mouse_y;
		SP_TIMED(SP_KEYS, keys = sp_poll_keys(ctx));
		SP_TIMED(SP_MOUSE, sprach_handle_mouse(ctx));
		if (keys || x != ctx->mouse_x || y != ctx->mouse_y ||
		    ctx->btn_was_down || ctx->btn2_was_down) {
			last_input = musr_sc_uptime();
			busy = 1;
		}
#ifdef SPRACH_FPS_DIAG
		sp_diag_end(ctx);
#endif
		sp_pace(ctx, busy || live);
	}
}
