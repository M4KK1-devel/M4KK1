/*
 * M4KK1 4P1 - usr/src/sprach/sp_stack.c
 * Description: Copland surface ordering and identity (2026-12-29).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "sprach_int.h"


/** Apply the relocation once, including the displaced owner on a swap. */
static int sp_remap(int value, int from, int to, int swap) {
	if (value == from)
		return to;
	if (swap && value == to)
		return from;
	return value;
}

/** Update slot-indexed state before the next focus or redraw decision. */
static void sp_relocate(struct sprach_ctx *ctx, int from, int to, int swap) {
	int *owners[] = {
		&ctx->term_slot, &ctx->clock_slot, &ctx->toast_slot,
		&ctx->menu_slot, &ctx->mbmenu_slot, &ctx->lp_slot,
		&ctx->panel_slot, &ctx->wmenu_slot,
		&ctx->client_drag_slot, &ctx->client_resize_slot, &focus_fg_slot
	};
	for (unsigned i = 0; i < sizeof(owners) / sizeof(owners[0]); i++)
		*owners[i] = sp_remap(*owners[i], from, to, swap);
	for (int i = 0; i < SPRACH_WINDOW_COUNT; i++)
		ctx->wins[i].slot = sp_remap(ctx->wins[i].slot, from, to, swap);
	for (int i = 0; i < SPRACH_CLIENT_MAX; i++)
		ctx->clients[i].slot = sp_remap(ctx->clients[i].slot, from, to, swap);
	for (int i = 0; i < ctx->alt_n; i++)
		ctx->alt_slot[i] = sp_remap(ctx->alt_slot[i], from, to, swap);

	int16_t displaced = ga_slot_app[to];
	ga_slot_app[to] = ga_slot_app[from];
	ga_slot_app[from] = swap ? displaced : -1;

	_Static_assert(COPLAND_MAX_SURFACES <= 32, "slot masks must fit uint32_t");
	uint32_t a = 1u << from, b = 1u << to;
	uint32_t hidden = ctx->sd_surf_mask;
	ctx->sd_surf_mask = (hidden & ~(a | b)) |
		((hidden & a) ? b : 0) | ((swap && (hidden & b)) ? a : 0);
	focus_seen_mask = (focus_seen_mask & ~a) | b | (swap ? a : 0);
}

/** Desktop and bars keep fixed slots outside the window order. */
static int sp_fixed(struct sprach_ctx *ctx, int slot) {
	return slot == desk_slot || slot == ctx->menubar_slot || slot == ctx->taskbar_slot;
}

/** Raise without reversing the order of the windows under a temporary panel. */
void sprach_raise_surface(struct sprach_ctx *ctx, int slot) {
	struct copland_surface *sf = ctx->shm->surfaces;
	if (slot < 0 || slot >= COPLAND_MAX_SURFACES ||
	    !sf[slot].in_use || sp_fixed(ctx, slot))
		return;

	int top = slot, free_slot = -1;
	for (int i = COPLAND_MAX_SURFACES - 1; i > slot; i--) {
		if (sp_fixed(ctx, i))
			continue;
		if (sf[i].in_use) {
			top = i;
			break;
		}
		free_slot = i;
	}
	if (top == slot)
		return;
	if (free_slot >= 0) {
		sf[free_slot] = sf[slot];
		sf[slot].in_use = 0;
		sp_relocate(ctx, slot, free_slot, 0);
		return;
	}

	/* Shift only the occupied suffix down to the nearest hole. When
	 * full, the raised window's original slot supplies that hole. */
	int hole = top;
	while (hole > slot && (sf[hole].in_use || sp_fixed(ctx, hole)))
		hole--;
	struct copland_surface raised = sf[slot];
	int at = hole;
	for (int i = hole + 1; i <= top; i++) {
		if (sp_fixed(ctx, i))
			continue;
		sf[at] = sf[i];
		sp_relocate(ctx, i, at, hole == slot);
		at = i;
	}
	sf[top] = raised;
	if (hole != slot) {
		sf[slot].in_use = 0;
		sp_relocate(ctx, slot, top, 0);
	}
}

/** Return the highest visible content slot. Ignore transient and shell layers. */
int sp_front_window(struct sprach_ctx *ctx) {
	for (int i = COPLAND_MAX_SURFACES - 1; i >= 0; i--) {
		struct copland_surface *sf = &ctx->shm->surfaces[i];
		if (!sf->in_use || !sf->buffer_ptr || !(sf->flags & COPLAND_SURF_VISIBLE))
			continue;
		if (i != desk_slot && i != ctx->taskbar_slot && i != ctx->menubar_slot &&
		    !(sf->flags & COPLAND_SURF_CHROME))
			return i;
	}
	return -1;
}
