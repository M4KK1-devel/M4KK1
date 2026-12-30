/*
 * M4KK1 4P1 - sprach_mode_stack.c
 * Description: Sprach stacking mode - overlapping windows, active on top
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "sprach.h"

/** A new workspace has no internal window focus. */
void sprach_mode_init(struct sprach_ctx *ctx) {
	ctx->active = -1;
}

/** Stacking has no timer-driven layout. */
void sprach_mode_tick(struct sprach_ctx *ctx) {
	(void)ctx;
}

/** Cycle only live windows on this desktop. Empty slots never take focus. */
void sprach_mode_key(struct sprach_ctx *ctx, unsigned char key) {
	if (key != ' ' && key != '\r' && key != '\n')
		return;
	for (int step = 1; step <= SPRACH_WINDOW_COUNT; step++) {
		int i = (ctx->active + step) % SPRACH_WINDOW_COUNT;
		struct sprach_window *w = &ctx->wins[i];
		if (w->hidden || w->desktop != ctx->desktop_idx ||
		    w->slot < 0 || w->slot >= COPLAND_MAX_SURFACES ||
		    !ctx->shm->surfaces[w->slot].in_use ||
		    !(ctx->shm->surfaces[w->slot].flags & COPLAND_SURF_VISIBLE))
			continue;
		ctx->active = i;
		sprach_raise_surface(ctx, w->slot);
		ctx->shm->dirty = 1;
		return;
	}
}

const char *sprach_mode_name(void) {
	return "stacking";
}
