/*
 * M4KK1 4P1 - libcopland.h
 * Description: Copland display server shared-memory IPC protocol.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * Both the Copland daemon (/usr/bin/copland) and its clients (e.g. the
 * Sprach desktop shell) include this header.  Because M4KK1 has no MMU,
 * every user process sees the same flat physical address space, so the
 * server state lives at a fixed address (COPLAND_SHM_BASE) inside RAM
 * (QEMU default 128 MiB; 7 MiB sits between the kernel heap and the
 * user binary load zone at 0x800000) and is directly readable/writable
 * by every process.
 */

#ifndef LIBCOPLAND_H
#define LIBCOPLAND_H

#include <stdint.h>

/* ── Fixed shared-memory region ── */

#define COPLAND_SHM_BASE      0x04000000u
#define COPLAND_SHM_MAGIC     0x434F504Cu   /* 'COPL' */
#define COPLAND_VERSION       1

/* ── Limits ── */

#define COPLAND_MAX_SURFACES  32
#define COPLAND_CMD_RING_SIZE 32

/* ── Terminal input mailbox ──
 *
 * The Sprach WM owns the keyboard (it polls m4k_get_keyboard_event in
 * its main loop, which is the only sane routing point in a single
 * address-space kernel without a TTY layer).  When the active window
 * is the terminal, Sprach forwards every keystroke into this fixed
 * shared ring; the /bin/terminal process consumes it.  Single
 * producer (Sprach) / single consumer (terminal) under cooperative
 * scheduling, so no locks are required.  Address sits just above the
 * Copland shared region, in free user RAM. */

#define TERM_MAILBOX_BASE   0x04010000u
#define TERM_MAILBOX_MAGIC  0x5445524Du   /* 'TERM' */
#define TERM_MAILBOX_SIZE   256

struct term_mailbox {
    uint32_t magic;        /* TERM_MAILBOX_MAGIC when the terminal lives */
    uint32_t write_idx;    /* producer: Sprach */
    uint32_t read_idx;     /* consumer: /bin/terminal */
    uint8_t  buf[TERM_MAILBOX_SIZE];
    /* Geometry announced by the terminal right after its CREATE
     * succeeds: lets Sprach's poll claim the RIGHT surface instead of
     * whichever ≥50x50 client surface appeared first (boot demo
     * windows are 800x528 and used to get adopted as "terminal"). */
    uint32_t surf_w;       /* TERM_W */
    uint32_t surf_h;       /* TERM_H */
};

/* ── Surface flags ── */

/* VISIBLE is a COMPOSITOR bit: the server skips surfaces that do not
 * carry it.  The WM clears it to minimise, to switch workspace and for
 * Show Desktop, so a client must never treat it as "time to exit". */
#define COPLAND_SURF_VISIBLE  0x00000001u

/* CLOSED is a LIFETIME bit: the WM sets it when the user really wants
 * the window gone (close box, Window>Close).  Clients poll it and
 * exit.  Kept separate from VISIBLE because the two questions —
 * "is this on screen?" and "does this still exist?" — used to share
 * one bit, which made minimise look exactly like a close request. */
#define COPLAND_SURF_CLOSED   0x00000002u

/* CHROME marks a surface owned by the window manager (menu bar, dock,
 * desktop layer, dropdowns, overlays).  The WM must recognise its own
 * surfaces in order not to adopt them as client windows and not to
 * retire real clients.  It travels with the surface struct, so unlike
 * a cached slot number it survives raise-to-front relocations. */
#define COPLAND_SURF_CHROME   0x00000004u

/* CONFIRM_CLOSE is set by a CLIENT on its own surface when it wants to
 * mediate the close request (e.g. an editor with unsaved buffers).  The
 * WM still sets CLOSED, but keeps VISIBLE and leaves focus with the app
 * until the app clears CLOSED after showing its own confirmation.  A
 * plain client never sets this flag, so its close path is unchanged. */
#define COPLAND_SURF_CONFIRM_CLOSE 0x00000008u

/* RESIZABLE is set by a client that allocated headroom (buffer_stride >= max_w)
 * and honours WM resize updates.  RESIZED is raised by the WM whenever it
 * changes s->w / s->h during a corner drag; the client repaints at the new
 * dimensions and clears RESIZED. */
#define COPLAND_SURF_RESIZABLE 0x00000010u
#define COPLAND_SURF_RESIZED   0x00000020u

/* ── Window surface ── */

struct copland_surface {
    uint32_t in_use;      /* 1 = slot occupied */
    int32_t  x, y;        /* top-left on screen */
    int32_t  w, h;        /* size in pixels */
    uint32_t buffer_ptr;  /* client pixel buffer (flat addr), 0 = none */
    uint32_t color;       /* fill color (BGRA) */
    uint32_t flags;       /* COPLAND_SURF_* */
    /* Incremental damage rect (screen coords, half-open union/
     * intersect rectangle semantics).  Set by the client after
     * writing its
     * buffer; Copland unions all pending damage and re-composites
     * only that region (m4k_flip_rect), then clears it.  dmg_w = 0
     * means no pending damage. */
    int32_t  dmg_x, dmg_y;
    int32_t  dmg_w, dmg_h;
    /* Source row stride of buffer_ptr in PIXELS.  0 = legacy
     * semantics (stride == w, correct for every client whose backing
     * array is exactly w*h).  The terminal is the exception: its
     * buffer keeps an 800-px stride so one allocation serves both
     * the 680-px normal and 800-px maximized geometries — Copland
     * must blit it with m4k_gfx_blit_stride.  Appended at the
     * struct tail to keep every existing offset stable. */
    uint32_t buffer_stride;
    /* ── Design-language fields (appended at the tail, same reason as
     * buffer_stride: every existing offset stays stable) ──
     *
     * opacity: material opacity, 0 = legacy default (fully opaque).
     *          1..255 is blended by Copland over the REAL backdrop,
     *          so a translucent bar over the wallpaper and the same
     *          bar over a window both look right.
     * radius:  corner radius in pixels (0 = square window).
     * shadow:  drop-shadow spread in pixels (0 = none).  Windows use
     *          6; chrome plates use 4 or 8.
     *
     * All three are honoured by copland_render_surface(); a client
     * that never touches them keeps the old opaque square look. */
    uint32_t opacity;
    uint32_t radius;
    uint32_t shadow;
    /* Frosted glass: backdrop blur radius (0 = none, 1..8).  The
     * compositor defocuses the REAL backdrop inside the surface rect
     * just before blending it, so translucent chrome no longer leaks
     * readable glyphs from the windows underneath.  Tail-appended to
     * keep every earlier field offset stable (no-MMU ELF pairs). */
    uint32_t blur;
    /* Dynamic resize bounds (M2, tail-appended for ABI stability).
     * 0 means "use default floor (160x100)" or "not resizable". */
    int32_t  min_w, min_h;
    int32_t  max_w, max_h;
    /* Developer "View Source" metadata (#6, tail-appended for ABI stability):
     * Ctrl+Shift+Right-Click on any window jumps Altr directly to src_file:src_line. */
    char     src_file[48];
    uint32_t src_line;
};

/* ── IPC commands ── */

enum copland_cmd {
    COPLAND_CMD_NONE = 0,
    COPLAND_CMD_CREATE_SURFACE,   /* args: x, y, w, h, color, flags */
    COPLAND_CMD_MOVE_SURFACE,     /* args: id, x, y */
    COPLAND_CMD_RESIZE_SURFACE,   /* args: id, w, h */
    COPLAND_CMD_REDRAW_SURFACE,   /* args: id, color */
    COPLAND_CMD_DESTROY_SURFACE,  /* args: id */
    COPLAND_CMD_STATUS            /* args: (none) -> ready flag */
};

struct copland_command {
    uint32_t cmd;         /* enum copland_cmd */
    int32_t  args[6];
};

/* ── Shared server state ── */

struct copland_shm {
    uint32_t magic;               /* COPLAND_SHM_MAGIC */
    uint32_t version;             /* COPLAND_VERSION */
    uint32_t ready;               /* 1 = server initialized */
    uint32_t heartbeat;           /* bumped by the WM client (watchdog) */
    uint32_t surface_count;       /* number of live surfaces */
    uint32_t dirty;               /* 1 = scene changed, composite+flip needed */
    uint32_t shutdown;            /* 1 = WM requests session end: the
                                     server exits so MDM regains the
                                     screen (lock/logout/shutdown) */
    uint32_t reboot;              /* 1 = WM chose "Shut Down": after the
                                     session ends, issue the magic-gated
                                     reboot syscall (QEMU std i386 has
                                     no ACPI poweroff) */

    struct copland_surface
        surfaces[COPLAND_MAX_SURFACES];

    uint32_t cmd_write_idx;       /* producer (client) side */
    uint32_t cmd_read_idx;        /* consumer (server) side */
    struct copland_command
        cmd_ring[COPLAND_CMD_RING_SIZE];

    /* Wallpaper theme id (see libgui gui_wallpapers[]).  Appended at
     * the tail: every existing offset is stable (no MMU — sprach and
     * copland map this struct at 0x700000 and both are rebuilt
     * together, but keeping the field order append-only preserves
     * compatibility with older ELF pairs). */
    uint32_t wallpaper_theme;      /* 0 = classic blue gradient */
    /* UI appearance theme (M2, tail-appended): 0 = Light, 1 = Dark. */
    uint32_t ui_theme;
    uint32_t ui_generation;
    uint32_t ui_scale_pct; /* zero also means 100% for legacy producers */
};

#define COPLAND_THEME_LIGHT  0u
#define COPLAND_THEME_DARK   1u

/* ── Accessors ── */

static inline struct copland_shm *copland_shm_get(void)
{
    return (struct copland_shm *)COPLAND_SHM_BASE;
}

/* Active wallpaper theme id (tail field of copland_shm).  Returns 0
 * when the region is not yet initialized (classic blue). */
static inline uint32_t shm_wallpaper_theme(void)
{
    struct copland_shm *shm = copland_shm_get();
    if (shm->magic != COPLAND_SHM_MAGIC)
        return 0;
    return shm->wallpaper_theme;
}

static inline uint32_t shm_ui_theme(void)
{
    struct copland_shm *shm = copland_shm_get();
    if (shm->magic != COPLAND_SHM_MAGIC)
        return COPLAND_THEME_LIGHT;
    return shm->ui_theme ? COPLAND_THEME_DARK : COPLAND_THEME_LIGHT;
}

static inline void shm_set_ui_theme(uint32_t theme)
{
    struct copland_shm *shm = copland_shm_get();
    if (shm->magic != COPLAND_SHM_MAGIC)
        return;
    uint32_t next = theme ? COPLAND_THEME_DARK : COPLAND_THEME_LIGHT;
    if (!shm->ui_scale_pct) shm->ui_scale_pct = 100;
    if (shm->ui_theme != next || !shm->ui_generation) {
        shm->ui_theme = next;
        shm->ui_generation++;
    }
    shm->dirty = 1;
}

/* Find a free surface slot; returns index or -1.  The caller fills
 * the geometry afterwards — in_use is set to 1 HERE only because the
 * compositor (same process for CREATE commands) is the one filling
 * it; cross-process creators must fill fields first and publish
 * in_use LAST themselves (see Sprach's create_launchpad). */
static inline int copland_surface_alloc(struct copland_shm *shm)
{
    int i;
    for (i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (!shm->surfaces[i].in_use) {
            shm->surfaces[i].in_use = 1;
            return i;
        }
    }
    return -1;
}

/* Push one command into the ring; returns 0 on success, -1 when full. */
static inline int copland_cmd_push(struct copland_shm *shm, uint32_t cmd,
                                   int32_t a0, int32_t a1, int32_t a2,
                                   int32_t a3, int32_t a4, int32_t a5)
{
    uint32_t next = (shm->cmd_write_idx + 1) & (COPLAND_CMD_RING_SIZE - 1);
    if (next == shm->cmd_read_idx)
        return -1;
    struct copland_command *c = &shm->cmd_ring[shm->cmd_write_idx];
    c->cmd = cmd;
    c->args[0] = a0; c->args[1] = a1; c->args[2] = a2;
    c->args[3] = a3; c->args[4] = a4; c->args[5] = a5;
    shm->cmd_write_idx = next;
    return 0;
}

/* Pop one command; returns 1 if a command was returned, else 0. */
static inline int copland_cmd_pop(struct copland_shm *shm,
                                  struct copland_command *out)
{
    if (shm->cmd_read_idx == shm->cmd_write_idx)
        return 0;
    *out = shm->cmd_ring[shm->cmd_read_idx];
    shm->cmd_read_idx =
        (shm->cmd_read_idx + 1) & (COPLAND_CMD_RING_SIZE - 1);
    return 1;
}

/**
 * copland_client_alive - 1 while our window still exists.
 *
 * Every Copland client needs the same two answers: "is my surface
 * still there?" and "has the WM asked me to quit?".  Sharing the
 * lookup here keeps all apps consistent and fixes two long-standing
 * bugs at once:
 *   - keying on VISIBLE made minimise / workspace switch / Show
 *     Desktop look like a close request, so apps died instead of
 *     hiding;
 *   - caching the slot number made Close a no-op as soon as the WM
 *     raised the window (raise migrates a surface to a new slot).
 * @shm:  shared region returned by copland_shm_get()
 * @slot: in/out slot cache — updated in place when the WM moves us
 * @buf:  the client's pixel buffer, used as a stable identity
 */
static int copland_client_alive(struct copland_shm *shm, int *slot,
                                uint32_t buf)
{
    if (!shm || !buf || !slot)
        return 0;
    if (!(*slot >= 0 && *slot < COPLAND_MAX_SURFACES &&
          shm->surfaces[*slot].in_use &&
          shm->surfaces[*slot].buffer_ptr == buf)) {
        int found = -1;
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
            if (shm->surfaces[i].in_use &&
                shm->surfaces[i].buffer_ptr == buf) {
                found = i;
                break;
            }
        if (found < 0)
            return 0;              /* surface gone */
        *slot = found;
    }
    return (shm->surfaces[*slot].flags & COPLAND_SURF_CLOSED) ? 0 : 1;
}

#endif /* LIBCOPLAND_H */
