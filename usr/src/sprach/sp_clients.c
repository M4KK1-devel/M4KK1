/*
 * M4KK1 4P1 - usr/src/sprach/sp_clients.c
 * Description: Sprach window manager module (sp_clients.c).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "sprach_int.h"

/* ── Terminal client window ──
 *
 * Ctrl+Alt+T (detected in the keyboard path) forks a child that execs
 * /bin/terminal at 0xC00000 — a separate flat-address-space process
 * whose code/data never overlap Sprach's 0x1100000 zone, mirroring how
 * Copland (0x600000) forks Sprach (0x1100000).  The terminal owns its
 * surface's pixel buffer and paints both chrome and the 80×25 grid.
 * Sprach only tracks the slot, routes chrome clicks, raises it in
 * z-order and forwards keystrokes through the term_mailbox ring. */

void sprach_spawn_terminal(struct sprach_ctx *ctx)
{
    if (ctx->term_slot >= 0) {
        ser_puts("[SPRACH] terminal already running\n");
        return;
    }
    /* A stale pid whose child died before registering its surface would
     * block relaunch forever; allow a retry once the spawn timeouts. */
    if (ctx->term_pid > 0) {
        ser_puts("[SPRACH] terminal pid stale (retrying)\n");
        m4k_kill(ctx->term_pid, 2 /* SIGKILL */);
        ctx->term_pid = -1;
    }
    ser_puts("[SPRACH] Ctrl+Alt+T: launching /bin/terminal...\n");
    int pid = musr_sc_fork();
    if (pid == 0) {
        /* Child: become the terminal emulator */
        int r = m4k_spawn("/bin/terminal", 0);
        ser_puts("[SPRACH] terminal spawn failed (ret=");
        print_u32((uint32_t)r);
        ser_puts(")\n");
        m4k_exit(1);
    }
    if (pid < 0) {
        ser_puts("[SPRACH] terminal fork failed\n");
        return;
    }
    ctx->term_pid = pid;
    ctx->term_slot = -1;
    ctx->term_buf = 0;
    ctx->term_hidden = 0;
    ctx->term_maximized = 0;
    ctx->term_spawn_tick = ctx->tick;
    ser_puts("[SPRACH] terminal pid=");
    print_u32((uint32_t)pid);
    ser_puts("\n");
}

/* Find the terminal's surface: the mailbox announces the process, the
 * surface is the first in-use slot Sprach does not own that is not the
 * taskbar/menubar.  Called every frame; cheap scan over 16 slots. */
void sprach_poll_terminal(struct sprach_ctx *ctx)
{
    struct term_mailbox *mb = (struct term_mailbox *)TERM_MAILBOX_BASE;
    if (ctx->term_slot >= 0) {
        /* Terminal was killed / closed: its surface vanishes.  If it
         * held focus, fall back to the next window (raised, logged). */
        if (!ctx->shm->surfaces[ctx->term_slot].in_use) {
            int had_focus = ctx->active < 0 && focus_fg_slot < 0;
            ser_puts("[SPRACH] terminal surface gone\n");
            ctx->term_slot = -1;
            ctx->term_buf = 0;
            ctx->term_pid = -1;
            if (had_focus)
                sprach_focus_fallback(ctx);
        }
        return;
    }
    /* Stale-spawn timeout.  The forked child can die before it
     * announces itself (missing /bin/terminal, a crash during
     * init), leaving term_pid set and the mailbox magic untouched;
     * the WM then answers the next launch with "already running"
     * for a window that does not exist.  term_spawn_tick was
     * declared for exactly this read and was never read. */
    if (mb->magic != TERM_MAILBOX_MAGIC && ctx->term_pid > 0 &&
        (uint32_t)(ctx->tick - ctx->term_spawn_tick) > 300u) {
        ser_puts("[SPRACH] terminal spawn timed out (pid ");
        print_u32((uint32_t)ctx->term_pid);
        ser_puts("), reaping\n");
        m4k_kill(ctx->term_pid, 2 /* SIGKILL */);
        ctx->term_pid = -1;
        ctx->term_spawn_tick = 0;
    }
    if (mb->magic != TERM_MAILBOX_MAGIC)
        return;   /* no terminal process yet */
    if (mb->surf_w == 0 || mb->surf_h == 0)
        return;   /* terminal alive but its surface is not up yet */

    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (!ctx->shm->surfaces[i].in_use)
            continue;
        /* Claim ONLY the surface the terminal announced — boot demo
         * windows (800x528) used to get adopted here and the real
         * terminal (680x456) stayed unclaimed. */
        if (ctx->shm->surfaces[i].w != (int)mb->surf_w ||
            ctx->shm->surfaces[i].h != (int)mb->surf_h)
            continue;
        if (i == ctx->taskbar_slot || i == ctx->menubar_slot)
            continue;
        if (i == ctx->clock_slot || i == ctx->menu_slot ||
            i == ctx->lp_slot)
            continue;   /* our own popup surfaces */
        int ours = 0;
        for (int j = 0; j < SPRACH_WINDOW_COUNT; j++)
            if (ctx->wins[j].slot == i)
                ours = 1;
        if (ours)
            continue;
        /* A surface with a pixel buffer that Sprach did not create.
         * Guard against transient half-created surfaces from other
         * clients: require a plausible window size. */
        if (ctx->shm->surfaces[i].w < 50 ||
            ctx->shm->surfaces[i].h < 50)
            continue;
        ctx->term_slot = i;
        ctx->term_buf = ctx->shm->surfaces[i].buffer_ptr;
        ctx->term_hidden = 0;
        ctx->term_maximized = 0;
        /* The terminal belongs to the desktop it was opened on —
         * switching away must hide it (was hard-pinned to 0, so the
         * terminal showed on every desktop). */
        ctx->term_desktop = ctx->desktop_idx;
        ctx->term_normal_x = ctx->shm->surfaces[i].x;
        ctx->term_normal_y = ctx->shm->surfaces[i].y;
        ctx->term_normal_w = ctx->shm->surfaces[i].w;
        ctx->term_normal_h = ctx->shm->surfaces[i].h;
        ser_puts("[SPRACH] terminal window registered (slot=");
        print_u32((uint32_t)i);
        ser_puts(") @ ");
        print_u32((uint32_t)ctx->shm->surfaces[i].x);
        ser_puts(",");
        print_u32((uint32_t)ctx->shm->surfaces[i].y);
        ser_puts(" ");
        print_u32((uint32_t)ctx->shm->surfaces[i].w);
        ser_puts("x");
        print_u32((uint32_t)ctx->shm->surfaces[i].h);
        ser_puts(")\n");
        sprach_focus_foreign(ctx, i);
        return;
    }
}

/* ── New-client focus policy ──
 * A freshly launched client (fm / guiapp suite / altr2) registers its
 * surface asynchronously: it appears in the shm slot table with a
 * plausible size and a client-owned pixel buffer.  Focus policy: a
 * NEW window takes the focus (activate + raise) the moment it is
 * first seen — this is what makes the just-launched app receive its
 * keystrokes (ga_key dispatches by top-most surface) instead of the
 * keystrokes leaking to the terminal.  One-shot per slot via the
 * seen bitmask; slot swaps by raise_surface do not re-trigger because
 * the client identity (w×h) moved with the struct. */

int sprach_slot_is_ours(struct sprach_ctx *ctx, int i)
{
    if (i < 0 || i >= COPLAND_MAX_SURFACES)
        return 0;
    /* Authoritative test: we stamp every surface we create with
     * COPLAND_SURF_CHROME.  The flag travels with the surface when
     * raise-to-front relocates it, whereas the cached slot numbers
     * below go stale on the same move.  Relying on the stale numbers
     * had two visible consequences: a live client restored from the
     * dock was retired ("its slot is chrome now") and a 184x52
     * dropdown got adopted as a client window. */
    if (ctx->shm->surfaces[i].flags & COPLAND_SURF_CHROME)
        return 1;
    /* Terminal surface: created by the terminal app, managed here.
     * The slot number is only a hint — raise-to-front relocates the
     * surface — so fall back to the buffer pointer the terminal
     * announced, which travels with the pixels.  Re-pointing term_slot
     * here keeps every later hit-test, key route and chrome action
     * aimed at the real terminal. */
    if (ctx->term_buf &&
        ctx->shm->surfaces[i].buffer_ptr == ctx->term_buf) {
        ctx->term_slot = i;
        return 1;
    }
    if (i == ctx->term_slot)
        return 1;
    return 0;
}

/* ── Client window registry ──────────────────────────────────────
 *
 * Reconciled from the compositor once per frame.  Everything the
 * desktop shell needs to treat a foreign surface as a first-class
 * window (Alt+Tab, dock icons, workspaces, minimise/maximise/close)
 * reads from here; nothing else pokes at clients[] directly. */

struct sprach_client *sprach_client_by_slot(struct sprach_ctx *ctx, int slot)
{
    if (slot < 0)
        return 0;
    for (int i = 0; i < SPRACH_CLIENT_MAX; i++)
        if (ctx->clients[i].slot == slot)
            return &ctx->clients[i];
    return 0;
}

static int sprach_client_count(struct sprach_ctx *ctx)
{
    int n = 0;
    for (int i = 0; i < SPRACH_CLIENT_MAX; i++)
        if (ctx->clients[i].slot >= 0)
            n++;
    return n;
}

void sprach_clients_sync(struct sprach_ctx *ctx)
{
    uint32_t hash = 2166136261u;

    if (!ga_bind_ready)
        sprach_ga_bind_reset();

    /* 0. Re-point the terminal by buffer identity.  Raise-to-front
     * relocates a surface to a new slot, and every chrome hit-test and
     * key route below compares slot numbers, so a stale term_slot sent
     * the terminal's own keystrokes and clicks to whatever surface had
     * taken the old number.  buffer_ptr travels with the pixels. */
    if (ctx->term_buf) {
        int t = -1;
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
            if (ctx->shm->surfaces[i].in_use &&
                ctx->shm->surfaces[i].buffer_ptr == ctx->term_buf)
                t = i;
        ctx->term_slot = t;
    }

    /* 1. Retire entries whose surface is gone (or became chrome). */
    for (int i = 0; i < SPRACH_CLIENT_MAX; i++) {
        struct sprach_client *c = &ctx->clients[i];
        if (c->slot < 0)
            continue;
        /* Slots move when a surface is raised, so re-resolve by the
         * pixel buffer before deciding the client died.  Without this
         * a raised window looked "gone" (its old slot became free)
         * and the dock lost it while the window was still on screen. */
        if (!ctx->shm->surfaces[c->slot].in_use ||
            ctx->shm->surfaces[c->slot].buffer_ptr != c->buf) {
            int found = -1;
            for (int s = 0; s < COPLAND_MAX_SURFACES; s++) {
                if (ctx->shm->surfaces[s].in_use &&
                    ctx->shm->surfaces[s].buffer_ptr == c->buf &&
                    ctx->shm->surfaces[s].buffer_ptr) {
                    found = s;
                    break;
                }
            }
            if (found >= 0) {
                c->slot = found;
                continue;
            }
        }
        if (!ctx->shm->surfaces[c->slot].in_use ||
            sprach_slot_is_ours(ctx, c->slot)) {
            ser_puts("[SPRACH] CLIENT EXIT slot=");
            print_u32((uint32_t)c->slot);
            ser_puts(" (");
            ser_puts(c->title ? c->title : "?");
            ser_puts(")\n");
            c->slot = -1;
            c->buf = 0;
            c->title = 0;
            c->app = -1;
            c->hidden = 0;
            c->maximized = 0;
        }
    }
    /* 1b. Reap surfaces the user closed.  A closed client exits on its
     * own, but nothing frees its slot: the shm surface table carries no
     * owner pid, so a window closed sixteen times exhausted the table
     * and no new window could ever appear again.  Give the client a few
     * frames to observe COPLAND_SURF_CLOSED and leave, then destroy the
     * surface through the compositor. */
    {
        static unsigned char closed_age[COPLAND_MAX_SURFACES];
        for (int s = 0; s < COPLAND_MAX_SURFACES; s++) {
            struct copland_surface *sf = &ctx->shm->surfaces[s];

            if (!sf->in_use || !(sf->flags & COPLAND_SURF_CLOSED)) {
                closed_age[s] = 0;
                continue;
            }
            if (closed_age[s] < 12) {
                closed_age[s]++;
                continue;
            }
            closed_age[s] = 0;
            copland_cmd_push(ctx->shm, COPLAND_CMD_DESTROY_SURFACE,
                             s, 0, 0, 0, 0, 0);
            ctx->shm->dirty = 1;
            ser_puts("[SPRACH] reap closed surface ");
            print_u32((uint32_t)s);
            ser_puts("\n");
        }
    }

	/* A package may have a different filename from the built-in with
	 * the same window width. Never infer exit from its display name. */
	if ((ctx->tick & 15u) == 8u) {
		for (int i = 0; i < SPRACH_CLIENT_MAX; i++) {
			struct sprach_client *c = &ctx->clients[i];
			if (c->slot < 0 || c->owner_pid <= 0)
				continue;
			struct copland_surface *sf = &ctx->shm->surfaces[c->slot];
			if (!sf->in_use || sf->buffer_ptr != c->buf)
				continue;
			int owner = m4k_surface_owner(c->buf);
			if (owner < 0 || owner == c->owner_pid)
				continue;
			sf->flags |= COPLAND_SURF_CLOSED;
			sf->flags &= ~COPLAND_SURF_VISIBLE;
			ctx->shm->dirty = 1;
			c->owner_pid = 0;
		}
	}

    for (int s = 0; s < COPLAND_MAX_SURFACES; s++) {
        if (!ctx->shm->surfaces[s].in_use &&
            !sprach_client_by_slot(ctx, s))
            ga_slot_app[s] = -1;
    }

    /* 2. Adopt newly appeared client surfaces. */
    for (int s = 0; s < COPLAND_MAX_SURFACES; s++) {
        struct copland_surface *sf = &ctx->shm->surfaces[s];
        int free_at = -1;
        struct sprach_client *c;

        if (!sf->in_use || !sf->buffer_ptr || (sf->flags & COPLAND_SURF_CLOSED))
            continue;
        if (sf->w < 50 || sf->h < 50)
            continue;              /* transient, half-created */
        if (sprach_slot_is_ours(ctx, s))
            continue;
        if (sprach_client_by_slot(ctx, s))
            continue;
        for (int i = 0; i < SPRACH_CLIENT_MAX; i++)
            if (ctx->clients[i].slot < 0) {
                free_at = i;
                break;
            }
        if (free_at < 0)
            continue;              /* registry full: ignore the extra */

        sprach_ga_bind_slot(s, (int)sf->w);

        c = &ctx->clients[free_at];
        c->slot = s;
        c->buf = sf->buffer_ptr;
        c->owner_pid = m4k_surface_owner(c->buf);
        c->desktop = ctx->desktop_idx;
        c->hidden = 0;
        c->maximized = 0;
        c->nx = (int)sf->x;
        c->ny = (int)sf->y;
        c->nw = (int)sf->w;
        c->nh = (int)sf->h;
        c->app = ga_slot_app[s];
        if (c->app < 0 && sf->w == FM_SURF_W)
            c->app = -2;           /* files manager: layout known */
        if (c->app >= 0)
            c->title = sp_catalog[c->app].name;
        else if (c->app == -2)
            c->title = "Files";
        else
            c->title = "Window";
        ser_puts("[SPRACH] CLIENT ADD slot=");
        print_u32((uint32_t)s);
        ser_puts(" ");
        print_u32(sf->w);
        ser_puts("x");
        print_u32(sf->h);
        ser_puts(" (");
        ser_puts(c->title);
        ser_puts(")\n");
    }

    /* 3. State hash: lets the dock/desktop repaint only on change. */
    for (int i = 0; i < SPRACH_CLIENT_MAX; i++) {
        struct sprach_client *c = &ctx->clients[i];
        hash = (hash ^ (uint32_t)(c->slot + 2)) * 16777619u;
        hash = (hash ^ (uint32_t)(c->hidden ? 1 : 0)) * 16777619u;
        hash = (hash ^ (uint32_t)(c->desktop + 2)) * 16777619u;
        hash = (hash ^ (uint32_t)(c->maximized ? 1 : 0)) * 16777619u;
    }
    if (hash != ctx->clients_state) {
        ctx->clients_state = hash;
        ctx->shm->dirty = 1;
    }
}


void sprach_client_minimize(struct sprach_ctx *ctx, struct sprach_client *c)
{
    if (!c || c->slot < 0 || c->hidden)
        return;
    c->hidden = 1;
    /* Keep the geometry for restore; the surface is simply made
     * invisible.  A glide animation is skipped on purpose: client
     * pixels are not ours to animate without tearing. */
    ctx->shm->surfaces[c->slot].flags &= ~COPLAND_SURF_VISIBLE;
    if (focus_fg_slot == c->slot)
        focus_fg_slot = -1;
    /* Repaint the desktop layer as well: the window's pixels are gone
     * but the icon layer underneath is only restored by a desk repaint
     * (Copland composites from the layer buffer, it does not keep the
     * occluded pixels). */
    sprach_desktop_paint(ctx);
    ctx->shm->dirty = 1;
    ser_puts("[SPRACH] CLIENT MIN slot=");
    print_u32((uint32_t)c->slot);
    ser_puts("\n");
}

void sprach_client_restore(struct sprach_ctx *ctx, struct sprach_client *c)
{
    if (!c || c->slot < 0)
        return;
    if (c->desktop != ctx->desktop_idx)
        sprach_switch_desktop(ctx, c->desktop);
    c->hidden = 0;
    ctx->shm->surfaces[c->slot].flags |= COPLAND_SURF_VISIBLE;
    sprach_raise_surface(ctx, c->slot);
    sprach_desktop_paint(ctx);
    ctx->shm->dirty = 1;
    ser_puts("[SPRACH] CLIENT RESTORE slot=");
    print_u32((uint32_t)c->slot);
    ser_puts("\n");
}


int sprach_client_close(struct sprach_ctx *ctx, struct sprach_client *c)
{
    struct copland_surface *sf;
    int mediated;

    if (!c || c->slot < 0)
        return 1;
    sf = &ctx->shm->surfaces[c->slot];
    mediated = (sf->flags & COPLAND_SURF_CONFIRM_CLOSE) != 0;

    /* Plain clients poll COPLAND_SURF_CLOSED and exit on their own, so
     * this is a graceful request, not a kill; clearing VISIBLE gets the
     * window off screen immediately.  A CONFIRM_CLOSE client keeps its
     * window and focus so its own unsaved-changes prompt is usable. */
    if (!mediated)
        sf->flags &= ~COPLAND_SURF_VISIBLE;
    sf->flags |= COPLAND_SURF_CLOSED;
    sprach_desktop_paint(ctx);
    ctx->shm->dirty = 1;
    ser_puts("[SPRACH] CLIENT CLOSE slot=");
    print_u32((uint32_t)c->slot);
    if (mediated)
        ser_puts(" (confirm by client)");
    ser_puts("\n");
    return !mediated;
}

void sprach_poll_new_clients(struct sprach_ctx *ctx)
{
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (!ctx->shm->surfaces[i].in_use) {
            focus_seen_mask &= ~(1u << i);   /* slot freed: re-arm */
            continue;
        }
        if (i >= 32 || (focus_seen_mask & (1u << i)))
            continue;
        if (ctx->shm->surfaces[i].w < 50 || ctx->shm->surfaces[i].h < 50)
            continue;   /* transient half-created surface */
        if (!ctx->shm->surfaces[i].buffer_ptr)
            continue;   /* creator has not claimed it yet — re-poll */
        if (sprach_slot_is_ours(ctx, i)) {
            focus_seen_mask |= (1u << i);
            continue;
        }
        focus_seen_mask |= (1u << i);
        ser_puts("[SPRACH] FOCUS NEW CLIENT ");
        print_u32((uint32_t)ctx->shm->surfaces[i].w);
        ser_puts("x");
        print_u32((uint32_t)ctx->shm->surfaces[i].h);
        ser_puts("\n");
        sprach_focus_foreign(ctx, i);
    }

    /* Focus-policy fix (2026-09-19): a foreign client that OWNED the
     * focus (focus_fg_slot) may exit on its own — its 'q'/Esc key
     * handler, a crash — freeing its surface slot directly.  The
     * focus then evaporates: no FOCUS line is ever printed again and
     * keystrokes fall through to whatever dispatch happens to match.
     * Detect the freed slot here and hand the focus to the next
     * visible window via the standard fallback (demo window →
     * terminal → top-most client → none).  (The WM-close path —
     * APP CLOSE via the red box — already cleared focus_fg_slot and
     * ran the fallback from the click handler, so it does not pass
     * through here twice.) */
    if (focus_fg_slot >= 0 &&
        !ctx->shm->surfaces[focus_fg_slot].in_use) {
        ser_puts("[SPRACH] FOCUS FG GONE\n");
        focus_fg_slot = -1;
        if (ctx->active < 0)
            sprach_focus_fallback(ctx);
    }
}

/* Forward one keystroke to the terminal process.  Only called when the
 * terminal window is active (ctx->active < 0) and not minimized. */
void sprach_terminal_key(struct sprach_ctx *ctx, unsigned char ch)
{
    struct term_mailbox *mb = (struct term_mailbox *)TERM_MAILBOX_BASE;
    if (mb->magic != TERM_MAILBOX_MAGIC)
        return;
    uint32_t next = (mb->write_idx + 1) % TERM_MAILBOX_SIZE;
    if (next == mb->read_idx)
        return;   /* ring full: drop keystroke */
    mb->buf[mb->write_idx] = ch;
    mb->write_idx = next;
}

/* ── File-manager key forwarding ──
 * The FM client (/bin/fm) registers a key mailbox at 0x610000 on
 * startup (same ring protocol as the terminal mailbox; see fm.c).
 * We forward keystrokes when the FM window is the top-most surface.
 * It is identified by its 560-px width — the same convention fm.c
 * itself uses to claim its slot. */


/* Forward one keystroke to the FM if it runs and owns the top-most
 * surface.  Returns 1 when the key was consumed (or dropped on a full
 * ring), 0 when the FM should not receive it. */
int sprach_fm_key(struct sprach_ctx *ctx, unsigned char ch)
{
    volatile struct sprach_fm_mailbox *mb =
        (volatile struct sprach_fm_mailbox *)FM_MAILBOX_BASE;
    if (mb->magic != FM_MAILBOX_MAGIC)
        return 0;                     /* FM not running */
	int top = sp_front_window(ctx);
	if (top < 0 || top == ctx->term_slot || ctx->active >= 0)
		return 0;
	struct sprach_client *client = sprach_client_by_slot(ctx, top);
	/* Files is a catalog entry with a dedicated mailbox. Its current
	 * width can change after a resize. */
	int width = ctx->shm->surfaces[top].w;
	if (client && client->app >= 0)
		width = sp_catalog[client->app].w;
	if (width != FM_SURF_W && !(client && client->app == -2))
		return 0;

    uint32_t next = (mb->write_idx + 1) % FM_MAILBOX_SIZE;
    if (next == mb->read_idx)
        return 1;                     /* ring full: drop keystroke */
    mb->buf[mb->write_idx] = ch;
    mb->write_idx = next;
    return 1;
}

/* ── Global shortcuts (kernel chord codes) ──
 * The keyboard driver maps Alt+Tab / Super+D / Super+E to the private
 * codes 0x03/0x04/0x05 (same namespace as PageUp=0x01/PageDown=0x02)
 * because HMP/probe injection cannot latch a modifier onto a second
 * key — the kernel sees the bare key.  Handlers here run FIRST in the
 * key loop, before any overlay/terminal/FM/ga forwarding. */
/* Super+D: toggle show-desktop — minimize every window (incl. ga
 * apps' foreign surfaces), or restore the ones this toggle hid. */
void sprach_show_desktop(struct sprach_ctx *ctx)
{
    if (!ctx->show_desktop_mode) {
        /* Hide everything on the current desktop except chrome.
         * Record exactly what this toggle hid: a window the user had
         * already minimized must still be minimized when the toggle
         * is undone, so the restore pass cannot simply un-hide every
         * window that happens to sit on the current desktop. */
        ctx->sd_hid_mask = 0;
        ctx->sd_surf_mask = 0;
        for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
            if (ctx->wins[i].slot < 0 || ctx->wins[i].hidden)
                continue;
            if (ctx->wins[i].desktop == ctx->desktop_idx) {
                ctx->wins[i].hidden = 1;
                ctx->shm->surfaces[ctx->wins[i].slot].flags &=
                    ~COPLAND_SURF_VISIBLE;
                ctx->sd_hid_mask |= 1u << i;
            }
        }
        if (ctx->term_slot >= 0 && !ctx->term_hidden &&
            ctx->term_desktop == ctx->desktop_idx) {
            ctx->term_hidden = 1;
            ctx->shm->surfaces[ctx->term_slot].flags &=
                ~COPLAND_SURF_VISIBLE;
            ctx->sd_hid_mask |= 1u << SPRACH_WINDOW_COUNT;
        }
        /* Foreign surfaces (ga apps, FM): hide the visible ones and
         * record which, so the restore re-shows only these. */
        for (int i = 0; i < SPRACH_CLIENT_MAX; i++) {
            struct sprach_client *c = &ctx->clients[i];
            if (c->slot < 0 || c->hidden)
                continue;
            if (c->desktop != ctx->desktop_idx)
                continue;
            c->hidden = 1;
            ctx->shm->surfaces[c->slot].flags &=
                ~COPLAND_SURF_VISIBLE;
            ctx->sd_surf_mask |= 1u << c->slot;
        }
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
            if (!ctx->shm->surfaces[i].in_use ||
                i == ctx->taskbar_slot || i == ctx->menubar_slot ||
                i == desk_slot)
                continue;
            int known = (i == ctx->term_slot);
            for (int j = 0; j < SPRACH_WINDOW_COUNT; j++)
                if (ctx->wins[j].slot == i)
                    known = 1;
            if (!known &&
                (ctx->shm->surfaces[i].flags & COPLAND_SURF_VISIBLE)) {
                ctx->shm->surfaces[i].flags &=
                    ~COPLAND_SURF_VISIBLE;
                ctx->sd_surf_mask |= 1u << i;
            }
        }
        ctx->show_desktop_mode = 1;
        ctx->shm->dirty = 1;
        ser_puts("[SPRACH] Super+D: show desktop (all hidden)\n");
    } else {
        /* Restore only what this toggle hid, so a window the user had
         * minimized before Super+D comes back still minimized.  The
         * un-hide clears our own "hidden" write unconditionally, but
         * the surface is only made visible again when the desktop rule
         * agrees: a desktop switch taken while show-desktop was active
         * must not leak a window onto another desktop. */
        for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
            if (ctx->wins[i].slot < 0)
                continue;
            if (!(ctx->sd_hid_mask & (1u << i)))
                continue;
            ctx->wins[i].hidden = 0;
            if (ctx->wins[i].desktop == ctx->desktop_idx)
                ctx->shm->surfaces[ctx->wins[i].slot].flags |=
                    COPLAND_SURF_VISIBLE;
        }
        if (ctx->term_slot >= 0 &&
            (ctx->sd_hid_mask & (1u << SPRACH_WINDOW_COUNT))) {
            ctx->term_hidden = 0;
            if (ctx->term_desktop == ctx->desktop_idx)
                ctx->shm->surfaces[ctx->term_slot].flags |=
                    COPLAND_SURF_VISIBLE;
        }
        for (int i = 0; i < SPRACH_CLIENT_MAX; i++) {
            struct sprach_client *c = &ctx->clients[i];
            if (c->slot >= 0 && (ctx->sd_surf_mask & (1u << c->slot)))
                c->hidden = 0;
        }
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
            if (!ctx->shm->surfaces[i].in_use ||
                i == ctx->taskbar_slot || i == ctx->menubar_slot ||
                i == desk_slot)
                continue;
            if (!(ctx->sd_surf_mask & (1u << i)))
                continue;
            ctx->shm->surfaces[i].flags |= COPLAND_SURF_VISIBLE;
        }
        ctx->sd_hid_mask = 0;
        ctx->sd_surf_mask = 0;
        ctx->show_desktop_mode = 0;
        ctx->shm->dirty = 1;
        ser_puts("[SPRACH] Super+D: restore (windows shown)\n");
    }
}

/* Close every menubar popup except `keep`.  This clears state and
 * visibility bits directly instead of calling the individual toggle
 * functions, so it cannot recurse back into the open path that invoked
 * it. */
void sprach_dismiss_popups(struct sprach_ctx *ctx, int keep)
{
    int changed = 0;

    if (keep != POP_KEEP_APPMENU && ctx->menu_open) {
        ctx->menu_open = 0;
        if (ctx->menu_slot >= 0)
            ctx->shm->surfaces[ctx->menu_slot].flags &=
                ~COPLAND_SURF_VISIBLE;
        changed = 1;
    }
    if (keep != POP_KEEP_MBMENU && ctx->mbmenu_open) {
        ctx->mbmenu_open = 0;
        ctx->mbmenu_hover = -1;
        if (ctx->mbmenu_slot >= 0)
            ctx->shm->surfaces[ctx->mbmenu_slot].flags &=
                ~COPLAND_SURF_VISIBLE;
        sprach_draw_menubar(ctx);      /* drop the title highlight */
        changed = 1;
    }
    if (keep != POP_KEEP_CLOCK && ctx->clock_open) {
        ctx->clock_open = 0;
        ctx->tray_mode = 0;
        ctx->clock_about = 0;
        if (ctx->clock_slot >= 0)
            ctx->shm->surfaces[ctx->clock_slot].flags &=
                ~COPLAND_SURF_VISIBLE;
        changed = 1;
    }
    if (keep != POP_KEEP_PANEL && ctx->panel_open) {
        ser_puts("[SPRACH] dismiss panel keep=");
        print_u32((uint32_t)keep);
        ser_puts("\n");
        ctx->panel_open = 0;
        if (ctx->panel_slot >= 0)
            ctx->shm->surfaces[ctx->panel_slot].flags &=
                ~COPLAND_SURF_VISIBLE;
        changed = 1;
    }
    if (changed)
        ctx->shm->dirty = 1;
}

/* ── Menubar dropdown: open / close / activate ─────────────────────
 *
 * The dropdown is a single shared surface that moves to the clicked
 * title.  Item actions deliberately reuse the same helpers the mouse
 * paths use (sprach_win_minimize, sprach_win_toggle_max,
 * sprach_switch_desktop, ...), so a menu item and the equivalent
 * gesture can never diverge in behaviour. */
void sprach_mbmenu_close(struct sprach_ctx *ctx)
{
    if (ctx->mbmenu_open == 0)
        return;
    ctx->mbmenu_open = 0;
    ctx->mbmenu_hover = -1;
    if (ctx->mbmenu_slot >= 0)
        ctx->shm->surfaces[ctx->mbmenu_slot].flags &=
            ~COPLAND_SURF_VISIBLE;
    sprach_draw_menubar(ctx);
    ctx->shm->dirty = 1;
}

void sprach_mbmenu_open_at(struct sprach_ctx *ctx, int idx)
{
    int nmb = sprach_mb_title_count(ctx);
    if (idx < 1 || idx > nmb)
        return;
    if (ctx->mbmenu_open == idx) {
        sprach_mbmenu_close(ctx);
        return;
    }
    sprach_dismiss_popups(ctx, POP_KEEP_MBMENU);
    ctx->mbmenu_open = idx;
    ctx->mbmenu_n = sprach_mb_count(ctx, idx);
    ctx->mbmenu_x = sprach_mb_title_x(ctx, idx - 1) - 6;
    ctx->mbmenu_hover = -1;
    if (ctx->mbmenu_x + MBMENU_W > SCREEN_W)
        ctx->mbmenu_x = SCREEN_W - MBMENU_W;
    if (ctx->mbmenu_x < 0)
        ctx->mbmenu_x = 0;

    ctx->shm->surfaces[ctx->mbmenu_slot].x = ctx->mbmenu_x;
    ctx->shm->surfaces[ctx->mbmenu_slot].y = MENUBAR_H;
    sprach_draw_mbmenu(ctx);
    sprach_draw_menubar(ctx);
    ser_puts("[SPRACH] menubar menu open: ");
    ser_puts(sprach_mb_title(ctx, idx - 1));
    ser_puts("\n");
}

void sprach_mbmenu_activate(struct sprach_ctx *ctx, int mi)
{
    int which = ctx->mbmenu_open;
    int idx = (ctx->active >= 0) ? ctx->active : -1;

    if (!sprach_mb_item_enabled(ctx, which, mi)) {
        sprach_mbmenu_close(ctx);
        return;
    }
    sprach_mbmenu_close(ctx);

    if (which == 1) {                    /* Desktop / App switcher */
        if (mi >= 0 && mi < SPRACH_DESKTOPS)
            sprach_switch_desktop(ctx, mi);
        else if (mi == SPRACH_DESKTOPS)
            sprach_show_desktop(ctx);
        return;
    }
    if (which == 2) {                    /* Files / App Actions */
        if (mi == 0)
            sprach_spawn_terminal(ctx);
        else if (mi == 1)
            sprach_launch_fm(ctx);
        else if (mi == 2) {
            sp_write_tab_file("/tmp/.m4_office_tab", 0);
            int pid = musr_sc_fork();
            if (pid == 0) {
                m4k_spawn("/bin/office", 0);
                m4k_exit(1);
            }
        } else if (mi == 3)
            sprach_overlay_open(ctx, OVERLAY_LAUNCHPAD);
        return;
    }
    if (which == 3) {                    /* Window */
        int cmod = mb_win_is_client(ctx);
        int act = mb_win_action(mi, cmod);

        if (cmod) {
            struct sprach_client *c =
                sprach_client_by_slot(ctx, focus_fg_slot);
            if (c) {
                if (act == 0)
                    sprach_client_minimize(ctx, c);
                else
                    sprach_client_close(ctx, c);
            }
        } else if (idx >= 0) {
            if (act == 0)
                sprach_win_minimize(ctx, idx);
            else if (act == 1)
                sprach_win_toggle_max(ctx, idx);
            else if (act == 2)
                sprach_win_close(ctx, idx);
        } else if (ctx->term_slot >= 0) {
            if (act == 0)
                sprach_term_minimize(ctx);
            else if (act == 1)
                sprach_term_toggle_max(ctx);
            else if (act == 2)
                sprach_term_close(ctx);
        }
        ser_puts("[SPRACH] Window menu item ");
        print_u32((uint32_t)mi);
        ser_puts("\n");
        return;
    }
    if (which == 4) {                    /* Extra / About */
        if (mi == 0)
            sprach_app_panel_toggle(ctx, 1, APP_PANEL_ABOUT);
        else
            sprach_overlay_open(ctx, OVERLAY_LAUNCHPAD);
        return;
    }
}

/* Super+E: launch /bin/fm (or focus it via Alt+Tab-style raise if
 * its mailbox is already registered). */
void sprach_launch_fm(struct sprach_ctx *ctx)
{
    volatile struct sprach_fm_mailbox *mb =
        (volatile struct sprach_fm_mailbox *)FM_MAILBOX_BASE;
    if (mb->magic == FM_MAILBOX_MAGIC) {
        /* Already running: raise its surface if we can find it */
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
            if (ctx->shm->surfaces[i].in_use &&
                ctx->shm->surfaces[i].w == FM_SURF_W &&
                i != ctx->taskbar_slot && i != ctx->menubar_slot) {
                if (ctx->show_desktop_mode)
                    sprach_show_desktop(ctx);  /* un-hide first */
                ctx->shm->surfaces[i].flags |=
                    COPLAND_SURF_VISIBLE;
                ser_puts("[SPRACH] FOCUS RAISE app 560x400 (super-e)\n");
                sprach_raise_surface(ctx, i);
                ctx->shm->dirty = 1;
                ser_puts("[SPRACH] Super+E: fm already running, raised\n");
                return;
            }
        }
    }
    ser_puts("[SPRACH] Super+E: launching /bin/fm...\n");
    int pid = musr_sc_fork();
    if (pid == 0) {
        int r = m4k_spawn("/bin/fm", 0);
        ser_puts("[SPRACH] fm spawn failed (ret=");
        print_u32((uint32_t)r);
        ser_puts(")\n");
        m4k_exit(1);
    }
    if (pid < 0) {
        ser_puts("[SPRACH] fm fork failed\n");
        return;
    }
    ctx->fm_pid = pid;
}

/* ── Generic GUI-app keyboard dispatch ──
 * Every client that is not the terminal gets its keystrokes through a
 * small ring mailbox in its own address space.  The app is identified
 * by the slot binding (ga_slot_app[]), which sprach_clients_sync()
 * fills the moment the surface appears; the width is only a fallback
 * for a keystroke that races the adoption pass. */
#define GA_MAILBOX_SIZE 64

int sprach_ga_key(struct sprach_ctx *ctx, unsigned char ch,
                        uint32_t mods)
{
	int top = sp_front_window(ctx);
	if (top < 0 || top == ctx->term_slot || ctx->active >= 0)
		return 0;
	struct sprach_client *client = sprach_client_by_slot(ctx, top);
	int app = client ? client->app : sprach_app_for_width(ctx->shm->surfaces[top].w);
	if (mods & M4K_MOD_CTRL) {
		if (ch >= 'a' && ch <= 'z')
			ch -= 'a' - 1;
		else if (ch >= 'A' && ch <= 'Z')
			ch -= 'A' - 1;
		else if (ch == ' ')
			ch = 0;
	}
    if (app < 0 || sp_catalog[app].addr == 0)
        return 0;                     /* app has no key mailbox */
    {
        volatile struct {
            uint32_t magic, write_idx, read_idx;
            unsigned char buf[GA_MAILBOX_SIZE];
        } *mb = (volatile void *)sp_catalog[app].addr;
        if (sp_catalog[app].magic && mb->magic != sp_catalog[app].magic)
            return 0;                 /* app not running */
        uint32_t next = (mb->write_idx + 1) % GA_MAILBOX_SIZE;
        if (next == mb->read_idx)
            return 1;                 /* ring full: drop */
        mb->buf[mb->write_idx] = ch;
        mb->write_idx = next;
        return 1;
    }
}
/* Window-control hit test with a hit box larger than the painted dot.
 *
 * The three traffic lights are painted at CTRL_SIZE (10px) but the
 * click target is CTRL_HIT (14px), centred on the same point.  Before
 * this, the 10x10 target was the single hardest thing to click in the
 * whole UI: the software pointer had to land inside a 100px square.
 * Buttons are 14px apart, so the grown boxes tile exactly. */
int sprach_ctrl_hit(int lx, int ly, int bx)
{
    return lx >= bx - CTRL_HIT_PAD && lx < bx + CTRL_SIZE + CTRL_HIT_PAD &&
           ly >= CTRL_Y - CTRL_HIT_PAD &&
           ly < CTRL_Y + CTRL_SIZE + CTRL_HIT_PAD;
}

void sprach_handle_terminal_click(struct sprach_ctx *ctx, int sx, int sy,
                                  int sw, int sh, int lx, int ly)
{
    if (ctx->term_slot < 0)
        return;

    /* Close: tear down the surface and kill the terminal process */
    if (sprach_ctrl_hit(lx, ly, CTRL_CLOSE_X)) {
        sprach_term_close(ctx);
        return;
    }

    /* Minimize: hide the surface, keep the taskbar button */
    if (sprach_ctrl_hit(lx, ly, CTRL_MIN_X)) {
        sprach_term_minimize(ctx);
        return;
    }

    /* Maximize / restore: span the whole work area */
    if (sprach_ctrl_hit(lx, ly, CTRL_MAX_X)) {
        sprach_term_toggle_max(ctx);
        return;
    }

    /* Title bar click → activate + raise ... and start a drag (the
     * terminal is a Copland-surface client, not a ctx->wins window,
     * so it drags through its own flag). */
    if (ctx->active >= 0)
        ser_puts("[SPRACH] FOCUS CLICK terminal\n");
    sprach_focus_foreign(ctx, ctx->term_slot);
    if (!ctx->term_maximized) {
        ctx->term_drag = 1;
        ctx->term_drag_dx = lx;
        ctx->term_drag_dy = ly;
        ser_puts("[SPRACH] TERM DRAG START\n");
    }
}
