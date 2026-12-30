/*
 * ==== guiapp.h — shared Copland GUI-app scaffolding ====
 * M4KK1 4P1 - usr/src/cmd/guiapp.h
 * Description: Common header for standalone Copland client apps
 *              (clock, logview, info, automission, backup, ...).
 *              Provides desktop typography, clipped draw helpers, surface
 *              claim loop, key-mailbox ring, and the click-close
 *              chrome convention used by /bin/fm and /bin/calcg.
 *
 * Protocol summary (all Sprach-visible conventions):
 *   - app creates its surface via COPLAND_CMD_CREATE_SURFACE with a
 *     WIDTH UNIQUE TO THE APP (Sprach dispatches keyboard by width)
 *   - app registers a key mailbox at a fixed address with a magic;
 *     Sprach writes keystrokes, app drains the ring
 *   - title bar height 18px; close box at the right edge (12x12)
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_CMD_GUIAPP_H_
#define _M4KK1_CMD_GUIAPP_H_

#include "m4sh.h"
#include "../lib/libcopland.h"
/* Design tokens.  Every guiapp window shares one chrome, so the
 * tokens live in one header rather than being re-guessed per app. */
#include "../lib/ui_apple.h"

/* ── Pixel buffer in the surface arena (passby / MMU) ──
 * A client's pixels live in a private 4 MiB slot of the kernel's
 * surface arena (m4k_surface_alloc), not in this process's .bss.
 * Address spaces are private page tables now, so a buffer in .bss is
 * invisible to Copland and Sprach; a slot in the arena is readable by
 * the compositor and by nobody else.  The arena page is zero on
 * first touch.  Exits the process when the arena is exhausted. */
static uint32_t *ga_surface_pixels(uint32_t w, uint32_t h)
{
    uint32_t va = m4k_surface_alloc(w * h * sizeof(uint32_t));
    if (!va) {
        ser_puts("ga: surface_alloc failed\n");
        m4k_exit(1);
    }
    return (uint32_t *)(uintptr_t)va;
}


/* Globals required by m4sh.h (every app defines these) */
extern int out_fd;
extern char cwd[256];

/* ── app geometry conventions ── */
#define GA_TITLE_H     UA_TITLE_H   /* 20: Apple window titlebar */
#define GA_CLOSE_W     12           /* legacy: no longer painted   */
#define GA_ROW_H       10          /* legacy compact row pitch */


/* ── generic key mailbox (Sprach writes, app drains) ── */
#define GA_MAILBOX_SIZE 64

struct ga_mailbox {
    uint32_t magic;
    uint32_t write_idx;    /* producer: Sprach */
    uint32_t read_idx;     /* consumer: app */
    unsigned char buf[GA_MAILBOX_SIZE];
};

/* ga_app: per-app state the helpers below need.  The app defines:
 *   static struct ga_app app = { .w=..., .h=..., .mb_addr=...,
 *                                .mb_magic=..., .title="..." };
 */
struct ga_app {
    int w, h;
    uint32_t mb_addr;
    uint32_t mb_magic;
    const char *title;
    /* filled in by ga_init(): */
    struct copland_shm *shm;
    volatile struct ga_mailbox *mb;
    uint32_t *buf;          /* app pixel buffer (app allocates) */
    int slot;               /* copland surface slot */
    /* M2: optional resize headroom & theme tracking (0 = legacy fixed) */
    int stride;
    int max_w, max_h;
    uint32_t last_theme;
    uint32_t last_generation;
};

/* Adaptive input-burst counter: bumped on every key, pointer, wheel, or
 * repaint event so ga_wait() yields immediately (<1 ms wakeup) during active
 * interaction and caps idle event-loop sleep to <= 8 ms. */
static uint32_t ga_hot_burst;

/**
 * ga_init - claim a Copland surface and register the key mailbox.
 * Returns 0 on success; on failure the app should m4k_exit(1).
 * @pApp: app descriptor (w/h/mb_addr/mb_magic/title set by caller;
 *        buf must point at the app's static pixel buffer)
 */
static int ga_init(struct ga_app *pApp)
{
    if (!pApp->buf)
        return -1;   /* no pixel buffer: the surface would publish
                      * buffer_ptr=0 and be invisible + skipped by
                      * the WM new-client focus poll */
    pApp->shm = copland_shm_get();
    if (!pApp->shm || pApp->shm->magic != COPLAND_SHM_MAGIC)
        return -1;

    pApp->mb = (volatile struct ga_mailbox *)pApp->mb_addr;
    pApp->mb->magic = pApp->mb_magic;
    pApp->mb->write_idx = 0;
    pApp->mb->read_idx = 0;

    if (copland_cmd_push(pApp->shm, COPLAND_CMD_CREATE_SURFACE,
                         60, 60, pApp->w, pApp->h, 0x00A05010,
                         COPLAND_SURF_VISIBLE) != 0)
        return -1;

    /* wait for copland to allocate the slot (match by width, like
     * calc_gui; widths are unique per app by convention) */
    int guard = 0;
    pApp->slot = -1;
    while (guard++ < 200000) {
        m4k_yield();
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
            if (pApp->shm->surfaces[i].in_use &&
                !pApp->shm->surfaces[i].buffer_ptr &&
                pApp->shm->surfaces[i].w == pApp->w) {
                pApp->slot = i;
                break;
            }
        if (pApp->slot >= 0)
            break;
    }
    if (pApp->slot < 0)
        return -1;
    pApp->shm->surfaces[pApp->slot].buffer_ptr =
        (uint32_t)(uintptr_t)pApp->buf;
    /* Window material: rounded corners and a soft shadow.  This is
     * the whole "windows are cards floating over the desktop"
     * idea, and it is one assignment per surface because the
     * compositor does the clipping and the shadow. */
    pApp->shm->surfaces[pApp->slot].radius = UA_R_WINDOW;
    pApp->shm->surfaces[pApp->slot].shadow = 6;
    if (pApp->stride > 0)
        pApp->shm->surfaces[pApp->slot].buffer_stride = (uint32_t)pApp->stride;
    pApp->last_theme = shm_ui_theme();
    pApp->last_generation = copland_shm_get()->ui_generation;
    return 0;
}

/**
 * ga_set_source - Attach source file & line metadata to our Copland surface
 * so Ctrl+Shift+Right-Click in Sprach opens Altr directly at the widget/app source.
 */
static void ga_set_source(struct ga_app *pApp, const char *file, uint32_t line)
{
    if (!pApp || !pApp->shm || pApp->slot < 0 || !file)
        return;
    struct copland_surface *s = &pApp->shm->surfaces[pApp->slot];
    int i = 0;
    while (file[i] && i < (int)sizeof(s->src_file) - 1) {
        s->src_file[i] = file[i];
        i++;
    }
    s->src_file[i] = '\0';
    s->src_line = line;
}

#define ga_bind_source(app_var) ga_set_source(&(app_var), __FILE__, (uint32_t)__LINE__)

/**
 * ga_enable_resize - Opt a guiapp surface into live WM corner-drag resize.
 * Caller must have allocated pApp->buf with size max_w * max_h and set
 * pApp->stride = max_w before ga_init (or we announce buffer_stride here).
 */
static void ga_enable_resize(struct ga_app *pApp, int min_w, int min_h,
                             int max_w, int max_h)
{
    if (!pApp || !pApp->shm || pApp->slot < 0)
        return;
    struct copland_surface *s = &pApp->shm->surfaces[pApp->slot];
    pApp->max_w = max_w;
    pApp->max_h = max_h;
    if (pApp->stride < max_w)
        pApp->stride = max_w;
    s->buffer_stride = (uint32_t)pApp->stride;
    s->min_w = min_w;
    s->min_h = min_h;
    s->max_w = max_w;
    s->max_h = max_h;
    s->flags |= COPLAND_SURF_RESIZABLE;
}

/**
 * ga_sync_resize - Poll whether the WM resized our surface; updates pApp->w/h.
 * Returns 1 if geometry changed (caller should re-render and ga_flip).
 */
static int ga_sync_resize(struct ga_app *pApp)
{
    if (!pApp || !pApp->shm || !pApp->buf)
        return 0;
    if (pApp->slot < 0 || pApp->slot >= COPLAND_MAX_SURFACES
        || !pApp->shm->surfaces[pApp->slot].in_use
        || pApp->shm->surfaces[pApp->slot].buffer_ptr
               != (uint32_t)(uintptr_t)pApp->buf) {
        int found = -1;
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
            if (pApp->shm->surfaces[i].in_use
                && pApp->shm->surfaces[i].buffer_ptr
                       == (uint32_t)(uintptr_t)pApp->buf) {
                found = i;
                break;
            }
        }
        if (found < 0)
            return 0;
        pApp->slot = found;
    }
    struct copland_surface *s = &pApp->shm->surfaces[pApp->slot];
    if ((s->flags & COPLAND_SURF_RESIZED) || s->w != pApp->w || s->h != pApp->h) {
        int nw = s->w, nh = s->h;
        if (pApp->max_w > 0 && nw > pApp->max_w) nw = pApp->max_w;
        if (pApp->max_h > 0 && nh > pApp->max_h) nh = pApp->max_h;
        if (nw > 0 && nh > 0) {
            pApp->w = nw;
            pApp->h = nh;
        }
        s->flags &= ~COPLAND_SURF_RESIZED;
        return 1;
    }
    return 0;
}

/** ga_theme_changed - 1 when global Light/Dark ui_theme toggled since last check. */
static int ga_theme_changed(struct ga_app *pApp)
{
    uint32_t cur = shm_ui_theme();
    uint32_t generation = copland_shm_get()->ui_generation;
    if (cur != pApp->last_theme || generation != pApp->last_generation) {
        pApp->last_generation = generation;
        pApp->last_theme = cur;
        return 1;
    }
    return 0;
}

/**
 * ga_relocate - re-find our surface by pixel buffer.
 *
 * The WM is allowed to MOVE a surface to a different slot (that is how
 * raise-to-front is implemented).  The slot number captured in
 * ga_init() then points at somebody else's window, so the visibility
 * flag the WM clears on "Close" is never observed by the owner: the
 * app kept running and the window stayed on screen.  The pixel buffer
 * address is unique per app, so it is a reliable identity.
 * Returns the slot, or -1 when our surface is gone.
 */
static int ga_relocate(struct ga_app *pApp)
{
    if (!pApp->shm || !pApp->buf)
        return -1;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (pApp->shm->surfaces[i].in_use &&
            pApp->shm->surfaces[i].buffer_ptr ==
                (uint32_t)(uintptr_t)pApp->buf) {
            pApp->slot = i;
            return i;
        }
    }
    return -1;
}

/**
 * ga_dead - 1 when the WM wants this app to exit, 0 otherwise.
 *
 * Delegates to copland_client_alive() so every Copland client — the
 * guiapp scaffold and the hand-rolled apps — answers "may I keep
 * running?" the same way.  Keyed on COPLAND_SURF_CLOSED, not on
 * VISIBLE: the WM clears VISIBLE for minimise, workspace switch and
 * Show Desktop, and the app has to survive all three.
 */
static int ga_dead(struct ga_app *pApp)
{
    if (!pApp->shm || !pApp->buf)
        return 1;
    if (!copland_client_alive(pApp->shm, &pApp->slot,
                              (uint32_t)(uintptr_t)pApp->buf)) {
        if (pApp->slot >= 0 && pApp->slot < COPLAND_MAX_SURFACES &&
            pApp->shm->surfaces[pApp->slot].in_use &&
            pApp->shm->surfaces[pApp->slot].buffer_ptr ==
                (uint32_t)(uintptr_t)pApp->buf) {
            copland_cmd_push(pApp->shm, COPLAND_CMD_DESTROY_SURFACE,
                             pApp->slot, 0, 0, 0, 0, 0);
            pApp->shm->dirty = 1;
        }
        return 1;
    }
    return 0;
}

/**
 * ga_getkey - pop one keystroke from the mailbox, or -1.
 */
static int ga_getkey(struct ga_app *pApp)
{
    if (pApp->mb->read_idx == pApp->mb->write_idx)
        return -1;
    unsigned char ch = pApp->mb->buf[pApp->mb->read_idx];
    pApp->mb->read_idx = (pApp->mb->read_idx + 1) % GA_MAILBOX_SIZE;
    ga_hot_burst = 4u;
    return ch;
}

/**
 * ga_flip - mark this window's surface rect dirty so Copland re-composites
 * incrementally (only this window's bounds instead of a 1.92 MB full-screen
 * redraw).  Falls back to shm->dirty=1 only if geometry is uninitialized.
 */
static void ga_flip(struct ga_app *pApp)
{
    struct copland_surface *s;
    if (!pApp->shm)
        return;
    if (!(pApp->slot >= 0 && pApp->slot < COPLAND_MAX_SURFACES &&
          pApp->shm->surfaces[pApp->slot].in_use &&
          pApp->shm->surfaces[pApp->slot].buffer_ptr ==
              (uint32_t)(uintptr_t)pApp->buf))
        if (ga_relocate(pApp) < 0)
            return;                /* surface gone: nothing to damage */
    s = &pApp->shm->surfaces[pApp->slot];
    if (s->w > 0 && s->h > 0) {
        s->dmg_x = s->x; s->dmg_y = s->y;
        s->dmg_w = s->w; s->dmg_h = s->h;
    } else {
        pApp->shm->dirty = 1;
    }
    ga_hot_burst = 4u;
}

/* ── Pointer events ──
 *
 * guiapp clients were keyboard-only: the WM had no way to deliver a
 * click, so every "button" drawn in a client window was decoration.
 * A single shared event cell carries the latest pointer state to
 * whichever client holds the focus.  One cell (not a ring) is enough
 * because a client polls on every tick and only cares about the most
 * recent press; a ring would need per-app addressing, and the address
 * space of these mailboxes is already hand-allocated.
 *
 * Contract: seq bumps once per delivered event, x/y are WINDOW-LOCAL
 * pixels, buttons uses 1=left 2=right 4=middle.  A press is a new seq
 * with buttons != 0; the release is a new seq with buttons == 0 at the
 * same coordinates. */
#define GA_MOUSE_ADDR 0x04030000u

struct ga_mouse_ev {
    volatile uint32_t seq;        /* +0x00: bumps on button/move event      */
    volatile int32_t  x, y;       /* +0x04, +0x08: window-local pixels      */
    volatile uint32_t buttons;    /* +0x0C: 1=left 2=right 4=middle         */
    volatile int32_t  dz;         /* +0x10: last wheel delta (>0 down, <0 up) */
    volatile uint32_t wheel_seq;  /* +0x14: bumps on every wheel event      */
    volatile int32_t  wheel_acc;  /* +0x18: per-focus signed wheel sum      */
    volatile uint32_t target_buf; /* +0x1C: focused client buffer_ptr       */
};

/**
 * ga_mouse - 1 if a new pointer event arrived since the last call.
 * Fills only the non-NULL output pointers.
 */
static int ga_mouse(int32_t *x, int32_t *y, uint32_t *buttons)
{
    static uint32_t seen;
    volatile struct ga_mouse_ev *m =
        (volatile struct ga_mouse_ev *)GA_MOUSE_ADDR;

    if (m->seq == seen)
        return 0;
    seen = m->seq;
    if (x) *x = m->x;
    if (y) *y = m->y;
    if (buttons) *buttons = m->buttons;
    ga_hot_burst = 4u;
    return 1;
}

/**
 * ga_mouse_wheel_for - return accumulated signed wheel delta (>0 down, <0 up)
 * delivered to pApp since the last call, or 0 if none.  Zero dropped ticks and
 * zero cross-app leakage across focus switches.
 */
static int ga_mouse_wheel_for(const struct ga_app *pApp)
{
    static uint32_t seen_seq;
    static int32_t  seen_acc;
    static uint32_t seen_buf;
    static int      inited;
    volatile struct ga_mouse_ev *m =
        (volatile struct ga_mouse_ev *)GA_MOUSE_ADDR;
    uint32_t my_buf = (pApp && pApp->buf) ? (uint32_t)(uintptr_t)pApp->buf : 0u;
    uint32_t tbuf = m->target_buf;
    uint32_t wseq = m->wheel_seq;
    int32_t  wacc = m->wheel_acc;

    if (!inited) {
        seen_seq = wseq;
        seen_acc = wacc;
        seen_buf = tbuf;
        inited = 1;
        return 0;
    }
    if (my_buf && tbuf && tbuf != my_buf) {
        seen_buf = 0u;
        return 0;
    }
    if (wseq == seen_seq)
        return 0;
    int32_t d = (seen_buf == tbuf && tbuf != 0u) ? (wacc - seen_acc) : wacc;
    seen_seq = wseq;
    seen_acc = wacc;
    seen_buf = tbuf;
    if (d != 0)
        ga_hot_burst = 4u;
    return (int)d;
}

/**
 * ga_mouse_wheel - convenience 0-arg wheel delta poll (accumulated signed dz).
 */
static int ga_mouse_wheel(void)
{
    return ga_mouse_wheel_for((const struct ga_app *)0);
}

/**
 * ga_mouse_ex - combined pointer + wheel poll.  Returns 1 if either a pointer
 * event or a wheel event arrived since the last call.
 */
static int ga_mouse_ex(const struct ga_app *pApp, int32_t *x, int32_t *y,
                       uint32_t *buttons, int32_t *dz)
{
    int got_ptr = ga_mouse(x, y, buttons);
    int w = ga_mouse_wheel_for(pApp);
    if (dz)
        *dz = w;
    if (!got_ptr && w != 0) {
        volatile struct ga_mouse_ev *m =
            (volatile struct ga_mouse_ev *)GA_MOUSE_ADDR;
        if (x) *x = m->x;
        if (y) *y = m->y;
        if (buttons) *buttons = m->buttons;
    }
    return (got_ptr || w != 0) ? 1 : 0;
}

/* ── clipped draw helpers into app->buf (stride-aware for live resize) ── */

static inline int ga_stride(const struct ga_app *pApp)
{
    return pApp->stride > 0 ? pApp->stride : pApp->w;
}

static void ga_rect(struct ga_app *pApp, int x, int y,
                    int w, int h, uint32_t c)
{
    int st = ga_stride(pApp);
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > pApp->w) w = pApp->w - x;
    if (y + h > pApp->h) h = pApp->h - y;
    if (w <= 0 || h <= 0)
        return;
    for (int yy = y; yy < y + h; yy++) {
        uint32_t *dst = &pApp->buf[yy * st + x];
        int rem = w;
        while (rem >= 4) {
            dst[0] = c; dst[1] = c; dst[2] = c; dst[3] = c;
            dst += 4;
            rem -= 4;
        }
        while (rem-- > 0)
            *dst++ = c;
    }
}

#define M4K_UI_HEADING
#define M4K_UI_CLIENT
#include "../lib/ui_text.h"

static void ga_char(struct ga_app *pApp, int x, int y, char ch, uint32_t c) {
	char text[2] = {ch, 0};
	musr_ui_text(pApp->buf, ga_stride(pApp), pApp->w, pApp->h, x, y, text, 1, c, 0);
}

static int ga_strlen(const char *s)
{
    int n = 0;
    while (s && s[n]) n++;
    return n;
}

static void ga_str(struct ga_app *pApp, int x, int y,
                   const char *s, uint32_t c)
{
	musr_ui_text(pApp->buf, ga_stride(pApp), pApp->w, pApp->h, x, y, s, -1, c, 0);
}

static void ga_str_clip(struct ga_app *pApp, int x, int y,
                        const char *s, int maxch, uint32_t c)
{
	musr_ui_text(pApp->buf, ga_stride(pApp), pApp->w, pApp->h, x, y, s, maxch, c, 0);
}

static void ga_itoa(int v, char *out)
{
    char tmp[12];
    int neg = v < 0;
    unsigned uv = neg ? -v : v;
    int i = 0;
    do { tmp[i++] = '0' + uv % 10; uv /= 10; } while (uv);
    int o = 0;
    if (neg) out[o++] = '-';
    while (i > 0) out[o++] = tmp[--i];
    out[o] = 0;
}

static void ga_str_bold(struct ga_app *pApp, int x, int y, const char *s, uint32_t c) {
	musr_ui_text(pApp->buf, ga_stride(pApp), pApp->w, pApp->h, x, y, s, -1, c, 1);
}

/**
 * ga_chrome - draw the standard window title bar.
 *
 * Apple window anatomy: a light titlebar separated from content by one
 * hairline, three traffic lights on the LEFT, and a centred title in
 * secondary grey.  The old bar was an orange slab with a red box in the
 * top-right corner — a different design language from the terminal's
 * chrome, sitting in the same desktop.  There is now exactly one window
 * chrome in the system.
 *
 * Returns 0; click routing lives in ga_chrome_hit() and in the WM (the
 * WM owns close, so a window can be closed even if its app ignores
 * chrome clicks).
 */
static int ga_chrome(struct ga_app *pApp, const char *title)
{
    int cy = GA_TITLE_H / 2;
    int st = ga_stride(pApp);
    ua_aqua_titlebar(pApp->buf, st, pApp->h, 0, 0, pApp->w, GA_TITLE_H);
    for (int i = 0; i < 3; i++)
        ua_traffic_light(pApp->buf, st, pApp->h, UA_TRAFFIC_X0 + i * UA_TRAFFIC_GAP,
                         cy, UA_TRAFFIC_R, i);

    /* Subtle bottom-right resize grip ticks for resizable windows */
    if (pApp->max_w > 0 && pApp->w > 24 && pApp->h > GA_TITLE_H + 16) {
        for (int d = 0; d < 3; d++) {
            int span = 4 + d * 3;
            for (int k = 0; k < span; k++)
                ga_rect(pApp, pApp->w - 3 - k, pApp->h - 3 - (span - 1 - k),
                        1, 1, UA_LABEL4);
        }
    }

    int tw = musr_ui_size(title, 1);
    int room = pApp->w - 2 * (UA_TRAFFIC_X0 + UA_TRAFFIC_GAP * 2 + 8);
    if (tw > room) tw = room;
    if (tw > 0)
        musr_ui_label(pApp->buf, st, pApp->w, pApp->h, (pApp->w - tw) / 2,
                      cy - 4, title, tw, UA_LABEL, 1);
    return 0;
}

/** ga_chrome_hit - which titlebar control is at (lx,ly), if any. */
#define GA_HIT_NONE   0
#define GA_HIT_CLOSE  1
#define GA_HIT_MIN    2
#define GA_HIT_MAX    3
static int ga_chrome_hit(struct ga_app *pApp, int lx, int ly)
{
    (void)pApp;
    if (ly < 0 || ly >= GA_TITLE_H)
        return GA_HIT_NONE;
    if (lx >= UA_TRAFFIC_X0 - 7 && lx < UA_TRAFFIC_X0 + 7)
        return GA_HIT_CLOSE;
    if (lx >= UA_TRAFFIC_X0 + UA_TRAFFIC_GAP - 7 &&
        lx < UA_TRAFFIC_X0 + UA_TRAFFIC_GAP + 7)
        return GA_HIT_MIN;
    if (lx >= UA_TRAFFIC_X0 + UA_TRAFFIC_GAP * 2 - 7 &&
        lx < UA_TRAFFIC_X0 + UA_TRAFFIC_GAP * 2 + 7)
        return GA_HIT_MAX;
    return GA_HIT_NONE;
}

/* ══════════════ shared widget helpers (sys suite apps) ══════════════
 * Added for the 2026-09 desktop-app suite: 3D button, progress bar,
 * line-graph plot, checkbox, click hit-test.  All clip like ga_rect. */

#define GA_BTN_DOWN 1
#define GA_BTN_UP   0

/* Button states.  `focus` is orthogonal: a disabled button can still
 * be reached by Tab and show why it is unavailable, but it never
 * paints itself as actionable. */
#define GA_BTN_NORMAL    0
#define GA_BTN_HOVER     1
#define GA_BTN_PRESSED   2
#define GA_BTN_DISABLED  3

/** ga_focus_ring - 2px accent ring OUTSIDE a control. */
static void ga_focus_ring(struct ga_app *pApp, int x, int y,
                          int w, int h, int r)
{
    ua_stroke_round(pApp->buf, ga_stride(pApp), pApp->h,
                    x - 2, y - 2, w + 4, h + 4,
                    r + 2, UA_BLUE);
}

/** ga_button_state - a push button with all four widget states.
 *
 * The old helper only knew `pressed`; every other control was drawn
 * permanently normal, so unavailable actions (Kill with no selection,
 * Mount with no row, Stop before playback) looked identical to live
 * ones.  Disabled now reads as recessed grey + tertiary label, hover
 * as a blue tint, pressed as the accent fill, and focus as an outer
 * ring.  Hit-testing stays with the caller via ga_in(). */
static void ga_button_state(struct ga_app *pApp, int x, int y,
                            int w, int h, const char *label,
                            int state, int focus)
{
    int st = ga_stride(pApp);
    int dark = (int)ua_theme_id();
    uint32_t top, bot, rim, fg;
    int spec = 140;

    if (state == GA_BTN_PRESSED) {
        top = UA_AQUA_HI;
        bot = UA_AQUA_BOT;
        rim = 0x0024589Au;
        fg = UA_LABEL_ON_BLUE;
        spec = 120;
    } else if (state == GA_BTN_DISABLED) {
        top = UA_FILL4;
        bot = UA_FILL4;
        rim = UA_SEP;
        fg = UA_LABEL3;
        spec = 0;
    } else if (state == GA_BTN_HOVER) {
        top = dark ? 0x00304868u : 0x00ECF4FCu;
        bot = dark ? 0x00243852u : 0x00D4E4F6u;
        rim = dark ? 0x004A70A0u : 0x007AA4D6u;
        fg = UA_LABEL;
    } else {
        top = dark ? 0x003E424Au : 0x00FEFEFEu;
        bot = dark ? 0x002E3138u : 0x00E2E2E6u;
        rim = dark ? 0x00525660u : 0x009B9B9Fu;
        fg = UA_LABEL;
        spec = dark ? 35 : 210;
    }

    ua_fill_round_grad(pApp->buf, st, pApp->h, x, y, w, h,
                       UA_R_CONTROL, top, bot, rim, spec);
    if (focus)
        ga_focus_ring(pApp, x, y, w, h, UA_R_CONTROL);

    if (label && w > 4) {
        int room = w > 16 ? w - 10 : w - 2;
        int width = musr_ui_measure(label);
        int tx = x + (w - (width < room ? width : room)) / 2;
        musr_ui_label(pApp->buf, st, pApp->w, pApp->h, tx, y + (h-8)/2,
                      label, room, fg, 0);
    }
}

/** ga_button - compatibility wrapper: normal or pressed only. */
static int ga_button(struct ga_app *pApp, int x, int y,
                     int w, int h, const char *label, int pressed)
{
    ga_button_state(pApp, x, y, w, h, label,
                    pressed ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
    return 1;   /* bounds checked by caller via ga_in */
}

/** ga_in - rect hit-test for window-local click coords. */
static int ga_in(int lx, int ly, int x, int y, int w, int h)
{
    return lx >= x && lx < x + w && ly >= y && ly < y + h;
}

/** ga_progress - horizontal progress bar (0..1000 permille).
 *
 * Light trough, accent fill, both rounded: a dark 0x606060 slab on a
 * white window read as a hole punched through the surface.  The fill
 * turns red only when the value is at the top of its range, which is
 * the one case where colour carries information instead of decoration. */
static void ga_progress(struct ga_app *pApp, int x, int y,
                        int w, int h, int permille)
{
    int st = ga_stride(pApp);
    int r = h / 2 > UA_R_CONTROL ? UA_R_CONTROL : h / 2;
    int dark = (int)ua_theme_id();
    uint32_t top = UA_AQUA_HI;
    uint32_t bot = UA_AQUA_BOT;

    ua_fill_round_grad(pApp->buf, st, pApp->h, x, y, w, h, r,
                       dark ? 0x001C1E22u : 0x00D0D2D8u,
                       dark ? 0x002A2D34u : 0x00EAECEF,
                       dark ? 0x00444850u : 0x00A8ACB4u, 0);
    if (permille < 0) permille = 0;
    if (permille > 1000) permille = 1000;
    if (permille >= 900) {
        top = 0x00FF7A70u;
        bot = 0x00C8241Cu;
    }
    int fw = (w - 2) * permille / 1000;
    if (fw > 2)
        ua_fill_round_grad(pApp->buf, st, pApp->h, x + 1, y + 1, fw, h - 2,
                           (h - 2) / 2 > UA_R_CONTROL ? UA_R_CONTROL : (h - 2) / 2,
                           top, bot, 0xFFFFFFFFu, 140);
}

/** ga_graph - plot a history of 0..1000 permille samples as a
 * filled area chart inside (x,y,w,h).  `samples` holds up to `cap`
 * entries and `n` of them are valid; the trace is right-aligned so a
 * short history leaves the left side blank instead of stretching two
 * samples into half-screen-wide blocks. */
static void ga_graph(struct ga_app *pApp, int x, int y,
                     int w, int h, const uint16_t *samples,
                     int n, int cap, uint32_t line, uint32_t fill)
{
    /* A well, not a black box: the graph is data inside a document
     * window, so it gets the same recessed fill an input field uses,
     * with hairline grid rules.  The trace colours come from the
     * caller and are now tints rather than near-black slabs. */
    ua_fill_round(pApp->buf, pApp->w, pApp->h, x, y, w, h,
                  UA_R_CARD, UA_WELL);
    /* grid lines every quarter */
    for (int g = 1; g < 4; g++)
        ua_hline(pApp->buf, pApp->w, pApp->h, x + 1, y + h * g / 4,
                 w - 2, UA_SEP);
    if (cap < 2)
        cap = 2;
    if (n > cap)
        n = cap;
    if (n < 1)
        return;
    /* Area chart: every column is filled from the sample down to the
     * baseline, then the trace is drawn on top.  The earlier version
     * only filled BETWEEN consecutive samples, so a flat trace
     * collapsed to a row of 1px dots and the panels looked empty. */
    int first = cap - n;
    for (int i = 0; i < n; i++) {
        int c = first + i;
        int sx = x + c * (w - 1) / (cap - 1);
        int nx = (c + 1 < cap) ? x + (c + 1) * (w - 1) / (cap - 1)
                               : x + w;
        int cw = nx - sx;
        if (cw < 1)
            cw = 1;
        int sy = y + h - 2 - (h - 4) * samples[i] / 1000;
        if (sy > y + h - 2)
            sy = y + h - 2;
        ga_rect(pApp, sx, sy, cw, y + h - sy, fill);
        ga_rect(pApp, sx, sy, cw, 1, line);
    }
}

/** Native 18 px headings with their own face and baseline. */
static void ga_char2(struct ga_app *pApp, int x, int y, char ch, uint32_t c) {
	char str[2] = {ch, 0};
	musr_ui_label(pApp->buf, ga_stride(pApp), pApp->w, pApp->h, x, y, str, -1, c, 2);
}

static void ga_str2(struct ga_app *pApp, int x, int y, const char *s, uint32_t c) {
	musr_ui_label(pApp->buf, ga_stride(pApp), pApp->w, pApp->h, x, y, s, -1, c, 2);
}

/**
 * ga_wait - Cooperative adaptive event-loop pacing for Copland GUI apps.
 * Yields briefly (4 frames) right after any mouse/key/wheel/flip event for
 * < 1 ms interactive response, then sleeps <= 20 ms when idle so background
 * apps never starve Sprach or Copland in QEMU TCG.
 */
static inline void ga_wait(uint32_t ms)
{
    if (ga_hot_burst > 0u) {
        ga_hot_burst--;
        m4k_yield();
        return;
    }
    if (ms == 0u) {
        m4k_yield();
    } else if (ms <= 100u) {
        m4k_sleep(ms > 20u ? 20u : ms);
    } else {
        m4k_sleep(ms);
    }
}

/* Route guiapp event-loop m4k_sleep() calls through adaptive ga_wait(). */
#define m4k_sleep(ms) ga_wait((uint32_t)(ms))

#endif /* _M4KK1_CMD_GUIAPP_H_ */
