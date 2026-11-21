/*
 * M4KK1 4P1 - sprach_mode_stack.c
 * Description: Sprach stacking mode - overlapping windows, active on top
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * Windows overlap diagonally.  Copland composites surfaces in slot
 * order (back to front), so "raise" = move the surface struct to the
 * highest in-use slot.  The active window cycles automatically and on
 * SPACE/ENTER.
 */

#include "sprach.h"

void sprach_mode_init(struct sprach_ctx *ctx)
{
    /* No demo windows at boot.
     *
     * This used to create three decorative 256x192 windows at fixed
     * offsets.  They were never backed by a process, so the dock
     * advertised three running applications that did not exist, and
     * Alt+Tab could raise one of them as an empty untitled rectangle
     * with no content.  A daily-driver desktop must start empty: the
     * dock is the entry point, and every window in it must belong to a
     * real process.
     *
     * The slots stay available (SPRACH_WINDOW_COUNT) for windows that
     * are created later by the normal launch path. */
    ctx->active = -1;
}

/* Raise window idx to the top of the composite order.
 *
 * This used to reimplement the raise with a raw surface-struct swap that
 * only stepped over the menubar and the taskbar, so the "top" slot it
 * picked was normally a client window, the clock popup, the launchpad or
 * the app panel.  Swapping a demo window with one of those moved that
 * surface's pixels into the window's old slot while every ctx owner
 * (term_slot / clock_slot / menu_slot / lp_slot / panel_slot / wmenu_slot
 * and the other windows) kept pointing at the old number, so SPACE/ENTER
 * scrambled the chrome.  sprach.c already has the chrome-aware raiser —
 * it relocates into a free slot above the stack and re-points every
 * tracked owner — so delegate to it instead of duplicating the logic. */
static void sprach_raise(struct sprach_ctx *ctx, int idx)
{
    struct sprach_window *w = &ctx->wins[idx];

    if (w->slot < 0)
        return;

    /* sprach_raise_surface() re-points w->slot itself. */
    sprach_raise_surface(ctx, w->slot);
}

static void sprach_activate(struct sprach_ctx *ctx, int idx)
{
    ctx->active = idx;
    sprach_raise(ctx, idx);
}

void sprach_mode_tick(struct sprach_ctx *ctx)
{
    (void)ctx;
}

void sprach_mode_key(struct sprach_ctx *ctx, unsigned char key)
{
    if (key == ' ' || key == '\r' || key == '\n')
        sprach_activate(ctx, (ctx->active + 1) % SPRACH_WINDOW_COUNT);
}

const char *sprach_mode_name(void)
{
    return "stacking";
}
