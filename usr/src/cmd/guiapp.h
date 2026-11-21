/*
 * ==== guiapp.h — shared Copland GUI-app scaffolding ====
 * M4KK1 4P1 - usr/src/cmd/guiapp.h
 * Description: Common header for standalone Copland client apps
 *              (clock, logview, info, automission, backup, ...).
 *              Provides the 5x7 font, clipped draw helpers, surface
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

/* Globals required by m4sh.h (every app defines these) */
extern int out_fd;
extern char cwd[256];

/* ── app geometry conventions ── */
#define GA_TITLE_H     18
#define GA_CLOSE_W     12
#define GA_ROW_H       10          /* 5x7 text line pitch */

/* ══════════════ tiny 5x7 font (same table as calc/fm) ══════════════ */
static const uint8_t ga_font5x7[96][5] = {
    {0,0,0,0,0},{0,0,95,0,0},{0,7,0,7,0},{20,127,20,127,20},{36,42,127,42,18},{35,19,8,100,98},{54,73,85,34,80},{0,5,3,0,0},
    {0,28,34,65,0},{0,65,34,28,0},{20,8,62,8,20},{8,8,62,8,8},{0,80,48,0,0},{8,8,8,8,8},{0,96,96,0,0},{64,48,8,6,1},
    {62,81,73,69,62},{0,66,127,64,0},{66,97,81,73,70},{34,65,73,73,54},{24,20,18,127,16},{39,69,69,69,57},{60,74,73,73,48},{1,113,9,5,3},
    {54,73,73,73,54},{6,73,73,73,62},{0,54,54,0,0},{0,86,54,0,0},{8,20,34,65,0},{20,20,20,20,20},{0,65,34,20,8},{2,1,81,9,6},
    {50,73,121,65,62},{126,9,9,9,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,65,62},{127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},
    {127,8,8,8,127},{0,65,127,65,0},{32,64,65,63,1},{127,8,20,34,65},{127,64,64,64,64},{127,2,12,2,127},{127,2,4,8,127},{62,65,65,65,62},
    {127,9,9,9,6},{62,65,81,33,94},{127,9,25,41,70},{70,73,73,73,49},{1,1,127,1,1},{63,64,64,64,63},{31,32,64,32,31},{127,32,24,32,127},
    {99,20,8,20,99},{3,4,120,4,3},{97,81,73,69,67},{0,127,65,65,0},{1,6,8,48,64},{0,65,65,127,0},{4,2,1,2,4},{64,64,64,64,64},
    {0,1,2,4,0},{32,84,84,84,120},{127,68,68,68,56},{56,68,68,68,40},{56,68,68,68,127},{56,84,84,84,24},{8,126,9,1,2},{12,82,82,82,62},
    {127,4,4,4,120},{0,68,125,64,0},{32,64,68,61,0},{127,16,40,68,0},{0,65,127,64,0},{124,4,120,4,120},{124,4,4,4,120},{56,68,68,68,56},
    {124,20,20,20,8},{8,20,20,20,124},{124,8,4,4,8},{72,84,84,84,36},{4,63,68,64,32},{60,64,64,32,124},{28,32,64,32,28},{60,64,48,64,60},
    {68,40,16,40,68},{12,80,80,80,60},{68,100,84,76,68},{8,54,65,65,0},{0,0,127,0,0},{0,65,65,54,8},{2,1,2,4,2},{0,0,0,0,0},
};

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
};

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
    return copland_client_alive(pApp->shm, &pApp->slot,
                                (uint32_t)(uintptr_t)pApp->buf) ? 0 : 1;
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
    return ch;
}

/**
 * ga_flip - mark the whole surface dirty so copland re-composites.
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
    s->dmg_x = s->x; s->dmg_y = s->y;
    s->dmg_w = s->w; s->dmg_h = s->h;
    pApp->shm->dirty = 1;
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
#define GA_MOUSE_ADDR 0x006F0000u

struct ga_mouse_ev {
    volatile uint32_t seq;
    volatile int32_t  x, y;
    volatile uint32_t buttons;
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
    return 1;
}

/* ── clipped draw helpers into app->buf ── */

static void ga_rect(struct ga_app *pApp, int x, int y,
                    int w, int h, uint32_t c)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > pApp->w) w = pApp->w - x;
    if (y + h > pApp->h) h = pApp->h - y;
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++)
            pApp->buf[yy * pApp->w + xx] = c;
}

static void ga_char(struct ga_app *pApp, int x, int y,
                    char ch, uint32_t c)
{
    if (ch < 32 || ch > 126 || x < 0 || y < 0 ||
        x + 5 > pApp->w || y + 7 > pApp->h)
        return;
    const uint8_t *g = ga_font5x7[ch - 32];
    for (int col = 0; col < 5; col++) {
        uint8_t bits = g[col];
        for (int row = 0; row < 7; row++)
            if (bits & (1u << row))
                pApp->buf[(y + row) * pApp->w + x + col] = c;
    }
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
    for (int i = 0; s && s[i]; i++)
        ga_char(pApp, x + i * 6, y, s[i], c);
}

static void ga_str_clip(struct ga_app *pApp, int x, int y,
                        const char *s, int maxch, uint32_t c)
{
    for (int i = 0; s && s[i] && i < maxch; i++)
        ga_char(pApp, x + i * 6, y, s[i], c);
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

/**
 * ga_chrome - draw the standard title bar + close box.
 * Returns 1 if (lx,ly) window-local coordinates hit the close box.
 */
static int ga_chrome(struct ga_app *pApp, const char *title)
{
    uint32_t tc = 0x00A05010;
    ga_rect(pApp, 0, 0, pApp->w, GA_TITLE_H, tc);
    ga_str_clip(pApp, 4, 5, title,
                (pApp->w - GA_CLOSE_W - 8) / 6, 0x00FFFFFF);
    /* close box: red square with X, top-right */
    int cx = pApp->w - GA_CLOSE_W - 3;
    ga_rect(pApp, cx, 3, GA_CLOSE_W, GA_CLOSE_W, 0x00C03030);
    ga_char(pApp, cx + 3, 5, 'x', 0x00FFFFFF);
    return 0;
}

/* ══════════════ shared widget helpers (sys suite apps) ══════════════
 * Added for the 2026-09 desktop-app suite: 3D button, progress bar,
 * line-graph plot, checkbox, click hit-test.  All clip like ga_rect. */

#define GA_BTN_DOWN 1
#define GA_BTN_UP   0

/** ga_button - draw a 3D-shaded button.  Returns 1 when (lx,ly) is
 * inside its rect (click hit-test). */
static int ga_button(struct ga_app *pApp, int x, int y,
                     int w, int h, const char *label, int pressed)
{
    uint32_t face = pressed ? 0x00808080 : 0x00C8C8C8;
    ga_rect(pApp, x, y, w, h, face);
    /* top/left highlight, bottom/right shadow */
    ga_rect(pApp, x, y, w, 1, 0x00FFFFFF);
    ga_rect(pApp, x, y, 1, h, 0x00FFFFFF);
    ga_rect(pApp, x, y + h - 1, w, 1, 0x00505050);
    ga_rect(pApp, x + w - 1, y, 1, h, 0x00505050);
    if (label) {
        int n = ga_strlen(label);
        ga_str(pApp, x + (w - n * 6) / 2,
               y + (h - 7) / 2, label, 0x00202020);
    }
    return 1;   /* bounds checked by caller via ga_in */
}

/** ga_in - rect hit-test for window-local click coords. */
static int ga_in(int lx, int ly, int x, int y, int w, int h)
{
    return lx >= x && lx < x + w && ly >= y && ly < y + h;
}

/** ga_progress - horizontal progress bar (0..1000 permille). */
static void ga_progress(struct ga_app *pApp, int x, int y,
                        int w, int h, int permille)
{
    ga_rect(pApp, x, y, w, h, 0x00606060);
    if (permille < 0) permille = 0;
    if (permille > 1000) permille = 1000;
    int fw = (w - 2) * permille / 1000;
    ga_rect(pApp, x + 1, y + 1, fw, h - 2, 0x0030A030);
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
    ga_rect(pApp, x, y, w, h, 0x00181820);
    /* grid lines every quarter */
    for (int g = 1; g < 4; g++)
        ga_rect(pApp, x, y + h * g / 4, w, 1, 0x00303040);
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

/** ga_str2 - 2x scaled string (headers). */
static void ga_char2(struct ga_app *pApp, int x, int y,
                     char ch, uint32_t c)
{
    if (ch < 32 || ch > 126) return;
    const uint8_t *g = ga_font5x7[ch - 32];
    for (int col = 0; col < 5; col++) {
        uint8_t bits = g[col];
        for (int row = 0; row < 7; row++)
            if (bits & (1u << row))
                ga_rect(pApp, x + col * 2, y + row * 2, 2, 2, c);
    }
}

static void ga_str2(struct ga_app *pApp, int x, int y,
                    const char *s, uint32_t c)
{
    for (int i = 0; s && s[i]; i++)
        ga_char2(pApp, x + i * 12, y, s[i], c);
}

#endif /* _M4KK1_CMD_GUIAPP_H_ */
