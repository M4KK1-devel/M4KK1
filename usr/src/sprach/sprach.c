/*
 * M4KK1 4P1 - sprach.c
 * Description: Sprach window manager - core (mode-independent)
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * REFACTOR (2026-08-05):
 *   - Conditional compositing: m4k_flip() only on structural changes
 *     (window create/destroy, move, resize, Z-order change).
 *   - Top menubar (24 px, Mac OS style) with system name + clock.
 *   - Bottom taskbar (30 px) with window buttons.
 *   - Work area: y = MENUBAR_H .. SCREEN_H - TASKBAR_H.
 *   - Arrow cursor bitmap defined for future software-cursor use.
 *   - m4k_yield() + spin-wait for cooperative frame pacing.
 *
 * REFACTOR (2026-08-12) — Desktop redraft (bar + dock):
 *   - Bottom dock is 48 px (Mac OS style); 1 px bright top edge.
 *   - Dock shows one button per live window plus a "Terminal" launch
 *     button at the far right (spawns /bin/terminal, or focuses it).
 *   - Top menubar draws real "M4KK1" text and a HH:MM:SS clock that
 *     repaints every second (previously HH:MM on a 60-tick cadence).
 *   - Frame pacing via m4k_sleep(20) (~50 FPS) instead of spin-wait.
 *
 * BUGFIX (2026-08-12) — mouse Y axis, dock focus, dock clock:
 *   - Mouse Y: PS/2 dy > 0 = DOWN (toward the operator), screen Y grows
 *     down, so the accumulator ADDS (y += dy * 2).  The earlier strict
 *     inversion mirrored hit-test Y against the visible cursor.  Every
 *     move event is logged (x, y, dx, dy) on serial.
 *   - Dock buttons: active-window caching no longer pins "-2" while a
 *     terminal runs, so button clicks switch focus + repaint the dock;
 *     the click path also invalidates the highlight cache directly.
 *   - Dock: window buttons only; the HH:MM:SS clock lives on the menubar.
 */

#include "../lib/libgui.h"
#include "../lib/icons.h"
#include "../lib/icons_data.h"
#include "../lib/musr_inline.h"
#include "../lib/ui_apple.h"
#include "../../../sys/src/copland/copland_proto.h"
#include "sprach.h"
#include "sprach_theme.h"

/* Globals required by the m4sh.h ABI */
int out_fd = 1;
char cwd[256] = "/";

/* ── Zig hot-path pixel primitives (docs/zig-standard.md) ──
 * Build with -DUSE_ZIG_DRAW routes sp_fill/sp_rect/sp_draw_char/
 * sp_draw_str/sp_draw_str_bold to the Zig exports in spr_draw.zig
 * (byte-equivalent, verified by tools/build/zig_equivalence_test.py).
 * Without the define the pure-C originals below stay in use. */
#ifdef USE_ZIG_DRAW
extern void zsp_fill(uint32_t *buf, int n, uint32_t c);
extern void zsp_rect(uint32_t *buf, int bw, int bh, int x, int y,
                     int rw, int rh, uint32_t c);
extern void zsp_px(uint32_t *buf, int bw, int bh, int x, int y,
                   uint32_t c);
extern void zsp_draw_char(uint32_t *buf, int bw, int bh, int x, int y,
                          unsigned char ch, uint32_t fg);
extern void zsp_draw_str(uint32_t *buf, int bw, int bh, int x, int y,
                         const char *s, uint32_t fg);
extern void zsp_draw_str_bold(uint32_t *buf, int bw, int bh, int x, int y,
                              const char *s, uint32_t fg);
extern void zsp_gradient(uint32_t *buf, int bw, int bh, uint32_t top,
                         uint32_t bot, int gbase, int gmax);
extern void zsp_icon_blit32(uint32_t *buf, int bw, int x, int y,
                            const uint32_t *icon);
extern void zsp_icon_blit(uint32_t *buf, int bw, int bh, int x, int y,
                          const uint32_t *icon);
extern void zsp_draw_circle(uint32_t *buf, int bw, int bh, int cx, int cy,
                            int r, uint32_t c);
#endif

/* ── Copland new-protocol client state (phase 3: WM identity) ──
 *
 * Sprach connects through the same connection table as cptest, but
 * binds copland_compositor FIRST and thereby claims the WM privilege
 * (spec §15).  Its chrome surfaces (menubar, taskbar) live on the
 * new protocol; app windows stay on the legacy shm cmd ring until
 * they are migrated. */
static struct cp_conn sp_conn;
static struct cp_objmap sp_map;
static uint8_t sp_reqbuf[CP_MSG_MAX];
static struct cp_msgbuf sp_mb;

static uint32_t sp_id_comp;       /* compositor object id */
static uint32_t sp_id_shm;        /* shm object id */
static uint32_t sp_id_pool;       /* pool covering all chrome buffers */
static uint32_t sp_id_mb_surf;    /* menubar surface */
static uint32_t sp_id_tb_surf;    /* taskbar surface */
static uint32_t sp_id_mb_buf;     /* menubar buffer */
static uint32_t sp_id_tb_buf;     /* taskbar buffer */
static uint8_t  sp_proto_ready;   /* handshake done */

static void sp_send(uint32_t obj, uint32_t op)
{
    struct cp_ring r;

    if (cp_msg_finish(&sp_mb) < 0)
        return;
    cp_ring_init(&r, &sp_conn.req_head, &sp_conn.req_tail,
                 sp_conn.req_data, sp_conn.req_size);
    cp_ring_write(&r, sp_reqbuf, sp_mb.len);
}

/* Forward decl: defined later in this file (used by the Preferences
 * panel click handler for the theme-change repaint). */
static void sprach_desktop_paint(struct sprach_ctx *ctx);
static int desk_slot;   /* desktop background surface (-1 = none) */

static void sp_req(uint32_t obj, uint32_t op)
{
    cp_msg_start(&sp_mb, sp_reqbuf, sizeof(sp_reqbuf), obj, op);
}

static int sp_evt_pop(uint32_t *obj, uint32_t *op, uint32_t *a0)
{
    uint8_t buf[CP_MSG_MAX];
    struct cp_ring r;
    int rc;

    cp_ring_init(&r, &sp_conn.evt_head, &sp_conn.evt_tail,
                 sp_conn.evt_data, sp_conn.evt_size);
    rc = cp_ring_read(&r, buf, sizeof(buf));
    if (rc <= 0)
        return rc;
    *obj = (uint32_t)buf[0] | ((uint32_t)buf[1] << 8)
        | ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
    *op = (uint32_t)buf[4] | ((uint32_t)buf[5] << 8);
    if (a0) {
        struct cp_msg_reader rd;
        cp_reader_init(&rd, buf, (uint32_t)rc);
        *a0 = cp_get_u32(&rd);
    }
    return rc;
}

static int sp_wait_evt(uint32_t obj, uint32_t op, int spins)
{
    uint32_t eo, ep, ea;
    int s;

    for (s = 0; s < spins; s++) {
        while (sp_evt_pop(&eo, &ep, &ea) > 0) {
            if (eo == obj && ep == op)
                return 1;
        }
        m4k_yield();
    }
    return 0;
}

/* Click handler defined below sprach_handle_mouse; forward-declared so
 * the whole file compiles cleanly under -Werror=implicit-function-
 * declaration (GCC >= 14 treats implicit declarations as errors). */
static void sprach_handle_click(struct sprach_ctx *ctx);
static void sprach_terminal_key(struct sprach_ctx *ctx, unsigned char ch);
static void sprach_focus_foreign(struct sprach_ctx *ctx, int slot);
static void sprach_focus_fallback(struct sprach_ctx *ctx);
static void sprach_launch_fm(struct sprach_ctx *ctx);
static uint32_t focus_seen_mask;   /* new-client one-shot (poll_new_clients) */
static int focus_fg_slot = -1;     /* last foreign client we focused (-1 none) */

static uint32_t sprach_bufs[SPRACH_WINDOW_COUNT]
                          [SPRACH_WIN_W * SPRACH_WIN_H]
    __attribute__((aligned(16)));

/* Per-window maximize backing stores.  A single shared buffer let two
 * maximized windows alias each other's pixels — the second MAX
 * silently repainted the first window's content. */
static uint32_t maximize_bufs[SPRACH_WINDOW_COUNT]
                             [SCREEN_W * SCREEN_H]
    __attribute__((aligned(16)));

static uint32_t taskbar_buf[SCREEN_W * TASKBAR_H]
    __attribute__((aligned(16)));
/* menubar_buf stays static; its address is passed directly. */
#define SP_TASKBAR_BUF taskbar_buf

static uint32_t menubar_buf[SCREEN_W * MENUBAR_H]
    __attribute__((aligned(16)));

/* ── 16×16 Arrow cursor bitmap (BGRA) ──
 *
 * Each pixel: 0x00FFFFFF = white arrow, 0x00000000 = background.
 * Used when/if software cursor rendering is needed (currently the
 * kernel handles cursor drawing via m4k_update_cursor). */

static const uint32_t cursor_arrow[16 * 16] = {
    0x00FFFFFF, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00FFFFFF, 0x00FFFFFF, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00000000, 0x00000000, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00FFFFFF, 0x00FFFFFF, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00FFFFFF, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00FFFFFF, 0x00FFFFFF, 0x00FFFFFF, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
};

/* ── 5×7 bitmap font, full printable ASCII (0x20..0x7E) ── */
/* Each row: bits 4..0 = 5 horizontal pixels (bit4 = leftmost). */

static const unsigned char font5x7[95][7] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* ' ' */
    {0x04,0x04,0x04,0x04,0x04,0x00,0x04}, /* ! */
    {0x0A,0x0A,0x0A,0x00,0x00,0x00,0x00}, /* " */
    {0x0A,0x0A,0x1F,0x0A,0x1F,0x0A,0x0A}, /* # */
    {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04}, /* $ */
    {0x18,0x19,0x02,0x04,0x08,0x13,0x03}, /* % */
    {0x0C,0x12,0x14,0x08,0x15,0x12,0x0D}, /* & */
    {0x0C,0x04,0x08,0x00,0x00,0x00,0x00}, /* ' */
    {0x02,0x04,0x08,0x08,0x08,0x04,0x02}, /* ( */
    {0x08,0x04,0x02,0x02,0x02,0x04,0x08}, /* ) */
    {0x00,0x04,0x15,0x0E,0x15,0x04,0x00}, /* * */
    {0x00,0x04,0x04,0x1F,0x04,0x04,0x00}, /* + */
    {0x00,0x00,0x00,0x00,0x0C,0x04,0x08}, /* , */
    {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, /* - */
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}, /* . */
    {0x01,0x02,0x02,0x04,0x08,0x08,0x10}, /* / */
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, /* 0 */
    {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, /* 1 */
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, /* 2 */
    {0x0E,0x11,0x01,0x06,0x01,0x11,0x0E}, /* 3 */
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, /* 4 */
    {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, /* 5 */
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, /* 6 */
    {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, /* 7 */
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, /* 8 */
    {0x0E,0x11,0x11,0x0F,0x01,0x01,0x0E}, /* 9 */
    {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}, /* : */
    {0x00,0x0C,0x0C,0x00,0x0C,0x04,0x08}, /* ; */
    {0x02,0x04,0x08,0x10,0x08,0x04,0x02}, /* < */
    {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00}, /* = */
    {0x08,0x04,0x02,0x01,0x02,0x04,0x08}, /* > */
    {0x0E,0x11,0x01,0x02,0x04,0x00,0x04}, /* ? */
    {0x0E,0x11,0x01,0x0D,0x15,0x15,0x0E}, /* @ */
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, /* A */
    {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, /* B */
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, /* C */
    {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E}, /* D */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, /* E */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, /* F */
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, /* G */
    {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, /* H */
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, /* I */
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, /* J */
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, /* K */
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, /* L */
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, /* M */
    {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, /* N */
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, /* O */
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, /* P */
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, /* Q */
    {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, /* R */
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, /* S */
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, /* T */
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, /* U */
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, /* V */
    {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}, /* W */
    {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, /* X */
    {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, /* Y */
    {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, /* Z */
    {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E}, /* [ */
    {0x10,0x08,0x08,0x04,0x02,0x02,0x01}, /* \ */
    {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E}, /* ] */
    {0x04,0x0A,0x11,0x00,0x00,0x00,0x00}, /* ^ */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x1F}, /* _ */
    {0x08,0x04,0x02,0x00,0x00,0x00,0x00}, /* ` */
    {0x00,0x00,0x0E,0x01,0x0F,0x11,0x0F}, /* a */
    {0x10,0x10,0x1E,0x11,0x11,0x11,0x1E}, /* b */
    {0x00,0x00,0x0E,0x11,0x10,0x11,0x0E}, /* c */
    {0x01,0x01,0x0F,0x11,0x11,0x11,0x0F}, /* d */
    {0x00,0x00,0x0E,0x11,0x1F,0x10,0x0E}, /* e */
    {0x06,0x09,0x08,0x1C,0x08,0x08,0x08}, /* f */
    {0x00,0x0F,0x11,0x11,0x0F,0x01,0x0E}, /* g */
    {0x10,0x10,0x1E,0x11,0x11,0x11,0x11}, /* h */
    {0x04,0x00,0x0C,0x04,0x04,0x04,0x0E}, /* i */
    {0x02,0x00,0x06,0x02,0x02,0x12,0x0C}, /* j */
    {0x10,0x10,0x12,0x14,0x18,0x14,0x12}, /* k */
    {0x0C,0x04,0x04,0x04,0x04,0x04,0x0E}, /* l */
    {0x00,0x00,0x1A,0x15,0x15,0x15,0x15}, /* m */
    {0x00,0x00,0x1E,0x11,0x11,0x11,0x11}, /* n */
    {0x00,0x00,0x0E,0x11,0x11,0x11,0x0E}, /* o */
    {0x00,0x00,0x1E,0x11,0x1E,0x10,0x10}, /* p */
    {0x00,0x00,0x0F,0x11,0x0F,0x01,0x01}, /* q */
    {0x00,0x00,0x16,0x19,0x10,0x10,0x10}, /* r */
    {0x00,0x00,0x0F,0x10,0x0E,0x01,0x1E}, /* s */
    {0x08,0x08,0x1C,0x08,0x08,0x09,0x06}, /* t */
    {0x00,0x00,0x11,0x11,0x11,0x13,0x0D}, /* u */
    {0x00,0x00,0x11,0x11,0x11,0x0A,0x04}, /* v */
    {0x00,0x00,0x11,0x11,0x15,0x15,0x0A}, /* w */
    {0x00,0x00,0x11,0x0A,0x04,0x0A,0x11}, /* x */
    {0x00,0x00,0x11,0x11,0x0F,0x01,0x0E}, /* y */
    {0x00,0x00,0x1F,0x02,0x04,0x08,0x1F}, /* z */
    {0x06,0x08,0x08,0x10,0x08,0x08,0x06}, /* { */
    {0x04,0x04,0x04,0x04,0x04,0x04,0x04}, /* | */
    {0x0C,0x02,0x02,0x01,0x02,0x02,0x0C}, /* } */
    {0x08,0x15,0x02,0x00,0x00,0x00,0x00}, /* ~ */
};

/* ── Generic pixel helpers (into arbitrary buffer) ── */

static void sp_px(uint32_t *buf, int bw, int bh, int x, int y, uint32_t c)
{
#ifdef USE_ZIG_DRAW
    zsp_px(buf, bw, bh, x, y, c);
#else
    if (x >= 0 && x < bw && y >= 0 && y < bh)
        buf[y * bw + x] = c;
#endif
}

static void sp_fill(uint32_t *buf, int n, uint32_t c)
{
#ifdef USE_ZIG_DRAW
    zsp_fill(buf, n, c);
#else
    musr_fill32(buf, (size_t)n, c);
#endif
}

static void sp_rect(uint32_t *buf, int bw, int bh, int x, int y,
                    int rw, int rh, uint32_t c)
{
#ifdef USE_ZIG_DRAW
    zsp_rect(buf, bw, bh, x, y, rw, rh, c);
#else
    /* Per-row dword fill with full clipping: (bw,bh) is the buffer's
     * true geometry — never SCREEN_W/SCREEN_H, which are only correct
     * for full-screen buffers (taskbar/menubar pass bigger bh on
     * purpose; popups pass smaller). */
    int x0 = x > 0 ? x : 0;
    int y0 = y > 0 ? y : 0;
    int x1 = x + rw;
    int y1 = y + rh;
    if (x1 > bw)
        x1 = bw;
    if (y1 > bh)
        y1 = bh;
    for (int py = y0; py < y1; py++)
        musr_fill32(buf + (size_t)py * bw + x0,
                    (size_t)(x1 - x0), c);
#endif
}

/* 1-px outline.  sp_rect() is a FILL: passing a surface's full
 * geometry to it (which several menus did, reading it as "draw the
 * border") painted the whole panel in the border colour, so every chrome
 * surface came out as a solid 0x505050 slab with barely readable text.
 * Use this for frames. */
static void sp_frame(uint32_t *buf, int bw, int bh, int x, int y,
                     int rw, int rh, uint32_t c)
{
    sp_rect(buf, bw, bh, x, y, rw, 1, c);
    sp_rect(buf, bw, bh, x, y + rh - 1, rw, 1, c);
    sp_rect(buf, bw, bh, x, y, 1, rh, c);
    sp_rect(buf, bw, bh, x + rw - 1, y, 1, rh, c);
}

/* ── Window-buffer helpers (type-safe) ── */

static void sp_buf_px(struct sprach_window *w, int x, int y, uint32_t c)
{
    if (x >= 0 && x < w->w && y >= 0 && y < w->h)
        w->buf[y * w->w + x] = c;
}

static void sp_buf_fill(struct sprach_window *w, uint32_t c)
{
    /* rep stosd bulk fill instead of a per-pixel C loop */
    musr_fill32(w->buf, (size_t)(w->w * w->h), c);
}

static void sp_buf_rect(struct sprach_window *w, int x, int y,
                        int rw, int rh, uint32_t c)
{
    /* Per-row bulk fill with clipping — sp_buf_px did a bounds check
     * per pixel (35 ops per pixel where 1 dword store suffices). */
    int x0 = x > 0 ? x : 0;
    int y0 = y > 0 ? y : 0;
    int x1 = x + rw;
    int y1 = y + rh;
    if (x1 > w->w)
        x1 = w->w;
    if (y1 > w->h)
        y1 = w->h;
    for (int yy = y0; yy < y1; yy++)
        musr_fill32(w->buf + (size_t)yy * w->w + x0,
                    (size_t)(x1 - x0), c);
}

/* ── Draw one 5×7 font character into a pixel buffer ── */

static void sp_draw_char(uint32_t *buf, int bw, int bh, int x, int y,
                         char ch, uint32_t fg)
{
#ifdef USE_ZIG_DRAW
    zsp_draw_char(buf, bw, bh, x, y, (unsigned char)ch, fg);
#else
    int idx;
    if (ch >= 0x20 && ch <= 0x7E)
        idx = ch - 0x20;
    else
        return;

    for (int row = 0; row < 7; row++) {
        unsigned char bits = font5x7[idx][row];
        for (int col = 0; col < 5; col++) {
            if (bits & (1 << (4 - col)))
                sp_px(buf, bw, bh, x + col, y + row, fg);
        }
    }
#endif
}

/* Draw a NUL-terminated string, 6px advance per char (5 + 1 gap). */
static void sp_draw_str(uint32_t *buf, int bw, int bh, int x, int y,
                        const char *s, uint32_t fg)
{
#ifdef USE_ZIG_DRAW
    zsp_draw_str(buf, bw, bh, x, y, s, fg);
#else
    if (!s)
        return;
    while (*s) {
        sp_draw_char(buf, bw, bh, x, y, *s, fg);
        x += 6;
        s++;
    }
#endif
}

/* Draw bold by double-striking: 1px right + 1px down offset. */
static void sp_draw_char_bold(uint32_t *buf, int bw, int bh, int x, int y,
                              char ch, uint32_t fg)
{
    sp_draw_char(buf, bw, bh, x, y, ch, fg);
    sp_draw_char(buf, bw, bh, x + 1, y, ch, fg);
    sp_draw_char(buf, bw, bh, x, y + 1, ch, fg);
}

static void sp_draw_str_bold(uint32_t *buf, int bw, int bh, int x, int y,
                             const char *s, uint32_t fg)
{
#ifdef USE_ZIG_DRAW
    zsp_draw_str_bold(buf, bw, bh, x, y, s, fg);
#else
    if (!s)
        return;
    while (*s) {
        sp_draw_char_bold(buf, bw, bh, x, y, *s, fg);
        x += 7;
        s++;
    }
#endif
}

/* ── Wallpaper sampling (for materials) ──
 *
 * The desktop wallpaper is a vertical gradient.  Sprach knows its
 * exact formula, so chrome that sits over bare wallpaper (menubar,
 * dock band, and the glass plate inside it) can be composited as a
 * translucent material by blending against the colour that is really
 * behind it — real vibrancy without a per-pixel alpha channel.
 *
 * KEEP IN SYNC with copland_wallpapers[] in usr/src/cmd/copland.c and
 * with the table in sprach_desktop_paint(): those two paint the
 * exposed band and the work area respectively. */
static const struct { uint32_t top, bot; } sp_wall_themes[6] = {
    UA_WALLPAPER_TABLE
};

/** sp_wall_at - wallpaper colour at screen row y. */
static uint32_t sp_wall_at(int y)
{
    uint32_t theme = shm_wallpaper_theme();
    uint32_t top, bot, f;
    uint32_t c;

    if (theme >= 6)
        theme = 0;
    if (y < 0)
        y = 0;
    if (y >= SCREEN_H)
        y = SCREEN_H - 1;
    top = sp_wall_themes[theme].top;
    bot = sp_wall_themes[theme].bot;
    f = (uint32_t)y * 255u / (uint32_t)(SCREEN_H - 1);
    c = (((top & 0xFF0000u) * (255u - f) + (bot & 0xFF0000u) * f) / 255u)
        & 0xFF0000u;
    c |= (((top & 0xFF00u) * (255u - f) + (bot & 0xFF00u) * f) / 255u)
         & 0xFF00u;
    c |= (((top & 0xFFu) * (255u - f) + (bot & 0xFFu) * f) / 255u)
         & 0xFFu;
    return c;
}

/** sp_material - `base` at `op` (0..255) over the wallpaper at row y. */
static uint32_t sp_material(int y, uint32_t base, int op)
{
    return ua_blend(sp_wall_at(y), base, op);
}

/** sp_material_span - fill a horizontal run with the material tint. */
static void sp_material_span(uint32_t *buf, int bw, int bh, int x, int y,
                             int w, uint32_t base, int op)
{
    ua_span(buf, bw, bh, x, y, w, sp_material(y, base, op), 255);
}

/** sp_brand_mark - system mark for the menubar: a solid accent disc
 * carrying "4", the 4P1 lineage.  Ten pixels is the smallest size at
 * which a 5x7 glyph inside a disc is still legible. */
static void sp_brand_mark(uint32_t *buf, int bw, int bh, int x, int y,
                          uint32_t c)
{
    ua_disc(buf, bw, bh, x + 6, y + 6, 6, c, c);
    sp_draw_char(buf, bw, bh, x + 4, y + 3, '4', UA_LABEL_ON_BLUE);
}

/* ── Dock icons (32x32, pixel-drawn) ── */

/* Blit a real 32x32 RGBA bitmap (from icons_data.c) with transparency;
 * falls back to nothing when the named asset is missing.  The lookup
 * result is cached per name (taskbar repaints hit the same handful of
 * names every second — the old per-call linear scan walked the whole
 * table for every icon on every repaint). */
static uint32_t *sp_icon_lookup(const char *name)
{
    /* tiny 8-entry direct-mapped cache: key = name pointer identity +
     * strcmp fallback (callers pass static literals, so pointer hits
     * are the common case and strcmp only validates first miss). */
    static const char *nk[8];
    static uint32_t *nv[8];
    static uint8_t init;
    if (!init) {
        for (int i = 0; i < 8; i++)
            nv[i] = (uint32_t *)0;
        init = 1;
    }
    uint8_t h = (uint8_t)(((uintptr_t)name >> 4) & 7);
    if (nk[h] == name && name)
        return nv[h];
    uint32_t *ic = icons_data_find(name);
    nk[h] = name;
    nv[h] = ic;
    return ic;
}

static void sp_icon_blit32(uint32_t *buf, int bw, int bh, int x, int y,
                           const char *name)
{
    uint32_t *ic = sp_icon_lookup(name);
    if (!ic)
        return;
#ifdef USE_ZIG_DRAW
    zsp_icon_blit(buf, bw, bh, x, y, ic);
#else
    for (int yy = 0; yy < 32; yy++)
        for (int xx = 0; xx < 32; xx++) {
            uint32_t px = ic[yy * 32 + xx];
            if (!(px >> 24))
                continue;
            if (x + xx < 0 || x + xx >= bw || y + yy < 0 || y + yy >= bh)
                continue;
            buf[(y + yy) * bw + x + xx] = px;
        }
#endif
}

/* Terminal icon: dark screen with a ">_" prompt, Mac-ish rounded top. */
static void sp_icon_terminal(uint32_t *buf, int bw, int bh, int x, int y,
                             uint32_t body_col)
{
    int s = DOCK_ICON_SIZE;
    /* Frame */
    sp_rect(buf, bw, bh, x, y, s, s, 0x00202020);
    sp_rect(buf, bw, bh, x + 1, y + 1, s - 2, s - 2, body_col);
    /* Screen inset */
    sp_rect(buf, bw, bh, x + 4, y + 8, s - 8, s - 14, 0x00080818);
    /* Prompt glyph "> " + "_" */
    sp_draw_char(buf, bw, bh, x + 6, y + 12, '>', 0x0030E070);
    sp_draw_char(buf, bw, bh, x + 14, y + 12, '_', 0x00E0E0E0);
    /* Title-bar dots row */
    sp_rect(buf, bw, bh, x + 4, y + 3, 4, 3, 0x00E05050);
    sp_rect(buf, bw, bh, x + 10, y + 3, 4, 3, 0x00E0C040);
    sp_rect(buf, bw, bh, x + 16, y + 3, 4, 3, 0x0040C040);
}

/* Generic app-window icon: colored title bar over a doc body. */
static void sp_icon_window(uint32_t *buf, int bw, int bh, int x, int y,
                           uint32_t title_col)
{
    int s = DOCK_ICON_SIZE;
    sp_rect(buf, bw, bh, x, y, s, s, 0x00202020);
    sp_rect(buf, bw, bh, x + 1, y + 1, s - 2, s - 2, 0x00E8E8E8);
    sp_rect(buf, bw, bh, x + 3, y + 3, s - 6, 8, title_col);
    /* fake text lines */
    for (int l = 0; l < 3; l++)
        sp_rect(buf, bw, bh, x + 5, y + 16 + l * 4,
                s - 10 - l * 4, 2, 0x00808080);
}

/* Clock icon for the menubar popup: simple analog face. */
static void sp_icon_clock(uint32_t *buf, int bw, int bh, int x, int y,
                          uint32_t face_col)
{
    int s = DOCK_ICON_SIZE;
    sp_rect(buf, bw, bh, x, y, s, s, 0x00202020);
    sp_rect(buf, bw, bh, x + 1, y + 1, s - 2, s - 2, face_col);
    /* hands at 10:09-ish */
    sp_rect(buf, bw, bh, x + 15, y + 8, 2, 9, 0x00101010);
    sp_rect(buf, bw, bh, x + 17, y + 15, 8, 2, 0x00101010);
    sp_rect(buf, bw, bh, x + 14, y + 14, 4, 4, 0x00101010);
}

/* ── Wait helper: poll keyboard until Copland creates a surface ── */

/* System tray glyphs: 16x16 hand-drawn shapes for the menubar.
 * volume: speaker + arcs; network: connected dots (up) or an X
 * (down); bluetooth: the rune, dim when off. */
#define TRAY_W     56           /* 3 glyphs * 16px + 2 * 8px spacing */
#define TRAY_ICON  16

static void sp_icon_volume(uint32_t *buf, int bw, int bh, int x, int y,
                           uint32_t col)
{
    /* speaker box */
    sp_rect(buf, bw, bh, x + 2, y + 6, 4, 5, col);
    sp_rect(buf, bw, bh, x, y + 7, 2, 3, col);
    /* sound arcs */
    sp_rect(buf, bw, bh, x + 8, y + 4, 1, 1, col);
    sp_rect(buf, bw, bh, x + 9, y + 5, 1, 2, col);
    sp_rect(buf, bw, bh, x + 9, y + 9, 1, 2, col);
    sp_rect(buf, bw, bh, x + 8, y + 11, 1, 1, col);
    sp_rect(buf, bw, bh, x + 11, y + 2, 1, 2, col);
    sp_rect(buf, bw, bh, x + 12, y + 4, 1, 8, col);
    sp_rect(buf, bw, bh, x + 11, y + 12, 1, 2, col);
}

static void sp_icon_network(uint32_t *buf, int bw, int bh, int x, int y,
                            uint32_t col, int up)
{
    if (up) {
        /* three ascending link bars */
        sp_rect(buf, bw, bh, x + 1, y + 9, 3, 5, col);
        sp_rect(buf, bw, bh, x + 6, y + 5, 3, 9, col);
        sp_rect(buf, bw, bh, x + 11, y + 1, 3, 13, col);
    } else {
        /* crossed-out bars: dim base + X */
        uint32_t dim = 0x00A0A0A0;
        sp_rect(buf, bw, bh, x + 1, y + 9, 3, 5, dim);
        sp_rect(buf, bw, bh, x + 6, y + 5, 3, 9, dim);
        sp_rect(buf, bw, bh, x + 11, y + 1, 3, 13, dim);
        for (int i = 0; i < 12; i++) {
            sp_rect(buf, bw, bh, x + 2 + i, y + 2 + i, 1, 1, col);
            sp_rect(buf, bw, bh, x + 13 - i, y + 2 + i, 1, 1, col);
        }
    }
}

static void sp_icon_bluetooth(uint32_t *buf, int bw, int bh, int x, int y,
                              uint32_t col, int on)
{
    uint32_t c = on ? col : 0x00A0A0A0;
    /* the bluetooth rune: vertical stem + diagonals */
    sp_rect(buf, bw, bh, x + 7, y + 1, 2, 14, c);
    for (int i = 0; i < 5; i++) {
        sp_rect(buf, bw, bh, x + 9 + i, y + 2 + i, 1, 1, c);  /* / hi */
        sp_rect(buf, bw, bh, x + 9 + i, y + 13 - i, 1, 1, c); /* \ lo */
        sp_rect(buf, bw, bh, x + 6 - i, y + 3 + i, 1, 1, c);  /* \ hi */
        sp_rect(buf, bw, bh, x + 6 - i, y + 12 - i, 1, 1, c); /* / lo */
    }
    if (!on) {
        /* small "off" slash across */
        for (int i = 0; i < 10; i++)
            sp_rect(buf, bw, bh, x + 3 + i, y + 3 + i, 1, 1, col);
    }
}

/* Surface width the file manager claims.  Declared up here because the
 * client registry (which runs before the FM mailbox section) needs it;
 * fm.c's own FM_W must stay in sync. */
#define FM_SURF_W           560

/* ── Application catalog ──
 *
 * See struct sprach_appdef in sprach.h.  Widths are the surface width
 * each client requests on creation and MUST stay unique: that is how
 * a newly appeared surface is identified.  When a client is resized
 * (maximised) the width stops matching, which is why the app id is
 * bound to the slot once, at discovery, and kept until the slot dies
 * (ga_slot_app[] below).
 *
 * Terminal is listed with w=TERM_WIN_W but addr=0: it has its own
 * mailbox protocol (term_mailbox) and its own chrome path, so the WM
 * only uses its entry for the dock/title. */
const struct sprach_appdef sp_catalog[] = {
    /* name          path                width  addr        magic        icon          docked */
    { "Terminal",   "/bin/terminal",      680, 0,          0,           SP_ICON_TERM,   1 },
    { "Files",      "/bin/fm",            560, 0,          0,           SP_ICON_FOLDER, 1 },
    { "Editor",     "/bin/altr",          640, 0x00620000u, 0x414C5431u, SP_ICON_DOC,    1 },
    { "Settings",   "/bin/pref",          384, 0x006D0000u, 0x50524631u, SP_ICON_GEAR,   1 },
    { "Monitor",    "/bin/sysmon",        460, 0x00690000u, 0x53594D31u, SP_ICON_CHART,  1 },
    { "Calculator", "/bin/calcg",         260, 0x00630000u, 0x43414C31u, SP_ICON_CALC,   1 },
    { "Logs",       "/bin/logview",       420, 0x00650000u, 0x4C475631u, SP_ICON_LIST,   1 },
    { "Clock",      "/bin/clock",         268, 0x00640000u, 0x434C4B31u, SP_ICON_CLOCK,  0 },
    { "System Info","/bin/info",          380, 0x00660000u, 0x494E4631u, SP_ICON_INFO,   0 },
    { "Calendar",   "/bin/cal",           360, 0x006B0000u, 0x434C3200u, SP_ICON_CALC,   0 },
    { "Disk",       "/bin/disk",          424, 0x006C0000u, 0x44534B31u, SP_ICON_CHART,  0 },
    { "Player",     "/bin/mpl4yer",       382, 0x006A0000u, 0x4D503100u, SP_ICON_LIST,   0 },
    { "Backup",     "/bin/backup",        400, 0x00680000u, 0x424B5031u, SP_ICON_DOC,    0 },
    { "Mission",    "/bin/automission",   340, 0x00670000u, 0x414D5331u, SP_ICON_DOC,    0 },
    { "UI Kit",     "/bin/uikit_demo",    428, 0x006E0000u, 0x554B4954u, SP_ICON_DOC,    0 },
};
const int sp_catalog_n =
    (int)(sizeof(sp_catalog) / sizeof(sp_catalog[0]));

/* Sticky slot → catalog binding.
 *
 * Dispatch used to re-match on the surface WIDTH every keystroke, so a
 * window that was maximised (or otherwise resized) stopped receiving
 * keyboard input entirely, and the failure was silent.  Bind once at
 * discovery, keep until the slot is freed. */
static int16_t ga_slot_app[COPLAND_MAX_SURFACES];
static int ga_bind_ready;

static void sprach_ga_bind_reset(void)
{
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
        ga_slot_app[i] = -1;
    ga_bind_ready = 1;
}

static void sprach_ga_bind_slot(int slot, int w)
{
    if (!ga_bind_ready)
        sprach_ga_bind_reset();
    if (slot < 0 || slot >= COPLAND_MAX_SURFACES)
        return;
    if (ga_slot_app[slot] >= 0)
        return;
    for (int i = 0; i < sp_catalog_n; i++)
        if (sp_catalog[i].w == w) {
            ga_slot_app[slot] = (int16_t)i;
            return;
        }
}

/* Width lookup used only before the registry has seen a surface
 * (first keypress racing the adoption pass). */
static int sprach_app_for_width(int w)
{
    for (int i = 0; i < sp_catalog_n; i++)
        if (sp_catalog[i].w == w)
            return i;
    return -1;
}

/* Boot-time sanity: duplicate widths would make discovery
 * ambiguous.  Prints the offenders instead of failing the boot. */
static void sprach_app_catalog_check(void)
{
    for (int i = 0; i < sp_catalog_n; i++)
        for (int j = i + 1; j < sp_catalog_n; j++)
            if (sp_catalog[i].w == sp_catalog[j].w) {
                ser_puts("[SPRACH] WARN duplicate app width ");
                print_u32((uint32_t)sp_catalog[i].w);
                ser_puts(" (");
                ser_puts(sp_catalog[i].name);
                ser_puts("/");
                ser_puts(sp_catalog[j].name);
                ser_puts(")\n");
            }
}

/* ── Pointer delivery to guiapp clients ──
 *
 * One shared cell (see ga_mouse() in guiapp.h): the focused client
 * polls it and sees the newest press/release.  Window-local
 * coordinates, so a client never needs to know where it sits. */
#define GA_MOUSE_ADDR 0x006F0000u
struct sprach_ga_mouse {
    uint32_t seq;
    int32_t  x, y;
    uint32_t buttons;
};

static void sprach_ga_mouse_post(int lx, int ly, uint32_t buttons)
{
    volatile struct sprach_ga_mouse *m =
        (volatile struct sprach_ga_mouse *)GA_MOUSE_ADDR;
    m->x = lx;
    m->y = ly;
    m->buttons = buttons;
    m->seq++;
}

static int sprach_wait_slot(struct sprach_ctx *ctx, int before)
{
    int guard = 0;
    for (;;) {
        struct m4k_keyboard_event ev;
        m4k_get_keyboard_event(&ev);          /* cooperatively yields */
        if (++guard > 200000)
            return -1;
        int after = 0;
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
            if (ctx->shm->surfaces[i].in_use)
                after++;
        if (after > before)
            return 0;
    }
}

/* ── Window creation ── */

int sprach_create_window(struct sprach_ctx *ctx, int idx, int x, int y,
                         uint32_t title, uint32_t body)
{
    struct sprach_window *w = &ctx->wins[idx];

    w->slot = -1;
    w->x = x;
    w->y = y;
    w->w = SPRACH_WIN_W;
    w->h = SPRACH_WIN_H;
    w->normal_x = x;
    w->normal_y = y;
    w->normal_w = SPRACH_WIN_W;
    w->normal_h = SPRACH_WIN_H;
    w->title = title;
    w->body = body;
    w->buf = sprach_bufs[idx];
    w->hidden = 0;
    w->maximized = 0;
    w->btn_clicked = 0;
    w->click_tick = 0;
    w->desktop = ctx->desktop_idx;

    /* Short title shown in the taskbar button */
    static const char *win_titles[SPRACH_WINDOW_COUNT] = {
        "Win 1", "Win 2", "Win 3"
    };
    w->title_str = (idx >= 0 && idx < SPRACH_WINDOW_COUNT)
                       ? win_titles[idx] : "Window";

    int before = 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
        if (ctx->shm->surfaces[i].in_use)
            before++;

    if (copland_cmd_push(ctx->shm, COPLAND_CMD_CREATE_SURFACE,
                         x, y, w->w, w->h, (int32_t)body,
                         COPLAND_SURF_VISIBLE) != 0)
        return -1;

    if (sprach_wait_slot(ctx, before) != 0)
        return -1;

    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (ctx->shm->surfaces[i].in_use &&
            !ctx->shm->surfaces[i].buffer_ptr) {
            w->slot = i;
            ctx->shm->surfaces[i].buffer_ptr = (uint32_t)(uintptr_t)w->buf;
            ctx->shm->dirty = 1;
            return 0;
        }
    }
    return -1;
}

/* ── Window painting (into pixel buffer, NOT to framebuffer) ── */

static void sp_draw_circle(struct sprach_window *w, int cx, int cy,
                            int r, uint32_t c)
{
#ifdef USE_ZIG_DRAW
    zsp_draw_circle(w->buf, w->w, w->h, cx, cy, r, c);
#else
    /* Per-row span fill: the old loop pushed every pixel through
     * sp_buf_px's bounds check (r^2 calls for one button).  Here
     * each scanline costs one clip check plus one contiguous fill;
     * the half-width is derived by walking dx while dx^2 fits the
     * remaining radius (buttons are small — this stays cheaper
     * than linking a sqrt). */
    for (int dy = -r; dy <= r; dy++) {
        int yy = cy + dy;
        if (yy < 0 || yy >= w->h)
            continue;
        int rem = r * r - dy * dy;
        int dx = 0;
        while ((dx + 1) * (dx + 1) <= rem)
            dx++;
        int x0 = cx - dx;
        int x1 = cx + dx + 1;
        if (x0 < 0)
            x0 = 0;
        if (x1 > w->w)
            x1 = w->w;
        if (x0 < x1)
            musr_fill32(w->buf + (size_t)yy * w->w + x0,
                        (size_t)(x1 - x0), c);
    }
#endif
}

void sprach_paint_window(struct sprach_ctx *ctx, struct sprach_window *w){
    int is_max = w->maximized;
    int cw = is_max ? SCREEN_W : w->w;
    int ch = is_max ? WORK_AREA_H : w->h;
    int one_frame = (ctx->tick - w->click_tick <= 1) ? 1 : 0;
    int pw, bx, by, r, i;

    /* Body: macOS window white. */
    sp_buf_fill(w, MAC_WIN_BG);

    /* Title bar: subtle vertical gradient (macOS unified toolbar). */
    for (r = 0; r < SPRACH_TITLE_H; r++) {
        uint32_t c = mac_lerp(MAC_WIN_TITLE, MAC_WIN_TITLE2,
                              (r * 255) / (SPRACH_TITLE_H - 1));
        sp_buf_rect(w, 0, r, cw, 1, c);
    }
    sp_buf_rect(w, 0, SPRACH_TITLE_H - 1, cw, 1, MAC_WIN_EDGE);

    /* Traffic lights: close / minimise / zoom. */
    for (i = 0; i < 3; i++) {
        uint32_t c = (i == 0) ? MAC_CLOSE : (i == 1) ? MAC_MIN : MAC_MAX;
        if (one_frame && w->btn_clicked == i + 1)
            c = mac_blend(c, 0x00000000u, 96);
        sp_draw_circle(w, MAC_TL_X0 + i * MAC_TL_GAP, MAC_TL_Y, MAC_TL_R, c);
    }

    /* Progress bar (tick-driven) */
    pw = (int)((ctx->tick * 3) % (uint32_t)(cw - 24));
    sp_buf_rect(w, 12, ch - 20, pw, 8, MAC_ACCENT);

    /* Bouncing dot */
    bx = (int)((ctx->tick * 5 + (uint32_t)(w->slot + 1) * 37)
               % (uint32_t)(cw - 24)) + 12;
    by = (int)((ctx->tick * 7 + (uint32_t)(w->slot + 1) * 53)
               % (uint32_t)(ch - 44)) + SPRACH_TITLE_H + 8;
    sp_buf_rect(w, bx, by, 6, 6, MAC_DOT);

    /* Rounded outer edge. */
    mac_stroke_round(w->buf, w->w, w->h, 0, 0, cw, ch, MAC_RADIUS,
                     MAC_WIN_EDGE);

    if (one_frame)
        w->btn_clicked = 0;
}

/* ── Layout commit: push MOVE commands for all surfaces ── */

void sprach_commit_layout(struct sprach_ctx *ctx)
{
    for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
        struct sprach_window *w = &ctx->wins[i];
        if (w->slot < 0 || w->hidden)
            continue;
        if (sprach_anim_active(ctx, i))
            continue;   /* gliding: anim_tick owns the position */
        copland_cmd_push(ctx->shm, COPLAND_CMD_MOVE_SURFACE,
                         w->slot, w->x, w->y, 0, 0, 0);
    }
    /* Taskbar: always at bottom */
    if (ctx->taskbar_slot >= 0)
        copland_cmd_push(ctx->shm, COPLAND_CMD_MOVE_SURFACE,
                         ctx->taskbar_slot, 0, SCREEN_H - TASKBAR_H, 0, 0, 0);
    /* Menubar: always at top */
    if (ctx->menubar_slot >= 0)
        copland_cmd_push(ctx->shm, COPLAND_CMD_MOVE_SURFACE,
                         ctx->menubar_slot, 0, 0, 0, 0, 0);
}

/* ── Taskbar (bottom) ── */

/* ── New-protocol WM bootstrap (phase 3) ──
 *
 * Connects through the connection table, wins the WM identity by
 * binding copland_compositor first, then creates the chrome
 * surfaces (menubar + taskbar) with buffers covering the existing
 * static pixel buffers.  On failure the caller falls back to the
 * legacy shm surfaces (graceful degradation, not a boot failure). */
static int sprach_proto_connect(void)
{
    uint32_t eo, ep, ea;
    uint32_t id_reg;

    /* sp_conn lives in BSS (zeroed): without conn_init it never
     * carries COPLAND_CONN_MAGIC and cp_client_connect refuses it
     * ("new protocol unavailable, legacy surfaces"). */
    cp_client_conn_init(&sp_conn);
    if (cp_client_connect(&sp_conn, (uint32_t)m4k_getpid()) < 0)
        return -1;
    cp_objmap_init(&sp_map);

    /* registry */
    id_reg = cp_objmap_new_id(&sp_map);
    sp_req(CP_ID_DISPLAY, CP_DISPLAY_GET_REGISTRY);
    cp_put_u32(&sp_mb, id_reg);
    sp_send(CP_ID_DISPLAY, CP_DISPLAY_GET_REGISTRY);
    if (!sp_wait_evt(id_reg, CP_REGISTRY_GLOBAL, 4000))
        return -1;
    while (sp_evt_pop(&eo, &ep, &ea) > 0)
        ;   /* drain remaining globals */

    /* bind compositor FIRST: claims the WM privilege (spec §15) */
    sp_id_comp = cp_objmap_new_id(&sp_map);
    sp_req(2, CP_REGISTRY_BIND);
    cp_put_u32(&sp_mb, CP_IF_COMPOSITOR);
    cp_put_u32(&sp_mb, sp_id_comp);
    sp_send(2, CP_REGISTRY_BIND);

    /* bind shm + wait for the format event */
    sp_id_shm = cp_objmap_new_id(&sp_map);
    sp_req(2, CP_REGISTRY_BIND);
    cp_put_u32(&sp_mb, CP_IF_SHM);
    cp_put_u32(&sp_mb, sp_id_shm);
    sp_send(2, CP_REGISTRY_BIND);
    if (!sp_wait_evt(sp_id_shm, CP_SHM_FORMAT, 4000))
        return -1;
    while (sp_evt_pop(&eo, &ep, &ea) > 0)
        ;

    return 0;
}

/* Create one chrome surface on the new protocol:
 * pool + buffer + surface + set_position + attach + damage + commit.
 * buf points at the caller's static pixel store (must stay alive).
 * Returns 0 on success; the surface id lands in *surf_out. */
static int sprach_proto_chrome(uint32_t *surf_out, uint32_t *buf_out,
                               uint32_t buf_addr, int32_t sx, int32_t sy,
                               int32_t w, int32_t h)
{
    /* The pool is created once and resized per chrome surface to
     * cover [0, accumulated size); buffers address it by offset.
     * v1 keeps it simple: one pool spanning both chrome buffers,
     * created with the final size on the first call. */
    static uint32_t pool_created;
    uint32_t id_surf, id_buf;

    if (!pool_created) {
        /* Pool covers both chrome pixel stores: taskbar_buf then
         * menubar_buf (flat BSS addresses, page-less granularity
         * allowed by spec §6).  Size = distance from taskbar_buf
         * start to menubar_buf end.  Both are static in this
         * file, so the linker keeps them in BSS order. */
        uint32_t base = (uint32_t)(uintptr_t)taskbar_buf;
        uint32_t end = (uint32_t)(uintptr_t)menubar_buf
                     + SCREEN_W * MENUBAR_H * 4;
#ifdef SPRACH_POOL_DEBUG
        ser_puts("[SPRACH] pool base=0x");
        print_u32(base);
        ser_puts(" end=0x");
        print_u32(end);
        ser_puts("\n");
#endif
        sp_id_pool = cp_objmap_new_id(&sp_map);
        sp_req(sp_id_shm, CP_SHM_CREATE_POOL);
        cp_put_u32(&sp_mb, sp_id_pool);
        cp_put_u32(&sp_mb, base);
        cp_put_i32(&sp_mb, (int32_t)(end - base));
        sp_send(sp_id_shm, CP_SHM_CREATE_POOL);
        pool_created = 1;
    }

    id_buf = cp_objmap_new_id(&sp_map);
    sp_req(sp_id_pool, CP_POOL_CREATE_BUFFER);
    cp_put_u32(&sp_mb, id_buf);
    cp_put_i32(&sp_mb, buf_addr - (uint32_t)(uintptr_t)taskbar_buf);
    cp_put_i32(&sp_mb, w);
    cp_put_i32(&sp_mb, h);
    cp_put_i32(&sp_mb, w * 4);
    cp_put_i32(&sp_mb, 0);   /* xrgb8888 */
    sp_send(sp_id_pool, CP_POOL_CREATE_BUFFER);
    *buf_out = id_buf;

    id_surf = cp_objmap_new_id(&sp_map);
    sp_req(sp_id_comp, CP_COMPOSITOR_CREATE_SURFACE);
    cp_put_u32(&sp_mb, id_surf);
    sp_send(sp_id_comp, CP_COMPOSITOR_CREATE_SURFACE);

    /* WM privilege: place the surface before first commit */
    sp_req(id_surf, CP_SURFACE_SET_POSITION);
    cp_put_i32(&sp_mb, sx);
    cp_put_i32(&sp_mb, sy);
    sp_send(id_surf, CP_SURFACE_SET_POSITION);

    sp_req(id_surf, CP_SURFACE_ATTACH);
    cp_put_u32(&sp_mb, id_buf);
    sp_send(id_surf, CP_SURFACE_ATTACH);

    sp_req(id_surf, CP_SURFACE_DAMAGE);
    cp_put_i32(&sp_mb, 0);
    cp_put_i32(&sp_mb, 0);
    cp_put_i32(&sp_mb, w);
    cp_put_i32(&sp_mb, h);
    sp_send(id_surf, CP_SURFACE_DAMAGE);

    sp_req(id_surf, CP_SURFACE_COMMIT);
    sp_send(id_surf, CP_SURFACE_COMMIT);
    *surf_out = id_surf;
    return 0;
}

/* Push one full-surface damage+commit for a chrome surface. */
static void sprach_proto_repaint(uint32_t surf, int32_t w, int32_t h)
{
    sp_req(surf, CP_SURFACE_DAMAGE);
    cp_put_i32(&sp_mb, 0);
    cp_put_i32(&sp_mb, 0);
    cp_put_i32(&sp_mb, w);
    cp_put_i32(&sp_mb, h);
    sp_send(surf, CP_SURFACE_DAMAGE);
    sp_req(surf, CP_SURFACE_COMMIT);
    sp_send(surf, CP_SURFACE_COMMIT);
}

int sprach_create_taskbar(struct sprach_ctx *ctx)
{
    ctx->taskbar_slot = -1;
    int before = 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
        if (ctx->shm->surfaces[i].in_use)
            before++;

    if (copland_cmd_push(ctx->shm, COPLAND_CMD_CREATE_SURFACE,
                         0, SCREEN_H - TASKBAR_H, SCREEN_W, TASKBAR_H,
                         (int32_t)SPRACH_COL_TASKBAR_BG,
                         COPLAND_SURF_VISIBLE |
                         COPLAND_SURF_CHROME) != 0)
        return -1;

    if (sprach_wait_slot(ctx, before) != 0)
        return -1;

    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (ctx->shm->surfaces[i].in_use &&
            !ctx->shm->surfaces[i].buffer_ptr) {
            ctx->taskbar_slot = i;
            ctx->shm->surfaces[i].buffer_ptr = (uint32_t)(uintptr_t)taskbar_buf;
            return 0;
        }
    }
    return -1;
}


/* ── Dock (bottom strip) ──────────────────────────────────────────
 *
 * Entry model, in order:
 *   [0]              Launchpad overlay
 *   [1 .. P]         pinned launchers (sp_catalog[] entries whose
 *                    `docked` flag is set), always present
 *   [P+1 ..]         running client windows that are not already
 *                    represented by a pinned icon
 *
 * Pinned icons never move: whether an app is running only changes the
 * indicator dot under it.  The previous dock shifted every icon right
 * as windows appeared, so a control was never in the same place twice
 * and muscle memory could not form.  Running state comes from the
 * client registry, not from the modal `wins[]` array (empty since the
 * demo windows were removed from boot). */
#define DOCK_MAX_ENTRIES (2 + SPRACH_CLIENT_MAX)

enum { DOCK_LP = 0, DOCK_PIN = 1, DOCK_WIN = 2 };

struct dock_entry {
    int kind;
    int cat;      /* DOCK_PIN: catalog index   */
    int client;   /* DOCK_WIN: clients[] index */
};

static int sprach_dock_entries(struct sprach_ctx *ctx,
                               struct dock_entry *out, int max)
{
    int n = 0;

    out[n].kind = DOCK_LP;
    out[n].cat = -1;
    out[n].client = -1;
    n++;

    for (int i = 0; i < sp_catalog_n && n < max; i++) {
        if (!sp_catalog[i].docked)
            continue;
        out[n].kind = DOCK_PIN;
        out[n].cat = i;
        out[n].client = -1;
        n++;
    }

    for (int i = 0; i < SPRACH_CLIENT_MAX && n < max; i++) {
        struct sprach_client *c = &ctx->clients[i];
        if (c->slot < 0)
            continue;
        /* a pinned app is represented by its pinned icon */
        if (c->app >= 0 && c->app < sp_catalog_n &&
            sp_catalog[c->app].docked)
            continue;
        out[n].kind = DOCK_WIN;
        out[n].cat = -1;
        out[n].client = i;
        n++;
    }
    return n;
}

/* Is this catalog app running right now? */
static int sprach_app_running(struct sprach_ctx *ctx, int cat)
{
    if (cat < 0 || cat >= sp_catalog_n)
        return 0;
    if (sp_catalog[cat].w == TERM_WIN_W)
        return ctx->term_slot >= 0;
    for (int i = 0; i < SPRACH_CLIENT_MAX; i++)
        if (ctx->clients[i].slot >= 0 && ctx->clients[i].app == cat)
            return 1;
    return 0;
}

/* ── Pixel app icons (fallback when no PNG asset matches) ──
 * One meaning per icon is the rule the U4 guidelines set: folder =
 * files, page = document, gear = settings, bars = monitor, grid =
 * calculator, lines = list. */

static void sp_icon_folder(uint32_t *buf, int bw, int bh, int x, int y)
{
    uint32_t body = 0x00E8C370, edge = 0x00946A20;

    sp_rect(buf, bw, bh, x + 1, y + 6, DOCK_ICON_SIZE - 2, 1, edge);
    sp_rect(buf, bw, bh, x + 1, y + 6, 1, DOCK_ICON_SIZE - 8, edge);
    sp_rect(buf, bw, bh, x + 2, y + 7, DOCK_ICON_SIZE - 4,
            DOCK_ICON_SIZE - 10, body);
    sp_rect(buf, bw, bh, x + 1, y + 3, 12, 5, edge);
    sp_rect(buf, bw, bh, x + 2, y + 4, 10, 3, body);
}

static void sp_icon_doc(uint32_t *buf, int bw, int bh, int x, int y)
{
    sp_rect(buf, bw, bh, x + 6, y + 2, 20, 28, 0x00FFFFFF);
    sp_rect(buf, bw, bh, x + 6, y + 2, 20, 1, 0x00808890);
    sp_rect(buf, bw, bh, x + 25, y + 2, 1, 28, 0x00808890);
    sp_rect(buf, bw, bh, x + 6, y + 29, 20, 1, 0x00808890);
    sp_rect(buf, bw, bh, x + 6, y + 2, 1, 28, 0x00808890);
    for (int i = 0; i < 5; i++)
        sp_rect(buf, bw, bh, x + 10, y + 8 + i * 4, 12, 1, 0x009AA2AC);
}

static void sp_icon_gear(uint32_t *buf, int bw, int bh, int x, int y)
{
    uint32_t c = 0x00586068;

    sp_rect(buf, bw, bh, x + 13, y + 3, 6, 26, c);
    sp_rect(buf, bw, bh, x + 3, y + 13, 26, 6, c);
    sp_rect(buf, bw, bh, x + 8, y + 8, 16, 16, c);
}

static void sp_icon_bars(uint32_t *buf, int bw, int bh, int x, int y)
{
    sp_rect(buf, bw, bh, x + 5, y + 18, 4, 10, 0x0030A060);
    sp_rect(buf, bw, bh, x + 12, y + 12, 4, 16, 0x0030A060);
    sp_rect(buf, bw, bh, x + 19, y + 6, 4, 22, 0x0030A060);
    sp_rect(buf, bw, bh, x + 4, y + 29, 24, 1, 0x00586068);
}

static void sp_icon_calc(uint32_t *buf, int bw, int bh, int x, int y)
{
    sp_rect(buf, bw, bh, x + 5, y + 3, 22, 26, 0x00384048);
    sp_rect(buf, bw, bh, x + 7, y + 5, 18, 6, 0x00B8C4A0);
    for (int r = 0; r < 3; r++)
        for (int cix = 0; cix < 3; cix++)
            sp_rect(buf, bw, bh, x + 7 + cix * 6, y + 13 + r * 5,
                    5, 4, 0x00C8D0D8);
}

static void sp_icon_list(uint32_t *buf, int bw, int bh, int x, int y)
{
    for (int i = 0; i < 4; i++) {
        sp_rect(buf, bw, bh, x + 6, y + 7 + i * 6, 3, 3, 0x00347BC2);
        sp_rect(buf, bw, bh, x + 11, y + 8 + i * 6, 15, 1, 0x00586068);
    }
}

static void sp_icon_info(uint32_t *buf, int bw, int bh, int x, int y)
{
    sp_rect(buf, bw, bh, x + 12, y + 4, 8, 8, 0x00347BC2);
    sp_rect(buf, bw, bh, x + 11, y + 5, 2, 2, 0x00FFFFFF);
    sp_rect(buf, bw, bh, x + 14, y + 14, 4, 14, 0x00347BC2);
    sp_rect(buf, bw, bh, x + 11, y + 27, 10, 2, 0x00347BC2);
}

static void sp_icon_kind(uint32_t *buf, int bw, int bh, int x, int y,
                         int kind, const char *asset)
{
    if (asset && icons_data_find(asset)) {
        sp_icon_blit32(buf, bw, bh, x, y, asset);
        return;
    }
    switch (kind) {
    case SP_ICON_TERM:   sp_icon_terminal(buf, bw, bh, x, y, 0x00306030); return;
    case SP_ICON_FOLDER: sp_icon_folder(buf, bw, bh, x, y); return;
    case SP_ICON_DOC:    sp_icon_doc(buf, bw, bh, x, y); return;
    case SP_ICON_GEAR:   sp_icon_gear(buf, bw, bh, x, y); return;
    case SP_ICON_CHART:  sp_icon_bars(buf, bw, bh, x, y); return;
    case SP_ICON_CALC:   sp_icon_calc(buf, bw, bh, x, y); return;
    case SP_ICON_CLOCK:  sp_icon_clock(buf, bw, bh, x, y, 0x00406080); return;
    case SP_ICON_LIST:   sp_icon_list(buf, bw, bh, x, y); return;
    case SP_ICON_INFO:   sp_icon_info(buf, bw, bh, x, y); return;
    default:             sp_icon_window(buf, bw, bh, x, y, 0x00506070); return;
    }
}

/* ── Dock geometry ──
 *
 * The dock is a FLOATING capsule, not a full-width bar.  The surface
 * still covers the 48-px band (a surface is the smallest thing this
 * compositor can move), but everything outside the capsule is painted
 * with the wallpaper colour for that scanline, so the band reads as
 * empty desktop with a single object floating in it.
 *
 * This is what replaces the old "light grey strip across the whole
 * bottom of the screen", which was the most dated element on the
 * desktop: a bar that touched both screen edges cannot be a floating
 * object, and an object is what makes a desktop feel spatial. */
#define DOCK_CAP_H    40
#define DOCK_CAP_Y    ((TASKBAR_H - DOCK_CAP_H) / 2)

static int sprach_dock_cap_w(int n)
{
    int w;

    if (n <= 0)
        return 0;
    w = (n - 1) * DOCK_ICON_PITCH + DOCK_ICON_SIZE + 2 * DOCK_PAD;
    if (w > SCREEN_W - 16)
        w = SCREEN_W - 16;
    return w;
}

static int sprach_dock_cap_x(int n)
{
    return (SCREEN_W - sprach_dock_cap_w(n)) / 2;
}

static int sprach_dock_x(int idx, int n)
{
    return sprach_dock_cap_x(n) + DOCK_PAD + idx * DOCK_ICON_PITCH;
}

void sprach_draw_taskbar(struct sprach_ctx *ctx)
{
    struct dock_entry e[DOCK_MAX_ENTRIES];
    int n = sprach_dock_entries(ctx, e, DOCK_MAX_ENTRIES);
    int band_y = SCREEN_H - TASKBAR_H;
    int cap_w = sprach_dock_cap_w(n);
    int cap_x = sprach_dock_cap_x(n);
    int icon_y = DOCK_CAP_Y + (DOCK_CAP_H - DOCK_ICON_SIZE) / 2;
    int hover_x = -1;
    int row;

    /* 1. Band = wallpaper.  A translucent plate is only convincing
     *    when what surrounds it is the same surface it is made of;
     *    painting the band with the wallpaper keeps the capsule from
     *    sitting on a grey plinth. */
    for (row = 0; row < TASKBAR_H; row++)
        ua_span(taskbar_buf, SCREEN_W, TASKBAR_H, 0, row, SCREEN_W,
                sp_wall_at(band_y + row), 255);

    /* 2. Shadow: four rings, each a little further out and a little
     *    fainter.  Drawn outward-in so the falloff reads as depth
     *    rather than as an outline. */
    for (row = 4; row >= 1; row--)
        ua_fill_round_a(taskbar_buf, SCREEN_W, TASKBAR_H,
                        cap_x - row, DOCK_CAP_Y - row + 2,
                        cap_w + row * 2, DOCK_CAP_H + row * 2,
                        UA_R_DOCK + row, 0x00000000, 14);

    /* 3. Capsule material: the wallpaper tint under the glass, so the
     *    capsule changes tone with the wallpaper behind it. */
    for (row = 0; row < DOCK_CAP_H; row++) {
        int ins = ua_inset(UA_R_DOCK, row, DOCK_CAP_H);
        uint32_t tint = sp_material(band_y + DOCK_CAP_Y + row,
                                    UA_MAT_BAR, UA_OP_BAR);
        if (row == 0)
            tint = ua_blend(tint, 0x00FFFFFFu, 110);
        else if (row == DOCK_CAP_H - 1)
            tint = ua_blend(tint, 0x00000000u, 26);
        else if (row == 1)
            tint = ua_blend(tint, 0x00FFFFFFu, 40);
        ua_span(taskbar_buf, SCREEN_W, TASKBAR_H,
                cap_x + ins, DOCK_CAP_Y + row, cap_w - 2 * ins, tint, 255);
    }

    if (ctx->dock_hover >= 0 && ctx->dock_hover < n)
        hover_x = sprach_dock_x(ctx->dock_hover, n);

    /* Hovered icon sits on a tinted tile and lifts a few pixels --
     * the closest a scaler-less compositor gets to magnification. */
    if (hover_x >= 0) {
        ua_fill_round_a(taskbar_buf, SCREEN_W, TASKBAR_H,
                        hover_x - 5, icon_y - 5,
                        DOCK_ICON_SIZE + 10, DOCK_ICON_SIZE + 10,
                        UA_R_CARD, UA_BLUE, 46);
        ua_stroke_round(taskbar_buf, SCREEN_W, TASKBAR_H,
                        hover_x - 5, icon_y - 5,
                        DOCK_ICON_SIZE + 10, DOCK_ICON_SIZE + 10,
                        UA_R_CARD, UA_BLUE_TINT2);
    }

    for (int i = 0; i < n; i++) {
        int bx = sprach_dock_x(i, n);
        int iy = (bx == hover_x) ? icon_y - 4 : icon_y;
        int running = 0;
        int focused = 0;

        if (e[i].kind == DOCK_LP) {
            if (icons_data_find("launchpad")) {
                sp_icon_blit32(taskbar_buf, SCREEN_W, TASKBAR_H, bx, iy,
                               "launchpad");
            } else {
                sp_rect(taskbar_buf, SCREEN_W, TASKBAR_H, bx, iy,
                        DOCK_ICON_SIZE, DOCK_ICON_SIZE, 0x00506070);
                sp_rect(taskbar_buf, SCREEN_W, TASKBAR_H, bx + 1, iy + 1,
                        DOCK_ICON_SIZE - 2, DOCK_ICON_SIZE - 2, 0x0080A0B0);
                for (int gy = 0; gy < 3; gy++)
                    for (int gx = 0; gx < 3; gx++)
                        sp_rect(taskbar_buf, SCREEN_W, TASKBAR_H,
                                bx + 6 + gx * 8, iy + 6 + gy * 8, 5, 5,
                                ctx->lp_open ? 0x00FFFFFF : 0x00203040);
            }
        } else if (e[i].kind == DOCK_PIN) {
            int cat = e[i].cat;
            running = sprach_app_running(ctx, cat);
            if (sp_catalog[cat].w == TERM_WIN_W) {
                focused = (ctx->term_slot >= 0 && ctx->term_hidden == 0 &&
                           focus_fg_slot < 0);
            } else {
                for (int k = 0; k < SPRACH_CLIENT_MAX; k++)
                    if (ctx->clients[k].slot >= 0 &&
                        ctx->clients[k].app == cat &&
                        ctx->clients[k].slot == focus_fg_slot)
                        focused = 1;
            }
            sp_icon_kind(taskbar_buf, SCREEN_W, TASKBAR_H, bx, iy,
                         sp_catalog[cat].icon, sp_catalog[cat].path + 5);
        } else {
            struct sprach_client *c = &ctx->clients[e[i].client];
            int kind = SP_ICON_DOC;
            const char *asset = 0;

            running = 1;
            focused = (c->slot == focus_fg_slot && !c->hidden);
            if (c->app >= 0 && c->app < sp_catalog_n) {
                kind = sp_catalog[c->app].icon;
                asset = sp_catalog[c->app].path + 5;
            }
            sp_icon_kind(taskbar_buf, SCREEN_W, TASKBAR_H, bx, iy,
                         kind, asset);
        }

        /* Running indicator: a dot under the icon; the focused window's
         * dot is wider, so "open" and "front-most" stay distinguishable
         * at 32 px. */
        if (running) {
            int dw = focused ? 8 : 4;
            ua_fill_round(taskbar_buf, SCREEN_W, TASKBAR_H,
                          bx + DOCK_ICON_SIZE / 2 - dw / 2,
                          DOCK_CAP_Y + DOCK_CAP_H - 6, dw, 3, 1,
                          focused ? UA_BLUE : 0x00808088);
        }
    }
}

/* ── Dock hover hit-test ──
 * Returns the dock entry under the cursor, or -1 when the cursor is
 * not over the capsule.  Shares the geometry helpers with the painter,
 * so the plate and the hit box can no longer disagree. */
int sprach_dock_hit(struct sprach_ctx *ctx, int mx, int my)
{
    struct dock_entry e[DOCK_MAX_ENTRIES];
    int n, ly, cap_w, cap_x;

    if (my < SCREEN_H - TASKBAR_H || my >= SCREEN_H)
        return -1;

    ly = my - (SCREEN_H - TASKBAR_H);
    if (ly < DOCK_CAP_Y || ly >= DOCK_CAP_Y + DOCK_CAP_H)
        return -1;

    n = sprach_dock_entries(ctx, e, DOCK_MAX_ENTRIES);
    cap_w = sprach_dock_cap_w(n);
    cap_x = sprach_dock_cap_x(n);
    if (mx < cap_x || mx >= cap_x + cap_w)
        return -1;

    for (int i = 0; i < n; i++) {
        int bx = sprach_dock_x(i, n);
        if (mx >= bx - 6 && mx < bx + DOCK_ICON_SIZE + 6)
            return i;
    }
    return -1;
}

/* ── Menubar hover label ──
 * The hovered app's name is shown in the MENUBAR, next to the system
 * name — the macOS model, where the menubar describes what is in
 * front.  A floating tooltip would need a surface of its own above
 * the dock band; a name in the bar costs nothing, never overlaps the
 * icon it describes, and is where a Mac user already looks.
 *
 * Returns 1 when the hovered entry changed since the bar was last
 * painted, i.e. the bar must be redrawn this tick.  Both the title
 * area and the menubar's own material band are on the same surface,
 * so a single repaint covers it. */
int sprach_menubar_hover_dirty(struct sprach_ctx *ctx)
{
    if (ctx->dock_hover == ctx->menu_hover_painted)
        return 0;
    ctx->menu_hover_painted = ctx->dock_hover;
    return 1;
}

/* ── Taskbar invalidation ──
 * Returns 1 when the dock buffer must be repainted: window set or
 * active-window state changed.  Lets the main loop skip the fill+icon
 * pass on the vast majority of frames.  active is used EXACTLY as
 * stored (window index, or -1 = terminal focused). */

int sprach_taskbar_dirty(struct sprach_ctx *ctx)
{
    int dirty = (ctx->active != ctx->last_tbar_active);

    uint32_t wstate = 0;
    for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
        if (ctx->wins[i].slot >= 0)
            wstate |= (1u << (i * 2));
        if (ctx->wins[i].hidden)
            wstate |= (1u << (i * 2 + 1));
    }
    if (ctx->term_slot >= 0)
        wstate |= (1u << 16);
    /* Client registry: the dock paints one icon per unpinned client,
     * so a window appearing/disappearing must repaint it.  Riding the
     * clients_state hash keeps this to one compare. */
    wstate ^= ctx->clients_state;
    dirty |= (wstate != ctx->last_tbar_win);

    /* Dock hover state (taskbar-hover-preview): repaint whenever the
     * hovered entry changes so the highlight plate + title tooltip
     * follow the cursor; dock_hover_painted mirrors what the buffer
     * was last painted with. */
    dirty |= (ctx->dock_hover != ctx->dock_hover_painted);
    if (dirty) {
        ctx->last_tbar_active = ctx->active;
        ctx->last_tbar_win = wstate;
        ctx->dock_hover_painted = ctx->dock_hover;
    }
    return dirty;
}

/* Focus change must also repaint the dock: the front-most window gets
 * the wider indicator dot.  focus_fg_slot is the only state that
 * tracks it, so fold it into the same cache. */

/* ── Top Menubar (Mac OS style) ── */

/* ── Menubar dropdowns ────────────────────────────────────────────
 *
 * "File Edit View Window Help" used to be painted text with no
 * hit-test whatsoever: five words that looked interactive and did
 * nothing.  Three of them are gone (there is no document model to put
 * behind File/Edit/View yet) and the remaining three are real menus
 * over state this WM actually owns: window actions, virtual desktops,
 * and help/about.
 *
 * All three share one surface.  Opening a different menu moves and
 * resizes it instead of allocating a second slot -- COPLAND_MAX_SURFACES
 * is small and the clock popup, launchpad, context menu, app panel and
 * app menu already compete for slots. */
#define MBMENU_W         184
#define MBMENU_ITEM_H     22
#define MBMENU_PAD         4
#define MBMENU_MAX_ITEMS   6
static uint32_t mbmenu_buf[MBMENU_W *
                           (MBMENU_PAD * 2 + MBMENU_ITEM_H * MBMENU_MAX_ITEMS)];

static const char *mb_titles[SPRACH_MBMENU_COUNT] = {
    "Window", "Desktop", "Help"
};

static const char *mb_win_items[3] = {
    "Minimize", "Zoom", "Close"
};

/* Client windows (guiapp/fm/etc.) own fixed-size pixel buffers, so the
 * WM cannot resize their surface without making the compositor blit
 * past the end of the buffer.  "Zoom" is therefore not offered when
 * one of them has the focus: the menu shows Minimize and Close only,
 * and both indices shift by one.  A grabbable-but-dead item would be
 * worse than a shorter menu. */
static int mb_win_is_client(struct sprach_ctx *ctx)
{
    if (ctx->active >= 0)
        return 0;                        /* a WM-owned window wins */
    if (ctx->term_slot >= 0 && focus_fg_slot < 0)
        return 0;                        /* the terminal has the focus */
    for (int i = 0; i < SPRACH_CLIENT_MAX; i++)
        if (ctx->clients[i].slot >= 0 &&
            ctx->clients[i].slot == focus_fg_slot)
            return 1;
    return 0;
}

/* Map a menu index to its action slot, honouring the shortened client
 * menu: 0=minimize 1=zoom 2=close normally, but 0=minimize 1=close
 * when a client window is focused. */
static int mb_win_action(int mi, int client_mode)
{
    if (!client_mode)
        return mi;
    return (mi == 0) ? 0 : 2;
}

/* Name of whatever the WM currently has in front, for the menubar's
 * context slot.  Two window models have to be consulted: the WM-owned
 * demo windows in wins[] (tracked by ctx->active) and the standalone
 * clients -- guiapp apps, fm and the terminal -- which the WM only
 * knows by surface slot, matched against focus_fg_slot.  Reading
 * ctx->active alone reported "Desktop" for every client window, i.e.
 * for every app a user actually opens. */
static const char *sprach_front_name(struct sprach_ctx *ctx)
{
    int i;

    if (ctx->active >= 0 && ctx->active < SPRACH_WINDOW_COUNT &&
        ctx->wins[ctx->active].slot >= 0 &&
        !ctx->wins[ctx->active].hidden &&
        ctx->wins[ctx->active].title_str)
        return ctx->wins[ctx->active].title_str;

    for (i = 0; i < SPRACH_CLIENT_MAX; i++) {
        if (ctx->clients[i].slot >= 0 &&
            ctx->clients[i].slot == focus_fg_slot && ctx->clients[i].title)
            return ctx->clients[i].title;
    }

    if (ctx->term_slot >= 0 && focus_fg_slot == ctx->term_slot)
        return "Terminal";

    return "Desktop";
}

static const char *mb_desk_items[SPRACH_DESKTOPS + 1] = {
    "Desktop 1", "Desktop 2", "Desktop 3", "Desktop 4", "Show Desktop"
};

static const char *mb_help_items[2] = {
    "Shortcuts", "About This PC"
};

static int sprach_mb_count(struct sprach_ctx *ctx, int idx)
{
    if (idx == 1)
        return mb_win_is_client(ctx) ? 2 : 3;
    if (idx == 2)
        return SPRACH_DESKTOPS + 1;
    if (idx == 3)
        return 2;
    return 0;
}

static const char *sprach_mb_item(struct sprach_ctx *ctx, int idx, int mi)
{
    if (idx == 1) {
        if (mb_win_is_client(ctx))
            return (mi == 0) ? mb_win_items[0]
                 : (mi == 1) ? mb_win_items[2] : 0;
        return (mi >= 0 && mi < 3) ? mb_win_items[mi] : 0;
    }
    if (idx == 2)
        return (mi >= 0 && mi < SPRACH_DESKTOPS + 1) ? mb_desk_items[mi] : 0;
    if (idx == 3)
        return (mi >= 0 && mi < 2) ? mb_help_items[mi] : 0;
    return 0;
}

/* A menu item that cannot do anything must look dead and must refuse to
 * activate.  The Window menu is the only one with such items today: it
 * describes the focused window, so with no window open there is nothing
 * to minimise, zoom or close — the menu used to offer all three anyway
 * and swallowing the click silently read as a broken WM. */
static int sprach_mb_item_enabled(struct sprach_ctx *ctx, int idx, int mi)
{
    (void)mi;
    if (idx != 1)
        return 1;
    if (mb_win_is_client(ctx))
        return 1;
    if (ctx->active >= 0)
        return 1;
    if (ctx->term_slot >= 0)
        return 1;
    return 0;
}

/* Title x, computed with the same arithmetic as the paint loop so the
 * hit box and the glyphs can never drift apart. */
static int sprach_mb_title_x(int idx)
{
    int mx = MB_CTX_X + MB_CTX_W + 12;
    int i;

    for (i = 0; i < idx; i++) {
        int w = 0;
        while (mb_titles[i][w])
            w++;
        mx += w * 6 + 14;
    }
    return mx;
}

static int sprach_mb_title_w(int idx)
{
    int w = 0;

    while (mb_titles[idx][w])
        w++;
    return w * 6;
}

static void sprach_mbmenu_close(struct sprach_ctx *ctx);
static void sprach_mbmenu_open_at(struct sprach_ctx *ctx, int idx);

/* ── Popup exclusivity ─────────────────────────────────────────────
 *
 * The menubar owns four independent popups (brand menu, Window /
 * Desktop / Help dropdown, tray+clock panel, Preferences panel).  Each
 * one used to open without closing the others, so clicking "Window"
 * while the brand menu was down left both on screen, one covering the
 * other, and a tray panel could sit underneath a dropdown.  Only one
 * may be open at a time; every open path calls this first with the
 * popup it is about to show.
 *
 * The ids below are also passed to sprach_dismiss_popups(), so "keep"
 * and "open" always name the same thing. */
#define POP_KEEP_NONE     0
#define POP_KEEP_APPMENU  1
#define POP_KEEP_MBMENU   2
#define POP_KEEP_CLOCK    3
#define POP_KEEP_PANEL    4

static void sprach_dismiss_popups(struct sprach_ctx *ctx, int keep);

/* Filled disc (defined with the popup painters below); the menubar pager
 * and the clock face both need it before that point. */
static void sp_disc(uint32_t *buf, int bw, int bh, int cx, int cy, int r,
                    uint32_t fill, uint32_t rim);

/* Paint the open dropdown into mbmenu_buf and publish it. */
static void sprach_draw_mbmenu(struct sprach_ctx *ctx)
{
    int n = ctx->mbmenu_n;
    int h;
    int i;

    if (ctx->mbmenu_slot < 0 || ctx->mbmenu_open < 1)
        return;

    h = MBMENU_PAD * 2 + n * MBMENU_ITEM_H;
    sp_fill(mbmenu_buf, MBMENU_W * (MBMENU_PAD * 2 +
             MBMENU_ITEM_H * MBMENU_MAX_ITEMS), UA_MAT_MENU);

    for (i = 0; i < n; i++) {
        int iy = MBMENU_PAD + i * MBMENU_ITEM_H;
        int ok = sprach_mb_item_enabled(ctx, ctx->mbmenu_open, i);
        int sel = ok && (i == ctx->mbmenu_hover);

        if (sel)
            ua_fill_round(mbmenu_buf, MBMENU_W,
                          MBMENU_PAD * 2 + MBMENU_ITEM_H * MBMENU_MAX_ITEMS,
                          4, iy, MBMENU_W - 8, MBMENU_ITEM_H - 1,
                          UA_R_CONTROL, UA_BLUE);
        sp_draw_str(mbmenu_buf, MBMENU_W,
                    MBMENU_PAD * 2 + MBMENU_ITEM_H * MBMENU_MAX_ITEMS,
                    10, iy + 7, sprach_mb_item(ctx, ctx->mbmenu_open, i),
                    sel ? UA_LABEL_ON_BLUE
                        : (ok ? UA_LABEL : UA_LABEL3));
    }

    {
        struct copland_surface *s = &ctx->shm->surfaces[ctx->mbmenu_slot];
        s->x = ctx->mbmenu_x;
        s->y = MENUBAR_H;
        s->w = MBMENU_W;
        s->h = h;
        s->flags |= COPLAND_SURF_VISIBLE;
        sprach_raise_surface(ctx, ctx->mbmenu_slot);
    }
    ctx->shm->dirty = 1;
}

int sprach_create_menubar(struct sprach_ctx *ctx)
{
    ctx->menubar_slot = -1;
    int before = 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
        if (ctx->shm->surfaces[i].in_use)
            before++;

    /* Created AFTER taskbar → gets a higher slot → composited on top */
    if (copland_cmd_push(ctx->shm, COPLAND_CMD_CREATE_SURFACE,
                         0, 0, SCREEN_W, MENUBAR_H,
                         (int32_t)SPRACH_COL_MENUBAR_BG,
                         COPLAND_SURF_VISIBLE |
                         COPLAND_SURF_CHROME) != 0)
        return -1;

    if (sprach_wait_slot(ctx, before) != 0)
        return -1;

    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (ctx->shm->surfaces[i].in_use &&
            !ctx->shm->surfaces[i].buffer_ptr) {
            ctx->menubar_slot = i;
            ctx->shm->surfaces[i].buffer_ptr = (uint32_t)(uintptr_t)menubar_buf;
            return 0;
        }
    }
    return -1;
}

/* Left: bold "M4KK1" brand, center: "Desktop N" (multi-desktop
 * reserved), right: HH:MM:SS clock (repainted once per second by the
 * main loop; see menu_last_second).  Clicking the clock area toggles
 * a popup clock window (see sprach_handle_click / clock_open). */
void sprach_draw_menubar(struct sprach_ctx *ctx){
    int i;
    int epoch;
    int total_sec;
    int hours, minutes, seconds;
    char time_str[9];
    int ty = (MENUBAR_H - 7) / 2;

    /* Material, not a painted bar.  The menubar is a translucent
     * layer: the wallpaper's tone shows through it, and a single
     * hairline separates it from content.  The old vertical gradient
     * plus two hairlines was a titlebar from another decade — flat
     * fill plus one separator reads calmer and is what the eye
     * actually needs to know the bar ends here. */
    for (i = 0; i < MENUBAR_H; i++)
        sp_material_span(menubar_buf, SCREEN_W, MENUBAR_H, 0, i, SCREEN_W,
                         UA_MAT_BAR, UA_OP_BAR);
    ua_hline(menubar_buf, SCREEN_W, MENUBAR_H, 0, MENUBAR_H - 1, SCREEN_W,
             UA_SEP);

    /* System mark + name.  The mark is a solid accent disc carrying
     * "4" (the 4P1 lineage) rather than a fruit silhouette: this is
     * an Apple-STYLE language, not Apple's logo. */
    sp_brand_mark(menubar_buf, SCREEN_W, MENUBAR_H, 10,
                  (MENUBAR_H - 12) / 2, UA_BLUE);
    sp_draw_str_bold(menubar_buf, SCREEN_W, MENUBAR_H, 26, ty,
                     "M4KK1", UA_LABEL);

    /* Context slot — the name of the app this bar is describing.
     * macOS always shows it between the system menu and the app menus;
     * it is how you answer "what is in front?" without looking at the
     * screen behind the bar.  Hovering a dock icon previews that app
     * here, which is the tooltip: in the bar, where a Mac user already
     * looks, and never covering the icon it names.
     * The width is fixed (MB_CTX_W) so the menus after it never shift
     * when the name changes length. */
    {
        const char *cname = 0;
        int hot = 0;

        if (ctx->dock_hover >= 0) {
            struct dock_entry he[DOCK_MAX_ENTRIES];
            int hn = sprach_dock_entries(ctx, he, DOCK_MAX_ENTRIES);

            if (ctx->dock_hover < hn) {
                if (he[ctx->dock_hover].kind == DOCK_LP)
                    cname = "Launchpad";
                else if (he[ctx->dock_hover].kind == DOCK_PIN)
                    cname = sp_catalog[he[ctx->dock_hover].cat].name;
                else {
                    struct sprach_client *hc =
                        &ctx->clients[he[ctx->dock_hover].client];
                    cname = hc->title ? hc->title : "Window";
                }
                hot = 1;
            }
        }
        if (!cname || !cname[0])
            cname = sprach_front_name(ctx);

        {
            char slot_s[MB_CTX_CHARS + 1];
            int n = 0;

            while (cname[n] && n < MB_CTX_CHARS) {
                slot_s[n] = cname[n];
                n++;
            }
            slot_s[n] = '\0';
            sp_draw_str(menubar_buf, SCREEN_W, MENUBAR_H, MB_CTX_X, ty,
                        slot_s, hot ? UA_LABEL : UA_LABEL2);
        }
    }

    /* Three real menus (Window / Desktop / Help).  The open one gets a
     * filled plate, so the menubar itself shows which dropdown is
     * down -- the only affordance a 24px bar can offer. */
    for (i = 0; i < SPRACH_MBMENU_COUNT; i++) {
        int mx = sprach_mb_title_x(i);
        int open = (ctx->mbmenu_open == i + 1);

        if (open)
            ua_fill_round(menubar_buf, SCREEN_W, MENUBAR_H,
                          mx - 7, 4, sprach_mb_title_w(i) + 14,
                          MENUBAR_H - 9, UA_R_CONTROL, UA_BLUE);
        sp_draw_str(menubar_buf, SCREEN_W, MENUBAR_H, mx, ty, mb_titles[i],
                    open ? UA_LABEL_ON_BLUE : UA_LABEL);
    }

    {
        /* Workspace pager: one dot per desktop, the current one filled.
         * The old centre label always read "Desktop 1" -- a string that
         * repeats what the user already knows and, at 6 px per glyph,
         * was the widest item in the bar.  Dots also make the other
         * three desktops discoverable, which the label never did. */
        if (SPRACH_DESKTOPS > 1) {
            int gap = 5, r = 3;
            int total = SPRACH_DESKTOPS * (2 * r) +
                        (SPRACH_DESKTOPS - 1) * gap;
            int px = (SCREEN_W - total) / 2;
            int py = MENUBAR_H / 2;

            for (i = 0; i < SPRACH_DESKTOPS; i++) {
                int cx = px + i * (2 * r + gap) + r;

                if (i == ctx->desktop_idx)
                    sp_disc(menubar_buf, SCREEN_W, MENUBAR_H, cx, py, r,
                            UA_LABEL, UA_LABEL);
                else
                    sp_disc(menubar_buf, SCREEN_W, MENUBAR_H, cx, py, r,
                            UA_LABEL4, UA_LABEL4);
            }
        }
    }

    epoch = musr_sc_time();
    if (epoch < 0)
        epoch = 0;
    total_sec = epoch % 86400;
    hours = total_sec / 3600;
    minutes = (total_sec % 3600) / 60;
    seconds = total_sec % 60;
    time_str[0] = '0' + (char)(hours / 10);
    time_str[1] = '0' + (char)(hours % 10);
    time_str[2] = ':';
    time_str[3] = '0' + (char)(minutes / 10);
    time_str[4] = '0' + (char)(minutes % 10);
    time_str[5] = ':';
    time_str[6] = '0' + (char)(seconds / 10);
    time_str[7] = '0' + (char)(seconds % 10);
    time_str[8] = 0;

    {
        int tx = SCREEN_W - 8 * 7 - 10;
        for (i = 0; i < 8; i++)
            sp_draw_char(menubar_buf, SCREEN_W, MENUBAR_H, tx + i * 7, ty,
                         time_str[i], UA_LABEL);

        {
            int tray_x = tx - TRAY_W - 8;
            uint32_t ip, mask, gw;
            uint32_t net_up = musr_sc3(S_NETINFO, (uint32_t)&ip,
                                       (uint32_t)&mask, (uint32_t)&gw);
            sp_icon_volume(menubar_buf, SCREEN_W, MENUBAR_H,
                           tray_x, 4, UA_LABEL);
            sp_icon_network(menubar_buf, SCREEN_W, MENUBAR_H,
                            tray_x + 20, 4, UA_LABEL, net_up != 0);
            sp_icon_bluetooth(menubar_buf, SCREEN_W, MENUBAR_H,
                              tray_x + 40, 4, UA_LABEL, ctx->bt_on);
        }
    }
}

/* ── Clock popup window (own surface under the menubar) ── */

#define CLOCK_POP_W     216
#define CLOCK_POP_H     64
#define ABOUT_POP_H     160         /* tray control / About panel height */
static uint32_t clock_popup_buf[CLOCK_POP_W * ABOUT_POP_H];

/* Epoch → YYYY-MM-DD (proleptic Gregorian, good to 9999). */
static void clock_fmt_date(int epoch, char out[11])
{
    int days = epoch / 86400;
    int year = 1970, month = 1;
    static const int dim[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    for (;;) {
        int leap = (year % 4 == 0 && year % 100 != 0)
                   || year % 400 == 0;
        int ylen = leap ? 366 : 365;
        if (days >= ylen) {
            days -= ylen;
            year++;
            continue;
        }
        int md = dim[month - 1];
        if (month == 2 && leap)
            md = 29;
        if (days >= md) {
            days -= md;
            month++;
            continue;
        }
        break;
    }
    int day = days + 1;
    out[0] = '0' + (year / 1000) % 10;
    out[1] = '0' + (year / 100) % 10;
    out[2] = '0' + (year / 10) % 10;
    out[3] = '0' + year % 10;
    out[4] = '-';
    out[5] = '0' + month / 10;
    out[6] = '0' + month % 10;
    out[7] = '-';
    out[8] = '0' + day / 10;
    out[9] = '0' + day % 10;
    out[10] = '\0';
}

/* Create the popup surface hidden; shown on clock-area click. */
int sprach_create_clock_popup(struct sprach_ctx *ctx)
{
    if (ctx->clock_slot >= 0)
        return 0;
    int before = 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
        if (ctx->shm->surfaces[i].in_use)
            before++;
    /* Create hidden (no COPLAND_SURF_VISIBLE) */
    if (copland_cmd_push(ctx->shm, COPLAND_CMD_CREATE_SURFACE,
                         SCREEN_W - CLOCK_POP_W - 8, MENUBAR_H,
                         CLOCK_POP_W, CLOCK_POP_H,
                         (int32_t)0x00E8E8E8,
                         COPLAND_SURF_CHROME) != 0)
        return -1;
    if (sprach_wait_slot(ctx, before) != 0)
        return -1;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (ctx->shm->surfaces[i].in_use &&
            !ctx->shm->surfaces[i].buffer_ptr) {
            ctx->clock_slot = i;
            ctx->shm->surfaces[i].buffer_ptr =
                (uint32_t)(uintptr_t)clock_popup_buf;
            ctx->shm->surfaces[i].radius = UA_R_POPUP;
            ctx->shm->surfaces[i].opacity = UA_OP_POPUP;
            ctx->shm->surfaces[i].shadow = 8;
            return 0;
        }
    }
    return -1;
}

/* ── Notification centre ──
 *
 * A desktop that can only fail silently is worse than one that is slow:
 * an app that refuses to launch, or a client that dies mid-edit, used to
 * leave the screen exactly as it was.  This is the channel for that —
 * a toast in the top-right corner for four seconds, plus a short
 * history reachable by clicking it, so a notice glimpsed out of the
 * corner of the eye can still be read.
 *
 * Deliberately NOT a general "anything happened" log: window opens,
 * workspace switches and focus changes are already visible on screen,
 * and toasting them would make the corner the loudest thing on the
 * desktop.  Three sources qualify: the system finishing boot, a spawn
 * failure, and a client that vanished without being closed. */
#define TOAST_W      268
#define TOAST_H      54
#define TOAST_MS     4000
#define TOAST_BODY_CH 41          /* (TOAST_W - 14) / 6 */

static uint32_t toast_buf[TOAST_W * TOAST_H];

int sprach_create_toast(struct sprach_ctx *ctx)
{
    int before = 0;

    if (ctx->toast_slot >= 0)
        return 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
        if (ctx->shm->surfaces[i].in_use)
            before++;
    if (copland_cmd_push(ctx->shm, COPLAND_CMD_CREATE_SURFACE,
                         SCREEN_W - TOAST_W - 10, MENUBAR_H + 8,
                         TOAST_W, TOAST_H, (int32_t)0x00F4F4F6,
                         COPLAND_SURF_CHROME) != 0)
        return -1;
    if (sprach_wait_slot(ctx, before) != 0)
        return -1;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (ctx->shm->surfaces[i].in_use &&
            !ctx->shm->surfaces[i].buffer_ptr) {
            ctx->toast_slot = i;
            ctx->shm->surfaces[i].buffer_ptr =
                (uint32_t)(uintptr_t)toast_buf;
            ctx->shm->surfaces[i].radius = UA_R_POPUP;
            ctx->shm->surfaces[i].opacity = UA_OP_POPUP;
            ctx->shm->surfaces[i].shadow = 6;
            return 0;
        }
    }
    return -1;
}

static void sprach_toast_hide(struct sprach_ctx *ctx)
{
    if (!ctx->toast_open || ctx->toast_slot < 0)
        return;
    ctx->toast_open = 0;
    ctx->shm->surfaces[ctx->toast_slot].flags &= ~COPLAND_SURF_VISIBLE;
    ctx->shm->dirty = 1;
}

static void sprach_draw_toast(struct sprach_ctx *ctx, int idx)
{
    uint32_t *b = toast_buf;
    char body[TOAST_BODY_CH + 1];
    int i;

    sp_fill(b, TOAST_W * TOAST_H, 0x00F4F4F6);
    sp_frame(b, TOAST_W, TOAST_H, 0, 0, TOAST_W, TOAST_H, 0x00505060);
    /* Accent rail: makes a 54-px strip read as a notification rather
     * than as a stray grey rectangle over the wallpaper. */
    sp_rect(b, TOAST_W, TOAST_H, 1, 1, 3, TOAST_H - 2, 0x002A6FD6);
    sp_rect(b, TOAST_W, TOAST_H, TOAST_W - 1, 1, 1, TOAST_H - 2,
            0x00505060);
    sp_draw_str(b, TOAST_W, TOAST_H, 12, 10, ctx->notify_title[idx],
                0x00101418);
    for (i = 0; i < TOAST_BODY_CH && ctx->notify_body[idx][i]; i++)
        body[i] = ctx->notify_body[idx][i];
    body[i] = '\0';
    sp_draw_str(b, TOAST_W, TOAST_H, 12, 28, body, 0x00505A66);
    /* "click for history" affordance — a toast that looks inert would
     * not be discovered as the way into the history. */
    sp_draw_str(b, TOAST_W, TOAST_H, 12, 42, "click for history",
                0x00889098);
}

void sprach_notify(struct sprach_ctx *ctx, const char *title, const char *body)
{
    int n = ctx->notify_n;
    int i = 0, k;

    /* Ring buffer with shift: depth 8, so the copy is trivial and the
     * popup can draw the list in chronological order without wrapping. */
    if (n < SPRACH_NOTIFY_MAX) {
        i = n;                 /* append at the tail, NOT index 0 */
        ctx->notify_n = n + 1;
    } else {
        for (i = 1; i < SPRACH_NOTIFY_MAX; i++) {
            for (k = 0; k < 24; k++)
                ctx->notify_title[i - 1][k] = ctx->notify_title[i][k];
            for (k = 0; k < 44; k++)
                ctx->notify_body[i - 1][k] = ctx->notify_body[i][k];
        }
        i = SPRACH_NOTIFY_MAX - 1;
    }
    for (k = 0; k < 23 && title[k]; k++)
        ctx->notify_title[i][k] = title[k];
    ctx->notify_title[i][k] = '\0';
    for (k = 0; k < 43 && body[k]; k++)
        ctx->notify_body[i][k] = body[k];
    ctx->notify_body[i][k] = '\0';

    if (ctx->toast_slot < 0)
        sprach_create_toast(ctx);
    if (ctx->toast_slot < 0)
        return;                    /* no slot: history still recorded */
    sprach_draw_toast(ctx, i);
    ctx->shm->surfaces[ctx->toast_slot].x = SCREEN_W - TOAST_W - 10;
    ctx->shm->surfaces[ctx->toast_slot].y = MENUBAR_H + 8;
    ctx->shm->surfaces[ctx->toast_slot].w = TOAST_W;
    ctx->shm->surfaces[ctx->toast_slot].h = TOAST_H;
    ctx->shm->surfaces[ctx->toast_slot].flags |= COPLAND_SURF_VISIBLE;
    sprach_raise_surface(ctx, ctx->toast_slot);
    sprach_draw_toast(ctx, i);     /* raise migrates: repaint at the new slot */
    ctx->toast_open = 1;
    ctx->toast_until_ms = musr_sc_uptime() + TOAST_MS;
    ctx->shm->dirty = 1;

    ser_puts("[SPRACH] notify: ");
    ser_puts(title);
    ser_puts("\n");
}

/* Called from the WM loop: a toast that never goes away is a bug, and
 * one that only goes away on the next input event is worse (it would
 * sit on top of the window the user just opened). */
void sprach_toast_poll(struct sprach_ctx *ctx)
{
    if (ctx->toast_open && musr_sc_uptime() >= ctx->toast_until_ms)
        sprach_toast_hide(ctx);
}

/* ── Desktop settings persistence (/etc/desktop.cfg) ──
 *
 * Plain-text key=value store, one line each:
 *   theme=N vol=N bt=N
 * Read once at boot; rewritten on every change (small file, VFS
 * truncates on O_TRUNC reopen).  Missing file = defaults.
 */
#define SPRACH_CFG_PATH "/etc/desktop.cfg"

static void sprach_cfg_save(struct sprach_ctx *ctx)
{
    char b[48];
    int k = 0;
    const char *s;

    s = "theme="; while (*s) b[k++] = *s++;
    b[k++] = (char)('0' + gui_wallpaper_get_theme());
    b[k++] = '\n';
    s = "vol=";   while (*s) b[k++] = *s++;
    b[k++] = (char)('0' + ctx->vol_level / 100);
    b[k++] = (char)('0' + (ctx->vol_level / 10) % 10);
    b[k++] = (char)('0' + ctx->vol_level % 10);
    b[k++] = '\n';
    s = "bt=";    while (*s) b[k++] = *s++;
    b[k++] = ctx->bt_on ? '1' : '0';
    b[k++] = '\n';

    int fd = musr_sc_open(SPRACH_CFG_PATH, O_CREAT | O_WRONLY | O_TRUNC);
    if (fd < 0) {
        ser_puts("[SPRACH] cfg save: open failed\n");
        return;
    }
    musr_sc_write(fd, b, k);
    musr_sc_close(fd);
}

/* ── Wallpaper theme persistence (/etc/wallpaper) ──
 *
 * Single-digit theme id (0..5), one line.  Written on every theme
 * change (rmenu submenu, settings swatches); read at boot AFTER the
 * legacy desktop.cfg / pref wallpaper.conf so it wins. */
#define SPRACH_WP_PATH "/etc/wallpaper"

static void sprach_wallpaper_save(void)
{
    char b[2];
    b[0] = (char)('0' + gui_wallpaper_get_theme());
    b[1] = '\n';
    int fd = musr_sc_open(SPRACH_WP_PATH, O_CREAT | O_WRONLY | O_TRUNC);
    if (fd < 0) {
        ser_puts("[SPRACH] wallpaper save: open failed\n");
        return;
    }
    musr_sc_write(fd, b, 2);
    musr_sc_close(fd);
    ser_puts("[SPRACH] wallpaper saved: theme ");
    print_u32((uint32_t)(b[0] - '0'));
    ser_puts("\n");
}

static void sprach_wallpaper_load(void)
{
    char b[4];
    int fd = musr_sc_open(SPRACH_WP_PATH, O_RDONLY);
    if (fd < 0)
        return;
    int n = musr_sc_read(fd, b, sizeof(b));
    musr_sc_close(fd);
    if (n <= 0)
        return;
    int t = b[0] - '0';
    if (t >= 0 && t < 6)
        gui_wallpaper_set_theme(t);
}

static void sprach_cfg_load(struct sprach_ctx *ctx)
{
    char b[64];
    int fd = musr_sc_open(SPRACH_CFG_PATH, O_RDONLY);
    if (fd < 0)
        goto pref;
    int n = musr_sc_read(fd, b, sizeof(b) - 1);
    musr_sc_close(fd);
    if (n <= 0)
        goto pref;
    b[n] = '\0';

    /* Minimal key=value scan (no sscanf in this environment). */
    for (int i = 0; i + 6 < n; i++) {
        if (b[i] == 't' && b[i+1] == 'h' && b[i+2] == 'e' &&
            b[i+3] == 'm' && b[i+4] == 'e' && b[i+5] == '=') {
            int v = b[i+6] - '0';
            if (v >= 0 && v < 6)
                gui_wallpaper_set_theme(v);
        } else if (b[i] == 'v' && b[i+1] == 'o' && b[i+2] == 'l' &&
                   b[i+3] == '=') {
            int v = 0;
            int j = i + 4;
            while (j < n && b[j] >= '0' && b[j] <= '9' && v < 1000)
                v = v * 10 + (b[j++] - '0');
            if (v > 100) v = 100;
            ctx->vol_level = v;
        } else if (b[i] == 'b' && b[i+1] == 't' && b[i+2] == '=') {
            ctx->bt_on = (b[i+3] == '1');
        }
    }

pref:
    /* pref app persistence: a single-digit theme in
     * /export/cfg/pref/wallpaper.conf overrides the legacy
     * desktop.cfg theme (written by the Preferences Wallpaper
     * tab; applies live via shm, survives reboot via this read).
     */
    {
        char v[8];
        int fd2 = musr_sc_open(
            "/export/cfg/pref/wallpaper.conf", O_RDONLY);
        if (fd2 < 0)
            return;
        int m = musr_sc_read(fd2, v, sizeof(v) - 1);
        musr_sc_close(fd2);
        if (m <= 0)
            return;
        int t = v[0] - '0';
        if (t >= 0 && t < 6)
            gui_wallpaper_set_theme(t);
    }

    /* /etc/wallpaper (rmenu theme submenu) overrides everything:
     * it is the most recent explicit user choice. */
    sprach_wallpaper_load();
}

/* ── Popup geometry ────────────────────────────────────────────────
 *
 * One surface serves five views: the clock face, the volume / network /
 * bluetooth tray panels and "About This PC".  Each view has its own
 * height and the surface is resized to it on every open.
 *
 * Drawing has to follow that rule strictly.  The old painter fell
 * through from the About block into the tray block and finally always
 * painted the clock face at the bottom, so opening a tray panel put
 * three strings on top of each other ("About This PC" over
 * "Bluetooth") and the rows below the first 64 kept whatever the
 * previous view had left there.
 */
#define POP_VIEW_CLOCK   0
#define POP_VIEW_VOLUME  2
#define POP_VIEW_NETWORK 3
#define POP_VIEW_BT      4
#define POP_VIEW_NOTIFY  5

static int popup_view(const struct sprach_ctx *ctx)
{
    if (ctx->tray_mode == 1)
        return POP_VIEW_VOLUME;
    if (ctx->tray_mode == 2)
        return POP_VIEW_NETWORK;
    if (ctx->tray_mode == 3)
        return POP_VIEW_BT;
    if (ctx->tray_mode == 4)
        return POP_VIEW_NOTIFY;
    return POP_VIEW_CLOCK;
}

/* Notifications shown at once: four entries, newest first.  The popup
 * is a glance, not a log viewer — anything older is still in the ring
 * until it is pushed out. */
#define NOTIFY_SHOWN 4
#define NOTIFY_ROW_H 30

static int popup_height(const struct sprach_ctx *ctx, int view)
{
    switch (view) {
    case POP_VIEW_VOLUME:  return 78;
    case POP_VIEW_NETWORK: return 76;
    case POP_VIEW_BT:      return 74;
    case POP_VIEW_NOTIFY: {
        int n = ctx->notify_n;
        if (n > NOTIFY_SHOWN)
            n = NOTIFY_SHOWN;
        return 30 + (n ? n * NOTIFY_ROW_H : 22) + 26;
    }
    default:               return CLOCK_POP_H;
    }
}

/* Small decimal writer (PCC has no sprintf in this build). */
static int pop_dec(char *out, int pos, int max, uint32_t v)
{
    char dg[12];
    int n = 0;
    do {
        dg[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v && n < 11);
    while (n && pos < max)
        out[pos++] = dg[--n];
    return pos;
}

/* Filled disc with a 1 px rim.  The shared icon painters only know
 * rectangles (sp_icon_clock draws a square, which is fine for the 32 px
 * dock tile but reads as a dark box in a 216x64 panel). */
static void sp_disc(uint32_t *buf, int bw, int bh, int cx, int cy, int r,
                    uint32_t fill, uint32_t rim)
{
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++) {
            int d2 = dx * dx + dy * dy;
            int px, py;

            if (d2 > r * r)
                continue;
            px = cx + dx;
            py = cy + dy;
            if (px < 0 || px >= bw || py < 0 || py >= bh)
                continue;
            buf[py * bw + px] =
                (d2 > (r - 1) * (r - 1)) ? rim : fill;
        }
}

void sprach_draw_clock_popup(struct sprach_ctx *ctx)
{
    if (ctx->clock_slot < 0 || !ctx->clock_open)
        return;

    int view = popup_view(ctx);
    int pw = CLOCK_POP_W;
    int ph = popup_height(ctx, view);

    /* Geometry is owned here (single source of truth): callers set
     * clock_x / clock_y plus the view, then ask for a repaint. */
    if (ctx->clock_x + pw > SCREEN_W)
        ctx->clock_x = SCREEN_W - pw;
    if (ctx->clock_x < 0)
        ctx->clock_x = 0;
    if (ctx->clock_y < MENUBAR_H)
        ctx->clock_y = MENUBAR_H;
    if (ctx->clock_y + ph > SCREEN_H - TASKBAR_H)
        ctx->clock_y = SCREEN_H - TASKBAR_H - ph;

    sp_fill(clock_popup_buf, pw * ph, 0x00E8E8E8);
    sp_frame(clock_popup_buf, pw, ph, 0, 0, pw, ph, SPRACH_COL_BORDER);

    if (view == POP_VIEW_CLOCK) {
        /* Round face, minute hand up, hour hand right. */
        sp_disc(clock_popup_buf, pw, ph, 28, 32, 11,
                0x00FFFFFF, 0x00505070);
        sp_rect(clock_popup_buf, pw, ph, 27, 24, 2, 8, 0x00303060);
        sp_rect(clock_popup_buf, pw, ph, 28, 31, 7, 2, 0x00303060);
        sp_rect(clock_popup_buf, pw, ph, 26, 30, 4, 4, 0x00303060);

        int epoch = musr_sc_time();
        if (epoch < 0)
            epoch = 0;
        int total_sec = epoch % 86400;

        char ds[11];
        clock_fmt_date(epoch, ds);
        sp_draw_str(clock_popup_buf, pw, ph, 48, 10, ds,
                    SPRACH_COL_MENUBAR_FG);

        char ts[9];
        ts[0] = '0' + (char)((total_sec / 3600) / 10);
        ts[1] = '0' + (char)((total_sec / 3600) % 10);
        ts[2] = ':';
        ts[3] = '0' + (char)(((total_sec % 3600) / 60) / 10);
        ts[4] = '0' + (char)(((total_sec % 3600) / 60) % 10);
        ts[5] = ':';
        ts[6] = '0' + (char)((total_sec % 60) / 10);
        ts[7] = '0' + (char)((total_sec % 60) % 10);
        ts[8] = '\0';
        sp_draw_str_bold(clock_popup_buf, pw, ph, 48, 26, ts,
                         SPRACH_COL_MENUBAR_FG);

        sp_draw_str(clock_popup_buf, pw, ph, 48, 44, "M4KK1 4P1",
                    SPRACH_COL_MENUBAR_DIM);
    } else if (view == POP_VIEW_VOLUME) {
        sp_draw_str(clock_popup_buf, pw, ph, 10, 8, "Volume",
                    SPRACH_COL_MENUBAR_FG);
        sp_rect(clock_popup_buf, pw, ph, 8, 20, pw - 16, 1,
                SPRACH_COL_BORDER);

        char pct[8];
        int p = pop_dec(pct, 0, 3, (uint32_t)ctx->vol_level);
        pct[p++] = '%';
        pct[p] = '\0';
        sp_draw_str(clock_popup_buf, pw, ph, 10, 28, "Level:", 
                    SPRACH_COL_MENUBAR_FG);
        sp_draw_str(clock_popup_buf, pw, ph, 68, 28, pct,
                    SPRACH_COL_MENUBAR_FG);

        /* Groove: light fill inside a 1 px frame, so the blue level
         * reads as a value on a track instead of a dark slab with a
         * blue notch. */
        sp_rect(clock_popup_buf, pw, ph, 10, 42, pw - 20, 10, 0x00D8D8D8);
        sp_frame(clock_popup_buf, pw, ph, 10, 42, pw - 20, 10, 0x00909090);
        int fillw = (pw - 24) * ctx->vol_level / 100;
        if (fillw > 0)
            sp_rect(clock_popup_buf, pw, ph, 12, 44, fillw, 6, 0x003060C0);

        sp_draw_str(clock_popup_buf, pw, ph, 10, 58, "-",
                    SPRACH_COL_MENUBAR_FG);
        sp_draw_str(clock_popup_buf, pw, ph, pw - 16, 58, "+",
                    SPRACH_COL_MENUBAR_FG);
        sp_draw_str(clock_popup_buf, pw, ph, (pw - 14 * 6) / 2, 58,
                    "software mixer", SPRACH_COL_MENUBAR_DIM);
    } else if (view == POP_VIEW_NETWORK) {
        uint32_t ip = 0, mask = 0, gw = 0;
        uint32_t up = musr_sc3(S_NETINFO, (uint32_t)&ip,
                               (uint32_t)&mask, (uint32_t)&gw);
        sp_draw_str(clock_popup_buf, pw, ph, 10, 8, "Network",
                    SPRACH_COL_MENUBAR_FG);
        sp_rect(clock_popup_buf, pw, ph, 8, 20, pw - 16, 1,
                SPRACH_COL_BORDER);
        sp_draw_str(clock_popup_buf, pw, ph, 10, 28,
                    up ? "eth0: connected" : "eth0: disconnected",
                    up ? 0x00107010 : SPRACH_COL_MENUBAR_DIM);
        if (up) {
            char b[24];
            int k = 0;
            b[k++] = 'I'; b[k++] = 'P'; b[k++] = ':'; b[k++] = ' ';
            for (int i = 0; i < 4; i++) {
                uint8_t o = (uint8_t)(ip >> (24 - 8 * i));
                k = pop_dec(b, k, 18, o);
                if (i < 3)
                    b[k++] = '.';
            }
            b[k] = '\0';
            sp_draw_str(clock_popup_buf, pw, ph, 10, 44, b,
                        SPRACH_COL_MENUBAR_FG);

            k = 0;
            b[k++] = 'G'; b[k++] = 'W'; b[k++] = ':'; b[k++] = ' ';
            for (int i = 0; i < 4; i++) {
                uint8_t o = (uint8_t)(gw >> (24 - 8 * i));
                k = pop_dec(b, k, 18, o);
                if (i < 3)
                    b[k++] = '.';
            }
            b[k] = '\0';
            sp_draw_str(clock_popup_buf, pw, ph, 10, 58, b,
                        SPRACH_COL_MENUBAR_DIM);
        }
    } else if (view == POP_VIEW_BT) {
        sp_draw_str(clock_popup_buf, pw, ph, 10, 8, "Bluetooth",
                    SPRACH_COL_MENUBAR_FG);
        sp_rect(clock_popup_buf, pw, ph, 8, 20, pw - 16, 1,
                SPRACH_COL_BORDER);
        sp_draw_str(clock_popup_buf, pw, ph, 10, 28,
                    ctx->bt_on ? "Radio: ON" : "Radio: OFF",
                    ctx->bt_on ? 0x00107010 : SPRACH_COL_MENUBAR_DIM);
        sp_draw_str(clock_popup_buf, pw, ph, 10, 44,
                    "Adapter: none detected",
                    SPRACH_COL_MENUBAR_DIM);
        sp_draw_str(clock_popup_buf, pw, ph, 10, 58,
                    "click the radio line to toggle",
                    SPRACH_COL_MENUBAR_DIM);
    } else if (view == POP_VIEW_NOTIFY) {
        int n = ctx->notify_n;
        int shown = n > NOTIFY_SHOWN ? NOTIFY_SHOWN : n;
        sp_draw_str(clock_popup_buf, pw, ph, 10, 8, "Notifications",
                    SPRACH_COL_MENUBAR_FG);
        sp_rect(clock_popup_buf, pw, ph, 8, 20, pw - 16, 1,
                SPRACH_COL_BORDER);

        if (shown == 0) {
            sp_draw_str(clock_popup_buf, pw, ph, 10, 32,
                        "Nothing yet", SPRACH_COL_MENUBAR_DIM);
            sp_draw_str(clock_popup_buf, pw, ph, 10, 44,
                        "boot, launch failures, crashes",
                        SPRACH_COL_MENUBAR_DIM);
        }
        for (int i = 0; i < shown; i++) {
            int idx = n - 1 - i;       /* newest first */
            int y = 26 + i * NOTIFY_ROW_H;
            char body[33];
            int k;

            sp_draw_str(clock_popup_buf, pw, ph, 10, y,
                        ctx->notify_title[idx], 0x00101418);
            for (k = 0; k < 32 && ctx->notify_body[idx][k]; k++)
                body[k] = ctx->notify_body[idx][k];
            body[k] = '\0';
            sp_draw_str(clock_popup_buf, pw, ph, 10, y + 12, body,
                        0x00565E68);
            if (i + 1 < shown)
                sp_rect(clock_popup_buf, pw, ph, 10, y + 24, pw - 20, 1,
                        0x00D0D0D4);
        }

        /* Footer: Clear on the right, dismissal hint on the left. */
        sp_rect(clock_popup_buf, pw, ph, 8, ph - 22, pw - 16, 1,
                SPRACH_COL_BORDER);
        sp_draw_str(clock_popup_buf, pw, ph, 10, ph - 16, "esc / click away",
                    SPRACH_COL_MENUBAR_DIM);
        sp_rect(clock_popup_buf, pw, ph, pw - 50, ph - 18, 42, 14,
                0x00DCDCE0);
        sp_frame(clock_popup_buf, pw, ph, pw - 50, ph - 18, 42, 14,
                 0x00909098);
        sp_draw_str(clock_popup_buf, pw, ph, pw - 44, ph - 13, "Clear",
                    0x00101418);
    }

    {
        struct copland_surface *sf = &ctx->shm->surfaces[ctx->clock_slot];
        sf->x = ctx->clock_x;
        sf->y = ctx->clock_y;
        sf->w = pw;
        sf->h = ph;
        sf->flags |= COPLAND_SURF_VISIBLE;
    }
    ctx->shm->dirty = 1;
}

/* Show / hide.  Every open path goes through sprach_clock_popup_open():
 * it sets the view, parks the surface under the menubar and paints it,
 * so no caller has to remember the geometry rules. */
void sprach_clock_popup_close(struct sprach_ctx *ctx)
{
    if (ctx->clock_slot >= 0)
        ctx->shm->surfaces[ctx->clock_slot].flags &=
            ~COPLAND_SURF_VISIBLE;
    ctx->clock_open = 0;
    ctx->tray_mode = 0;
    ctx->clock_about = 0;
    ctx->shm->dirty = 1;
}

void sprach_clock_popup_open(struct sprach_ctx *ctx, int tray_mode,
                             int anchor_x)
{
    sprach_dismiss_popups(ctx, POP_KEEP_CLOCK);
    ctx->clock_open = 1;
    ctx->tray_mode = tray_mode;
    ctx->clock_about = 0;      /* the app menu owns "About This PC" */
    ctx->clock_x = anchor_x;
    ctx->clock_y = MENUBAR_H;
    ctx->clock_last_sec = -1;
    sprach_draw_clock_popup(ctx);
    /* Above client windows: the popup is created early, so a window
     * opened later would otherwise be composited over it.  Raise
     * migrates the surface to a new slot and re-points clock_slot
     * (see sprach_raise_surface), so paint again afterwards to keep
     * the pixels in step with the new slot. */
    sprach_raise_surface(ctx, ctx->clock_slot);
    sprach_draw_clock_popup(ctx);
}

/* ==== APP MENU (brand dropdown) =======================================
 * Clicking the bold "M4KK1" brand in the menubar opens a dropdown with
 * four entries.  It is drawn on its own surface below the brand. */

#define APP_MENU_W     160
#define APP_MENU_H     168          /* 6 items * 26 + padding */
#define APP_MENU_ITEM_H 26
#define APP_MENU_ITEMS 6
#define APP_MENU_X     2            /* dropdown x: under the brand text */
static uint32_t app_menu_buf[APP_MENU_W * APP_MENU_H];

static const char *app_menu_items[APP_MENU_ITEMS] = {
    "About This PC",
    "Preferences",
    "Force Quit",
    "Lock Screen",
    "Shut Down",
    "Restart",
};

/* App-menu popup panel (About / Preferences): app-menu-owned
 * replacement for the old clock-popup reuse (System Settings used to
 * fake-activate because the popup surface stayed hidden when opened
 * via the menu).  Own buffer + own open state; one panel at a time,
 * APP_PANEL_MODE decides the content. */
#define APP_PANEL_W  240
#define APP_PANEL_H  180
#define APP_PANEL_ABOUT 0
#define APP_PANEL_PREFS 1
#define APP_PANEL_SHORTCUTS 2
static uint32_t app_panel_buf[APP_PANEL_W * APP_PANEL_H];

int sprach_create_app_menu(struct sprach_ctx *ctx)
{
    if (ctx->menu_slot >= 0)
        return 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (!ctx->shm->surfaces[i].in_use) {
            struct copland_surface *s =
                &ctx->shm->surfaces[i];
            s->x = 6;
            s->y = MENUBAR_H;
            s->w = APP_MENU_W;
            s->h = APP_MENU_H;
            s->color = 0x00E8E8E8;
            s->flags = COPLAND_SURF_CHROME /* hidden at first */;
            s->dmg_w = 0;
            s->buffer_ptr =
                (uint32_t)(uintptr_t)app_menu_buf;
            /* Apple menu material: 10-px radius, 95 % opacity,
             * a short shadow so the panel floats over the window. */
            s->radius = UA_R_MENU;
            s->opacity = UA_OP_MENU;
            s->shadow = 4;
            s->in_use = 1;      /* publish LAST: the compositor
                                 * must never see in_use=1 with
                                 * half-filled geometry */
            ctx->menu_slot = i;
            break;
        }
    }
    /* About/Preferences panel surface: also menu-owned, hidden. */
    if (ctx->panel_slot < 0) {
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
            if (!ctx->shm->surfaces[i].in_use) {
                struct copland_surface *s =
                    &ctx->shm->surfaces[i];
                s->x = (SCREEN_W - APP_PANEL_W) / 2;
                s->y = 180;
                s->w = APP_PANEL_W;
                s->h = APP_PANEL_H;
                s->color = 0x00E8E8E8;
                s->flags = COPLAND_SURF_CHROME /* hidden at first */;
                s->dmg_w = 0;
                s->buffer_ptr =
                    (uint32_t)(uintptr_t)app_panel_buf;
                s->radius = UA_R_POPUP;
                s->opacity = UA_OP_POPUP;
                s->shadow = 8;
                s->in_use = 1;
                ctx->panel_slot = i;
                break;
            }
        }
    }
    /* Menubar dropdown surface: hidden until a menu opens. */
    if (ctx->mbmenu_slot < 0) {
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
            if (!ctx->shm->surfaces[i].in_use) {
                struct copland_surface *s =
                    &ctx->shm->surfaces[i];
                s->x = 0;
                s->y = MENUBAR_H;
                s->w = MBMENU_W;
                s->h = MBMENU_PAD * 2 + MBMENU_ITEM_H * MBMENU_MAX_ITEMS;
                s->color = 0x00F4F4F4;
                s->flags = COPLAND_SURF_CHROME /* hidden until opened */;
                s->dmg_w = 0;
                s->buffer_ptr =
                    (uint32_t)(uintptr_t)mbmenu_buf;
                s->radius = UA_R_MENU;
                s->opacity = UA_OP_MENU;
                s->shadow = 4;
                s->in_use = 1;
                ctx->mbmenu_slot = i;
                break;
            }
        }
    }
    if (ctx->menu_slot < 0 || ctx->panel_slot < 0 ||
        ctx->mbmenu_slot < 0)
        return -1;
    return 0;
}

/* Draw the About / Preferences panel (content by ctx->panel_mode). */
static void sprach_draw_app_panel(struct sprach_ctx *ctx)
{
    if (ctx->panel_slot < 0 || !ctx->panel_open)
        return;

    sp_fill(app_panel_buf, APP_PANEL_W * APP_PANEL_H, 0x00E8E8E8);
    sp_frame(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 0, 0,
             APP_PANEL_W, APP_PANEL_H, SPRACH_COL_BORDER);

    if (ctx->panel_mode == APP_PANEL_ABOUT) {
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 8,
                    "About This PC", SPRACH_COL_MENUBAR_FG);
        sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 8, 24,
                APP_PANEL_W - 16, 1, SPRACH_COL_BORDER);

        struct utsname uts;
        int have_uts = (musr_sc_uname(&uts) == 0);
        char ln[48];
        int k = 0;
        const char *p = "OS:      ";
        while (*p && k < 46) ln[k++] = *p++;
        if (have_uts) {
            for (int i = 0; uts.sysname[i] && k < 46; i++)
                ln[k++] = uts.sysname[i];
            ln[k++] = ' ';
            for (int i = 0; uts.release[i] && k < 46; i++)
                ln[k++] = uts.release[i];
        } else {
            const char *fb = "M4KK1 4P1";
            while (*fb && k < 46) ln[k++] = *fb++;
        }
        ln[k] = '\0';
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 34,
                    ln, SPRACH_COL_MENUBAR_FG);

        k = 0;
        p = "Kernel:  ";
        while (*p && k < 46) ln[k++] = *p++;
        if (have_uts) {
            for (int i = 0; uts.version[i] && k < 46; i++)
                ln[k++] = uts.version[i];
        } else {
            const char *fb = "M4K i386 monolithic";
            while (*fb && k < 46) ln[k++] = *fb++;
        }
        ln[k] = '\0';
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 48,
                    ln, SPRACH_COL_MENUBAR_FG);

        /* Memory: used of total, in MB.  The old line printed raw
         * kilobytes as "total/used", which is unreadable, backwards
         * from every other memory readout in the system, and wrong
         * whenever free_ram is the only trustworthy field. */
        struct sysinfo si;
        if (musr_sc_sysinfo(&si) == 0 && si.total_ram) {
            uint32_t tot_mb = si.total_ram / (1024u * 1024u);
            uint32_t used_mb =
                (si.total_ram - si.free_ram) / (1024u * 1024u);

            k = 0;
            p = "Memory:  ";
            while (*p && k < 40) ln[k++] = *p++;
            k = pop_dec(ln, k, 40, used_mb);
            p = " MB of ";
            while (*p && k < 40) ln[k++] = *p++;
            k = pop_dec(ln, k, 40, tot_mb);
            p = " MB";
            while (*p && k < 40) ln[k++] = *p++;
            ln[k] = '\0';
            sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 62,
                        ln, SPRACH_COL_MENUBAR_FG);
        }

        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 76,
                    "CPU:     x86 i386", SPRACH_COL_MENUBAR_FG);

        {
            uint32_t secs = (uint32_t)musr_sc_uptime();

            k = 0;
            p = "Uptime:  ";
            while (*p && k < 40) ln[k++] = *p++;
            k = pop_dec(ln, k, 40, secs / 3600);
            ln[k++] = 'h';
            ln[k++] = ' ';
            k = pop_dec(ln, k, 40, (secs / 60) % 60);
            ln[k++] = 'm';
            ln[k] = '\0';
            sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 90,
                        ln, SPRACH_COL_MENUBAR_FG);
        }

        sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 8, 108,
                APP_PANEL_W - 16, 1, SPRACH_COL_BORDER);
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 118,
                    "M4KK1 4P1 Desktop", SPRACH_COL_MENUBAR_DIM);
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 130,
                    "Sprach WM / Copland", SPRACH_COL_MENUBAR_DIM);
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 164,
                    "click outside to close", SPRACH_COL_MENUBAR_DIM);
    } else if (ctx->panel_mode == APP_PANEL_SHORTCUTS) {
        /* Help > Shortcuts: the WM owns the chord table, so it is the
         * only component that can document it truthfully.  Before this
         * the shortcuts existed only in the serial log. */
        static const char *sc_keys[7] = {
            "Alt+Tab", "Super+D", "Super+E", "Ctrl+Alt+T",
            "Alt+Shift+1-4", "Esc", "Double-click"
        };
        static const char *sc_desc[7] = {
            "switch window", "show desktop", "file manager",
            "new terminal", "switch desktop", "close menu",
            "titlebar = zoom"
        };
        int r;

        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 8,
                    "Keyboard Shortcuts", SPRACH_COL_MENUBAR_FG);
        sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 8, 24,
                APP_PANEL_W - 16, 1, SPRACH_COL_BORDER);
        for (r = 0; r < 7; r++) {
            sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10,
                        32 + r * 16, sc_keys[r], SPRACH_COL_MENUBAR_FG);
            sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 118,
                        32 + r * 16, sc_desc[r], SPRACH_COL_MENUBAR_DIM);
        }
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 164,
                    "click outside to close", SPRACH_COL_MENUBAR_DIM);
    } else {
        /* Preferences: real actionable rows.  Row 0 theme picker
         * (6 swatches), row 1 volume +/-, row 2 bluetooth toggle. */
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 8,
                    "Preferences", SPRACH_COL_MENUBAR_FG);
        sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 8, 24,
                APP_PANEL_W - 16, 1, SPRACH_COL_BORDER);

        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 34,
                    "Theme:", SPRACH_COL_MENUBAR_FG);
        static const uint32_t pref_swatches[6] = {
            0x00306090u, 0x00308040u, 0x00804030u,
            0x00505070u, 0x00705850u, 0x00405060u,
        };
        int cur = gui_wallpaper_get_theme();
        for (int t = 0; t < 6; t++) {
            int sx = 70 + t * 26;
            /* Selected swatch: a 2 px ring, not a filled plate behind
             * it.  The plate was painted first, so the swatch covered
             * its middle and only a fat border showed through, which
             * read as "this swatch is turquoise". */
            if (t == cur)
                sp_frame(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                         sx - 3, 29, 24, 20, SPRACH_COL_ACCENT);
            sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, sx, 32,
                    18, 14, pref_swatches[t]);
            sp_frame(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                     sx, 32, 18, 14, 0x00808088);
        }

        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 64,
                    "Volume:", SPRACH_COL_MENUBAR_FG);
        /* Buttons are light chips with a dark glyph.  Drawn as solid
         * SPRACH_COL_BORDER slabs the "-" and "+" used the same colour
         * as the fill and vanished. */
        sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 70, 62, 18, 14,
                0x00F0F0F0);
        sp_frame(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 70, 62, 18, 14,
                 0x00808088);
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 75, 66, "-",
                    0x00202020);
        sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 92, 62, 18, 14,
                0x00F0F0F0);
        sp_frame(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 92, 62, 18, 14,
                 0x00808088);
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 97, 66, "+",
                    0x00202020);
        {
            char vb[5];

            /* No leading zero: the old formatter always printed three
             * digits, so 70 % showed as "070%". */
            if (ctx->vol_level >= 100) {
                vb[0] = '1';
                vb[1] = '0';
                vb[2] = '0';
                vb[3] = '%';
                vb[4] = '\0';
            } else if (ctx->vol_level >= 10) {
                vb[0] = (char)('0' + ctx->vol_level / 10);
                vb[1] = (char)('0' + ctx->vol_level % 10);
                vb[2] = '%';
                vb[3] = '\0';
            } else {
                vb[0] = (char)('0' + ctx->vol_level);
                vb[1] = '%';
                vb[2] = '\0';
            }
            sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 120, 66,
                        vb, SPRACH_COL_MENUBAR_FG);
        }

        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 96,
                    "Bluetooth:", SPRACH_COL_MENUBAR_FG);
        sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 78, 94, 30, 14,
                ctx->bt_on ? SPRACH_COL_ACCENT : SPRACH_COL_BORDER);
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 84, 98,
                    ctx->bt_on ? "ON" : "OFF",
                    ctx->bt_on ? 0x00101010 : SPRACH_COL_MENUBAR_FG);

        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 164,
                    "click outside to close", SPRACH_COL_MENUBAR_DIM);
    }

    /* Own the geometry here, like the clock popup does: a raise can
     * swap this surface with another one, and the paint must always
     * end with the panel mapped at its canonical rectangle. */
    {
        struct copland_surface *sf = &ctx->shm->surfaces[ctx->panel_slot];

        sf->x = (SCREEN_W - APP_PANEL_W) / 2;
        sf->y = MENUBAR_H + 40;
        sf->w = APP_PANEL_W;
        sf->h = APP_PANEL_H;
        sf->flags |= COPLAND_SURF_VISIBLE;
    }
    ctx->shm->dirty = 1;
}

/* Open/close the About/Preferences panel.  First open lazily creates
 * the popup surface (after Copland has fully booted); ser banner lines
 * are emitted for probe verification. */
static void sprach_app_panel_toggle(struct sprach_ctx *ctx, int open,
                                    int mode)
{
    if (open && ctx->panel_slot < 0) {
        int before = 0;
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
            if (ctx->shm->surfaces[i].in_use)
                before++;
        if (copland_cmd_push(ctx->shm, COPLAND_CMD_CREATE_SURFACE,
                             (SCREEN_W - APP_PANEL_W) / 2,
                             MENUBAR_H + 40, APP_PANEL_W, APP_PANEL_H,
                             (int32_t)0x00E8E8E8,
                             COPLAND_SURF_CHROME) != 0)
            return;
        if (sprach_wait_slot(ctx, before) != 0)
            return;
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
            if (ctx->shm->surfaces[i].in_use &&
                !ctx->shm->surfaces[i].buffer_ptr) {
                ctx->panel_slot = i;
                ctx->shm->surfaces[i].buffer_ptr =
                    (uint32_t)(uintptr_t)app_panel_buf;
                break;
            }
        }
        if (ctx->panel_slot < 0)
            return;
    }
    if (ctx->panel_slot < 0)
        return;
    if (open) {
        sprach_dismiss_popups(ctx, POP_KEEP_PANEL);
        ctx->panel_mode = mode;
        ctx->panel_open = 1;
        ctx->shm->surfaces[ctx->panel_slot].flags |=
            COPLAND_SURF_VISIBLE;
        sprach_raise_surface(ctx, ctx->panel_slot);
        sprach_draw_app_panel(ctx);
        ser_puts(mode == APP_PANEL_PREFS
                     ? "[SPRACH] preferences panel open\n"
                     : "[SPRACH] about panel open\n");
    } else {
        ctx->panel_open = 0;
        ctx->shm->surfaces[ctx->panel_slot].flags &=
            ~COPLAND_SURF_VISIBLE;
        ser_puts("[SPRACH] app panel closed\n");
        ctx->shm->dirty = 1;
    }
}

/* Handle a click inside the open Preferences panel (panel-local
 * coordinates).  Returns 1 if the click hit a control. */
static int sprach_prefs_click(struct sprach_ctx *ctx, int lx, int ly)
{
    /* Theme swatches: y 30..48, 6 boxes of 26 px from x 68. */
    if (ly >= 30 && ly < 48 && lx >= 68 && lx < 68 + 6 * 26) {
        int t = (lx - 68) / 26;
        if (t >= 0 && t < 6 && t != gui_wallpaper_get_theme()) {
            gui_wallpaper_set_theme(t);
            sprach_cfg_save(ctx);
            ctx->shm->dirty = 1;
            sprach_desktop_paint(ctx);
            sprach_draw_app_panel(ctx);
            ser_puts("[SPRACH] prefs: wallpaper theme -> ");
            print_u32((uint32_t)t);
            ser_puts("\n");
        }
        return 1;
    }
    /* Volume -/+ buttons: y 62..76 (see the paint code — the hit boxes
     * must follow the chips, not the old 180/200 pair). */
    if (ly >= 62 && ly < 76) {
        if (lx >= 70 && lx < 88) {
            ctx->vol_level -= 10;
            if (ctx->vol_level < 0)
                ctx->vol_level = 0;
        } else if (lx >= 92 && lx < 110) {
            ctx->vol_level += 10;
            if (ctx->vol_level > 100)
                ctx->vol_level = 100;
        } else {
            return 0;
        }
        sprach_cfg_save(ctx);
        sprach_draw_app_panel(ctx);
        ser_puts("[SPRACH] prefs: volume -> ");
        print_u32((uint32_t)ctx->vol_level);
        ser_puts("\n");
        return 1;
    }
    /* Bluetooth toggle box: y 92..110. */
    if (ly >= 92 && ly < 110 && lx >= 76 && lx < 110) {
        ctx->bt_on = !ctx->bt_on;
        sprach_cfg_save(ctx);
        sprach_draw_app_panel(ctx);
        ser_puts(ctx->bt_on
            ? "[SPRACH] prefs: bluetooth ON\n"
            : "[SPRACH] prefs: bluetooth OFF\n");
        return 1;
    }
    return 0;
}

/* Draw the app-menu dropdown. */
void sprach_draw_app_menu(struct sprach_ctx *ctx)
{
    if (ctx->menu_slot < 0 || !ctx->menu_open)
        return;
    sp_fill(app_menu_buf, APP_MENU_W * APP_MENU_H, UA_MAT_MENU);
    for (int i = 0; i < APP_MENU_ITEMS; i++) {
        int iy = 4 + i * APP_MENU_ITEM_H;
        int sel = (ctx->mouse_x >= 6 && ctx->mouse_x < 6 + APP_MENU_W &&
                   ctx->mouse_y >= MENUBAR_H + iy &&
                   ctx->mouse_y < MENUBAR_H + iy + APP_MENU_ITEM_H - 4);
        if (sel)
            ua_fill_round(app_menu_buf, APP_MENU_W, APP_MENU_H, 4, iy - 2,
                          APP_MENU_W - 8, APP_MENU_ITEM_H - 4,
                          UA_R_CONTROL, UA_BLUE);
        sp_draw_str(app_menu_buf, APP_MENU_W, APP_MENU_H, 12, iy + 5,
                    app_menu_items[i],
                    sel ? UA_LABEL_ON_BLUE : UA_LABEL);
        /* Separator under Force Quit (grouping break, Mac style). */
        if (i == 2)
            ua_hline(app_menu_buf, APP_MENU_W, APP_MENU_H, 8,
                     iy + APP_MENU_ITEM_H - 2, APP_MENU_W - 16, UA_SEP);
    }
    ctx->shm->dirty = 1;
}

/* Force Quit: list every open window on the serial log and destroy it
 * via each surface class's proper teardown path:
 *   - Sprach demo windows (wins[]): surface down + table entry freed;
 *   - terminal: surface down + SIGKILL its pid (if known);
 *   - standalone GUI clients + FM (guiapp.h model): clear VISIBLE so
 *     the client's own main loop sees the close and exits (the
 *     surface is then freed by its owner — the protocol has no
 *     WM-kills-client channel for width-identified clients).
 * Chrome surfaces (menubar/taskbar/desktop/dock, our popups) are not
 * windows and are left alone.  The serial log enumerates every window
 * that was open ("FQ-WIN:" lines) — that is the Force Quit list. */
static void sprach_app_menu_force_quit(struct sprach_ctx *ctx)
{
    int n = 0;

    /* Sprach-owned demo windows. */
    for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
        if (ctx->wins[i].slot < 0)
            continue;
        ser_puts("[SPRACH] FQ-WIN: ");
        ser_puts(ctx->wins[i].title_str);
        ser_puts(" (demo window)\n");
        ctx->shm->surfaces[ctx->wins[i].slot].in_use = 0;
        if (ctx->shm->surface_count > 0)
            ctx->shm->surface_count--;
        ctx->wins[i].slot = -1;
        n++;
    }

    /* Terminal window + its process. */
    if (ctx->term_slot >= 0) {
        ser_puts("[SPRACH] FQ-WIN: terminal\n");
        ctx->shm->surfaces[ctx->term_slot].in_use = 0;
        if (ctx->shm->surface_count > 0)
            ctx->shm->surface_count--;
        if (ctx->term_pid > 0)
            m4k_kill(ctx->term_pid, 2 /* SIGKILL */);
        ctx->term_slot = -1;
        ctx->term_buf = 0;
        ctx->term_pid = -1;
        ctx->term_hidden = 0;
        ctx->term_maximized = 0;
        n++;
    }

    /* The Super+E file manager is its own process, and the loop below
     * only hides its surface.  Left alone it keeps running with no
     * window and fm_pid stays armed, so the next Super+E is answered
     * by "already running" for a window the user cannot see. */
    if (ctx->fm_pid > 0) {
        ser_puts("[SPRACH] FQ-WIN: /bin/fm (pid ");
        print_u32((uint32_t)ctx->fm_pid);
        ser_puts(")\n");
        m4k_kill(ctx->fm_pid, 2 /* SIGKILL */);
        ctx->fm_pid = -1;
        n++;
    }

    /* Standalone GUI clients (guiapp.h) and the file manager:
     * hide their surface; the client exits on its own. */
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (!ctx->shm->surfaces[i].in_use)
            continue;
        if (i == ctx->taskbar_slot || i == ctx->menubar_slot ||
            i == desk_slot || i == ctx->clock_slot ||
            i == ctx->menu_slot || i == ctx->lp_slot ||
            i == ctx->panel_slot)
            continue;
        if (ctx->term_slot == i)
            continue;
        int ours = 0;
        for (int j = 0; j < SPRACH_WINDOW_COUNT; j++)
            if (ctx->wins[j].slot == i)
                ours = 1;
        if (ours)
            continue;
        if (ctx->shm->surfaces[i].w < 50 || ctx->shm->surfaces[i].h < 50)
            continue;   /* transient half-created surface */
        ser_puts("[SPRACH] FQ-WIN: app window ");
        print_u32((uint32_t)ctx->shm->surfaces[i].w);
        ser_puts("x");
        print_u32((uint32_t)ctx->shm->surfaces[i].h);
        ser_puts("\n");
        ctx->shm->surfaces[i].flags &= ~COPLAND_SURF_VISIBLE;
        n++;
    }

    ser_puts("[SPRACH] force quit: closed ");
    print_u32((uint32_t)n);
    ser_puts(" window(s)\n");

    /* Nothing owns the keyboard now.  The focused client was only
     * hidden, so the evaporation check in sprach_poll_new_clients
     * (which watches in_use) never fires for it, and keystrokes
     * would keep going to a window that is no longer on screen. */
    focus_fg_slot = -1;

    ctx->active = -1;
    ctx->last_tbar_active = -999;
    ctx->shm->dirty = 1;
}

/* Execute the clicked app-menu item (mi = 0..APP_MENU_ITEMS-1). */
static void sprach_app_menu_activate(struct sprach_ctx *ctx, int mi)
{
    ser_puts("[SPRACH] app menu: ");
    ser_puts(app_menu_items[mi]);
    ser_puts("\n");
    switch (mi) {
    case 0:   /* About This PC → app-menu-owned info panel */
        sprach_app_panel_toggle(ctx, 1, APP_PANEL_ABOUT);
        break;
    case 1:   /* Preferences → actionable settings panel */
        sprach_app_panel_toggle(ctx, 1, APP_PANEL_PREFS);
        break;
    case 2:   /* Force Quit → close every open window */
        sprach_app_menu_force_quit(ctx);
        break;
    case 3:   /* Lock Screen → end the session, MDM regains the screen */
        ser_puts("[SPRACH] locking screen...\n");
        ctx->shm->shutdown = 1;
        break;
    case 4:   /* Shut Down → reboot syscall (magic-gated 0x6D).
         * QEMU std i386 has no ACPI poweroff; the triple-fault warm
         * reset in the kernel's reboot handler is the only machine
         * restart this hardware offers. */
        ser_puts("[SPRACH] shutting down (reboot syscall)...\n");
        ctx->shm->shutdown = 1;
        ctx->shm->reboot = 1;
        break;
    case 5:   /* Restart → same reboot path, distinct log line */
        ser_puts("[SPRACH] restarting (reboot syscall)...\n");
        ctx->shm->shutdown = 1;
        ctx->shm->reboot = 1;
        break;
    }
    /* Dropdown discipline: activating any item closes the menu (a
     * click meant for the popup panel / desktop must never fall
     * through onto a still-open menu item). */
    sprach_app_menu_toggle(ctx, 0);
    ctx->shm->dirty = 1;
}

/* ==== LAUNCHPAD ======================================================
 * A full-work-area overlay with a 4-column grid of installed apps.
 * The app list is SCANNED at open time from /bin (= /usr/bin symlink)
 * and /usr/bin: every regular executable except the WM/server-internal
 * ELFs (spawning those again would kill or duplicate the session).
 * Clicking an icon forks+spawns the app; clicking the background or
 * pressing Esc closes the overlay. */

#define LP_W  SCREEN_W
#define LP_H  (SCREEN_H - MENUBAR_H - TASKBAR_H)
/* Launchpad grid: 5 columns of 150x78 cells from y=60.  The grid does
 * not scroll, so only the cells that fit above the bottom of the
 * overlay are reachable.  LP_MAX_CELLS bounds every loop that walks the
 * grid: without it a cell past the last row blitted its 32x32 icon past
 * the end of lp_buf into the following .bss objects, which is what made
 * the launchpad raise die with EIP inside lp_buf. */
#define LP_COLS      5
#define LP_CELL_W    150
#define LP_CELL_H    78
#define LP_GRID_X    ((LP_W - LP_COLS * LP_CELL_W) / 2)
#define LP_GRID_Y    60
#define LP_MAX_CELLS (LP_COLS * ((LP_H - LP_GRID_Y) / LP_CELL_H))
static uint32_t lp_buf[LP_W * LP_H];

#define LP_MAX_APPS 40
struct lp_app {
    char name[16];      /* basename shown under the icon */
    char path[40];      /* /bin/<name> used for spawn */
    uint32_t icon;      /* icon kind (LP_ICON_*) */
};
static struct lp_app lp_apps[LP_MAX_APPS];
static int lp_app_count = 0;

/* Search filter state: lp_query is the typed substring filter,
 * lp_visible[] maps on-screen cell i -> lp_apps index (rebuilt by
 * lp_rebuild_visible on every query edit).  lp_sel is the keyboard
 * selection index into the VISIBLE list (-1 = none). */
#define LP_QUERY_MAX 15
static char lp_query[LP_QUERY_MAX + 1];
static int lp_query_len = 0;
static int lp_visible[LP_MAX_APPS];
static int lp_vis_count = 0;
static int lp_sel = -1;

/* Search box geometry (launchpad-local coords, below the title). */
#define LP_SRCH_W  220
#define LP_SRCH_H  22
#define LP_SRCH_X  ((LP_W - LP_SRCH_W) / 2)
#define LP_SRCH_Y  36

/* WM/server-internal ELFs that must never be launched from Launchpad:
 * they already own the compositor/WM/session. */
static const char *lp_hidden_apps[] = {
    "copland", "sprach", "sprach_stack", "sprach_scroll", "sprach_tiling",
    "login", "mdm", "mdm_mini", "init", "reset-passwd", "fsck",
    /* Internal shells and verification binaries.  These live in /bin
     * for the test harness; leaving them in the launch surface put
     * "m4sht", "heaptest" and "cptest" on a user's desktop, which
     * reads as a debug image rather than a finished system. */
    "m4sh", "m4sht", "m4shg", "heaptest", "cptest",
    "flip_test", "gfx_test", "scrstress", "cptest2",
    "rain", "beep", "spawn", "sead", "quell", "at", "batch",
    "userlog", "uikit_demo", "pcc", "cc",
};

#define LP_ICON_TERMINAL 0
#define LP_ICON_WINDOW   1
#define LP_ICON_GEAR     2
#define LP_ICON_FILE     3
#define LP_ICON_FOLDER   4
#define LP_ICON_CAL      5
#define LP_ICON_CALC     6
#define LP_ICON_DISK     7
#define LP_ICON_MEDIA    8
#define LP_ICON_SYSMON   9

static uint32_t *lp_icon_for(struct lp_app *a)
{
    /* Named PNG assets first: app basename matches an icons_data
     * entry (e.g. "clock", "altr", "logview"). */
    uint32_t *pic = icons_data_find(a->name);
    if (pic)
        return (uint32_t *)pic;
    /* Network tools get the net icon set. */
    if (a->name[0] == 'p' && a->name[1] == 'i' && a->name[2] == 'n'
        && a->name[3] == 'g')
        return (uint32_t *)icons_data_find("net_056");
    if (a->name[0] == 'w' && a->name[1] == 'g' && a->name[2] == 'e'
        && a->name[3] == 't')
        return (uint32_t *)icons_data_find("net_057");
    if (a->name[0] == 'i' && a->name[1] == 'f')
        return (uint32_t *)icons_data_find("net_058");
    switch (a->icon) {
    case LP_ICON_TERMINAL: return icon_terminal;
    case LP_ICON_GEAR:     return icon_gear;
    case LP_ICON_FILE:     return icon_file;
    case LP_ICON_FOLDER:   return icon_folder;
    case LP_ICON_CAL:      return icon_cal;
    case LP_ICON_CALC:     return icon_calc;
    case LP_ICON_DISK:     return icon_disk;
    case LP_ICON_MEDIA:    return icon_media;
    case LP_ICON_SYSMON:   return icon_sysmon;
    default:               return icon_window;
    }
}

static int lp_name_hidden(const char *n)
{
    for (unsigned i = 0;
         i < sizeof(lp_hidden_apps) / sizeof(lp_hidden_apps[0]); i++) {
        const char *h = lp_hidden_apps[i];
        int j = 0;
        while (n[j] && h[j] && n[j] == h[j])
            j++;
        if (!n[j] && !h[j])
            return 1;
    }
    return 0;
}

/* Pick an icon kind from the app basename. */
static uint32_t lp_icon_kind(const char *n)
{
    if (n[0] == 't' && n[1] == 'e' && n[2] == 'r' && n[3] == 'm' &&
        n[4] == '\0')
        return LP_ICON_TERMINAL;
    if (n[0] == 'm' && n[1] == '4' && n[2] == 's' && n[3] == 'h')
        return LP_ICON_TERMINAL;
    if (n[0] == 'f' && n[1] == 'm' && n[2] == '\0')
        return LP_ICON_FOLDER;
    /* "cal" must be matched exactly, otherwise it would also swallow
     * "calc" (which is 4 characters and has its own silhouette). */
    if (n[0] == 'c' && n[1] == 'a' && n[2] == 'l' && n[3] == '\0')
        return LP_ICON_CAL;
    if (n[0] == 'c' && n[1] == 'a' && n[2] == 'l' && n[3] == 'c' &&
        n[4] == '\0')
        return LP_ICON_CALC;
    if (n[0] == 'd' && n[1] == 'i' && n[2] == 's' && n[3] == 'k' &&
        n[4] == '\0')
        return LP_ICON_DISK;
    if (n[0] == 'm' && n[1] == 'p' && n[2] == 'l' && n[3] == '4')
        return LP_ICON_MEDIA;
    if (n[0] == 's' && n[1] == 'y' && n[2] == 's' && n[3] == 'm')
        return LP_ICON_SYSMON;
    if (n[0] == 'p' && n[1] == 'a' && n[2] == 's' && n[3] == 's' &&
        n[4] == 'w' && n[5] == 'd')
        return LP_ICON_GEAR;
    if (n[0] == 'p' && n[1] == 'r' && n[2] == 'e' && n[3] == 'f')
        return LP_ICON_GEAR;
    if (n[0] == 'u' && n[1] == 's' && n[2] == 'e' && n[3] == 'r')
        return LP_ICON_GEAR;
    if (n[0] == 'p' && n[1] == 'a' && n[2] == 's' && n[3] == 's')
        return LP_ICON_GEAR;
    return LP_ICON_FILE;
}

/* Scan /bin and /usr/bin (dedup — /bin is a symlink to /usr/bin).
 * '.'-prefixed entries are skipped per spec. */
static int lp_app_prio(const struct lp_app *a);
static int lp_app_before(const struct lp_app *a,
                         const struct lp_app *b);

static void lp_scan(void)
{
    static const char *dirs[] = { "/bin", "/usr/bin" };
    lp_app_count = 0;
    for (int d = 0; d < 2 && lp_app_count < LP_MAX_APPS; d++) {
        int fd = musr_sc_open((char *)dirs[d], O_RDONLY);
        if (fd < 0)
            continue;
        struct dirent dbuf[48];
        int n = musr_sc_getdents(fd, dbuf, 48);
        musr_sc_close(fd);
        if (n <= 0)
            continue;
        if (n > 48)
            n = 48;
        for (int i = 0; i < n && lp_app_count < LP_MAX_APPS; i++) {
            const char *nm = dbuf[i].name;
            if (nm[0] == '.' || dbuf[i].type == 2 /* dir */)
                continue;
            if (lp_name_hidden(nm))
                continue;
            /* dedup against earlier entries */
            int dup = 0;
            for (int k = 0; k < lp_app_count; k++) {
                const char *a = lp_apps[k].name, *b = nm;
                while (*a && *b && *a == *b) { a++; b++; }
                if (!*a && !*b) { dup = 1; break; }
            }
            if (dup)
                continue;
            /* copy name (clamped) */
            int j = 0;
            while (nm[j] && j < 15) {
                lp_apps[lp_app_count].name[j] = nm[j];
                j++;
            }
            lp_apps[lp_app_count].name[j] = '\0';
            /* path: /bin/<name> */
            lp_apps[lp_app_count].path[0] = '/';
            lp_apps[lp_app_count].path[1] = 'b';
            lp_apps[lp_app_count].path[2] = 'i';
            lp_apps[lp_app_count].path[3] = 'n';
            lp_apps[lp_app_count].path[4] = '/';
            int p = 5;
            for (int q = 0; nm[q] && p < 39; q++, p++)
                lp_apps[lp_app_count].path[p] = nm[q];
            lp_apps[lp_app_count].path[p] = '\0';
            lp_apps[lp_app_count].icon = lp_icon_kind(nm);
            lp_app_count++;
        }
    }
    /* Sort: user-facing apps first (fm = file manager, terminal,
     * m4sh), then alphabetical.  The raw getdents order put altr
     * (a CLI helper) at desktop cell 0, so double-clicking the first
     * desktop icon launched the wrong app entirely. */
    for (int a = 1; a < lp_app_count; a++) {
        struct lp_app tmp = lp_apps[a];
        int b = a - 1;
        while (b >= 0 && lp_app_before(&tmp, &lp_apps[b])) {
            lp_apps[b + 1] = lp_apps[b];
            b--;
        }
        lp_apps[b + 1] = tmp;
    }
}

/* Priority for desktop/launchpad ordering (lower = closer to front).
 * 0: fm (file manager — the icon users actually look for)
 * 1: terminal family
 * 2: everything else (alphabetical via stable insertion) */
static int lp_app_prio(const struct lp_app *a)
{
    const char *n = a->name;
    if (n[0] == 'f' && n[1] == 'm' && n[2] == '\0')
        return 0;
    if (n[0] == 't' && n[1] == 'e' && n[2] == 'r' && n[3] == 'm')
        return 1;
    if (n[0] == 'm' && n[1] == '4' && n[2] == 's' && n[3] == 'h')
        return 1;
    return 2;
}

/* Ordering for the desktop grid and Launchpad: priority band first,
 * then alphabetical.  The sort used to compare ONLY the band, so
 * everything in band 2 kept the raw getdents order — the grid
 * reshuffled between boots and the same cell launched a different
 * app each time. */
static int lp_app_before(const struct lp_app *a, const struct lp_app *b)
{
    int pa = lp_app_prio(a), pb = lp_app_prio(b);
    if (pa != pb)
        return pa < pb;
    const char *x = a->name, *y = b->name;
    while (*x && *y && *x == *y) {
        x++;
        y++;
    }
    return (unsigned char)*x < (unsigned char)*y;
}

/* Case-insensitive character compare for the launchpad filter.  The
 * query arrives through the kernel keymap, which already bakes Shift
 * into the character, so "TERM" has to find "terminal" too. */
static int lp_ci_eq(char x, char y)
{
    if (x >= 'A' && x <= 'Z')
        x = (char)(x - 'A' + 'a');
    if (y >= 'A' && y <= 'Z')
        y = (char)(y - 'A' + 'a');
    return x == y;
}

/* Substring match: does app name contain lp_query (case-insensitive)? */
static int lp_matches(const struct lp_app *a)
{
    if (lp_query_len == 0)
        return 1;
    for (int i = 0; a->name[i]; i++) {
        int j = 0;
        while (j < lp_query_len && a->name[i + j] &&
               lp_ci_eq(a->name[i + j], lp_query[j]))
            j++;
        if (j == lp_query_len)
            return 1;
    }
    return 0;
}

/* Rebuild lp_visible[] from lp_apps through lp_query.  Called after
 * lp_scan() and after every query edit. */
static void lp_rebuild_visible(void)
{
    lp_vis_count = 0;
    for (int i = 0; i < lp_app_count && lp_vis_count < LP_MAX_APPS; i++)
        if (lp_matches(&lp_apps[i]))
            lp_visible[lp_vis_count++] = i;
    if (lp_sel >= lp_vis_count)
        lp_sel = lp_vis_count - 1;
    /* A cell past the last row that fits is never drawn, so it must not
     * be keyboard-selectable either. */
    if (lp_sel >= LP_MAX_CELLS)
        lp_sel = LP_MAX_CELLS - 1;
}

/* (grid geometry and LP_MAX_CELLS live next to LP_W/LP_H so the
 * filter and selection code above can bound itself by them) */

int sprach_create_launchpad(struct sprach_ctx *ctx)
{
    if (ctx->lp_slot >= 0)
        return 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (!ctx->shm->surfaces[i].in_use) {
            struct copland_surface *s =
                &ctx->shm->surfaces[i];
            s->x = 0;
            s->y = MENUBAR_H;
            s->w = LP_W;
            s->h = LP_H;
            s->color = 0x00102040;
            s->flags = COPLAND_SURF_CHROME /* hidden at first */;
            s->dmg_w = 0;
            s->buffer_ptr = (uint32_t)(uintptr_t)lp_buf;
            s->radius = UA_R_POPUP + 4;
            s->opacity = 246u;
            s->shadow = 10;
            s->in_use = 1;      /* publish LAST (same reason as
                                 * sprach_create_app_menu) */
            ctx->lp_slot = i;
            return 0;
        }
    }
    return -1;
}

void sprach_draw_launchpad(struct sprach_ctx *ctx)
{
    if (ctx->lp_slot < 0 || !ctx->lp_open)
        return;
    /* translucent-ish dark backdrop */
    for (int i = 0; i < LP_W * LP_H; i++)
        lp_buf[i] = 0x00101418;
    sp_draw_str(lp_buf, LP_W, LP_H, (LP_W - 7 * 9) / 2, 12, "Launchpad",
                0x00FFFFFF);
    /* Search box: rounded-ish frame + query text + blinking-style
     * caret.  Shows the live substring filter. */
    mac_fill_round(lp_buf, LP_W, LP_H, LP_SRCH_X - 2, LP_SRCH_Y - 2,
            LP_SRCH_W + 4, LP_SRCH_H + 4, (LP_SRCH_H + 4) / 2, 0x00787078);
    mac_fill_round(lp_buf, LP_W, LP_H, LP_SRCH_X, LP_SRCH_Y,
            LP_SRCH_W, LP_SRCH_H, LP_SRCH_H / 2, 0x001C1C20);
    mac_fill_round(lp_buf, LP_W, LP_H, LP_SRCH_X + 8, LP_SRCH_Y + 6,
            7, 7, 3, 0x00808088);
    sp_draw_str(lp_buf, LP_W, LP_H, LP_SRCH_X + 22, LP_SRCH_Y + 7,
            lp_query_len ? lp_query : "Search",
            lp_query_len ? 0x00FFFFFF : 0x00808088);
    /* Filter result count (serial-verifiable live filter state). */
    ser_puts("[SPRACH] launchpad: filter '");
    ser_puts(lp_query_len ? lp_query : "");
    ser_puts("' matches ");
    {
        char d[4];
        int p = 0, v = lp_vis_count;
        do { d[p++] = '0' + (char)(v % 10); v /= 10; } while (v > 0);
        while (p > 0)
            ser_putc(d[--p]);
    }
    ser_puts("\n");
    for (int c = 0; c < lp_vis_count && c < LP_MAX_CELLS; c++) {
        int a = lp_visible[c];
        int cx = LP_GRID_X + (c % LP_COLS) * LP_CELL_W;
        int cy = LP_GRID_Y + (c / LP_COLS) * LP_CELL_H;
        int sel = (c == lp_sel) ||
                  (ctx->mouse_x >= cx && ctx->mouse_x < cx + LP_CELL_W &&
                   ctx->mouse_y - MENUBAR_H >= cy &&
                   ctx->mouse_y - MENUBAR_H < cy + LP_CELL_H);
        if (sel)
            mac_fill_round_a(lp_buf, LP_W, LP_H, cx + 6, cy + 4,
                    LP_CELL_W - 12, LP_CELL_H - 8, 12, 0x00FFFFFF, 34);
        /* icon from the shared icons.c set (32x32 ARGB, centered) */
        {
            uint32_t *ic = lp_icon_for(&lp_apps[a]);
            int ix = cx + (LP_CELL_W - 32) / 2;
            int iy = cy + 14;
            for (int yy = 0; yy < 32; yy++)
                for (int xx = 0; xx < 32; xx++) {
                    uint32_t px = ic[yy * 32 + xx];
                    if (!(px >> 24))
                        continue;   /* transparent */
                    int dx = ix + xx;
                    int dy = iy + yy;
                    if (dx < 0 || dx >= LP_W || dy < 0 || dy >= LP_H)
                        continue;   /* keep every write inside lp_buf */
                    lp_buf[dy * LP_W + dx] = px;
                }
        }
        /* name centered under the icon */
        int nl = 0;
        for (const char *p = lp_apps[a].name; *p; p++)
            nl++;
        sp_draw_str(lp_buf, LP_W, LP_H, cx + (LP_CELL_W - nl * 6) / 2,
                    cy + 64, lp_apps[a].name,
                    sel ? 0x00FFFFFF : 0x00C8C8CC);
    }
    if (lp_vis_count == 0) {
        /* Empty grid: say so rather than showing a blank overlay. */
        sp_draw_str(lp_buf, LP_W, LP_H, (LP_W - 24 * 6) / 2, LP_GRID_Y + 40,
                    "No matching applications", 0x00FFFFFF);
    }

    ctx->shm->dirty = 1;
}

/* Launch the app at visible-cell index vc (keyboard path shares
 * this with the mouse path). */
static void lp_activate_index(struct sprach_ctx *ctx, int vc)
{
    if (vc < 0 || vc >= lp_vis_count)
        return;
    int a = lp_visible[vc];
    ser_puts("[SPRACH] launchpad: launching ");
    ser_puts(lp_apps[a].path);
    ser_puts("\n");
    if (lp_apps[a].path[5] == 't' && lp_apps[a].path[6] == 'e' &&
        lp_apps[a].path[7] == 'r' && lp_apps[a].path[8] == 'm' &&
        lp_apps[a].path[9] == '\0') {
        /* /bin/terminal: the WM-owned emulator */
        sprach_spawn_terminal(ctx);
    } else if (lp_apps[a].path[5] == 'm' && lp_apps[a].path[6] == '4' &&
               lp_apps[a].path[7] == 's' && lp_apps[a].path[8] == 'h' &&
               lp_apps[a].path[9] == '\0') {
        /* /bin/m4sh: the console shell would hog the raw
         * console — launch the graphical shell instead */
        int pid = musr_sc_fork();
        if (pid == 0) {
            m4k_spawn("/bin/m4shg", 0);
            m4k_exit(1);
        }
    } else {
        int pid = musr_sc_fork();
        if (pid == 0) {
            m4k_spawn(lp_apps[a].path, 0);
            m4k_exit(1);
        }
    }
    ctx->lp_open = 0;
    if (ctx->lp_slot >= 0)
        ctx->shm->surfaces[ctx->lp_slot].flags &=
            ~COPLAND_SURF_VISIBLE;
    ctx->shm->dirty = 1;
}

/* Launch the app under the launchpad click point. */
static void sprach_launchpad_activate(struct sprach_ctx *ctx)
{
    int lx = ctx->mouse_x;
    int ly = ctx->mouse_y - MENUBAR_H;
    for (int c = 0; c < lp_vis_count; c++) {
        int cx = LP_GRID_X + (c % LP_COLS) * LP_CELL_W;
        int cy = LP_GRID_Y + (c / LP_COLS) * LP_CELL_H;
        if (lx >= cx && lx < cx + LP_CELL_W &&
            ly >= cy && ly < cy + LP_CELL_H) {
            lp_activate_index(ctx, c);
            return;
        }
    }
    /* background click closes the launchpad */
    ctx->lp_open = 0;
    if (ctx->lp_slot >= 0)
        ctx->shm->surfaces[ctx->lp_slot].flags &= ~COPLAND_SURF_VISIBLE;
    ctx->shm->dirty = 1;
}

/* ==== DESKTOP ICONS ===================================================
 * A single surface covering the work area, painted with the active
 * wallpaper theme gradient as its background (the legacy compositor
 * has no per-pixel alpha, so the icon layer "pretends" to be part of
 * the wallpaper).  Icons are laid out in a grid on the left; a click
 * on an icon spawns the app, exactly like Launchpad entries.  The
 * layer always stays at the BOTTOM of the z-order (excluded from
 * raise swaps). */

#define DESK_ICON_MAX   12
#define DESK_ICON_COLS  3
#define DESK_CELL_W     76
#define DESK_CELL_H     76
#define DESK_GRID_X     16
#define DESK_GRID_Y     (MENUBAR_H + 16)
static uint32_t desk_buf[SCREEN_W * WORK_AREA_H];
static int desk_slot = -1;
static int desk_count = 0;
/* Reuse the launchpad app table: desk icons are simply the first
 * DESK_ICON_MAX launchable apps. */

static void sprach_desktop_paint(struct sprach_ctx *ctx)
{
    if (desk_slot < 0)
        return;
    /* Background: the wallpaper gradient, sampled from the SAME table
     * the chrome uses for its materials (sp_wall_at), so the menubar
     * and dock glass always agrees with what is behind them. */
    for (int y = 0; y < WORK_AREA_H; y++) {
        uint32_t c = sp_wall_at(WORK_AREA_Y + y);
        uint32_t *row = &desk_buf[y * SCREEN_W];
        for (int x = 0; x < SCREEN_W; x++)
            row[x] = c;
    }

    /* Icon grid */
    for (int a = 0; a < desk_count && a < DESK_ICON_MAX; a++) {
        int cx = DESK_GRID_X + (a % DESK_ICON_COLS) * DESK_CELL_W;
        int cy = DESK_GRID_Y - MENUBAR_H + (a / DESK_ICON_COLS) * DESK_CELL_H;
        if (cy + DESK_CELL_H > WORK_AREA_H)
            break;
        int sel = (ctx->mouse_x >= cx && ctx->mouse_x < cx + DESK_CELL_W &&
                   ctx->mouse_y >= cy + MENUBAR_H &&
                   ctx->mouse_y < cy + MENUBAR_H + DESK_CELL_H);
        if (sel)
            ua_fill_round_a(desk_buf, SCREEN_W, WORK_AREA_H, cx + 4, cy + 4,
                            DESK_CELL_W - 8, DESK_CELL_H - 8, UA_R_CARD,
                            UA_BLUE, 70);
        uint32_t *ic = lp_icon_for(&lp_apps[a]);
        int ix = cx + (DESK_CELL_W - 32) / 2;
        int iy = cy + 6;
#ifdef USE_ZIG_DRAW
        zsp_icon_blit32(desk_buf, SCREEN_W, ix, iy, ic);
#else
        for (int yy = 0; yy < 32; yy++)
            for (int xx = 0; xx < 32; xx++) {
                uint32_t px = ic[yy * 32 + xx];
                if (!(px >> 24))
                    continue;
                desk_buf[(iy + yy) * SCREEN_W + ix + xx] = px;
            }
#endif
        int nl = 0;
        for (const char *p = lp_apps[a].name; *p; p++)
            nl++;
        /* Label: a 1-px dark offset under the glyphs.  Icon captions
         * sit on arbitrary wallpaper values, and that one pixel is the
         * difference between "legible" and "hoping". */
        sp_draw_str(desk_buf, SCREEN_W, WORK_AREA_H,
                    cx + (DESK_CELL_W - nl * 6) / 2 + 1, cy + 45,
                    lp_apps[a].name, 0x00101418);
        sp_draw_str(desk_buf, SCREEN_W, WORK_AREA_H,
                    cx + (DESK_CELL_W - nl * 6) / 2, cy + 44,
                    lp_apps[a].name,
                    sel ? 0x00FFFFFF : 0x00EDEDF2);
    }
    ctx->shm->surfaces[desk_slot].dmg_x = 0;
    ctx->shm->surfaces[desk_slot].dmg_y = WORK_AREA_Y;
    ctx->shm->surfaces[desk_slot].dmg_w = SCREEN_W;
    ctx->shm->surfaces[desk_slot].dmg_h = WORK_AREA_H;
    ctx->shm->dirty = 1;
    /* Context-menu overlay paints LAST so it floats above icons. */
    sprach_draw_rmenu(ctx);
}

static int sprach_desktop_create(struct sprach_ctx *ctx)
{
    if (desk_slot >= 0)
        return 0;
    lp_scan();
    desk_count = lp_app_count;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (!ctx->shm->surfaces[i].in_use) {
            struct copland_surface *s = &ctx->shm->surfaces[i];
            s->x = 0;
            s->y = WORK_AREA_Y;
            s->w = SCREEN_W;
            s->h = WORK_AREA_H;
            s->color = 0x00000044;
            s->flags = COPLAND_SURF_VISIBLE | COPLAND_SURF_CHROME;
            s->dmg_w = 0;
            s->buffer_ptr = (uint32_t)(uintptr_t)desk_buf;
            s->in_use = 1;
            desk_slot = i;
            sprach_desktop_paint(ctx);
            return 0;
        }
    }
    return -1;
}

/* ── Motion interpolation (open/close window glide) ──
 *
 * One animated window at a time, driven by the main-loop tick
 * (sprach_anim_tick, ~5 ms cadence).  Minimize glides the surface to
 * its dock icon and hides it on the final frame -- the MODEL is
 * already hidden (hit-tests use w->hidden / term_hidden), so the
 * gliding window is inert.  Restore glides it back out.  Drag and
 * resize tracking write surface positions directly, so anim_tick
 * yields the moment the user grabs the animated window.
 *
 * Move-only by design: the surface keeps its size, so the blit path
 * (stride contract) is untouched and tearing stays prevented by the
 * existing vblank-bound flip. */
#define SPRACH_ANIM_DUR 60   /* main-loop ticks.  The loop runs at
 * m4k_sleep(5) ~= 5 ms/tick, so 60 ticks ~= 300 ms glide: visible to
 * a human, yet short enough that probe click trains (which settle
 * for ~0.3 s after each click) stay deterministic.  The original 20
 * (~100 ms) was indistinguishable from a teleport -- the anim_probe
 * mid-flight pixel sample caught it (samples all 0 red px). */

static int sprach_dock_icon_cx(int entry)
{
    return DOCK_PAD + DOCK_ICON_PITCH * (entry + 1)
           + DOCK_ICON_SIZE / 2;
}

static int sprach_dock_icon_cy(void)
{
    return SCREEN_H - TASKBAR_H + (TASKBAR_H - DOCK_ICON_SIZE) / 2
           + DOCK_ICON_SIZE / 2;
}

static int sprach_dock_entry_for_win(struct sprach_ctx *ctx, int idx)
{
    int e = 0;
    int i;
    for (i = 0; i < SPRACH_WINDOW_COUNT; i++) {
        if (ctx->wins[i].slot < 0)
            continue;
        if (i == idx)
            return e;
        e++;
    }
    return -1;
}

static int sprach_dock_entry_for_term(struct sprach_ctx *ctx)
{
    int e = 0;
    int i;
    for (i = 0; i < SPRACH_WINDOW_COUNT; i++)
        if (ctx->wins[i].slot >= 0)
            e++;
    return e;   /* terminal icon sits right after the window icons */
}

static void sprach_anim_start(struct sprach_ctx *ctx, int win, int kind,
                              int to_x, int to_y);

/* The pool entry gliding `win` (-2 = the terminal), or NULL. */
static struct sprach_anim *sprach_anim_find(struct sprach_ctx *ctx, int win)
{
    int a;
    for (a = 0; a < SPRACH_ANIM_MAX; a++)
        if (ctx->anims[a].win == win)
            return &ctx->anims[a];
    return 0;
}

int sprach_anim_active(struct sprach_ctx *ctx, int win)
{
    return sprach_anim_find(ctx, win) != 0;
}

/* Finish one glide NOW.  A half-hidden window hides immediately; a
 * half-shown one is simply left where it is (the next composite snaps
 * it back to the model position). */
static void sprach_anim_cancel_win(struct sprach_ctx *ctx, int win)
{
    struct sprach_anim *an = sprach_anim_find(ctx, win);
    int slot;
    if (!an)
        return;
    slot = (an->win == -2) ? ctx->term_slot : ctx->wins[an->win].slot;
    if (an->kind == 1 && slot >= 0 && slot < COPLAND_MAX_SURFACES)
        ctx->shm->surfaces[slot].flags &= ~COPLAND_SURF_VISIBLE;
    /* A cancelled hide still knows where the terminal lived, and the
     * restore glide needs that; only a cancelled show consumes it. */
    if (an->win == -2 && an->kind == 2)
        ctx->term_home_valid = 0;
    an->win = -1;
    ctx->shm->dirty = 1;
    ser_puts("[SPRACH] ANIM CANCEL\n");
}

static void sprach_anim_start_delayed(struct sprach_ctx *ctx, int win,
                                      int kind, int to_x, int to_y,
                                      uint32_t delay)
{
    struct sprach_anim *an;
    int slot, a, free = -1;
    slot = (win == -2) ? ctx->term_slot : ctx->wins[win].slot;
    if (slot < 0 || slot >= COPLAND_MAX_SURFACES)
        return;
    /* Re-aim an in-flight glide of the same surface. */
    if (sprach_anim_find(ctx, win))
        sprach_anim_cancel_win(ctx, win);
    /* nothing to glide (already at the target) */
    if (ctx->shm->surfaces[slot].x == to_x &&
        ctx->shm->surfaces[slot].y == to_y)
        return;
    if (win == -2 && kind == 1) {
        /* remember where the terminal lived: its surface IS its
         * only position store, and the glide overwrites it */
        ctx->term_home_x = ctx->shm->surfaces[slot].x;
        ctx->term_home_y = ctx->shm->surfaces[slot].y;
        ctx->term_home_valid = 1;
    }
    for (a = 0; a < SPRACH_ANIM_MAX; a++)
        if (ctx->anims[a].win == -1) {
            free = a;
            break;
        }
    if (free < 0) {
        /* Every slot is busy.  Apply the destination at once rather
         * than strand this surface at its start position -- a
         * minimize that never hid would leave a ghost on the Dock. */
        if (kind == 1)
            ctx->shm->surfaces[slot].flags &= ~COPLAND_SURF_VISIBLE;
        else {
            ctx->shm->surfaces[slot].x = to_x;
            ctx->shm->surfaces[slot].y = to_y;
        }
        ctx->shm->dirty = 1;
        return;
    }
    an = &ctx->anims[free];
    an->win = win;
    an->kind = kind;
    an->start = ctx->tick + delay;
    an->from_x = ctx->shm->surfaces[slot].x;
    an->from_y = ctx->shm->surfaces[slot].y;
    an->to_x = to_x;
    an->to_y = to_y;
    ctx->shm->dirty = 1;
    ser_puts(kind == 1 ? "[SPRACH] ANIM MIN " : "[SPRACH] ANIM SHOW ");
    if (win == -2)
        ser_puts("TERM\n");
    else {
        print_u32((uint32_t)win);
        ser_puts("\n");
    }
}

static void sprach_anim_start(struct sprach_ctx *ctx, int win, int kind,
                              int to_x, int to_y)
{
    sprach_anim_start_delayed(ctx, win, kind, to_x, to_y, 0);
}

/* Glide a window in from its Dock icon to its model position.  The
 * initial open and a restore share this path, so a window never just
 * pops into existence; `delay` staggers a batch (the boot windows). */
void sprach_anim_fly_in(struct sprach_ctx *ctx, int idx, uint32_t delay)
{
    struct sprach_window *w = &ctx->wins[idx];
    int entry = sprach_dock_entry_for_win(ctx, idx);
    if (w->slot < 0 || entry < 0)
        return;
    ctx->shm->surfaces[w->slot].x = sprach_dock_icon_cx(entry) - w->w / 2;
    ctx->shm->surfaces[w->slot].y = sprach_dock_icon_cy() - w->h / 2;
    sprach_anim_start_delayed(ctx, idx, 2, w->x, w->y, delay);
}

/* Restore glide for a demo window: Dock icon -> model position. */
static void sprach_anim_restore_win(struct sprach_ctx *ctx, int i)
{
    sprach_anim_fly_in(ctx, i, 0);
}

/* Restore glide for the terminal: Dock icon -> recorded home (where it
 * lived before minimize).  Without a recorded home (Super+D bulk hide)
 * the surface never moved, so the no-op check in start skips. */
static void sprach_anim_restore_term(struct sprach_ctx *ctx)
{
    struct copland_surface *ts;
    int entry, hx, hy;
    if (ctx->term_slot < 0)
        return;
    ts = &ctx->shm->surfaces[ctx->term_slot];
    hx = ts->x;
    hy = ts->y;
    if (ctx->term_home_valid && !sprach_anim_active(ctx, -2)) {
        hx = ctx->term_home_x;
        hy = ctx->term_home_y;
    }
    entry = sprach_dock_entry_for_term(ctx);
    ts->x = sprach_dock_icon_cx(entry) - ts->w / 2;
    ts->y = sprach_dock_icon_cy() - ts->h / 2;
    sprach_anim_start(ctx, -2, 2, hx, hy);
}

/* Advance every glide one frame.  Called once per main-loop tick. */
static void sprach_anim_tick(struct sprach_ctx *ctx)
{
    int a;
    for (a = 0; a < SPRACH_ANIM_MAX; a++) {
        struct sprach_anim *an = &ctx->anims[a];
        struct copland_surface *s;
        uint32_t k, d, e;
        int slot, nx, ny;
        if (an->win == -1)
            continue;
        if (ctx->tick < an->start)
            continue;   /* staggered: not due yet */
        slot = (an->win == -2) ? ctx->term_slot
                               : ctx->wins[an->win].slot;
        if (slot < 0 || slot >= COPLAND_MAX_SURFACES ||
            !ctx->shm->surfaces[slot].in_use) {
            an->win = -1;   /* surface vanished mid-flight */
            continue;
        }
        /* The user grabbed the animated window: the drag/resize
         * tracking that runs in sprach_handle_mouse owns the geometry
         * from here on -- stop animating before the two writers
         * fight. */
        if ((an->win >= 0 &&
             (ctx->drag_win == an->win ||
              ctx->resize_win == an->win)) ||
            (an->win == -2 && ctx->term_drag)) {
            sprach_anim_cancel_win(ctx, an->win);
            continue;
        }
        s = &ctx->shm->surfaces[slot];
        d = SPRACH_ANIM_DUR;
        k = ctx->tick - an->start;
        if (k >= d) {
            /* final frame: arrive, then finish */
            if (an->kind == 1)
                s->flags &= ~COPLAND_SURF_VISIBLE;
            else {
                s->x = an->to_x;
                s->y = an->to_y;
            }
            /* A completed terminal show consumes the recorded home;
             * a hide keeps it, because the surface itself now sits
             * at the Dock. */
            if (an->win == -2 && an->kind == 2)
                ctx->term_home_valid = 0;
            an->win = -1;
            ctx->shm->dirty = 1;
            ser_puts("[SPRACH] ANIM END\n");
            continue;
        }
        /* Apple-style motion curves, in 8-bit fixed point (0..256).
         *
         * A show SPRINGS into place: easeOutBack with a ~4% overshoot,
         * so the window decelerates and settles instead of stopping
         * dead.  A hide ACCELERATES away into the Dock: easeInQuad
         * reads as the window being pulled in. */
        {
            uint32_t u = (k * 256u) / d;
            if (an->kind == 2) {
                int w = (int)u - 256;
                e = (uint32_t)(256 + (w * w * w) / 32768
                               + (w * w) / 256);
            } else {
                e = (u * u) / 256u;
            }
        }
        nx = an->from_x + ((an->to_x - an->from_x) * (int)e) / 256;
        ny = an->from_y + ((an->to_y - an->from_y) * (int)e) / 256;
        s->x = nx;
        s->y = ny;
        ctx->shm->dirty = 1;
    }
}

/* ── Unified window actions ──
 * One code path per action, shared by the title-bar buttons AND the
 * right-click window menu (rmenu mode 4).  Extracted verbatim from
 * the button handlers so the two entry points can never drift apart
 * (that drift — close/min/max behaving differently depending on how
 * you reach them — was the reason this framework exists). */

static void sprach_win_close(struct sprach_ctx *ctx, int i)
{
    struct sprach_window *w = &ctx->wins[i];
    if (w->slot < 0)
        return;
    /* Drop interaction state that still points at this window: an
     * in-flight glide must finish NOW (its slot is about to be
     * released), and a held drag/resize grip must not keep driving a
     * surface that no longer exists. */
    sprach_anim_cancel_win(ctx, i);
    if (ctx->drag_win == i)
        ctx->drag_win = -1;
    if (ctx->resize_win == i)
        ctx->resize_win = -1;
    w->btn_clicked = 1;
    w->click_tick = ctx->tick;
    ctx->shm->surfaces[w->slot].in_use = 0;
    if (ctx->shm->surface_count > 0)
        ctx->shm->surface_count--;
    ctx->shm->dirty = 1;
    w->slot = -1;
    ser_puts("[SPRACH] CLOSE ");
    print_u32((uint32_t)i);
    ser_puts("\n");
    if (ctx->active == i)
        sprach_focus_fallback(ctx);
}

/* Move a window to the next virtual desktop (see the terminal
 * equivalent above).  w->desktop is the only thing that changes, so
 * the geometry the user arranged on each desktop survives the trip. */
static void sprach_win_move_desktop(struct sprach_ctx *ctx, int i)
{
    struct sprach_window *w = &ctx->wins[i];
    if (w->slot < 0)
        return;
    w->desktop = (w->desktop + 1) % SPRACH_DESKTOPS;
    if (w->desktop == ctx->desktop_idx && !w->hidden)
        ctx->shm->surfaces[w->slot].flags |= COPLAND_SURF_VISIBLE;
    else
        ctx->shm->surfaces[w->slot].flags &= ~COPLAND_SURF_VISIBLE;
    if (ctx->active == i)
        sprach_focus_fallback(ctx);
    ctx->last_tbar_active = -999;
    ctx->shm->dirty = 1;
    ser_puts("[SPRACH] MOVE DESKTOP ");
    print_u32((uint32_t)i);
    ser_puts(" -> ");
    print_u32((uint32_t)(w->desktop + 1));
    ser_puts("\n");
}

static void sprach_win_minimize(struct sprach_ctx *ctx, int i)
{
    struct sprach_window *w = &ctx->wins[i];
    if (w->slot < 0)
        return;
    w->btn_clicked = 2;
    w->click_tick = ctx->tick;
    w->hidden = 1;
    {
        /* Motion interpolation: keep the surface VISIBLE while it
         * glides into its dock icon (the model is already hidden, so
         * hit-tests ignore it); the final anim frame hides it.  A
         * running drag must never leave a half-animated window:
         * sprach_anim_start cancels any in-flight glide first, and a
         * glide whose window the user grabs self-cancels. */
        int entry = sprach_dock_entry_for_win(ctx, i);
        if (entry >= 0) {
            sprach_anim_start(ctx, i, 1,
                              sprach_dock_icon_cx(entry) - w->w / 2,
                              sprach_dock_icon_cy() - w->h / 2);
        } else {
            ctx->shm->surfaces[w->slot].flags &=
                ~COPLAND_SURF_VISIBLE;
        }
    }
    ctx->shm->dirty = 1;
    ser_puts("[SPRACH] MIN ");
    print_u32((uint32_t)i);
    ser_puts("\n");
    /* Focus-policy fix (2026-09-19): minimizing the ACTIVE window
     * must hand the focus to the next visible window — same rule as
     * CLOSE, which already did this. */
    if (ctx->active == i)
        sprach_focus_fallback(ctx);
}

static void sprach_win_toggle_max(struct sprach_ctx *ctx, int i)
{
    struct sprach_window *w = &ctx->wins[i];
    if (w->slot < 0)
        return;
    w->btn_clicked = 3;
    w->click_tick = ctx->tick;
    if (w->maximized) {
        /* If the user resized beyond the static 256×192 backing
         * store, keep painting in the full-screen buffer (restore
         * must never point w->buf at a smaller array than
         * w->w * w->h needs). */
        w->buf = (w->normal_w <= SPRACH_WIN_W &&
                  w->normal_h <= SPRACH_WIN_H)
                     ? sprach_bufs[i]
                     : maximize_bufs[i];
        w->w = w->normal_w;
        w->h = w->normal_h;
        w->x = w->normal_x;
        w->y = w->normal_y;
        w->maximized = 0;
        ser_puts("[SPRACH] RESTORE ");
        print_u32((uint32_t)i);
        ser_puts("\n");
    } else {
        w->normal_x = w->x;
        w->normal_y = w->y;
        w->normal_w = w->w;
        w->normal_h = w->h;
        w->buf = maximize_bufs[i];
        w->w = SCREEN_W;
        w->h = WORK_AREA_H;
        w->x = 0;
        w->y = WORK_AREA_Y;
        w->maximized = 1;
        ser_puts("[SPRACH] MAX ");
        print_u32((uint32_t)i);
        ser_puts("\n");
    }
    /* Keep the surface in sync: Copland blits from buffer_ptr with
     * the surface geometry.  Paint into the (possibly brand-new)
     * buffer NOW so a composite can never read unpainted memory. */
    ctx->shm->surfaces[w->slot].buffer_ptr =
        (uint32_t)(uintptr_t)w->buf;
    ctx->shm->surfaces[w->slot].x = w->x;
    ctx->shm->surfaces[w->slot].y = w->y;
    ctx->shm->surfaces[w->slot].w = w->w;
    ctx->shm->surfaces[w->slot].h = w->h;
    sprach_paint_window(ctx, w);
    ctx->shm->dirty = 1;
}

/* Terminal-window equivalents (the terminal is a Copland-surface
 * client, not a ctx->wins entry — hence separate helpers, but the
 * SAME unified action semantics as sprach windows). */

static void sprach_term_close(struct sprach_ctx *ctx)
{
    if (ctx->term_slot < 0)
        return;
    ser_puts("[SPRACH] TERMINAL CLOSE\n");
    ctx->shm->surfaces[ctx->term_slot].in_use = 0;
    if (ctx->shm->surface_count > 0)
        ctx->shm->surface_count--;
    ctx->shm->dirty = 1;
    if (ctx->term_pid > 0)
        m4k_kill(ctx->term_pid, 2 /* SIGKILL */);
    ctx->term_slot = -1;
    ctx->term_buf = 0;
    ctx->term_pid = -1;
    sprach_focus_fallback(ctx);
}

/* Move the terminal to the next virtual desktop.  Only the desktop
 * tag changes; the visibility rule is re-applied so the window leaves
 * the screen when it moves away from the current desktop (and comes
 * back when that desktop is entered again). */
static void sprach_term_move_desktop(struct sprach_ctx *ctx)
{
    if (ctx->term_slot < 0)
        return;
    ctx->term_desktop = (ctx->term_desktop + 1) % SPRACH_DESKTOPS;
    if (ctx->term_desktop == ctx->desktop_idx && !ctx->term_hidden)
        ctx->shm->surfaces[ctx->term_slot].flags |= COPLAND_SURF_VISIBLE;
    else
        ctx->shm->surfaces[ctx->term_slot].flags &= ~COPLAND_SURF_VISIBLE;
    if (ctx->active < 0)
        sprach_focus_fallback(ctx);
    ctx->last_tbar_active = -999;
    ctx->shm->dirty = 1;
    ser_puts("[SPRACH] TERMINAL MOVE DESKTOP -> ");
    print_u32((uint32_t)(ctx->term_desktop + 1));
    ser_puts("\n");
}

static void sprach_term_minimize(struct sprach_ctx *ctx)
{
    if (ctx->term_slot < 0)
        return;
    ser_puts("[SPRACH] TERMINAL MIN\n");
    ctx->term_hidden = 1;
    {
        int entry = sprach_dock_entry_for_term(ctx);
        if (entry >= 0) {
            struct copland_surface *ts =
                &ctx->shm->surfaces[ctx->term_slot];
            sprach_anim_start(ctx, -2, 1,
                              sprach_dock_icon_cx(entry) - ts->w / 2,
                              sprach_dock_icon_cy() - ts->h / 2);
        } else {
            ctx->shm->surfaces[ctx->term_slot].flags &=
                ~COPLAND_SURF_VISIBLE;
        }
    }
    ctx->shm->dirty = 1;
    if (ctx->active < 0)
        sprach_focus_fallback(ctx);
}

static void sprach_term_toggle_max(struct sprach_ctx *ctx)
{
    if (ctx->term_slot < 0)
        return;
    struct copland_surface *ts = &ctx->shm->surfaces[ctx->term_slot];
    if (ctx->term_maximized) {
        ts->x = ctx->term_normal_x;
        ts->y = ctx->term_normal_y;
        ts->w = ctx->term_normal_w;
        ts->h = ctx->term_normal_h;
        ctx->term_maximized = 0;
        ser_puts("[SPRACH] TERMINAL RESTORE\n");
    } else {
        ctx->term_normal_x = ts->x;
        ctx->term_normal_y = ts->y;
        ctx->term_normal_w = ts->w;
        ctx->term_normal_h = ts->h;
        ts->x = 0;
        ts->y = WORK_AREA_Y;
        ts->w = SCREEN_W;
        ts->h = WORK_AREA_H;
        ctx->term_maximized = 1;
        ser_puts("[SPRACH] TERMINAL MAX\n");
    }
    ctx->shm->dirty = 1;
}

/* ── Conditional context menu (right-click) ──
 *
 * Menus depending on WHERE the right-click landed:
 *   - on a desktop icon cell  → "Open" / "Properties" (mode 2)
 *   - on the bare wallpaper   → "New Terminal" / "Change Wallpaper" /
 *                               "Launchpad"          (mode 1)
 *   - on a window title bar   → "Minimize" / "Maximize|Restore" /
 *                               "Close"              (mode 4)
 * Modes 1-3 are painted as an overlay at the END of
 * sprach_desktop_paint(), so any desktop repaint refreshes them, and
 * hitting an item re-enters the normal sprach_handle_click path.
 * Mode 4 lives on the dedicated wmenu_slot surface so it floats
 * ABOVE the very window it acts on. */

static void sprach_draw_rmenu(struct sprach_ctx *ctx);

#define RMENU_ITEM_H   22
#define RMENU_ITEM_W   150
#define RMENU_PAD      2

static const char *const rmenu_desktop_labels[3] = {
    "New Terminal", "Change Wallpaper", "Launchpad",
};
static const char *const rmenu_icon_labels[2] = {
    "Open", "Properties",
};
/* mode 3 = wallpaper theme submenu: one item per gui_wallpapers[]
 * entry (indices must stay in sync with libgui.c). */
static const char *const rmenu_theme_labels[6] = {
    "Classic Blue", "Ocean", "Twilight",
    "Graphite", "Desert", "Forest",
};
/* mode 4 = window title-bar menu (sprach windows and the terminal
 * alike).  Item 1's label is swapped to "Restore" at draw time when
 * the target window is already maximized. */
static const char *const rmenu_win_labels[4] = {
    "Minimize", "Maximize", "Close", "Move to Desktop",
};
static const char rmenu_win_restore[] = "Restore";

/* Floating menu surface for mode 4 (window menus): RMENU_W x
 * (3*RMENU_ITEM_H + 2*RMENU_PAD) backing store, sized for the
 * largest menu it ever shows. */
#define WMENU_W     RMENU_ITEM_W
#define WMENU_H     (4 * RMENU_ITEM_H + RMENU_PAD * 2)
static uint32_t wmenu_buf[WMENU_W * WMENU_H];

static void sprach_draw_wmenu(struct sprach_ctx *ctx);

int sprach_create_wmenu(struct sprach_ctx *ctx)
{
    if (ctx->wmenu_slot >= 0)
        return 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (!ctx->shm->surfaces[i].in_use) {
            struct copland_surface *s =
                &ctx->shm->surfaces[i];
            s->x = 0;
            s->y = MENUBAR_H;
            s->w = WMENU_W;
            s->h = WMENU_H;
            s->color = 0x00E8E8E8;
            s->flags = COPLAND_SURF_CHROME /* hidden at first */;
            s->dmg_w = 0;
            s->buffer_ptr = (uint32_t)(uintptr_t)wmenu_buf;
            s->radius = UA_R_MENU;
            s->opacity = UA_OP_MENU;
            s->shadow = 4;
            s->in_use = 1;      /* publish LAST (same reason as
                                 * sprach_create_app_menu) */
            ctx->wmenu_slot = i;
            return 0;
        }
    }
    return -1;
}

/* ── Alt+Tab switcher overlay ─────────────────────────────────────
 *
 * The old Alt+Tab walked ctx->wins[] plus the terminal.  Once the demo
 * windows were removed from boot that list held at most one entry, so
 * the chord looked dead to a user with three real windows open.  The
 * switcher enumerates the client registry instead and commits the
 * focus immediately: the kernel keymap can only deliver a single
 * chord code (QMP injection cannot hold Alt across a second key), so
 * there is no "hold Alt to browse" phase to model.  Each press
 * therefore cycles one step and flashes a plate listing every window
 * with the newly focused one highlighted.
 */
#define SW_W      320
#define SW_HEAD_H 24
#define SW_ROW_H  20
#define SW_PAD    6
#define SW_ROWS   10
#define SW_MAX_H  (SW_HEAD_H + SW_ROWS * SW_ROW_H + SW_PAD)
static uint32_t sw_buf[SW_W * SW_MAX_H];

int sprach_create_switcher(struct sprach_ctx *ctx)
{
    if (ctx->sw_slot >= 0)
        return 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (!ctx->shm->surfaces[i].in_use) {
            struct copland_surface *s = &ctx->shm->surfaces[i];
            s->x = (SCREEN_W - SW_W) / 2;
            s->y = 120;
            s->w = SW_W;
            s->h = SW_MAX_H;
            s->color = 0x00F2F2F5;
            s->flags = COPLAND_SURF_CHROME;  /* hidden */
            s->dmg_w = 0;
            s->buffer_ptr = (uint32_t)(uintptr_t)sw_buf;
            s->radius = UA_R_POPUP;
            s->opacity = 248u;
            s->shadow = 8;
            s->in_use = 1;         /* publish last */
            ctx->sw_slot = i;
            return 0;
        }
    }
    return -1;
}

/* Plate painter + the chord handler.  Both live here because the
 * entry list is only valid for the instant the chord fires: focusing a
 * window relocates its surface to a new slot (z-order IS slot order in
 * the legacy compositor), so any snapshot kept for a later repaint
 * would already be stale.  Paint immediately, hide on a timer. */
#define SW_TITLE_MAX 22
static char sw_names[SW_ROWS][SW_TITLE_MAX + 1];

static void sw_set_name(int row, const char *s)
{
    int t;
    for (t = 0; t < SW_TITLE_MAX && s && s[t]; t++)
        sw_names[row][t] = s[t];
    sw_names[row][t] = 0;
}

void sprach_alt_close(struct sprach_ctx *ctx)
{
    if (!ctx->alt_open)
        return;
    ctx->alt_open = 0;
    if (ctx->sw_slot >= 0) {
        ctx->shm->surfaces[ctx->sw_slot].flags &=
            ~COPLAND_SURF_VISIBLE;
        ctx->shm->dirty = 1;
    }
}

void sprach_alt_tick(struct sprach_ctx *ctx)
{
    if (!ctx->alt_open)
        return;
    /* Wall clock, not ctx->tick: the main loop spins thousands of
     * iterations per second while idle, so a tick-based deadline
     * expired before the first frame could even composite. */
    if (musr_sc_uptime() - ctx->alt_tick > 1600)
        sprach_alt_close(ctx);
}

/* Build the entry list: every registered client on any desktop, then
 * the terminal.  Returns the count; `slots[]` receives -1 for the
 * terminal and the compositor slot for everything else. */
static int sprach_alt_entries(struct sprach_ctx *ctx, int *slots, int max)
{
    int n = 0;

    for (int i = 0; i < SPRACH_CLIENT_MAX && n < max; i++) {
        struct sprach_client *c = &ctx->clients[i];
        if (c->slot < 0)
            continue;
        slots[n] = c->slot;
        /* copy the label so it survives the focus-driven relocation */
        sw_set_name(n, c->title ? c->title : "Window");
        n++;
    }
    if (ctx->term_slot >= 0 && n < max) {
        sw_set_name(n, "Terminal");
        slots[n] = -1;
        n++;
    }
    return n;
}

static void sprach_alt_paint(struct sprach_ctx *ctx, int n, int sel)
{
    struct copland_surface *s;
    int h = SW_HEAD_H + n * SW_ROW_H + SW_PAD;
    int i;

    if (ctx->sw_slot < 0)
        return;
    s = &ctx->shm->surfaces[ctx->sw_slot];

    sp_fill(sw_buf, SW_W * h, 0x00F2F2F5);
    sp_rect(sw_buf, SW_W, h, 0, 0, SW_W, 1, 0x00FFFFFF);
    sp_rect(sw_buf, SW_W, h, 0, h - 1, SW_W, 1, 0x009098A0);
    sp_rect(sw_buf, SW_W, h, 0, 0, 1, h, 0x00FFFFFF);
    sp_rect(sw_buf, SW_W, h, SW_W - 1, 0, 1, h, 0x009098A0);
    sp_draw_str(sw_buf, SW_W, h, SW_PAD + 2, 8, "Switch Window",
                0x00404048);
    sp_rect(sw_buf, SW_W, h, SW_PAD, SW_HEAD_H - 4,
            SW_W - 2 * SW_PAD, 1, 0x00C0C4CC);

    for (i = 0; i < n; i++) {
        int y = SW_HEAD_H + i * SW_ROW_H;
        uint32_t fg = 0x00181820;
        char idx[3];

        idx[0] = (char)('1' + (i < 9 ? i : 8));
        idx[1] = ' ';
        idx[2] = 0;
        if (i == sel) {
            sp_rect(sw_buf, SW_W, h, SW_PAD, y, SW_W - 2 * SW_PAD,
                    SW_ROW_H - 2, 0x00347BC2);
            fg = 0x00FFFFFF;
        }
        sp_draw_str(sw_buf, SW_W, h, SW_PAD + 4, y + 4, idx, fg);
        sp_draw_str(sw_buf, SW_W, h, SW_PAD + 4 + 3 * 6, y + 4,
                    sw_names[i], fg);
    }

    s->x = (SCREEN_W - SW_W) / 2;
    s->y = (WORK_AREA_H - h) / 2 + MENUBAR_H;
    if (s->y < MENUBAR_H + 4)
        s->y = MENUBAR_H + 4;
    s->w = SW_W;
    s->h = h;
    s->flags |= COPLAND_SURF_VISIBLE;
    ctx->shm->dirty = 1;
    /* Z-order is slot order: lift the plate above every client window
     * that was created after boot. */
    sprach_raise_surface(ctx, ctx->sw_slot);
}

void sprach_alt_tab(struct sprach_ctx *ctx, int backward)
{
    int slots[SW_ROWS];
    int n, cur = -1, next;

    n = sprach_alt_entries(ctx, slots, SW_ROWS);
    if (n == 0) {
        ser_puts("[SPRACH] Alt+Tab: no windows\n");
        return;
    }

    /* Which entry holds the focus right now?  focus_fg_slot is the
     * foreign surface the WM last focused; -1 means the terminal. */
    for (int i = 0; i < n; i++)
        if (slots[i] == focus_fg_slot) {
            cur = i;
            break;
        }

    next = (cur + (backward ? -1 : 1) + n * 2) % n;

    if (slots[next] == -1) {
        if (ctx->term_hidden) {
            ctx->term_hidden = 0;
            ctx->shm->surfaces[ctx->term_slot].flags |=
                COPLAND_SURF_VISIBLE;
        }
        if (ctx->term_desktop != ctx->desktop_idx)
            sprach_switch_desktop(ctx, ctx->term_desktop);
        ctx->active = -1;
        sprach_raise_surface(ctx, ctx->term_slot);
        focus_fg_slot = -1;
    } else {
        struct sprach_client *c = sprach_client_by_slot(ctx, slots[next]);
        if (c) {
            sprach_client_restore(ctx, c);
            ctx->active = -1;
            focus_fg_slot = c->slot;
        }
    }

    ctx->alt_open = 1;
    ctx->alt_tick = musr_sc_uptime();
    ctx->alt_n = n;
    ctx->alt_sel = next;
    sprach_alt_paint(ctx, n, next);
    ser_puts("[SPRACH] Alt+Tab: entry ");
    print_u32((uint32_t)next);
    ser_puts("/");
    print_u32((uint32_t)n);
    ser_puts("\n");
}

/* Show/hide the floating window-menu surface.  Show positions it at
 * rmenu_x/rmenu_y (clamped inside the work area), raises it above
 * every client window and paints the items. */
static void sprach_wmenu_toggle(struct sprach_ctx *ctx, int open)
{
    if (ctx->wmenu_slot < 0)
        return;
    if (open) {
        ctx->rmenu_hover = -1;
        ctx->rmenu_sel = -1;
        int h = WMENU_H;
        int x = ctx->rmenu_x, y = ctx->rmenu_y;
        if (x < 0)
            x = 0;
        if (x + WMENU_W > SCREEN_W)
            x = SCREEN_W - WMENU_W;
        if (y < MENUBAR_H)
            y = MENUBAR_H;
        if (y + h > SCREEN_H - TASKBAR_H)
            y = SCREEN_H - TASKBAR_H - h;
        struct copland_surface *s =
            &ctx->shm->surfaces[ctx->wmenu_slot];
        s->x = x;
        s->y = y;
        s->flags |= COPLAND_SURF_VISIBLE;
        sprach_raise_surface(ctx, ctx->wmenu_slot);
        sprach_draw_wmenu(ctx);
        ctx->shm->dirty = 1;
    } else {
        ctx->shm->surfaces[ctx->wmenu_slot].flags &=
            ~COPLAND_SURF_VISIBLE;
        ctx->shm->dirty = 1;
    }
}

/* Paint the mode-4 menu into the floating surface buffer.  Same
 * visual language as the desktop overlay menu (panel, hover
 * highlight, dark labels) so all right-click menus look native. */
static void sprach_draw_wmenu(struct sprach_ctx *ctx)
{
    if (ctx->wmenu_slot < 0 || ctx->rmenu_mode != 4)
        return;
    struct copland_surface *s = &ctx->shm->surfaces[ctx->wmenu_slot];
    sp_fill(wmenu_buf, WMENU_W * WMENU_H, 0x00E8E8EC);
    sp_rect(wmenu_buf, WMENU_W, WMENU_H, 0, 0, WMENU_W, 1, 0x00FFFFFF);
    sp_rect(wmenu_buf, WMENU_W, WMENU_H, 0, 0, 1, WMENU_H, 0x00FFFFFF);
    sp_rect(wmenu_buf, WMENU_W, WMENU_H, WMENU_W - 1, 0, 1, WMENU_H,
            0x00909098);
    sp_rect(wmenu_buf, WMENU_W, WMENU_H, 0, WMENU_H - 1, WMENU_W, 1,
            0x00909098);
    int maximized = ctx->rmenu_is_term ? ctx->term_maximized
        : (ctx->rmenu_win >= 0 && ctx->rmenu_win < SPRACH_WINDOW_COUNT
               ? ctx->wins[ctx->rmenu_win].maximized : 0);
    for (int i = 0; i < 4; i++) {
        int iy = RMENU_PAD + i * RMENU_ITEM_H;
        if (ctx->mouse_y >= (int)s->y + iy &&
            ctx->mouse_y < (int)s->y + iy + RMENU_ITEM_H &&
            ctx->mouse_x >= (int)s->x &&
            ctx->mouse_x < (int)s->x + WMENU_W)
            sp_rect(wmenu_buf, WMENU_W, WMENU_H, 1, iy,
                    WMENU_W - 2, RMENU_ITEM_H, 0x00347BC2);
        /* keyboard selection (Tab) paints a persistent outline so
         * hover and kbd selection stay visually distinguishable */
        if (i == ctx->rmenu_sel) {
            sp_rect(wmenu_buf, WMENU_W, WMENU_H, 1, iy,
                    WMENU_W - 2, 1, 0x001A5276);
            sp_rect(wmenu_buf, WMENU_W, WMENU_H, 1,
                    iy + RMENU_ITEM_H - 1, WMENU_W - 2, 1,
                    0x001A5276);
            sp_rect(wmenu_buf, WMENU_W, WMENU_H, 1, iy, 1,
                    RMENU_ITEM_H, 0x001A5276);
            sp_rect(wmenu_buf, WMENU_W, WMENU_H, WMENU_W - 2, iy,
                    1, RMENU_ITEM_H, 0x001A5276);
        }
        const char *lbl = (i == 1 && maximized)
            ? rmenu_win_restore : rmenu_win_labels[i];
        sp_draw_str(wmenu_buf, WMENU_W, WMENU_H,
                    10, iy + (RMENU_ITEM_H - 8) / 2,
                    lbl, 0x001A1A1A);
    }
    s->dmg_x = 0;
    s->dmg_y = 0;
    s->dmg_w = WMENU_W;
    s->dmg_h = WMENU_H;
    ctx->shm->dirty = 1;
}

/* Paint the open context menu into the desktop overlay buffer. */
static void sprach_draw_rmenu(struct sprach_ctx *ctx)
{
    if (!ctx->rmenu_mode || ctx->rmenu_mode == 4 || desk_slot < 0)
        return;   /* closed, or mode 4 lives on the floating surface */
    const char *const *labels = ctx->rmenu_mode == 2
        ? rmenu_icon_labels
        : (ctx->rmenu_mode == 3 ? rmenu_theme_labels
                                : rmenu_desktop_labels);
    int cur = (ctx->rmenu_mode == 3) ? gui_wallpaper_get_theme() : -1;
    int n = ctx->rmenu_items;
    int h = n * RMENU_ITEM_H + RMENU_PAD * 2;
    int w = RMENU_ITEM_W;
    /* work-area-local coords: desk_buf covers y >= MENUBAR_H only */
    int x = ctx->rmenu_x;
    int y = ctx->rmenu_y - MENUBAR_H;
    if (x < 0)
        x = 0;
    if (x + w > SCREEN_W)
        x = SCREEN_W - w;
    if (y < 0)
        y = 0;
    if (y + h > WORK_AREA_H)
        y = WORK_AREA_H - h;
    /* panel */
    sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x, y, w, h, 0x00E8E8EC);
    sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x, y, w, 1, 0x00FFFFFF);
    sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x, y, 1, h, 0x00FFFFFF);
    sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x + w - 1, y, 1, h,
            0x00909098);
    sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x, y + h - 1, w, 1,
            0x00909098);
    /* hover highlight + label */
    for (int i = 0; i < n; i++) {
        int iy = y + RMENU_PAD + i * RMENU_ITEM_H;
        if (ctx->mouse_y >= iy + MENUBAR_H &&
            ctx->mouse_y < iy + MENUBAR_H + RMENU_ITEM_H &&
            ctx->mouse_x >= x && ctx->mouse_x < x + w)
            sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x + 1, iy,
                    w - 2, RMENU_ITEM_H, 0x00347BC2);
        /* keyboard selection (Tab) paints a persistent outline so
         * hover and kbd selection stay visually distinguishable */
        if (i == ctx->rmenu_sel) {
            sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x + 1, iy,
                    w - 2, 1, 0x001A5276);
            sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x + 1,
                    iy + RMENU_ITEM_H - 1, w - 2, 1, 0x001A5276);
            sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x + 1, iy, 1,
                    RMENU_ITEM_H, 0x001A5276);
            sp_rect(desk_buf, SCREEN_W, WORK_AREA_H, x + w - 2, iy,
                    1, RMENU_ITEM_H, 0x001A5276);
        }
        /* theme submenu: prefix the active theme with a marker so
         * the current selection is visible at a glance */
        if (i == cur)
            sp_draw_str(desk_buf, SCREEN_W, WORK_AREA_H,
                        x + 3, iy + (RMENU_ITEM_H - 8) / 2,
                        "*", 0x00347BC2);
        sp_draw_str(desk_buf, SCREEN_W, WORK_AREA_H,
                    x + 10, iy + (RMENU_ITEM_H - 8) / 2,
                    labels[i], 0x001A1A1A);
    }
    ctx->shm->surfaces[desk_slot].dmg_x = 0;
    ctx->shm->surfaces[desk_slot].dmg_y = WORK_AREA_Y;
    ctx->shm->surfaces[desk_slot].dmg_w = SCREEN_W;
    ctx->shm->surfaces[desk_slot].dmg_h = WORK_AREA_H;
    ctx->shm->dirty = 1;
}

/* Keyboard navigation for the open context menu (all modes).
 *   - 0x06 (kernel-translated Shift+Tab chord): cycle the kbd
 *     selection backward with wrap-around
 *   - Tab ('\t'): cycle forward with wrap-around
 *   - Enter ('\n'): activate ctx->rmenu_sel through the SAME
 *     mouse-position-based action path a click takes (the cursor
 *     is parked on the item centre for the duration of the call,
 *     then restored — the action helpers read ctx->mouse_x/y)
 *   - Esc (0x1B): close the menu (modes 1-3 too — Esc used to be
 *     mode-4-only by accident)
 * Returns 1 if the key was consumed.  Arrows never arrive
 * (scancodes without ASCII are dropped by the keymap). */
static int sprach_desktop_click(struct sprach_ctx *ctx);
static int sprach_rmenu_activate(struct sprach_ctx *ctx);

static int sprach_rmenu_key_nav(struct sprach_ctx *ctx, char ch)
{
    if (!ctx->rmenu_mode)
        return ch == 0x06;   /* orphan chord: swallow, never leak */
    int n = ctx->rmenu_items;
    if (n <= 0)
        return 0;
    if (ch == 0x06 || ch == '\t') {
        int sel = ctx->rmenu_sel;
        if (ch == '\t')
            sel = (sel + 1) % n;
        else
            sel = sel <= 0 ? n - 1 : sel - 1;
        ctx->rmenu_sel = sel;
        if (ctx->rmenu_mode == 4)
            sprach_draw_wmenu(ctx);
        else
            sprach_desktop_paint(ctx);
        ser_puts("[SPRACH] rmenu ksel ");
        ser_putc('0' + (char)sel);
        ser_puts("\n");
        return 1;
    }
    if (ch == '\n') {
        int item = ctx->rmenu_sel;
        if (item < 0 || item >= n)
            return 1;   /* Enter without a selection: swallow */
        /* Park the cursor on the item centre so the shared
         * mouse-geometry action path picks exactly this item. */
        int omx = ctx->mouse_x, omy = ctx->mouse_y;
        if (ctx->rmenu_mode == 4 && ctx->wmenu_slot >= 0) {
            struct copland_surface *s =
                &ctx->shm->surfaces[ctx->wmenu_slot];
            ctx->mouse_x = (int)s->x + WMENU_W / 2;
            ctx->mouse_y = (int)s->y + RMENU_PAD
                           + item * RMENU_ITEM_H + RMENU_ITEM_H / 2;
        } else {
            int x = ctx->rmenu_x, y = ctx->rmenu_y - MENUBAR_H;
            int w = RMENU_ITEM_W;
            int h = n * RMENU_ITEM_H + RMENU_PAD * 2;
            if (x + w > SCREEN_W)
                x = SCREEN_W - w;
            if (y + h > WORK_AREA_H)
                y = WORK_AREA_H - h;
            if (x < 0)
                x = 0;
            if (y < 0)
                y = 0;
            ctx->mouse_x = x + w / 2;
            ctx->mouse_y = y + MENUBAR_H + RMENU_PAD
                           + item * RMENU_ITEM_H + RMENU_ITEM_H / 2;
        }
        ctx->rmenu_sel = -1;
        ser_puts("[SPRACH] rmenu kact ");
        ser_putc('0' + (char)item);
        ser_puts("\n");
        sprach_rmenu_activate(ctx);
        ctx->mouse_x = omx;
        ctx->mouse_y = omy;
        return 1;
    }
    if (ch == 0x1B) {
        ctx->rmenu_sel = -1;
        if (ctx->rmenu_mode == 4) {
            sprach_wmenu_toggle(ctx, 0);
            ctx->rmenu_mode = 0;
            ctx->rmenu_win = -1;
            ctx->rmenu_is_term = 0;
        } else {
            ctx->rmenu_mode = 0;
            ctx->rmenu_sel_icon = -1;
            sprach_desktop_paint(ctx);
        }
        ser_puts("[SPRACH] rmenu kbd close\n");
        return 1;
    }
    return 0;
}

/* Opening a context menu suspends any in-flight geometry
 * interaction (title-bar drag / corner resize / terminal drag).
 * The button that started the interaction is typically still held
 * (L+R chord), and the drag/resize tracking blocks run AFTER the
 * event loop in sprach_handle_mouse — without this, the very
 * frame that opens the menu would also apply one more geometry
 * update underneath it, so the geometry the menu was opened
 * against silently changes.  The interaction is gone for good,
 * not paused: the next left press is consumed by the menu itself,
 * so there is no "resume" path to protect. */
static void sprach_rmenu_suspend_geometry(struct sprach_ctx *ctx)
{
	if (ctx->drag_win >= 0) {
		ctx->drag_win = -1;
		ser_puts("[SPRACH] DRAG SUSPEND (menu open)\n");
	}
	if (ctx->resize_win >= 0) {
		ctx->resize_win = -1;
		ser_puts("[SPRACH] RESIZE SUSPEND (menu open)\n");
	}
	if (ctx->term_drag) {
		ctx->term_drag = 0;
		ser_puts("[SPRACH] TERM DRAG SUSPEND (menu open)\n");
	}
}

/* Right-button press: dispatch to the menu matching the click
 * target, ONE unified entry: window title bar (mode 4) → desktop
 * icon cell (mode 2) → bare wallpaper (mode 1).  Falls through
 * silently outside the work area (menubar/dock keep their own
 * behaviour).  Title-bar targets are probed in the same top-most
 * first order as sprach_handle_click so right- and left-click
 * always agree on which window was hit. */
static void sprach_handle_rclick(struct sprach_ctx *ctx)
{
    if (ctx->mouse_y < MENUBAR_H ||
        ctx->mouse_y >= SCREEN_H - TASKBAR_H)
        return;
    /* An already-open menu gets re-targeted by the new right-click
     * (both overlay and floating variants close first). */
    if (ctx->rmenu_mode == 4)
        sprach_wmenu_toggle(ctx, 0);
    ctx->rmenu_mode = 0;
    ctx->rmenu_sel = -1;
    ctx->rmenu_sel_icon = -1;
    ctx->rmenu_win = -1;
    ctx->rmenu_is_term = 0;
    /* window title bar?  terminal first (it is typically raised
     * topmost), then sprach windows top-most first — mirroring
     * sprach_handle_click's hit-test order. */
    if (ctx->term_slot >= 0 && !ctx->term_hidden) {
        struct copland_surface *ts =
            &ctx->shm->surfaces[ctx->term_slot];
        if (ctx->mouse_x >= ts->x &&
            ctx->mouse_x < ts->x + ts->w &&
            ctx->mouse_y >= ts->y &&
            ctx->mouse_y < ts->y + TERM_TITLE_H) {
            ctx->rmenu_mode = 4;
            ctx->rmenu_items = 4;
            ctx->rmenu_is_term = 1;
            ctx->rmenu_x = ctx->mouse_x;
            ctx->rmenu_y = ctx->mouse_y;
            sprach_rmenu_suspend_geometry(ctx);
            sprach_wmenu_toggle(ctx, 1);
            ser_puts("[SPRACH] rmenu: term window menu\n");
            return;
        }
    }
    for (int i = SPRACH_WINDOW_COUNT - 1; i >= 0; i--) {
        struct sprach_window *w = &ctx->wins[i];
        if (w->slot < 0 || w->hidden)
            continue;
        int cw = w->maximized ? SCREEN_W : w->w;
        if (ctx->mouse_x >= w->x && ctx->mouse_x < w->x + cw &&
            ctx->mouse_y >= w->y &&
            ctx->mouse_y < w->y + SPRACH_TITLE_H) {
            ctx->rmenu_mode = 4;
            ctx->rmenu_items = 4;
            ctx->rmenu_win = i;
            ctx->rmenu_x = ctx->mouse_x;
            ctx->rmenu_y = ctx->mouse_y;
            sprach_rmenu_suspend_geometry(ctx);
            sprach_wmenu_toggle(ctx, 1);
            ser_puts("[SPRACH] rmenu: window menu\n");
            return;
        }
    }
    /* Right-click on a window CLIENT area (anything below the title
     * bar) opens nothing: the menu would be painted on the desktop
     * layer and hidden underneath the very window — and an open but
     * invisible menu would then swallow the next left click.  Right
     * buttons inside a client belong to the client, not the WM. */
    if (ctx->term_slot >= 0 && !ctx->term_hidden) {
        struct copland_surface *ts =
            &ctx->shm->surfaces[ctx->term_slot];
        if (ctx->mouse_x >= ts->x &&
            ctx->mouse_x < ts->x + ts->w &&
            ctx->mouse_y >= ts->y + TERM_TITLE_H &&
            ctx->mouse_y < ts->y + ts->h)
            return;
    }
    for (int i = SPRACH_WINDOW_COUNT - 1; i >= 0; i--) {
        struct sprach_window *w = &ctx->wins[i];
        if (w->slot < 0 || w->hidden)
            continue;
        int cw = w->maximized ? SCREEN_W : w->w;
        int ch = w->maximized ? WORK_AREA_H : w->h;
        if (ctx->mouse_x >= w->x && ctx->mouse_x < w->x + cw &&
            ctx->mouse_y >= w->y + SPRACH_TITLE_H &&
            ctx->mouse_y < w->y + ch)
            return;
    }
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (!ctx->shm->surfaces[i].in_use ||
            sprach_slot_is_ours(ctx, i))
            continue;
        struct copland_surface *fs = &ctx->shm->surfaces[i];
        if (fs->w < 50 || fs->h < 50)
            continue;   /* transient half-created surface */
        if (fs->flags & COPLAND_SURF_VISIBLE &&
            ctx->mouse_x >= (int)fs->x &&
            ctx->mouse_x < (int)fs->x + (int)fs->w &&
            ctx->mouse_y >= (int)fs->y &&
            ctx->mouse_y < (int)fs->y + (int)fs->h) {
            ser_puts("[SPRACH] rmenu: foreign window swallowed\n");
            return;
        }
    }
    /* icon cell? */
    for (int a = 0; a < desk_count && a < DESK_ICON_MAX; a++) {
        int cx = DESK_GRID_X + (a % DESK_ICON_COLS) * DESK_CELL_W;
        int cy = DESK_GRID_Y + (a / DESK_ICON_COLS) * DESK_CELL_H;
        if (ctx->mouse_x >= cx && ctx->mouse_x < cx + DESK_CELL_W &&
            ctx->mouse_y >= cy && ctx->mouse_y < cy + DESK_CELL_H) {
            ctx->rmenu_mode = 2;
            ctx->rmenu_items = 2;
            ctx->rmenu_sel_icon = a;
            ctx->rmenu_x = ctx->mouse_x;
            ctx->rmenu_y = ctx->mouse_y;
            sprach_rmenu_suspend_geometry(ctx);
            sprach_desktop_paint(ctx);   /* repaint incl. menu overlay */
            ser_puts("[SPRACH] rmenu: icon menu\n");
            return;
        }
    }
    /* bare wallpaper */
    ctx->rmenu_mode = 1;
    ctx->rmenu_items = 3;
    ctx->rmenu_x = ctx->mouse_x;
    ctx->rmenu_y = ctx->mouse_y;
    sprach_rmenu_suspend_geometry(ctx);
    sprach_desktop_paint(ctx);
    ser_puts("[SPRACH] rmenu: desktop menu\n");
}

/* Left-click while a context menu is open: run the hovered item or
 * close on any miss.  Returns 1 when the click was consumed. */
static int sprach_rmenu_activate(struct sprach_ctx *ctx)
{
    if (!ctx->rmenu_mode)
        return 0;
    int mode = ctx->rmenu_mode;
    int item = -1;
    if (mode == 4) {
        /* Floating surface: hit-test against the surface's ACTUAL
         * on-screen rect (clamped position, screen coords). */
        if (ctx->wmenu_slot >= 0) {
            struct copland_surface *s =
                &ctx->shm->surfaces[ctx->wmenu_slot];
            if (ctx->mouse_x >= (int)s->x &&
                ctx->mouse_x < (int)s->x + WMENU_W &&
                ctx->mouse_y >= (int)s->y &&
                ctx->mouse_y < (int)s->y + WMENU_H)
                item = (ctx->mouse_y - (int)s->y - RMENU_PAD)
                       / RMENU_ITEM_H;
        }
        int rwin = ctx->rmenu_win;
        int rterm = ctx->rmenu_is_term;
        sprach_wmenu_toggle(ctx, 0);
        ctx->rmenu_mode = 0;
        ctx->rmenu_win = -1;
        ctx->rmenu_is_term = 0;
        if (item < 0 || item >= 4)
            return 1;   /* miss = close, swallow */
        /* Unified window actions — the same helpers the title-bar
         * buttons call, so menu and buttons can never drift. */
        if (rterm) {
            if (item == 0)
                sprach_term_minimize(ctx);
            else if (item == 1)
                sprach_term_toggle_max(ctx);
            else if (item == 2)
                sprach_term_close(ctx);
            else
                sprach_term_move_desktop(ctx);
        } else if (rwin >= 0 && rwin < SPRACH_WINDOW_COUNT &&
                   ctx->wins[rwin].slot >= 0) {
            if (item == 0)
                sprach_win_minimize(ctx, rwin);
            else if (item == 1)
                sprach_win_toggle_max(ctx, rwin);
            else if (item == 2)
                sprach_win_close(ctx, rwin);
            else
                sprach_win_move_desktop(ctx, rwin);
        }
        return 1;
    }
    int x = ctx->rmenu_x, y = ctx->rmenu_y - MENUBAR_H;
    int w = RMENU_ITEM_W;
    int h = ctx->rmenu_items * RMENU_ITEM_H + RMENU_PAD * 2;
    if (x + w > SCREEN_W)
        x = SCREEN_W - w;
    if (y + h > WORK_AREA_H)
        y = WORK_AREA_H - h;
    if (ctx->mouse_x >= x && ctx->mouse_x < x + w &&
        ctx->mouse_y - MENUBAR_H >= y &&
        ctx->mouse_y - MENUBAR_H < y + h)
        item = (ctx->mouse_y - MENUBAR_H - y - RMENU_PAD)
               / RMENU_ITEM_H;
    int icon = ctx->rmenu_sel_icon;
    ctx->rmenu_mode = 0;
    ctx->rmenu_sel_icon = -1;
    sprach_desktop_paint(ctx);   /* menu overlay off */
    if (item < 0 || item >= (mode == 2 ? 2 : (mode == 3 ? 6 : 3)))
        return 1;   /* miss = close, swallow */
    if (mode == 2) {
        if (item == 0) {
            /* Open = same path as a normal icon click.  Aim at the
             * rmenu_sel_icon CELL centre, not the menu-item cursor
             * position: the menu is 150px wide but a desktop cell
             * only 76px, so a click near the item's right edge (and
             * every keyboard activation) would otherwise miss the
             * icon hit-test. */
            int omx = ctx->mouse_x, omy = ctx->mouse_y;
            if (icon >= 0 && icon < desk_count) {
                ctx->mouse_x = DESK_GRID_X
                    + (icon % DESK_ICON_COLS) * DESK_CELL_W
                    + DESK_CELL_W / 2;
                ctx->mouse_y = DESK_GRID_Y
                    + (icon / DESK_ICON_COLS) * DESK_CELL_H
                    + DESK_CELL_H / 2;
            }
            if (sprach_desktop_click(ctx))
                ser_puts("[SPRACH] rmenu: open\n");
            ctx->mouse_x = omx;
            ctx->mouse_y = omy;
        } else {
            ser_puts("[SPRACH] rmenu: properties -> ");
            if (icon >= 0 && icon < desk_count)
                ser_puts(lp_apps[icon].path);
            ser_puts("\n");
        }
    } else if (mode == 3) {
        /* theme submenu pick: apply live + persist to /etc/wallpaper */
        gui_wallpaper_set_theme(item);
        sprach_cfg_save(ctx);
        sprach_wallpaper_save();
        sprach_desktop_paint(ctx);
        ser_puts("[SPRACH] rmenu: theme ");
        print_u32((uint32_t)item);
        ser_puts("\n");
    } else {
        if (item == 0) {
            sprach_spawn_terminal(ctx);
        } else if (item == 1) {
            /* Change Wallpaper: open the 6-theme submenu (mode 3)
             * instead of blind-cycling. */
            ctx->rmenu_mode = 3;
            ctx->rmenu_items = 6;
            ctx->rmenu_sel = -1;
            ctx->rmenu_x = ctx->mouse_x;
            ctx->rmenu_y = ctx->mouse_y;
            sprach_desktop_paint(ctx);
            ser_puts("[SPRACH] rmenu: theme menu\n");
        } else {
            sprach_launchpad_toggle(ctx, 1);
        }
    }
    return 1;
}

/* Launch the app under a desktop-icon click (work-area coords). */
static int sprach_desktop_click(struct sprach_ctx *ctx)
{
    if (desk_slot < 0)
        return 0;
    for (int a = 0; a < desk_count && a < DESK_ICON_MAX; a++) {
        int cx = DESK_GRID_X + (a % DESK_ICON_COLS) * DESK_CELL_W;
        int cy = DESK_GRID_Y + (a / DESK_ICON_COLS) * DESK_CELL_H;
        if (ctx->mouse_x >= cx && ctx->mouse_x < cx + DESK_CELL_W &&
            ctx->mouse_y >= cy && ctx->mouse_y < cy + DESK_CELL_H) {
            ser_puts("[SPRACH] desktop icon: launching ");
            ser_puts(lp_apps[a].path);
            ser_puts("\n");
            if (lp_apps[a].path[5] == 't' && lp_apps[a].path[6] == 'e' &&
                lp_apps[a].path[7] == 'r' && lp_apps[a].path[8] == 'm' &&
                lp_apps[a].path[9] == '\0') {
                sprach_spawn_terminal(ctx);
            } else if (lp_apps[a].path[5] == 'm' && lp_apps[a].path[6] == '4' &&
                       lp_apps[a].path[7] == 's' && lp_apps[a].path[8] == 'h' &&
                       lp_apps[a].path[9] == '\0') {
                int pid = musr_sc_fork();
                if (pid == 0) {
                    m4k_spawn("/bin/m4shg", 0);
                    m4k_exit(1);
                }
            } else {
                int pid = musr_sc_fork();
                if (pid == 0) {
                    m4k_spawn(lp_apps[a].path, 0);
                    m4k_exit(1);
                }
            }
            return 1;
        }
    }
    return 0;
}

/* ==== VIRTUAL DESKTOPS ================================================
 * SPRACH_DESKTOPS workspaces.  Each window (and the terminal) carries
 * the desktop it was opened on; switching only toggles surface
 * visibility — nothing is destroyed. */

/* Toggle helpers used by keyboard (Esc) and click handlers. */
void sprach_app_menu_toggle(struct sprach_ctx *ctx, int open)
{
    if (ctx->menu_slot < 0)
        return;
    ctx->menu_open = open;
    if (open) {
        sprach_dismiss_popups(ctx, POP_KEEP_APPMENU);
        ctx->shm->surfaces[ctx->menu_slot].flags |=
            COPLAND_SURF_VISIBLE;
        /* Raise above client windows (low slot would hide it). */
        sprach_raise_surface(ctx, ctx->menu_slot);
        sprach_draw_app_menu(ctx);
        ser_puts("[SPRACH] app menu open\n");
    } else {
        ctx->shm->surfaces[ctx->menu_slot].flags &=
            ~COPLAND_SURF_VISIBLE;
        ser_puts("[SPRACH] app menu closed\n");
    }
    ctx->shm->dirty = 1;
}

void sprach_launchpad_toggle(struct sprach_ctx *ctx, int open)
{
    if (ctx->lp_slot < 0)
        return;
    ctx->lp_open = open;
    if (open) {
        lp_scan();
        lp_query[0] = '\0';
        lp_query_len = 0;
        lp_sel = -1;
        lp_rebuild_visible();
        ctx->shm->surfaces[ctx->lp_slot].flags |=
            COPLAND_SURF_VISIBLE;
        /* Raise above every client window — DIAGNOSTIC: still disabled,
         * bisecting the post-open EXC (EIP lands inside lp_buf).
         * draw stays ENABLED this round. */
        sprach_raise_surface(ctx, ctx->lp_slot);
        sprach_draw_launchpad(ctx);
        ser_puts("[SPRACH] launchpad open\n");
    } else {
        ctx->shm->surfaces[ctx->lp_slot].flags &=
            ~COPLAND_SURF_VISIBLE;
        ser_puts("[SPRACH] launchpad closed\n");
    }
    ctx->shm->dirty = 1;
}

/* Keyboard handler while the launchpad overlay is open.  Consumes:
 *   - printable chars -> append to the substring filter query
 *   - Backspace       -> delete the last query char
 *   - Tab             -> move the keyboard selection to the next
 *     match (wrap-around; arrows never arrive: scancodes without
 *     ASCII are dropped by the keymap, and vi-style letter keys
 *     would collide with filter typing)
 *   - Enter           -> launch the selected (or first) match
 *   - Esc             -> clear the query first, close on second Esc
 * Returns 1 if the key was consumed. */
static int sprach_launchpad_key(struct sprach_ctx *ctx, char ch)
{
    if (!ctx->lp_open)
        return 0;
    if (ch == '\n') {
        int vc = lp_sel >= 0 ? lp_sel : (lp_vis_count > 0 ? 0 : -1);
        if (vc < 0)
            return 1;
        ser_puts("[SPRACH] launchpad: enter at cell ");
        {
            char d[4];
            int p = 0, v = vc;
            do { d[p++] = '0' + (char)(v % 10); v /= 10; } while (v > 0);
            while (p > 0)
                ser_putc(d[--p]);
        }
        ser_puts("\n");
        lp_activate_index(ctx, vc);
        return 1;
    }
    if (ch == 0x1B) {   /* Esc: clear query, else close */
        if (lp_query_len > 0) {
            lp_query[0] = '\0';
            lp_query_len = 0;
            lp_sel = -1;
            lp_rebuild_visible();
            sprach_draw_launchpad(ctx);
            ser_puts("[SPRACH] launchpad: filter cleared\n");
        } else {
            sprach_launchpad_toggle(ctx, 0);
        }
        return 1;
    }
    if (ch == '\b') {
        if (lp_query_len > 0) {
            lp_query_len--;
            lp_query[lp_query_len] = '\0';
            lp_sel = -1;
            lp_rebuild_visible();
            sprach_draw_launchpad(ctx);
        }
        return 1;
    }
    if (ch == '\t') {   /* Tab: next match, wrap around */
        if (lp_vis_count == 0)
            return 1;
        /* Only the cells that fit are drawn, so Tab must wrap within
         * them; the search filter is how apps below the fold are
         * reached. */
        {
            int lp_nav = lp_vis_count < LP_MAX_CELLS
                ? lp_vis_count : LP_MAX_CELLS;
            lp_sel = (lp_sel + 1) % lp_nav;
        }
        ser_puts("[SPRACH] launchpad: select ");
        {
            char d2[4];
            int p = 0, v = lp_sel;
            do { d2[p++] = '0' + (char)(v % 10); v /= 10; } while (v > 0);
            while (p > 0)
                ser_putc(d2[--p]);
        }
        ser_puts("\n");
        sprach_draw_launchpad(ctx);
        return 1;
    }
    /* printable ASCII (no modifiers beyond shift, which the keymap
     * already baked into the char) -> filter query */
    if (ch >= 0x20 && ch < 0x7F) {
        if (lp_query_len < LP_QUERY_MAX) {
            lp_query[lp_query_len++] = ch;
            lp_query[lp_query_len] = '\0';
            lp_sel = -1;
            lp_rebuild_visible();
            sprach_draw_launchpad(ctx);
        }
        return 1;
    }
    return 1;   /* overlay open: swallow everything else */
}

/* Activate the Nth dock entry.  Shared by mouse clicks (through
 * sprach_dock_hit) and by Alt+N, so both follow the same layout the
 * painter uses. */
void sprach_dock_activate(struct sprach_ctx *ctx, int idx)
{
    struct dock_entry e[DOCK_MAX_ENTRIES];
    struct dock_entry *en;
    int n = sprach_dock_entries(ctx, e, DOCK_MAX_ENTRIES);

    if (idx < 0 || idx >= n) {
        ser_puts("[SPRACH] dock: no such entry\n");
        return;
    }
    en = &e[idx];

    if (en->kind == DOCK_LP) {
        sprach_launchpad_toggle(ctx, !ctx->lp_open);
        return;
    }

    if (en->kind == DOCK_PIN) {
        int cat = en->cat;

        if (sp_catalog[cat].w == TERM_WIN_W) {
            if (ctx->term_slot < 0) {
                sprach_spawn_terminal(ctx);
                return;
            }
            if (ctx->term_hidden) {
                ctx->term_hidden = 0;
                ctx->shm->surfaces[ctx->term_slot].flags |=
                    COPLAND_SURF_VISIBLE;
            }
            if (ctx->term_desktop != ctx->desktop_idx)
                sprach_switch_desktop(ctx, ctx->term_desktop);
            ctx->active = -1;
            sprach_raise_surface(ctx, ctx->term_slot);
            focus_fg_slot = -1;
            ctx->shm->dirty = 1;
            ser_puts("[SPRACH] dock: terminal focused\n");
            return;
        }
        /* Already running?  Bring it forward instead of starting a
         * second copy (a second calculator is never what was meant). */
        for (int i = 0; i < SPRACH_CLIENT_MAX; i++) {
            struct sprach_client *c = &ctx->clients[i];
            if (c->slot < 0 || c->app != cat)
                continue;
            sprach_client_restore(ctx, c);
            focus_fg_slot = c->slot;
            ctx->active = -1;
            ser_puts("[SPRACH] dock: app focused (");
            ser_puts(sp_catalog[cat].name);
            ser_puts(")\n");
            return;
        }
        sprach_launch_app(ctx, cat);
        return;
    }

    /* DOCK_WIN: an unpinned running window. */
    {
        struct sprach_client *c = &ctx->clients[en->client];
        if (!c || c->slot < 0)
            return;
        sprach_client_restore(ctx, c);
        focus_fg_slot = c->slot;
        ctx->active = -1;
    }
}

/* Spawn a catalog app.  The child exits immediately after the spawn
 * request, exactly like the Super+E path. */
void sprach_launch_app(struct sprach_ctx *ctx, int cat_idx)
{
    int pid;

    if (cat_idx < 0 || cat_idx >= sp_catalog_n)
        return;
    if (sp_catalog[cat_idx].w == TERM_WIN_W) {
        sprach_spawn_terminal(ctx);
        return;
    }
    if (sp_catalog[cat_idx].w == FM_SURF_W) {
        sprach_launch_fm(ctx);
        return;
    }
    ser_puts("[SPRACH] dock launch: ");
    ser_puts(sp_catalog[cat_idx].path);
    ser_puts("\n");
    pid = musr_sc_fork();
    if (pid == 0) {
        int r = m4k_spawn(sp_catalog[cat_idx].path, 0);
        ser_puts("[SPRACH] launch failed (ret=");
        print_u32((uint32_t)r);
        ser_puts(")\n");
        m4k_exit(1);
    }
    if (pid < 0)
        ser_puts("[SPRACH] launch fork failed\n");
}
void sprach_switch_desktop(struct sprach_ctx *ctx, int desk)
{
    if (desk < 0 || desk >= SPRACH_DESKTOPS || desk == ctx->desktop_idx)
        return;
    ctx->desktop_idx = desk;
    for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
        if (ctx->wins[i].slot < 0)
            continue;
        int vis = (ctx->wins[i].desktop == desk) && !ctx->wins[i].hidden;
        if (vis)
            ctx->shm->surfaces[ctx->wins[i].slot].flags |=
                COPLAND_SURF_VISIBLE;
        else
            ctx->shm->surfaces[ctx->wins[i].slot].flags &=
                ~COPLAND_SURF_VISIBLE;
        /* Show-desktop stays in force across the switch.  The toggle
         * only walked the desktop it was pressed on, so a window on
         * the desktop being entered would otherwise pop up in the
         * middle of "show desktop".  Hide it here too and record it,
         * so the eventual restore brings it back with the rest. */
        if (ctx->show_desktop_mode && vis) {
            ctx->wins[i].hidden = 1;
            ctx->shm->surfaces[ctx->wins[i].slot].flags &=
                ~COPLAND_SURF_VISIBLE;
            ctx->sd_hid_mask |= 1u << i;
        }
    }
    if (ctx->term_slot >= 0) {
        int vis = (ctx->term_desktop == desk) && !ctx->term_hidden;
        if (vis)
            ctx->shm->surfaces[ctx->term_slot].flags |=
                COPLAND_SURF_VISIBLE;
        else
            ctx->shm->surfaces[ctx->term_slot].flags &=
                ~COPLAND_SURF_VISIBLE;
        if (ctx->show_desktop_mode && vis) {
            ctx->term_hidden = 1;
            ctx->shm->surfaces[ctx->term_slot].flags &=
                ~COPLAND_SURF_VISIBLE;
            ctx->sd_hid_mask |= 1u << SPRACH_WINDOW_COUNT;
        }
    }
    /* Client windows: a workspace switch has to take their surfaces
     * with it, otherwise every app stays visible on every desktop and
     * the whole concept is decorative. */
    for (int i = 0; i < SPRACH_CLIENT_MAX; i++) {
        struct sprach_client *c = &ctx->clients[i];
        int vis;
        if (c->slot < 0)
            continue;
        vis = (c->desktop == desk) && !c->hidden;
        if (vis)
            ctx->shm->surfaces[c->slot].flags |= COPLAND_SURF_VISIBLE;
        else
            ctx->shm->surfaces[c->slot].flags &= ~COPLAND_SURF_VISIBLE;
        if (ctx->show_desktop_mode && vis) {
            c->hidden = 1;
            ctx->shm->surfaces[c->slot].flags &=
                ~COPLAND_SURF_VISIBLE;
            ctx->sd_surf_mask |= 1u << c->slot;
        }
    }
    ctx->last_tbar_active = -999;   /* dock indicator follows */
    sprach_draw_menubar(ctx);
    ctx->shm->dirty = 1;

    /* Workspace switch notice.  Without it the desktop simply becomes
     * empty: the only other cue is a 6-px dot in the menubar, and a
     * window that "disappeared" with no explanation reads as a crash.
     * Say which desktop and how much is on it — both are facts the WM
     * already has. */
    {
        char t[24];
        char b[44];
        int k = 0, nwin = 0, i;

        t[k++] = 'D'; t[k++] = 'e'; t[k++] = 's'; t[k++] = 'k';
        t[k++] = 't'; t[k++] = 'o'; t[k++] = 'p'; t[k++] = ' ';
        t[k++] = (char)('1' + desk);
        t[k] = '\0';

        for (i = 0; i < SPRACH_WINDOW_COUNT; i++)
            if (ctx->wins[i].slot >= 0 && ctx->wins[i].desktop == desk)
                nwin++;
        if (ctx->term_slot >= 0 && ctx->term_desktop == desk)
            nwin++;
        for (i = 0; i < SPRACH_CLIENT_MAX; i++)
            if (ctx->clients[i].slot >= 0 && ctx->clients[i].desktop == desk)
                nwin++;

        k = 0;
        b[k++] = '0' + (char)(nwin % 10);
        b[k++] = ' ';
        b[k++] = 'w'; b[k++] = 'i'; b[k++] = 'n'; b[k++] = 'd';
        b[k++] = 'o'; b[k++] = 'w';
        if (nwin != 1)
            b[k++] = 's';
        b[k] = '\0';
        if (nwin >= 10) {              /* two digits: rebuild */
            k = 0;
            b[k++] = '0' + (char)(nwin / 10);
            b[k++] = '0' + (char)(nwin % 10);
            b[k++] = ' ';
            b[k++] = 'w'; b[k++] = 'i'; b[k++] = 'n'; b[k++] = 'd';
            b[k++] = 'o'; b[k++] = 'w'; b[k++] = 's';
            b[k] = '\0';
        }
        sprach_notify(ctx, t, b);
    }

    ser_puts("[SPRACH] desktop ");
    print_u32((uint32_t)(desk + 1));
    ser_puts("\n");
}


/* ── Z-order: raise a surface slot to the top of the window stack ──
 * Excludes the menubar and taskbar slots; any other in-use surface is
 * a window and may swap.  Used for both Sprach-owned windows and the
 * terminal client surface. */

void sprach_raise_surface(struct sprach_ctx *ctx, int slot)
{
    if (slot < 0 || slot >= COPLAND_MAX_SURFACES)
        return;
    if (!ctx->shm->surfaces[slot].in_use)
        return;

    int top = -1;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
        if (ctx->shm->surfaces[i].in_use &&
            i != ctx->taskbar_slot &&
            i != ctx->menubar_slot &&
            i != desk_slot)
            top = i;
    if (top < 0 || top == slot)
        return;

    /* Move, don't swap.  The legacy implementation swapped the raised
     * surface with the top slot — but the top slot is often a CLIENT
     * window (terminal / fm / guiapp) whose process caches its slot
     * number; pushing it down made the client watch a surface it no
     * longer owned (terminal then killed its shell when the displaced
     * slot was closed).  Relocate the raised surface into the highest
     * FREE slot above `top` instead; only fall back to the legacy
     * swap when every slot above `top` is occupied. */
    int f = -1;
    for (int i = COPLAND_MAX_SURFACES - 1; i > top; i--)
        if (!ctx->shm->surfaces[i].in_use) {
            f = i;
            break;
        }

    int swapped = 0;

    if (f >= 0) {
        ctx->shm->surfaces[f] = ctx->shm->surfaces[slot];
        ctx->shm->surfaces[slot].in_use = 0;
        if (slot < 32)
            focus_seen_mask &= ~(1u << slot);
    } else {
        /* legacy swap (last resort) */
        struct copland_surface tmp = ctx->shm->surfaces[top];
        ctx->shm->surfaces[top] = ctx->shm->surfaces[slot];
        ctx->shm->surfaces[slot] = tmp;
        f = top;
        swapped = 1;
        if (slot < 32)
            focus_seen_mask |= (1u << slot);   /* client relocated */
    }

    /* Re-point every tracked owner in ONE pass.
     *
     * This used to be two blocks: first "top -> slot" (the displaced
     * surface in the swap case), then "slot -> f" (the raised one).
     * The second block re-matched whatever the first had just moved to
     * `slot`, so after a swap both owners ended up on the same slot.
     * Symptom: opening "About This PC" while the app menu was down put
     * the panel at slot 15, then closing the menu — which still pointed
     * at 15 — cleared the panel's VISIBLE bit, so the panel never
     * appeared on screen even though it had been painted.  One mapping,
     * applied once, or the identities cannot be trusted. */
    for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
        int v = ctx->wins[i].slot;
        if (v == slot)
            ctx->wins[i].slot = f;
        else if (swapped && v == top)
            ctx->wins[i].slot = slot;
    }
    for (int i = 0; i < SPRACH_CLIENT_MAX; i++) {
        int v = ctx->clients[i].slot;
        if (v < 0)
            continue;
        if (v == slot)
            ctx->clients[i].slot = f;
        else if (swapped && v == top)
            ctx->clients[i].slot = slot;
    }
    if (ctx->term_slot == slot)
        ctx->term_slot = f;
    else if (swapped && ctx->term_slot == top)
        ctx->term_slot = slot;
    if (ctx->clock_slot == slot)
        ctx->clock_slot = f;
    else if (swapped && ctx->clock_slot == top)
        ctx->clock_slot = slot;
    if (ctx->toast_slot == slot)
        ctx->toast_slot = f;
    else if (swapped && ctx->toast_slot == top)
        ctx->toast_slot = slot;
    if (ctx->menu_slot == slot)
        ctx->menu_slot = f;
    else if (swapped && ctx->menu_slot == top)
        ctx->menu_slot = slot;
    if (ctx->lp_slot == slot)
        ctx->lp_slot = f;
    else if (swapped && ctx->lp_slot == top)
        ctx->lp_slot = slot;
    if (ctx->panel_slot == slot)
        ctx->panel_slot = f;
    else if (swapped && ctx->panel_slot == top)
        ctx->panel_slot = slot;
    if (ctx->wmenu_slot == slot)
        ctx->wmenu_slot = f;
    else if (swapped && ctx->wmenu_slot == top)
        ctx->wmenu_slot = slot;
    if (ctx->mbmenu_slot == slot)
        ctx->mbmenu_slot = f;
    else if (swapped && ctx->mbmenu_slot == top)
        ctx->mbmenu_slot = slot;
    if (ctx->sw_slot == slot)
        ctx->sw_slot = f;
    else if (swapped && ctx->sw_slot == top)
        ctx->sw_slot = slot;
    if (focus_fg_slot == slot)
        focus_fg_slot = f;
    else if (swapped && focus_fg_slot == top)
        focus_fg_slot = slot;

    /* A client window has no process-local slot cache, but the
     * registry does: if the surface we just relocated is a tracked
     * client, the sticky keyboard binding (width -> app) must follow
     * it, or the next frame treats the window as an unknown app.  The
     * lookup is by the NEW slot: clients[] was already re-pointed
     * above, and the slot the surface left may now belong to the
     * surface it swapped with. */
    {
        struct sprach_client *c = sprach_client_by_slot(ctx, f);
        if (c && f < COPLAND_MAX_SURFACES) {
            ga_slot_app[f] = c->app >= 0 ? (int16_t)c->app : -1;
            ga_slot_app[slot] = -1;
        }
    }
    if (f < 32)
        focus_seen_mask |= (1u << f);
}

void sprach_raise_window(struct sprach_ctx *ctx, int idx)
{
    struct sprach_window *w = &ctx->wins[idx];
    if (w->slot < 0)
        return;
    if (w->slot >= COPLAND_MAX_SURFACES)
        return;
    /* raise_surface now re-points w->slot itself (move-to-free-slot
     * strategy; the old mirror-fix duplicated that bookkeeping). */
    sprach_raise_surface(ctx, w->slot);
}

/* ── Focus policy helpers ──
 * Uniform activate+raise for every focus change, each with a serial
 * log the QEMU probes assert on ("[SPRACH] FOCUS ...").  "Foreign"
 * below = a Copland client surface the WM does not own (terminal,
 * fm, guiapp clients, altr2). */

/* Focus a foreign client surface: make it visible, raise it to the
 * top of the z-order and deactivate our demo windows. */
static void sprach_focus_foreign(struct sprach_ctx *ctx, int slot)
{
    if (slot < 0 || slot >= COPLAND_MAX_SURFACES)
        return;
    if (!ctx->shm->surfaces[slot].in_use)
        return;
    ctx->shm->surfaces[slot].flags |= COPLAND_SURF_VISIBLE;
    sprach_raise_surface(ctx, slot);
    ctx->active = -1;
    ctx->last_tbar_active = -999;
    ctx->shm->dirty = 1;
}

/* Focus fallback after the foreground window closed, minimized or
 * vanished: top-most visible demo window, else the terminal, else
 * none.  NOTE: deliberately does NOT raise — raise is implemented by
 * slot-swap, and clients (terminal/fm/guiapp) cache their slot number,
 * so swapping a client surface down breaks the client (it then watches
 * a slot it no longer owns).  The fallback window is visible by
 * definition; key routing for demo windows uses ctx->active, not the
 * z-order, so focus and input stay coherent without the raise. */
static void sprach_focus_fallback(struct sprach_ctx *ctx)
{
    ctx->active = -1;
    ctx->last_tbar_active = -999;
    ctx->shm->dirty = 1;
    for (int j = SPRACH_WINDOW_COUNT - 1; j >= 0; j--) {
        if (ctx->wins[j].slot >= 0 && !ctx->wins[j].hidden) {
            ctx->active = j;
            ser_puts("[SPRACH] FOCUS FALLBACK window ");
            print_u32((uint32_t)j);
            ser_puts("\n");
            return;
        }
    }
    if (ctx->term_slot >= 0 && !ctx->term_hidden) {
        ser_puts("[SPRACH] FOCUS FALLBACK terminal\n");
        return;
    }
    /* Focus-policy fix (2026-09-19): after the foreground window is
     * gone there may still be a foreign CLIENT window (fm / guiapp
     * suite / altr2) left on screen — the old policy dropped focus
     * entirely ("FALLBACK none") even though a visible window could
     * take it.  Activate the top-most visible non-chrome client
     * surface (raise is NOT needed: it is already top-most among
     * the survivors, and raise relocates slots behind client
     * processes' backs).  ctx->active stays -1 = "foreign has
     * focus", which routes keystrokes via ga_key/FM top-most
     * dispatch — coherent with the click-to-focus policy. */
    for (int i = COPLAND_MAX_SURFACES - 1; i >= 0; i--) {
        if (!ctx->shm->surfaces[i].in_use ||
            !(ctx->shm->surfaces[i].flags & COPLAND_SURF_VISIBLE))
            continue;
        if (sprach_slot_is_ours(ctx, i))
            continue;
        ser_puts("[SPRACH] FOCUS FALLBACK app ");
        print_u32((uint32_t)ctx->shm->surfaces[i].w);
        ser_puts("x");
        print_u32((uint32_t)ctx->shm->surfaces[i].h);
        ser_puts("\n");
        return;
    }
    ser_puts("[SPRACH] FOCUS FALLBACK none\n");
}

/* ── Mouse input ── *
 *
 * Cursor-only moves: call m4k_update_cursor() (kernel-level hardware
 * cursor, NO flip needed).  Button actions: set shm->dirty = 1
 * individually to trigger exactly one Copland composite. */

void sprach_handle_mouse(struct sprach_ctx *ctx)
{
    struct m4k_mouse_event ev;
    int cursor_moved = 0;

    while (m4k_get_mouse_event(&ev)) {
        /* Raw deltas are consumed here only for the moved/click edge
         * detection; the ABSOLUTE position comes from the kernel mouse
         * driver (single source of truth — 2x ballistics + screen
         * clamp applied there), so hit-testing can never drift from
         * the visible cursor. */
        if (ev.dx || ev.dy)
            cursor_moved = 1;

        /* Right button: conditional context menu (icon vs wallpaper),
         * same edge-trigger discipline as the left button.  Checked
         * FIRST so an L+R chord (how the QEMU HMP test path injects
         * the right bit) opens the menu instead of left-clicking
         * through it. */
        if (ev.buttons & 2) {
            if (!ctx->btn2_was_down) {
                m4k_get_mouse_pos(&ctx->mouse_x, &ctx->mouse_y);
                sprach_handle_rclick(ctx);
            }
            ctx->btn2_was_down = 1;
        } else {
            ctx->btn2_was_down = 0;
        }

        if ((ev.buttons & 1) && !(ev.buttons & 2)) {
            /* Edge-trigger: fire the click only on the press edge, not on
             * every event that still carries the held button (trailing
             * move events would otherwise double-fire toggle actions). */
            if (!ctx->btn_was_down) {
                m4k_get_mouse_pos(&ctx->mouse_x, &ctx->mouse_y);
                /* An open context menu consumes ANY left click first:
                 * item hit runs it, any miss closes it. */
                if (sprach_rmenu_activate(ctx)) {
                    ctx->btn_was_down = 1;
                    continue;
                }
                sprach_handle_click(ctx);
            }
            ctx->btn_was_down = 1;
        } else {
            ctx->btn_was_down = 0;
        }

        /* Mouse wheel: forward to the focused terminal as the same
         * internal codes PageUp/PageDown use (0x01/0x02) — one notch
         * scrolls a viewport page of scrollback. */
        if (ev.dz && ctx->active < 0 && ctx->term_slot >= 0) {
            if ((int8_t)ev.dz < 0)
                sprach_terminal_key(ctx, 0x01);   /* wheel up */
            else
                sprach_terminal_key(ctx, 0x02);   /* wheel down */
        }

        /* Pointer delivery to the focused guiapp client: press,
         * release and drags go into the shared event cell.  Without
         * this every button drawn inside a client window was dead. */
        {
            static uint32_t ga_lb;
            uint32_t lb = (ev.buttons & 1) ? 1u : 0u;
            struct sprach_client *gc =
                sprach_client_by_slot(ctx, focus_fg_slot);

            if (gc && gc->slot >= 0 && !gc->hidden &&
                gc->slot < COPLAND_MAX_SURFACES) {
                struct copland_surface *cs =
                    &ctx->shm->surfaces[gc->slot];
                int clx, cly;
                m4k_get_mouse_pos(&ctx->mouse_x, &ctx->mouse_y);
                clx = ctx->mouse_x - (int)cs->x;
                cly = ctx->mouse_y - (int)cs->y;
                if (clx >= 0 && clx < (int)cs->w &&
                    cly >= 0 && cly < (int)cs->h) {
                    if (lb != ga_lb || (lb && (ev.dx || ev.dy)))
                        sprach_ga_mouse_post(clx, cly, lb);
                } else if (ga_lb && !lb) {
                    sprach_ga_mouse_post(clx, cly, 0);
                }
            }
            ga_lb = lb;
        }

        /* Same cell, second recipient: the terminal.  It is not a
         * guiapp client (Sprach owns its chrome and posts keystrokes
         * through its own mailbox), but it owns a scrollbar in the
         * right margin and Sprach owns the pointer — without this the
         * bar would be decoration.  Gated on `active < 0`, which is
         * how the rest of this file spells "the terminal has focus"
         * (see the wheel handling above): posting while a client
         * window is focused would scroll a terminal nobody touched. */
        if (ctx->active < 0 && ctx->term_slot >= 0) {
            static uint32_t term_lb;
            uint32_t lb = (ev.buttons & 1) ? 1u : 0u;
            struct copland_surface *ts =
                &ctx->shm->surfaces[ctx->term_slot];

            if (ts->in_use) {
                int tlx, tly;
                m4k_get_mouse_pos(&ctx->mouse_x, &ctx->mouse_y);
                tlx = ctx->mouse_x - (int)ts->x;
                tly = ctx->mouse_y - (int)ts->y;
                if (tlx >= 0 && tlx < (int)ts->w &&
                    tly >= 0 && tly < (int)ts->h) {
                    if (lb != term_lb || (lb && (ev.dx || ev.dy)))
                        sprach_ga_mouse_post(tlx, tly, lb);
                } else if (term_lb && !lb) {
                    sprach_ga_mouse_post(tlx, tly, 0);
                }
            }
            term_lb = lb;
        }
    }

    /* Keep the cached absolute position fresh for painting/hover even
     * when no click happened. */
    if (cursor_moved)
        m4k_get_mouse_pos(&ctx->mouse_x, &ctx->mouse_y);

    /* Dock hover tracking (taskbar-hover-preview): hit-test the fresh
     * absolute cursor position against the dock icons every time the
     * cursor moved.  sprach_taskbar_dirty() picks up the change and
     * schedules a taskbar repaint (highlight plate + title tooltip). */
    /* While a context menu is open the hover highlight must track
     * the cursor live (menus used to paint the hovered item only
     * once at open, so moving the mouse never refreshed it).  Both
     * variants repaint on cursor move while open: mode 4 via its
     * floating surface, 1-3 via the desktop overlay. */
    if (cursor_moved && ctx->rmenu_mode == 4 &&
        ctx->wmenu_slot >= 0) {
        struct copland_surface *ms =
            &ctx->shm->surfaces[ctx->wmenu_slot];
        int hv = -1;
        if (ctx->mouse_x >= (int)ms->x &&
            ctx->mouse_x < (int)ms->x + WMENU_W &&
            ctx->mouse_y >= (int)ms->y &&
            ctx->mouse_y < (int)ms->y + WMENU_H)
            hv = (ctx->mouse_y - (int)ms->y - RMENU_PAD)
                 / RMENU_ITEM_H;
        if (hv >= 3)
            hv = -1;
        if (hv != ctx->rmenu_hover) {
            ctx->rmenu_hover = hv;
            sprach_draw_wmenu(ctx);
            ser_puts("[SPRACH] wmenu hover ");
            if (hv < 0) {
                ser_puts("none\n");
            } else {
                ser_putc('0' + (char)hv);
                ser_puts("\n");
            }
        }
    } else if (cursor_moved && ctx->rmenu_mode) {
        sprach_desktop_paint(ctx);
    }

    if (cursor_moved && ctx->mbmenu_open >= 1 &&
        ctx->mbmenu_slot >= 0) {
        /* Menubar dropdown hover: the highlight used to be painted once
         * at open time and never moved, so the bar of blue sat on the
         * first item no matter where the cursor was. */
        struct copland_surface *ms =
            &ctx->shm->surfaces[ctx->mbmenu_slot];
        int hv = -1;
        if (ctx->mouse_x >= (int)ms->x &&
            ctx->mouse_x < (int)ms->x + MBMENU_W &&
            ctx->mouse_y >= (int)ms->y &&
            ctx->mouse_y < (int)ms->y + (int)ms->h)
            hv = (ctx->mouse_y - (int)ms->y - MBMENU_PAD)
                 / MBMENU_ITEM_H;
        if (hv >= ctx->mbmenu_n)
            hv = -1;
        if (hv >= 0 && !sprach_mb_item_enabled(ctx, ctx->mbmenu_open, hv))
            hv = -1;                  /* disabled rows never highlight */
        if (hv != ctx->mbmenu_hover) {
            ctx->mbmenu_hover = hv;
            sprach_draw_mbmenu(ctx);
        }
    }

    if (cursor_moved) {
        int hv = sprach_dock_hit(ctx, ctx->mouse_x, ctx->mouse_y);
        if (hv != ctx->dock_hover) {
            ctx->dock_hover = hv;
            ser_puts("[SPRACH] dock hover ");
            if (hv < 0) {
                ser_puts("none\n");
            } else {
                char d[4];
                int p = 0, v = hv;
                do { d[p++] = '0' + (char)(v % 10); v /= 10; } while (v > 0);
                while (p > 0)
                    ser_putc(d[--p]);
                ser_puts("\n");
            }
        }
    }

    /* Title-bar drag: while the left button is held on a window's
     * title bar, every cursor move re-positions that window so the
     * grab offset stays constant.  The surface follows directly
     * (x/y only — buffer and size don't change) plus a MOVE command
     * so Copland recomposites.  Skipped while a context menu is
     * open (sprach_rmenu_suspend_geometry already killed the
     * interaction; this belt-and-braces check keeps geometry frozen
     * even if a future menu path forgets to call it). */
    if (cursor_moved && !ctx->rmenu_mode && ctx->drag_win >= 0) {
        struct sprach_window *dw = &ctx->wins[ctx->drag_win];
        if (dw->slot >= 0 && !dw->hidden) {
            int nx = ctx->mouse_x - ctx->drag_dx;
            int ny = ctx->mouse_y - ctx->drag_dy;
            /* clamp: keep the title bar reachable inside the work
             * area — the user must always be able to grab it again */
            if (nx < -dw->w + 40)
                nx = -dw->w + 40;
            if (nx > SCREEN_W - 40)
                nx = SCREEN_W - 40;
            if (ny < WORK_AREA_Y)
                ny = WORK_AREA_Y;
            if (ny > SCREEN_H - TASKBAR_H - SPRACH_TITLE_H)
                ny = SCREEN_H - TASKBAR_H - SPRACH_TITLE_H;
            if (nx != dw->x || ny != dw->y) {
                dw->x = nx;
                dw->y = ny;
                ctx->shm->surfaces[dw->slot].x = nx;
                ctx->shm->surfaces[dw->slot].y = ny;
                copland_cmd_push(ctx->shm,
                                 COPLAND_CMD_MOVE_SURFACE,
                                 dw->slot, nx, ny, 0, 0, 0);
                ctx->shm->dirty = 1;
            }
        } else {
            ctx->drag_win = -1;
        }
    }

    /* Button release ends the drag (leave the window where it is). */
    if (!ctx->btn_was_down && ctx->drag_win >= 0)
        ctx->drag_win = -1;
    if (!ctx->btn_was_down && ctx->term_drag) {
        ctx->term_drag = 0;
        ser_puts("[SPRACH] TERM DRAG END\n");
    }
    if (!ctx->btn_was_down && ctx->client_drag_slot >= 0) {
        ctx->client_drag_slot = -1;
        ser_puts("[SPRACH] CLIENT DRAG END\n");
    }

    /* ── Corner-drag resize: while the left button is held in the
     * bottom-right grip zone, every cursor move re-sizes the
     * window so the corner tracks the cursor.  The paint code
     * writes through w->w/w->h strides, so a fresh paint after
     * each geometry change keeps the buffer consistent (the
     * maximize backing store is full-screen sized, so any
     * user-reachable geometry fits). */
    if (cursor_moved && !ctx->rmenu_mode && ctx->resize_win >= 0) {
        struct sprach_window *rw = &ctx->wins[ctx->resize_win];
        if (rw->slot >= 0 && !rw->hidden && !rw->maximized) {
            int ax = ctx->resize_axis;
            /* Start from the live rect and move only the edges the
             * grab selected; the opposite edges stay pinned, which is
             * what lets a left/top drag move the origin while the
             * window grows away from the cursor. */
            int nx = rw->x, ny = rw->y, nw = rw->w, nh = rw->h;
            int fixed_r = rw->x + rw->w;
            int fixed_b = rw->y + rw->h;
            if (ax == 0 || ax == 1 || ax == 6)
                nw = ctx->mouse_x - rw->x + ctx->resize_dw;
            if (ax == 0 || ax == 2 || ax == 7)
                nh = ctx->mouse_y - rw->y + ctx->resize_dh;
            if (ax == 3 || ax == 5 || ax == 7) {
                nx = ctx->mouse_x - ctx->resize_dl;
                nw = fixed_r - nx;
            }
            if (ax == 4 || ax == 5 || ax == 6) {
                ny = ctx->mouse_y - ctx->resize_dt;
                nh = fixed_b - ny;
            }
            /* Clip the rect to the work area first, then apply the
             * minimums (the 3 title buttons must always fit).  The
             * floors win when less room remains, exactly as before. */
            int area_r = SCREEN_W;
            int area_b = WORK_AREA_Y + WORK_AREA_H;
            if (nx < 0) {
                nw += nx;
                nx = 0;
            }
            if (ny < WORK_AREA_Y) {
                nh += ny - WORK_AREA_Y;
                ny = WORK_AREA_Y;
            }
            if (nx + nw > area_r)
                nw = area_r - nx;
            if (ny + nh > area_b)
                nh = area_b - ny;
            if (nw < 120) nw = 120;
            if (nh < SPRACH_TITLE_H + 40)
                nh = SPRACH_TITLE_H + 40;
            if (nx != rw->x || ny != rw->y ||
                nw != rw->w || nh != rw->h) {
                int idx = (int)(rw - ctx->wins);
                struct copland_surface *s =
                    &ctx->shm->surfaces[rw->slot];
                rw->buf = maximize_bufs[idx];
                rw->x = nx;
                rw->y = ny;
                rw->w = nw;
                rw->h = nh;
                s->x = nx;
                s->y = ny;
                s->w = nw;
                s->h = nh;
                s->buffer_ptr = (uint32_t)(uintptr_t)rw->buf;
                sprach_paint_window(ctx, rw);
                copland_cmd_push(ctx->shm,
                                 COPLAND_CMD_RESIZE_SURFACE,
                                 rw->slot, nw, nh, 0, 0, 0);
                copland_cmd_push(ctx->shm,
                                 COPLAND_CMD_MOVE_SURFACE,
                                 rw->slot, nx, ny, 0, 0, 0);
                ctx->shm->dirty = 1;
            }
        } else {
            ctx->resize_win = -1;
        }
    }
    if (!ctx->btn_was_down && ctx->resize_win >= 0) {
        ctx->resize_win = -1;
        ser_puts("[SPRACH] RESIZE END\n");
    }

    /* Terminal drag: same tracking, but on the Copland surface. */
    if (cursor_moved && !ctx->rmenu_mode && ctx->term_drag &&
        ctx->term_slot >= 0) {
        struct copland_surface *ts =
            &ctx->shm->surfaces[ctx->term_slot];
        if (ts->in_use && !ctx->term_maximized) {
            int nx = ctx->mouse_x - ctx->term_drag_dx;
            int ny = ctx->mouse_y - ctx->term_drag_dy;
            if (nx < -ts->w + 40)
                nx = -ts->w + 40;
            if (nx > SCREEN_W - 40)
                nx = SCREEN_W - 40;
            if (ny < WORK_AREA_Y)
                ny = WORK_AREA_Y;
            if (ny > SCREEN_H - TASKBAR_H - SPRACH_TITLE_H)
                ny = SCREEN_H - TASKBAR_H - SPRACH_TITLE_H;
            if (nx != (int)ts->x || ny != (int)ts->y) {
                ts->x = nx;
                ts->y = ny;
                copland_cmd_push(ctx->shm,
                                 COPLAND_CMD_MOVE_SURFACE,
                                 ctx->term_slot, nx, ny, 0, 0, 0);
                ctx->shm->dirty = 1;
            }
        } else {
            ctx->term_drag = 0;
        }
    }

    /* Client-surface drag (every foreign window that is not the
     * terminal): same 1:1 tracking, clamped so the title bar always
     * stays grabbable on screen. */
    if (cursor_moved && !ctx->rmenu_mode && ctx->client_drag_slot >= 0) {
        int cs = ctx->client_drag_slot;
        if (cs < COPLAND_MAX_SURFACES &&
            ctx->shm->surfaces[cs].in_use) {
            struct copland_surface *csf = &ctx->shm->surfaces[cs];
            int nx = ctx->mouse_x - ctx->client_drag_dx;
            int ny = ctx->mouse_y - ctx->client_drag_dy;
            if (nx < -(int)csf->w + 40)
                nx = -(int)csf->w + 40;
            if (nx > SCREEN_W - 40)
                nx = SCREEN_W - 40;
            if (ny < WORK_AREA_Y)
                ny = WORK_AREA_Y;
            if (ny > SCREEN_H - TASKBAR_H - SPRACH_TITLE_H)
                ny = SCREEN_H - TASKBAR_H - SPRACH_TITLE_H;
            if (nx != (int)csf->x || ny != (int)csf->y) {
                csf->x = nx;
                csf->y = ny;
                copland_cmd_push(ctx->shm, COPLAND_CMD_MOVE_SURFACE,
                                 cs, nx, ny, 0, 0, 0);
                ctx->shm->dirty = 1;
            }
        } else {
            ctx->client_drag_slot = -1;
        }
    }

    /* Advance the open/close glide (every call = every main-loop
     * tick, ~5 ms; self-cancels if the user grabbed the window). */
    sprach_anim_tick(ctx);

    if (cursor_moved)
        m4k_update_cursor();
}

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
            int had_focus = (ctx->active < 0);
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
        /* Raise it to the top immediately: the terminal is the newest
         * window and must composite above the demo windows (Copland
         * renders by slot order; without this the demo windows stay
         * on top of the freshly registered terminal surface). */
        ctx->active = -1;
        sprach_raise_surface(ctx, i);
        ctx->last_tbar_active = -999;
        ctx->shm->dirty = 1;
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
            if (closed_age[s] < 60) {
                closed_age[s]++;
                continue;
            }
            closed_age[s] = 0;
            copland_cmd_push(ctx->shm, COPLAND_CMD_DESTROY_SURFACE,
                             s, 0, 0, 0, 0, 0);
            ser_puts("[SPRACH] reap closed surface ");
            print_u32((uint32_t)s);
            ser_puts("\n");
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

        if (!sf->in_use || !sf->buffer_ptr)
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


void sprach_client_close(struct sprach_ctx *ctx, struct sprach_client *c)
{
    if (!c || c->slot < 0)
        return;
    /* guiapp clients poll COPLAND_SURF_CLOSED and exit on their own,
     * so this is a graceful request, not a kill.  Clearing VISIBLE as
     * well gets the window off screen immediately, before the app has
     * had a chance to notice. */
    ctx->shm->surfaces[c->slot].flags &= ~COPLAND_SURF_VISIBLE;
    ctx->shm->surfaces[c->slot].flags |= COPLAND_SURF_CLOSED;
    sprach_desktop_paint(ctx);
    ctx->shm->dirty = 1;
    ser_puts("[SPRACH] CLIENT CLOSE slot=");
    print_u32((uint32_t)c->slot);
    ser_puts("\n");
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
        focus_fg_slot = ctx->term_slot >= 0 && i == ctx->term_slot
                            ? -1 : i;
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
static void sprach_terminal_key(struct sprach_ctx *ctx, unsigned char ch)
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
#define FM_MAILBOX_BASE     0x00610000
#define FM_MAILBOX_MAGIC    0x464D4B31u   /* "FMK1" */
#define FM_MAILBOX_SIZE     64

struct sprach_fm_mailbox {
    uint32_t magic;
    uint32_t write_idx;
    uint32_t read_idx;
    unsigned char buf[FM_MAILBOX_SIZE];
};

/* Forward one keystroke to the FM if it runs and owns the top-most
 * surface.  Returns 1 when the key was consumed (or dropped on a full
 * ring), 0 when the FM should not receive it. */
static int sprach_fm_key(struct sprach_ctx *ctx, unsigned char ch)
{
    volatile struct sprach_fm_mailbox *mb =
        (volatile struct sprach_fm_mailbox *)FM_MAILBOX_BASE;
    if (mb->magic != FM_MAILBOX_MAGIC)
        return 0;                     /* FM not running */
    /* Top-most non-chrome surface must be a foreign FM-sized window */
    int top = -1;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
        if (ctx->shm->surfaces[i].in_use &&
            i != ctx->taskbar_slot && i != ctx->menubar_slot)
            top = i;
    if (top < 0 || ctx->shm->surfaces[top].w != FM_SURF_W)
        return 0;
    if (top == ctx->term_slot || top == ctx->clock_slot ||
        top == ctx->menu_slot || top == ctx->lp_slot)
        return 0;
    for (int i = 0; i < SPRACH_WINDOW_COUNT; i++)
        if (ctx->wins[i].slot == top)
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
static void sprach_show_desktop(struct sprach_ctx *ctx)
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
static void sprach_dismiss_popups(struct sprach_ctx *ctx, int keep)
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
static void sprach_mbmenu_close(struct sprach_ctx *ctx)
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

static void sprach_mbmenu_open_at(struct sprach_ctx *ctx, int idx)
{
    if (idx < 1 || idx > SPRACH_MBMENU_COUNT)
        return;
    if (ctx->mbmenu_open == idx) {
        sprach_mbmenu_close(ctx);
        return;
    }
    sprach_dismiss_popups(ctx, POP_KEEP_MBMENU);
    ctx->mbmenu_open = idx;
    ctx->mbmenu_n = sprach_mb_count(ctx, idx);
    ctx->mbmenu_x = sprach_mb_title_x(idx - 1) - 6;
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
    ser_puts(mb_titles[idx - 1]);
    ser_puts("\n");
}

static void sprach_mbmenu_activate(struct sprach_ctx *ctx, int mi)
{
    int which = ctx->mbmenu_open;
    int idx = (ctx->active >= 0) ? ctx->active : -1;

    if (!sprach_mb_item_enabled(ctx, which, mi)) {
        sprach_mbmenu_close(ctx);
        return;
    }
    sprach_mbmenu_close(ctx);

    if (which == 1) {                    /* Window */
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
    if (which == 2) {                    /* Desktop */
        if (mi >= 0 && mi < SPRACH_DESKTOPS)
            sprach_switch_desktop(ctx, mi);
        else if (mi == SPRACH_DESKTOPS)
            sprach_show_desktop(ctx);
        return;
    }
    if (which == 3) {                    /* Help */
        if (mi == 0)
            sprach_app_panel_toggle(ctx, 1, APP_PANEL_SHORTCUTS);
        else if (mi == 1)
            sprach_app_panel_toggle(ctx, 1, APP_PANEL_ABOUT);
        return;
    }
}

/* Super+E: launch /bin/fm (or focus it via Alt+Tab-style raise if
 * its mailbox is already registered). */
static void sprach_launch_fm(struct sprach_ctx *ctx)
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

static int sprach_ga_key(struct sprach_ctx *ctx, unsigned char ch,
                        uint32_t mods)
{
    /* Ctrl chord → control code: the kernel keymap delivers raw
     * ASCII (Ctrl+S arrives as 's'), but guiapp clients expect the
     * classic control codes (0x13 = Ctrl+S).  Translate here, at
     * the single dispatch point, so every ga app gets them. */
    if ((mods & 0x02u) && ch >= 'a' && ch <= 'z')
        ch = (unsigned char)(ch - 'a' + 1);
    if ((mods & 0x02u) && ch == ' ')
        ch = 0x00;
    /* Ctrl+Tab is the one chord whose control code is not derived from
     * its letter (Tab is already 0x09); the editor's next-tab shortcut
     * has always expected 0x09 there, and nothing else can produce it
     * now that the kernel stopped inventing codes. */
    if ((mods & 0x02u) && ch == '\t')
        ch = 0x09;

    /* top-most non-chrome surface */
    int top = -1;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
        if (ctx->shm->surfaces[i].in_use &&
            i != ctx->taskbar_slot && i != ctx->menubar_slot)
            top = i;
    if (top < 0)
        return 0;
    if (top == ctx->term_slot || top == ctx->clock_slot ||
        top == ctx->menu_slot || top == ctx->lp_slot)
        return 0;
    for (int i = 0; i < SPRACH_WINDOW_COUNT; i++)
        if (ctx->wins[i].slot == top)
            return 0;

    int app = (top < COPLAND_MAX_SURFACES) ? ga_slot_app[top] : -1;
    if (app < 0)
        app = sprach_app_for_width((int)ctx->shm->surfaces[top].w);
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
static int sprach_ctrl_hit(int lx, int ly, int bx)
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

/* ── Click handling ──
 *
 * Fired once per button press edge (the event loop edge-triggers this).
 * Hit-test order: taskbar buttons → terminal chrome → window chrome
 * (topmost first). */

static void sprach_handle_click(struct sprach_ctx *ctx)
{
    int hit = 0;

    /* A click on the toast is the way into the history: dismiss the
     * transient copy and open the list where the notice can actually be
     * read.  Checked first — the toast floats above everything. */
    if (ctx->toast_open && ctx->toast_slot >= 0) {
        struct copland_surface *ts = &ctx->shm->surfaces[ctx->toast_slot];
        if (ctx->mouse_x >= (int)ts->x &&
            ctx->mouse_x < (int)ts->x + TOAST_W &&
            ctx->mouse_y >= (int)ts->y &&
            ctx->mouse_y < (int)ts->y + TOAST_H) {
            sprach_toast_hide(ctx);
            sprach_clock_popup_open(ctx, 4, SCREEN_W - CLOCK_POP_W - 8);
            return;
        }
    }

    /* Any click dismisses the Alt+Tab plate before it can land on the
     * surface underneath (the plate is purely informational; the
     * focus change already happened when the chord fired). */
    if (ctx->alt_open)
        sprach_alt_close(ctx);

    /* Click-outside-to-dismiss for the menubar dropdown.  Doing this
     * first keeps every other hit-test unaffected: a click inside the
     * dropdown falls through to the item handler below, anything else
     * closes the menu and then behaves normally. */
    if (ctx->mbmenu_open && ctx->mbmenu_slot >= 0) {
        int inside = ctx->mouse_x >= ctx->mbmenu_x &&
                     ctx->mouse_x < ctx->mbmenu_x + MBMENU_W &&
                     ctx->mouse_y >= MENUBAR_H &&
                     ctx->mouse_y < MENUBAR_H + MBMENU_PAD * 2 +
                                     ctx->mbmenu_n * MBMENU_ITEM_H;
        if (!inside)
            sprach_mbmenu_close(ctx);
    }

            /* ── Menubar hit-test: clock area toggles the clock popup ── */
            if (ctx->mouse_y < MENUBAR_H) {
                /* Tray glyphs (left of the clock): open the control
                 * panel for the clicked indicator. */
                {
                    int clock_x0 = SCREEN_W - 8 * 7 - 12;
                    int tray_x0 = clock_x0 - TRAY_W - 8;
                    if (ctx->mouse_x >= tray_x0 &&
                        ctx->mouse_x < clock_x0) {
                        /* 20 px icons: map the click to the glyph it
                         * landed on and clamp — the old code computed
                         * t = 3 in the 4 px gutter and drove tray_mode
                         * to 4, a view that does not exist. */
                        int t = (ctx->mouse_x - tray_x0) / 20;
                        int want;
                        if (t < 0)
                            t = 0;
                        if (t > 2)
                            t = 2;
                        want = t + 1;      /* 1 vol 2 net 3 bt */
                        if (ctx->clock_open && ctx->tray_mode == want &&
                            !ctx->clock_about)
                            sprach_clock_popup_close(ctx);
                        else
                            sprach_clock_popup_open(ctx, want,
                                                    tray_x0 - 8);
                        ser_puts("[SPRACH] tray panel\n");
                        hit = 1;
                    }
                }
                int clock_x0 = SCREEN_W - 8 * 7 - 12;
                if (!hit && ctx->mouse_x >= clock_x0) {
                    if (ctx->clock_open && ctx->tray_mode == 0 &&
                        !ctx->clock_about)
                        sprach_clock_popup_close(ctx);
                    else
                        sprach_clock_popup_open(ctx, 0,
                                                SCREEN_W - CLOCK_POP_W - 8);
                    ser_puts(ctx->clock_open
                        ? "[SPRACH] clock popup open\n"
                        : "[SPRACH] clock popup closed\n");
                    hit = 1;
                }

                /* Brand mark + name → toggle the app menu dropdown.
                 * The hit box stops at the context slot so it can never
                 * overlap the app name that follows it. */
                if (!hit && ctx->mouse_x >= 4 &&
                    ctx->mouse_x < MB_CTX_X - 4) {
                    sprach_app_menu_toggle(ctx, !ctx->menu_open);
                    hit = 1;
                }

                /* Window / Desktop / Help titles. */
                if (!hit) {
                    int m;
                    for (m = 0; m < SPRACH_MBMENU_COUNT; m++) {
                        int tx = sprach_mb_title_x(m);
                        if (ctx->mouse_x >= tx - 6 &&
                            ctx->mouse_x < tx + sprach_mb_title_w(m) + 6) {
                            sprach_mbmenu_open_at(ctx, m + 1);
                            hit = 1;
                            break;
                        }
                    }
                }
            }

            /* Menubar dropdown items (below the bar). */
            if (!hit && ctx->mbmenu_open && ctx->mbmenu_slot >= 0 &&
                ctx->mouse_x >= ctx->mbmenu_x &&
                ctx->mouse_x < ctx->mbmenu_x + MBMENU_W &&
                ctx->mouse_y >= MENUBAR_H &&
                ctx->mouse_y < MENUBAR_H + MBMENU_PAD * 2 +
                                ctx->mbmenu_n * MBMENU_ITEM_H) {
                int mi = (ctx->mouse_y - MENUBAR_H - MBMENU_PAD) /
                         MBMENU_ITEM_H;
                if (mi >= 0 && mi < ctx->mbmenu_n)
                    sprach_mbmenu_activate(ctx, mi);
                hit = 1;
            }

            /* Clock popup BODY hit-test (below the menubar — outside
             * the y<MENUBAR_H block; inside it this was dead code:
             * popup y >= MENUBAR_H contradicts the enclosing guard). */
            if (!hit && ctx->clock_open && ctx->clock_slot >= 0 &&
                ctx->mouse_x >= ctx->clock_x &&
                ctx->mouse_x < ctx->clock_x + CLOCK_POP_W &&
                ctx->mouse_y >= ctx->clock_y &&
                ctx->mouse_y < ctx->clock_y +
                    (int)ctx->shm->surfaces[ctx->clock_slot].h) {
                /* Settings swatches: apply the clicked theme and
                 * force a full repaint (wallpaper + chrome).
                 * Bluetooth panel: clicking the radio line toggles
                 * the software radio state. */
                int lx = ctx->mouse_x - ctx->clock_x;
                int ly = ctx->mouse_y - ctx->clock_y;
                if (ctx->tray_mode == 3) {
                    if (ly >= 24 && ly < 40) {
                        ctx->bt_on = !ctx->bt_on;
                        sprach_cfg_save(ctx);
                        sprach_draw_menubar(ctx);
                        sprach_draw_clock_popup(ctx);
                        ser_puts(ctx->bt_on
                            ? "[SPRACH] bluetooth radio ON\n"
                            : "[SPRACH] bluetooth radio OFF\n");
                    }
                    hit = 1;
                } else if (ctx->tray_mode == 4) {
                    /* Notification history: only the Clear box acts,
                     * everything else in the panel is inert text, so a
                     * stray click must not feel like a button. */
                    int ph2 = (int)ctx->shm->surfaces[ctx->clock_slot].h;
                    if (lx >= CLOCK_POP_W - 50 && lx < CLOCK_POP_W - 8 &&
                        ly >= ph2 - 18 && ly < ph2 - 4) {
                        ctx->notify_n = 0;
                        sprach_draw_clock_popup(ctx);
                        ser_puts("[SPRACH] notifications cleared\n");
                    }
                    hit = 1;
                } else if (ctx->tray_mode == 1) {
                    /* Volume: the track is a slider (click sets the
                     * level under the cursor), the row below keeps
                     * -/+ 10 % nudges for keyboard-less accuracy. */
                    if (ly >= 38 && ly < 56) {
                        int track_w = CLOCK_POP_W - 24;
                        int v = (lx - 12) * 100 / (track_w > 0 ? track_w : 1);
                        if (v < 0)
                            v = 0;
                        if (v > 100)
                            v = 100;
                        ctx->vol_level = v;
                        sprach_cfg_save(ctx);
                        sprach_draw_clock_popup(ctx);
                        ser_puts("[SPRACH] volume -> ");
                        print_u32((uint32_t)ctx->vol_level);
                        ser_puts("\n");
                    } else if (ly >= 56 && ly < 74) {
                        if (lx < CLOCK_POP_W / 2)
                            ctx->vol_level -= 10;
                        else
                            ctx->vol_level += 10;
                        if (ctx->vol_level < 0)
                            ctx->vol_level = 0;
                        if (ctx->vol_level > 100)
                            ctx->vol_level = 100;
                        sprach_cfg_save(ctx);
                        sprach_draw_clock_popup(ctx);
                        ser_puts("[SPRACH] volume -> ");
                        print_u32((uint32_t)ctx->vol_level);
                        ser_puts("\n");
                    }
                    hit = 1;
                } else {
                    hit = 1;   /* swallow clicks inside the popup */
                }
            } else if (!hit && ctx->clock_open) {
                /* Click-outside-to-dismiss, same rule the menubar
                 * dropdown has always followed.  The `!hit` guard is
                 * essential: opening the popup from the menubar glyph
                 * sets hit=1, and without it this branch closed the
                 * popup in the very click that opened it. */
                sprach_clock_popup_close(ctx);
            }

            /* App-menu items (when the dropdown is open) — also moved
             * out of the y<MENUBAR_H block (items are BELOW it). */
            if (!hit && ctx->menu_open && ctx->menu_slot >= 0 &&
                ctx->mouse_x >= APP_MENU_X &&
                ctx->mouse_x < APP_MENU_X + APP_MENU_W &&
                ctx->mouse_y >= MENUBAR_H &&
                ctx->mouse_y < MENUBAR_H + APP_MENU_H) {
                int item = (ctx->mouse_y - MENUBAR_H) / APP_MENU_ITEM_H;
                if (item >= 0 && item < APP_MENU_ITEMS)
                    sprach_app_menu_activate(ctx, item);
                hit = 1;
            }

            /* Menubar dropdowns: a click anywhere outside them
             * dismisses them.  Neither the brand menu nor the
             * Window/Desktop/Help dropdown had this branch, so both
             * stayed on screen after a click on the desktop -- the one
             * behaviour a menu absolutely has to get right.  The click
             * is swallowed (hit = 1) rather than falling through to
             * whatever sits underneath: dismissing a menu must not also
             * press the thing behind it, same as macOS. */
            if (!hit && (ctx->menu_open || ctx->mbmenu_open)) {
                sprach_dismiss_popups(ctx, POP_KEEP_NONE);
                hit = 1;
            }

            /* About/Preferences panel: clicks inside either hit a
             * control (Preferences rows) or are swallowed; clicks
             * anywhere else close it (click-outside-to-dismiss). */
            if (!hit && ctx->panel_open && ctx->panel_slot >= 0) {
                int px = ctx->shm->surfaces[ctx->panel_slot].x;
                int py = ctx->shm->surfaces[ctx->panel_slot].y;
                if (ctx->mouse_x >= px &&
                    ctx->mouse_x < px + APP_PANEL_W &&
                    ctx->mouse_y >= py &&
                    ctx->mouse_y < py + APP_PANEL_H) {
                    if (ctx->panel_mode == APP_PANEL_PREFS)
                        sprach_prefs_click(ctx, ctx->mouse_x - px,
                                           ctx->mouse_y - py);
                    hit = 1;
                } else {
                    sprach_app_panel_toggle(ctx, 0, 0);
                    hit = 1;
                }
            }

            /* Launchpad overlay hit-test (covers the work area) */
            if (!hit && ctx->lp_open && ctx->lp_slot >= 0 &&
                ctx->mouse_x >= 0 && ctx->mouse_x < SCREEN_W &&
                ctx->mouse_y >= MENUBAR_H &&
                ctx->mouse_y < MENUBAR_H + LP_H) {
                sprach_launchpad_activate(ctx);
                hit = 1;
            }

            /* Dock icon hit-test: one entry table shared with the
             * painter and with sprach_dock_hit(), so a click can never
             * land on a different icon than the one under the cursor. */
            if (!hit &&
                ctx->mouse_y >= SCREEN_H - TASKBAR_H &&
                ctx->mouse_y < SCREEN_H) {
                int de = sprach_dock_hit(ctx, ctx->mouse_x, ctx->mouse_y);
                if (de >= 0) {
                    sprach_dock_activate(ctx, de);
                    hit = 1;
                    ctx->last_tbar_active = -999;
                }
            }

            /* Terminal window chrome hit-test (client window; typically
             * topmost when raised) */
            if (!hit && ctx->term_slot >= 0 && !ctx->term_hidden) {
                struct copland_surface *ts =
                    &ctx->shm->surfaces[ctx->term_slot];
                if (ctx->mouse_x >= ts->x &&
                    ctx->mouse_x < ts->x + ts->w &&
                    ctx->mouse_y >= ts->y &&
                    ctx->mouse_y < ts->y + TERM_TITLE_H) {
                    sprach_handle_terminal_click(ctx, ts->x, ts->y,
                                                 ts->w, ts->h,
                                                 ctx->mouse_x - ts->x,
                                                 ctx->mouse_y - ts->y);
                    hit = 1;
                }
            }

            /* Window chrome hit-test (topmost window first) */
            if (!hit) {
                for (int i = SPRACH_WINDOW_COUNT - 1; i >= 0; i--) {
                    struct sprach_window *w = &ctx->wins[i];
                    if (w->slot < 0 || w->hidden)
                        continue;
                    int cw = w->maximized ? SCREEN_W : w->w;
                    int ch = w->maximized ? WORK_AREA_H : w->h;

                    /* Resize grip: bottom-right 16×16 corner plus the right / bottom edge strips of a
                     * non-maximized window, checked BEFORE the title
                     * bar so a grip always wins over a drag.  The left
                     * edge strip and the two top corners are grips too;
                     * the middle of the top edge is not, so the title
                     * bar keeps its move drag. */
                    if (!w->maximized &&
                        ctx->mouse_x >= w->x - 1 &&
                        ctx->mouse_x < w->x + cw + 1 &&
                        ctx->mouse_y >= w->y - 1 &&
                        ctx->mouse_y < w->y + ch + 1) {
                        int lx_e = ctx->mouse_x < w->x + 16;
                        int rx_e = ctx->mouse_x >= w->x + cw - 16;
                        int ty_e = ctx->mouse_y < w->y + 16;
                        int by_e = ctx->mouse_y >= w->y + ch - 16;
                        int axis = -1;
                        if (ty_e && (lx_e || rx_e))
                            axis = lx_e ? 5 : 6;   /* top corners */
                        else if (ctx->mouse_y >= w->y + SPRACH_TITLE_H &&
                                 lx_e)
                            axis = by_e ? 7 : 3;   /* left / bottom-left */
                        else if (ctx->mouse_y >= w->y + SPRACH_TITLE_H &&
                                 (rx_e || by_e))
                            axis = (rx_e && by_e) ? 0 : (rx_e ? 1 : 2);
                        if (axis >= 0) {
                            ctx->resize_win = i;
                            ctx->resize_axis = axis;
                            ctx->resize_dw =
                                w->x + w->w - ctx->mouse_x;
                            ctx->resize_dh =
                                w->y + w->h - ctx->mouse_y;
                            ctx->resize_dl = ctx->mouse_x - w->x;
                            ctx->resize_dt = ctx->mouse_y - w->y;
                            ctx->active = i;
                            sprach_raise_window(ctx, i);
                            ser_puts("[SPRACH] RESIZE START\n");
                            hit = 1;
                            break;
                        }
                    }

                    if (ctx->mouse_x >= w->x && ctx->mouse_x < w->x + cw &&
                        ctx->mouse_y >= w->y && ctx->mouse_y < w->y + SPRACH_TITLE_H) {
                        int lx = ctx->mouse_x - w->x;
                        int ly = ctx->mouse_y - w->y;

                        /* Close */
                        if (sprach_ctrl_hit(lx, ly, CTRL_CLOSE_X)) {
                            sprach_win_close(ctx, i);
                            hit = 1;
                            break;
                        }
                        /* Minimize */
                        if (sprach_ctrl_hit(lx, ly, CTRL_MIN_X)) {
                            sprach_win_minimize(ctx, i);
                            hit = 1;
                            break;
                        }
                        /* Maximize / Restore */
                        if (sprach_ctrl_hit(lx, ly, CTRL_MAX_X)) {
                            sprach_win_toggle_max(ctx, i);
                            hit = 1;
                            break;
                        }
                        /* Title bar click → raise */
                        /* Double-click on the title bar toggles
                         * maximize/restore (the classic desktop
                         * idiom).  The latch is per-window and
                         * tick-based, so clicking another window in
                         * between resets the pair. */
                        if (ctx->last_title_win == i &&
                            ctx->tick - ctx->last_title_tick <= 25) {
                            ctx->last_title_win = -1;
                            sprach_win_toggle_max(ctx, i);
                            hit = 1;
                            break;
                        }
                        ctx->last_title_win = i;
                        ctx->last_title_tick = ctx->tick;

                        if (ctx->active != i) {
                            ser_puts("[SPRACH] FOCUS CLICK window ");
                            print_u32((uint32_t)i);
                            ser_puts("\n");
                        }
                        ctx->active = i;
                        sprach_raise_window(ctx, i);
                        /* ...and start a title-bar drag (unless
                         * maximized: dragging a maximized window is
                         * ambiguous — keep it pinned). */
                        if (!w->maximized) {
                            ctx->drag_win = i;
                            ctx->drag_dx = ctx->mouse_x - w->x;
                            ctx->drag_dy = ctx->mouse_y - w->y;
                            ser_puts("[SPRACH] DRAG START\n");
                        }
                        hit = 1;
                        break;
                    }
                }
            }

            /* Foreign client windows (fm / guiapp suite / altr2):
             * non-client-area policy.  Hit-test TOP-MOST first — the
             * top-most non-chrome surface is the only foreign window a
             * click can legitimately land on.  Title-bar band (top 18
             * px, guiapp convention GA_TITLE_H): click = focus+raise
             * (LOG "FOCUS CLICK app"); the red close box (12x12 at
             * w-15..w-3, 3..15 — same geometry ga_chrome draws) asks
             * the client to exit: clear VISIBLE, the client's main
             * loop sees it and quits, freeing its own surface.
             * altr2 (640x460, no close box) only gets focus+raise. */
            if (!hit) {
                int top = -1;
                for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
                    if (ctx->shm->surfaces[i].in_use &&
                        i != ctx->taskbar_slot && i != ctx->menubar_slot)
                        top = i;
                if (top >= 0 && top != ctx->term_slot &&
                    top != ctx->clock_slot && top != ctx->menu_slot &&
                    top != ctx->lp_slot && top != desk_slot &&
                    !sprach_slot_is_ours(ctx, top)) {
                    struct copland_surface *fs = &ctx->shm->surfaces[top];
                    int lx = ctx->mouse_x - (int)fs->x;
                    int ly = ctx->mouse_y - (int)fs->y;
                    if (lx >= 0 && lx < (int)fs->w &&
                        ly >= 0 && ly < (int)fs->h) {
                        int is_ga = 0, has_close = 1;
                        int gapp = ga_slot_app[top];
                        if (gapp < 0)
                            gapp = sprach_app_for_width((int)fs->w);
                        if (gapp >= 0) {
                            is_ga = 1;
                            if (sp_catalog[gapp].w == 640)
                                has_close = 0; /* altr: no close box */
                        }
                        if (fs->w == FM_SURF_W)
                            is_ga = 1;
                        /* Traffic lights (Apple chrome, top-left).
                         * The old hit box was "the whole top-right
                         * 20 px", which matched the old red box in
                         * the old titlebar; the bar is now light with
                         * close / minimise / zoom on the left, so the
                         * hit geometry follows the dots and the rest
                         * of the titlebar drags.  altr keeps its
                         * no-close convention (it owns its tab strip). */
                        if (is_ga && ly < UA_TITLE_H) {
                            if (has_close && lx >= 4 && lx < 24) {
                                struct sprach_client *cc =
                                    sprach_client_by_slot(ctx, top);
                                ser_puts("[SPRACH] APP CLOSE (ask client to exit)\n");
                                if (cc) {
                                    sprach_client_close(ctx, cc);
                                } else {
                                    fs->flags &= ~COPLAND_SURF_VISIBLE;
                                    fs->flags |= COPLAND_SURF_CLOSED;
                                    ctx->shm->dirty = 1;
                                }
                                /* Focus-policy fix (2026-09-19): closing the
                                 * top-most client via its red box must hand
                                 * the focus to the next window NOW (the
                                 * client only frees its slot dozens of ms
                                 * later, after its exit path runs).  Drop
                                 * the fg-client marker so the later
                                 * slot-free detection does not fire a
                                 * second FOCUS line for the same close. */
                                focus_fg_slot = -1;
                                sprach_focus_fallback(ctx);
                            } else if (has_close && lx >= 23 && lx < 37) {
                                /* Yellow: minimise.  Real behaviour —
                                 * the surface goes invisible and the
                                 * dock keeps a running dot. */
                                struct sprach_client *mc =
                                    sprach_client_by_slot(ctx, top);
                                if (mc)
                                    sprach_client_minimize(ctx, mc);
                            } else if (has_close && lx >= 39 && lx < 53) {
                                /* Green: zoom.  Client buffers are
                                 * fixed-size, so "fill the screen"
                                 * would read past a client's pixels;
                                 * zoom therefore re-centres the
                                 * window in the work area, which is
                                 * the classic non-resizable-window
                                 * behaviour.  Documented in
                                 * ui-apple-design.md §5. */
                                fs->x = (SCREEN_W - (int)fs->w) / 2;
                                fs->y = WORK_AREA_Y +
                                        (WORK_AREA_H - (int)fs->h) / 2;
                                sprach_desktop_paint(ctx);
                                ctx->shm->dirty = 1;
                                ser_puts("[SPRACH] APP ZOOM (recentre)\n");
                            } else {
                                uint32_t bp = fs->buffer_ptr;
                                ser_puts("[SPRACH] FOCUS CLICK app ");
                                print_u32((uint32_t)fs->w);
                                ser_puts("x");
                                print_u32((uint32_t)fs->h);
                                ser_puts("\n");
                                sprach_focus_foreign(ctx, top);
                                /* The raise relocates the surface into a
                                 * free slot (z-order IS slot order), so
                                 * the pointer `fs` is stale: locate the
                                 * live slot by its buffer address before
                                 * arming the drag. */
                                for (int si = 0; si < COPLAND_MAX_SURFACES;
                                     si++)
                                    if (ctx->shm->surfaces[si].in_use &&
                                        ctx->shm->surfaces[si].buffer_ptr ==
                                            bp) {
                                        top = si;
                                        break;
                                    }
                                focus_fg_slot = top;
                                ctx->client_drag_slot = top;
                                ctx->client_drag_dx = lx;
                                ctx->client_drag_dy = ly;
                                ser_puts("[SPRACH] CLIENT DRAG START\n");
                            }
                            hit = 1;
                        }
                    }
                }
            }

            /* FM client window: forward the click (window-local) into
             * the FM mailbox.  Double click = two presses within 25
             * ticks (~0.5 s) inside the FM surface. */
            if (!hit) {
                int top = -1;
                for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
                    if (ctx->shm->surfaces[i].in_use &&
                        i != ctx->taskbar_slot && i != ctx->menubar_slot)
                        top = i;
                if (top >= 0 && ctx->shm->surfaces[top].w == FM_SURF_W &&
                    top != ctx->term_slot && top != ctx->clock_slot &&
                    top != ctx->menu_slot && top != ctx->lp_slot) {
                    struct copland_surface *fs = &ctx->shm->surfaces[top];
                    int lx = ctx->mouse_x - (int)fs->x;
                    int ly = ctx->mouse_y - (int)fs->y;
                    if (lx >= 0 && lx < (int)fs->w &&
                        ly >= 0 && ly < (int)fs->h) {
                        static uint32_t last_fm_click_tick = 0;
                        static int last_fm_click_x = -99, last_fm_click_y = -99;
                        int dbl = (ctx->tick - last_fm_click_tick <= 25) &&
                                  (lx > last_fm_click_x - 6 &&
                                   lx < last_fm_click_x + 6) &&
                                  (ly > last_fm_click_y - 6 &&
                                   ly < last_fm_click_y + 6);
                        last_fm_click_tick = ctx->tick;
                        last_fm_click_x = lx;
                        last_fm_click_y = ly;
                        volatile struct sprach_fm_mailbox *mb =
                            (volatile struct sprach_fm_mailbox *)
                                FM_MAILBOX_BASE;
                        if (mb->magic == FM_MAILBOX_MAGIC) {
                            unsigned char code = dbl ? 0xF2 : 0xF1;
                            for (int b = 0; b < 3; b++) {
                                unsigned char v = b == 0 ? code
                                              : (b == 1 ? (unsigned char)lx
                                                        : (unsigned char)ly);
                                uint32_t next =
                                    (mb->write_idx + 1) % FM_MAILBOX_SIZE;
                                if (next == mb->read_idx)
                                    break;   /* ring full */
                                mb->buf[mb->write_idx] = v;
                                mb->write_idx = next;
                            }
                        }
                        hit = 1;
                    }
                }
            }

            /* Desktop icon hit-test: LAST resort — only clicks that
             * fell through every panel, menu, window and client
             * surface reach the desktop icons (they sit on the
             * wallpaper, under all floating chrome). */
            if (!hit && ctx->mouse_y >= MENUBAR_H &&
                ctx->mouse_y < SCREEN_H - TASKBAR_H) {
                hit = sprach_desktop_click(ctx);
            }
}

/* ── Entry point ── */

void _start(void)
{
    icons_init();
    ser_puts("[SPRACH] ================================\n");
    ser_puts("[SPRACH] Window manager starting (mode: ");
    ser_puts(sprach_mode_name());
    ser_puts(")...\n");
    /* Debug: confirm the mouse mapping on boot.  PS/2 dy > 0 = DOWN
     * (toward the operator); screen Y grows downward, so the raw delta
     * is added (y += dy * speed) — identical to the kernel's own
     * accumulation for the visible hardware cursor. */
    ser_puts("[SPRACH] mouse: y += dy * ");
    print_u32((uint32_t)SPRACH_MOUSE_SPEED);
    ser_puts(", speed ");
    print_u32((uint32_t)SPRACH_MOUSE_SPEED);
    ser_puts("px/step; clicks are edge-triggered\n");
    ser_puts("[SPRACH] ================================\n");

    struct copland_shm *shm = copland_shm_get();

    /* Wait for Copland to initialize the shared region */
    int guard = 0;
    while (!shm->ready) {
        /* m4k_yield only — NEVER m4k_get_keyboard_event(): it consumes
         * the kernel key buffer and steals keys from the login form. */
        m4k_yield();
        if (++guard > 2000000) {
            ser_puts("[SPRACH] timeout waiting for Copland\n");
            m4k_exit(1);
        }
    }

    struct sprach_ctx ctx;
    ctx.shm = shm;
    ctx.tick = 0;
    ctx.active = 0;
    ctx.dir = 1;
    ctx.offs = 0;
    ctx.taskbar_slot = -1;
    ctx.menubar_slot = -1;
    ctx.mouse_x = SCREEN_W / 2;
    ctx.mouse_y = SCREEN_H / 2;
    ctx.btn_was_down = 0;
    ctx.resize_win = -1;
    ctx.resize_axis = 0;
    ctx.resize_dl = 0;
    ctx.resize_dt = 0;
    ctx.last_title_tick = 0;
    ctx.last_title_win = -1;
    ctx.term_slot = -1;
    ctx.term_buf = 0;
    ctx.term_pid = -1;
    ctx.term_hidden = 0;
    ctx.term_maximized = 0;
    ctx.term_normal_x = 0;
    ctx.term_normal_y = 0;
    ctx.term_normal_w = 0;
    ctx.term_normal_h = 0;
    ctx.last_tbar_active = -999;
    ctx.last_tbar_win = 0xFFFFFFFFu;
    ctx.menu_last_second = -1;
    ctx.clock_open = 0;
    ctx.clock_slot = -1;
    ctx.clock_x = 0;
    ctx.clock_y = MENUBAR_H;
    ctx.clock_last_sec = -1;
    ctx.clock_about = 0;
    ctx.desktop_idx = 0;
    ctx.bt_on = 0;
    ctx.tray_mode = 0;
    ctx.vol_level = 70;
    /* Notification centre: the toast surface is created lazily by the
     * first sprach_notify() (there is nothing to say during WM init). */
    ctx.toast_slot = -1;
    ctx.toast_open = 0;
    ctx.toast_until_ms = 0;
    ctx.notify_n = 0;
    ctx.menu_open = 0;
    ctx.menu_slot = -1;
    ctx.mbmenu_open = 0;
    ctx.mbmenu_slot = -1;
    ctx.mbmenu_x = 0;
    ctx.mbmenu_n = 0;
    ctx.mbmenu_hover = -1;
    ctx.panel_open = 0;
    ctx.panel_slot = -1;
    ctx.panel_mode = 0;
    ctx.lp_open = 0;
    ctx.lp_slot = -1;
    ctx.term_desktop = 0;
    ctx.show_desktop_mode = 0;
    ctx.sd_hid_mask = 0;
    ctx.sd_surf_mask = 0;
    ctx.fm_pid = -1;
    /* The window slots start closed.  sprach_create_window() is the
     * only writer of wins[i].slot, and the stacking mode no longer
     * creates demo windows at boot, so without this the dock painted
     * whatever happened to be on the stack as "three running windows"
     * and Alt+Tab could focus a slot that owned no surface. */
    for (int wi = 0; wi < SPRACH_WINDOW_COUNT; wi++) {
        ctx.wins[wi].slot = -1;
        ctx.wins[wi].hidden = 0;
        ctx.wins[wi].desktop = 0;
        ctx.wins[wi].maximized = 0;
        ctx.wins[wi].title_str = 0;
    }
    ctx.dock_hover = -1;
    ctx.dock_hover_painted = -2;
    ctx.menu_hover_painted = -2;
    ctx.sw_slot = -1;
    ctx.alt_open = 0;
    ctx.alt_sel = -1;
    ctx.alt_n = 0;
    ctx.alt_tick = 0;
    ctx.clients_state = 0;
    for (int ci = 0; ci < SPRACH_CLIENT_MAX; ci++) {
        ctx.clients[ci].slot = -1;
        ctx.clients[ci].desktop = 0;
        ctx.clients[ci].hidden = 0;
        ctx.clients[ci].maximized = 0;
        ctx.clients[ci].nx = ctx.clients[ci].ny = 0;
        ctx.clients[ci].nw = ctx.clients[ci].nh = 0;
        ctx.clients[ci].title = 0;
        ctx.clients[ci].app = -1;
    }
    sprach_ga_bind_reset();
    ctx.rmenu_mode = 0;
    ctx.rmenu_x = 0;
    ctx.rmenu_y = 0;
    ctx.rmenu_items = 0;
    ctx.rmenu_sel_icon = -1;
    ctx.rmenu_win = -1;
    ctx.rmenu_is_term = 0;
    ctx.rmenu_hover = -1;
    ctx.rmenu_sel = -1;
    ctx.wmenu_slot = -1;
    ctx.btn2_was_down = 0;
    ctx.drag_win = -1;
    ctx.drag_dx = 0;
    ctx.drag_dy = 0;
    ctx.term_drag = 0;
    ctx.client_drag_slot = -1;
    ctx.client_drag_dx = 0;
    ctx.client_drag_dy = 0;
    ctx.term_drag_dx = 0;
    ctx.term_drag_dy = 0;
    {
        int aInit;
        for (aInit = 0; aInit < SPRACH_ANIM_MAX; aInit++)
            ctx.anims[aInit].win = -1;
    }
    ctx.term_home_valid = 0;

    /* Restore persisted desktop settings (theme/vol/bt) AFTER the
     * defaults above so a saved value wins, but BEFORE the first
     * paint — boot then shows the saved wallpaper immediately. */
    sprach_cfg_load(&ctx);

    sprach_mode_init(&ctx);

    /* Create chrome surfaces: taskbar first, then menubar.
     * Menubar gets higher slot → composited on top by Copland. */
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
            ctx.menubar_slot = -2;   /* sentinel: proto-backed */
            ctx.taskbar_slot = -2;
        } else {
            sp_proto_ready = 0;
            ser_puts("[SPRACH] chrome surface creation failed,"
                     " legacy fallback\n");
        }
    }
    if (!sp_proto_ready) {
        if (sprach_create_taskbar(&ctx) != 0)
            ser_puts("[SPRACH] warning: taskbar creation failed\n");
        if (sprach_create_menubar(&ctx) != 0)
            ser_puts("[SPRACH] warning: menubar creation failed\n");
    }
    /* Desktop icon layer FIRST: the legacy compositor paints in slot
     * order, so the lowest slot (created first) is the bottom-most
     * surface — windows opened later always composite above it. */
    if (sprach_desktop_create(&ctx) != 0)
        ser_puts("[SPRACH] warning: desktop icon layer creation failed\n");
    if (sprach_create_clock_popup(&ctx) != 0)
        ser_puts("[SPRACH] warning: clock popup creation failed\n");
    if (sprach_create_app_menu(&ctx) != 0)
        ser_puts("[SPRACH] warning: app menu creation failed\n");
    if (sprach_create_wmenu(&ctx) != 0)
        ser_puts("[SPRACH] warning: window menu creation failed\n");
    if (sprach_create_launchpad(&ctx) != 0)
        ser_puts("[SPRACH] warning: launchpad creation failed\n");
    if (sprach_create_switcher(&ctx) != 0)
        ser_puts("[SPRACH] warning: switcher creation failed\n");
    sprach_app_catalog_check();

    /* Initial full draw + composite */
    {
        int live = 0;
        for (int i = 0; i < SPRACH_WINDOW_COUNT; i++)
            if (ctx.wins[i].slot >= 0 && !ctx.wins[i].hidden)
                live++;
        ser_puts("[SPRACH] painting initial scene (");
        print_u32((uint32_t)live);
        ser_puts(" windows)\n");
    }
    for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
        if (ctx.wins[i].slot >= 0 && !ctx.wins[i].hidden)
            sprach_paint_window(&ctx, &ctx.wins[i]);
    }
    ser_puts("[SPRACH] Dock init OK (taskbar painted, proto=");
    ser_puts(sp_proto_ready ? "1" : "0");
    ser_puts(", slot=");
    print_u32((uint32_t)ctx.taskbar_slot);
    ser_puts(")\n");
    sprach_draw_taskbar(&ctx);
    ser_puts("[SPRACH] Bar init OK (menubar painted, slot=");
    print_u32((uint32_t)ctx.menubar_slot);
    ser_puts(")\n");
    sprach_draw_menubar(&ctx);
    sprach_commit_layout(&ctx);
    /* Paint once more now that commit_layout has bound the protocol
     * surfaces.  The dock's surface did not exist during the draw
     * above, so its pixels sat in the staging buffer and the compositor
     * had nothing to show: the dock stayed blank until the first click
     * forced a repaint. */
    sprach_draw_taskbar(&ctx);
    sprach_draw_menubar(&ctx);
    sprach_commit_layout(&ctx);
    shm->dirty = 1;

    ser_puts("[SPRACH] mode '");
    ser_puts(sprach_mode_name());
    ser_puts("' initialized\n");
    ser_puts("[SPRACH] Entering main loop\n");

    /* Boot notice.  The desktop is now fully painted, so this is the
     * first moment the corner is free; it also gives the notification
     * channel a guaranteed, real event on every boot instead of only
     * firing when something goes wrong. */
    {
        char up[24];
        int k = 0;
        struct sysinfo si;

        up[k++] = 'R'; up[k++] = 'A'; up[k++] = 'M'; up[k++] = ':';
        up[k++] = ' ';
        if (musr_sc_sysinfo(&si) == 0 && si.total_ram)
            k = pop_dec(up, k, 20, si.total_ram / (1024u * 1024u));
        else
            k = pop_dec(up, k, 20, 0);
        up[k++] = ' '; up[k++] = 'M'; up[k++] = 'B';
        up[k] = '\0';
        sprach_notify(&ctx, "M4KK1 4P1 desktop ready", up);
    }

#ifdef SPRACH_FPS_DIAG
    /* Per-stage timing accumulators (see the main loop). */
    static uint32_t fpsdiag_frames, fpsdiag_last;
    static uint32_t fpsdiag_ms_mouse, fpsdiag_ms_paint;
    static uint32_t fpsdiag_ms_tb, fpsdiag_ms_mb, fpsdiag_ms_kbd;
    static uint32_t fpsdiag_ms_loop;
    uint32_t fpsdiag_t0 = musr_sc_uptime();
    fpsdiag_last = fpsdiag_t0;
#endif

    /*
     * ── MAIN LOOP (refactored) ──
     *
     * shm->dirty = 1 ONLY for structural scene changes:
     *   1. Window create / destroy (mouse clicks on close button)
     *   2. Window move / resize (mode tick changes layout, maximize/restore)
     *   3. Window Z-order change (click-to-raise)
     *   4. Menubar clock second tick (HH:MM:SS, one composite/s)
     *
     * Mouse-only movement uses m4k_update_cursor() (kernel cursor)
     * and does NOT trigger a Copland composite+flip.
     *
     * Frame pacing: m4k_sleep(20) → ~50 FPS.  The int 0x4D syscall ISR
     * yields to the other processes (Copland/terminal) after every
     * handler, so the sleep also hands the CPU over cooperatively.
     */

    for (;;) {
        ctx.tick++;

        /* Toast expiry runs on the wall clock, not on "the next input
         * event": a notice that only disappears when the user clicks
         * something would sit on top of the window they just opened. */
        sprach_toast_poll(&ctx);

#ifdef SPRACH_FPS_DIAG
        /* ── FPS + per-stage timing instrumentation.  Build with
         * -DSPRACH_FPS_DIAG to enable; auto-throttled to one line
         * per second so the serial log stays readable. ── */
        {
            uint32_t t_loop = musr_sc_uptime();
            fpsdiag_frames++;
            if (t_loop - fpsdiag_last >= 1000) {
                ser_puts("[FPS] ");
                print_u32(fpsdiag_frames);
                ser_puts(" FPS  mouse=");
                print_u32(fpsdiag_ms_mouse / fpsdiag_frames);
                ser_puts("ms paint=");
                print_u32(fpsdiag_ms_paint / fpsdiag_frames);
                ser_puts("ms tb=");
                print_u32(fpsdiag_ms_tb / fpsdiag_frames);
                ser_puts("ms mb=");
                print_u32(fpsdiag_ms_mb / fpsdiag_frames);
                ser_puts("ms kbd=");
                print_u32(fpsdiag_ms_kbd / fpsdiag_frames);
                ser_puts("ms loop=");
                print_u32(fpsdiag_ms_loop / fpsdiag_frames);
                ser_puts("ms (avg over frame)\n");
                fpsdiag_frames = 0;
                fpsdiag_ms_mouse = 0;
                fpsdiag_ms_paint = 0;
                fpsdiag_ms_tb = 0;
                fpsdiag_ms_mb = 0;
                fpsdiag_ms_kbd = 0;
                fpsdiag_ms_loop = 0;
                fpsdiag_last = t_loop;
            }
        }
#endif

        /* ── DIAG: frame timing + memory watchdog.  Off by default;
         * build with -DSPRACH_DIAG to re-enable the ≈2 s serial
         * telemetry. ── */
#ifdef SPRACH_DIAG
        if ((ctx.tick % 100) == 0) {
            struct sysinfo si;
            uint32_t t0 = (uint32_t)musr_sc_time();
            musr_sc_sysinfo(&si);
            ser_puts("[DIAG] tick=");
            print_u32(ctx.tick);
            ser_puts(" t=");
            print_u32(t0);
            ser_puts(" used=");
            print_u32(si.used_ram / 1024);
            ser_puts("K proc=");
            print_u32(si.process_count);
            ser_puts(" hb=");
            print_u32(shm->heartbeat);
            ser_puts("\n");
        }
#endif

        /* ── Terminal client discovery (Ctrl+Alt+T spawns /bin/terminal;
         * the child registers its surface asynchronously) ── */
        sprach_poll_terminal(&ctx);
        sprach_poll_new_clients(&ctx);
        /* Reconcile the client registry with the compositor before
         * anything reads it (dock, Alt+Tab, workspace switching). */
        sprach_clients_sync(&ctx);
        sprach_alt_tick(&ctx);

        /* ── Mode tick (may change window positions) ── */
        int old_active = ctx.active;
        int old_offs   = ctx.offs;
        int old_dir    = ctx.dir;
        sprach_mode_tick(&ctx);
        int layout_changed = (ctx.active != old_active ||
                              ctx.offs   != old_offs   ||
                              ctx.dir    != old_dir);

        /* ── Repaint demo window buffers: ONLY on ticks whose result
         * will actually reach the screen.  A composite happens on
         * layout changes, per-second chrome repaints and every
         * SPRACH_ANIM_TICKS; repainting on the other ~29/30 ticks
         * wrote buffers nobody ever blitted (~36 MB/s of pure RAM
         * bandwidth at 50 FPS x 3 windows). ── */
        int epoch_now = musr_sc_time();
        if (epoch_now < 0)
            epoch_now = 0;
        int need_composite =
            layout_changed ||
            ((epoch_now % 86400) != ctx.menu_last_second) ||
            ((ctx.tick % SPRACH_ANIM_TICKS) == 0);
        if (need_composite) {
#ifdef SPRACH_FPS_DIAG
            uint32_t t_p = musr_sc_uptime();
#endif
            for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
                if (ctx.wins[i].slot >= 0 && !ctx.wins[i].hidden)
                    sprach_paint_window(&ctx, &ctx.wins[i]);
            }
#ifdef SPRACH_FPS_DIAG
            fpsdiag_ms_paint += musr_sc_uptime() - t_p;
#endif
        }

        /* ── Dock: repaint only when the window set or the active
         * window / terminal-launcher highlight changed ── */
        int taskbar_repainted = 0;
        if (sprach_taskbar_dirty(&ctx)) {
#ifdef SPRACH_FPS_DIAG
            uint32_t t_tb = musr_sc_uptime();
#endif
            sprach_draw_taskbar(&ctx);
#ifdef SPRACH_FPS_DIAG
            fpsdiag_ms_tb += musr_sc_uptime() - t_tb;
#endif
            taskbar_repainted = 1;
        }

        /* ── Menubar: repaint on the 1 Hz clock tick, or whenever the
         * hovered dock entry changed (the app name shown in the bar
         * must follow the cursor immediately, not on the next
         * second). ── */
        int menubar_repainted = 0;
        int sec_now = epoch_now % 86400;
        int clock_ticked = (sec_now != ctx.menu_last_second);
        if (clock_ticked || sprach_menubar_hover_dirty(&ctx)) {
#ifdef SPRACH_FPS_DIAG
            uint32_t t_mb = musr_sc_uptime();
#endif
            ctx.menu_last_second = sec_now;
            sprach_draw_menubar(&ctx);
#ifdef SPRACH_FPS_DIAG
            fpsdiag_ms_mb += musr_sc_uptime() - t_mb;
#endif
            menubar_repainted = 1;
            /* Clock popup (if open) repaints on the same 1 Hz tick. */
            if (clock_ticked && ctx.clock_open && ctx.clock_slot >= 0) {
                sprach_draw_clock_popup(&ctx);
                ctx.clock_last_sec = sec_now;
            }
        }

        /* ── Trigger composite ──
         * 1. Structural changes (layout) → commit + composite.
         * 2. Taskbar / menubar repaint → composite this tick only.
         * 3. Every SPRACH_ANIM_TICKS → slow (~0.5 s) refresh so the
         *    demo progress bar / bouncing dot stay alive without
         *    tanking FPS.  The kernel cursor is hardware-accelerated
         *    and never depends on this. */
        if (layout_changed) {
            sprach_commit_layout(&ctx);
            shm->dirty = 1;
        } else if (taskbar_repainted || menubar_repainted) {
            if (sp_proto_ready) {
                /* New-protocol chrome: push damage+commit instead
                 * of the legacy full-screen dirty flag. */
                if (taskbar_repainted)
                    sprach_proto_repaint(sp_id_tb_surf,
                                         SCREEN_W, TASKBAR_H);
                if (menubar_repainted)
                    sprach_proto_repaint(sp_id_mb_surf,
                                         SCREEN_W, MENUBAR_H);
            } else {
                shm->dirty = 1;
            }
        } else if ((ctx.tick % SPRACH_ANIM_TICKS) == 0) {
            shm->dirty = 1;
        }

        /* ── Reap finished children ──
         * Every app launch is fork + spawn, and the parent (this loop)
         * used to never wait.  A closed app therefore stayed a zombie
         * forever, and a zombie still owns its ELF image window: fm
         * loads at 0x1D00000, so the next launch of fm died in execve
         * with "image 0x1D00000..0x1E153F4 collides with pid 4" and
         * the icon silently did nothing.  That is what "double-click
         * an app twice and the second time it never opens" was.
         *
         * waitpid(-1, WNOHANG) drains every zombie and returns -1 as
         * soon as no child is left, 0 when children exist but none has
         * exited, so this loop always terminates. */
        {
            int wst;
            while (m4k_waitpid(-1, &wst, 1 /* WNOHANG */) > 0) {
                /* reap and drop */
            }
        }

        /* ── Heartbeat ── */
        shm->heartbeat++;

        /* ── Keyboard ── */
#ifdef SPRACH_FPS_DIAG
        {
        uint32_t t_kbd = musr_sc_uptime();
#endif
        struct m4k_keyboard_event ev;
        while (m4k_get_keyboard_event(&ev)) {
            if (!ev.ascii_char)
                continue;

            /* Global chord shortcuts (kernel pre-mapped 0x03..0x05).
             * Run FIRST — before overlays and every forward path. */
            if (ev.ascii_char == 0x03) {
                sprach_alt_tab(&ctx, 0);
                continue;
            }
            if (ev.ascii_char == 0x04) {
                sprach_show_desktop(&ctx);
                continue;
            }
            if (ev.ascii_char == 0x05) {
                sprach_launch_fm(&ctx);
                continue;
            }
            /* Alt+Left / Alt+Right → FM Back/Forward (kernel chord
             * codes 0x1C/0x1D, same namespace idea as 0x03..0x05).
             * Only meaningful when the FM is the top-most client;
             * sprach_fm_key drops them otherwise. */
            if (ev.ascii_char == 0x1C || ev.ascii_char == 0x1D) {
                sprach_fm_key(&ctx, ev.ascii_char);
                continue;
            }

            /* Ctrl+Alt+T → launch the terminal emulator */
            if ((ev.modifiers & (M4K_MOD_CTRL | M4K_MOD_ALT)) ==
                    (M4K_MOD_CTRL | M4K_MOD_ALT) &&
                (ev.ascii_char == 't' || ev.ascii_char == 'T')) {
                sprach_spawn_terminal(&ctx);
                continue;
            }

            /* Rule(=Alt)+Shift+1/2/3/4 → switch virtual desktop.
             * Shift maps the digit row to symbols on the US layout
             * (2→@, 3→#, 4→$) — accept both forms. */
            if ((ev.modifiers & (M4K_MOD_ALT | M4K_MOD_SHIFT)) ==
                    (M4K_MOD_ALT | M4K_MOD_SHIFT)) {
                int desk = -1;
                if (ev.ascii_char >= '1' && ev.ascii_char <= '4')
                    desk = ev.ascii_char - '1';
                else if (ev.ascii_char == '!') desk = 0;
                else if (ev.ascii_char == '@') desk = 1;
                else if (ev.ascii_char == '#') desk = 2;
                else if (ev.ascii_char == '$') desk = 3;
                if (desk >= 0) {
                    sprach_switch_desktop(&ctx, desk);
                    continue;
                }
            }

            /* Rule(=Alt)+1..9 → activate the Nth Dock entry */
            if ((ev.modifiers & M4K_MOD_ALT) &&
                !(ev.modifiers & M4K_MOD_SHIFT) &&
                ev.ascii_char >= '1' && ev.ascii_char <= '9') {
                sprach_dock_activate(&ctx, ev.ascii_char - '1');
                continue;
            }

            /* Launchpad overlay open → it owns the keyboard: filter
             * typing, vi/Tab navigation, Enter launch, Esc clear/
             * close.  Must run BEFORE the bare-Esc handler below
             * and before any terminal/FM forwarding. */
            if (ctx.lp_open && sprach_launchpad_key(&ctx, ev.ascii_char))
                continue;

            /* Open context menu owns the keyboard first: Tab /
             * Shift+Tab cycle items, Enter activates, Esc closes
             * (must run BEFORE the launchpad / Esc chrome handler
             * and before any terminal/FM forwarding). */
            if (sprach_rmenu_key_nav(&ctx, (char)ev.ascii_char))
                continue;

            /* Esc → close launchpad / app menu / app panel /
             * window context menu */
            if (ev.ascii_char == 0x1B) {
                if (ctx.lp_open)
                    sprach_launchpad_toggle(&ctx, 0);
                else if (ctx.mbmenu_open)
                    sprach_mbmenu_close(&ctx);
                else if (ctx.menu_open)
                    sprach_app_menu_toggle(&ctx, 0);
                else if (ctx.rmenu_mode == 4) {
                    sprach_wmenu_toggle(&ctx, 0);
                    ctx.rmenu_mode = 0;
                    ctx.rmenu_win = -1;
                    ctx.rmenu_is_term = 0;
                } else if (ctx.panel_open)
                    sprach_app_panel_toggle(&ctx, 0, 0);
                else if (ctx.clock_open)
                    /* Tray/clock/notification panel.  The notification
                     * popup advertises "esc / click away", so Esc has
                     * to actually do it. */
                    sprach_clock_popup_close(&ctx);
                else if (sprach_ga_key(&ctx, 0x1B,
                                       ev.modifiers))
                    ;   /* no chrome open: hand the Esc to the
                          * focused GUI app (altr INSERT→NORMAL) */
            }

            /* Ctrl+Alt+Q → quit the WM (bare 'q' used to kill the
             * whole desktop whenever the terminal/FM had focus and
             * the user typed a q — check AFTER the focus-forward
             * paths below would have consumed it). */
            if ((ev.modifiers & (M4K_MOD_CTRL | M4K_MOD_ALT)) ==
                    (M4K_MOD_CTRL | M4K_MOD_ALT) &&
                (ev.ascii_char == 'q' || ev.ascii_char == 'Q')) {
                ser_puts("[SPRACH] quitting (Ctrl+Alt+Q)\n");
                m4k_exit(0);
            }

            /* GUI-app clients (calc/clock/logview/.../altr2):
             * width-dispatched mailboxes.  This must run BEFORE the
             * terminal forward below — the serial-autologin terminal
             * is always present and !hidden on the full-test ISO, so
             * it used to swallow every keystroke and the newly
             * spawned top-most GUI app never saw its keys.  ga_key
             * only consumes a key when the TOP-MOST surface matches a
             * registered app width AND its mailbox magic is live. */
            if (sprach_ga_key(&ctx, ev.ascii_char, ev.modifiers)) {
                continue;
            }

            /* Terminal window active → forward the keystroke.
             *
             * The test used to be ctx.active < 0, which is true for
             * EVERY foreign client, not just the terminal: with a
             * terminal open, the file manager could never receive a
             * keystroke because this branch swallowed them all.
             * focus_fg_slot < 0 means "no foreign client holds the
             * focus", i.e. the terminal is the front window.  Ctrl
             * chords arrive as raw ASCII, so translate them to the
             * control codes a shell expects (Ctrl+C = 0x03). */
            if (focus_fg_slot < 0 && ctx.term_slot >= 0 &&
                !ctx.term_hidden) {
                unsigned char tch = ev.ascii_char;
                if ((ev.modifiers & M4K_MOD_CTRL)) {
                    if (tch >= 'a' && tch <= 'z')
                        tch = (unsigned char)(tch - 'a' + 1);
                    else if (tch >= 'A' && tch <= 'Z')
                        tch = (unsigned char)(tch - 'A' + 1);
                    else if (tch == ' ')
                        tch = 0x00;
                    else if (tch == '[')
                        tch = 0x1B;
                }
                sprach_terminal_key(&ctx, tch);
                continue;
            }

            /* File manager running and on top → forward there too.
             * The FM registers its key mailbox at FM_MAILBOX_BASE on
             * startup; if the magic isn't there it isn't running.
             * Ctrl chords arrive as raw ASCII from the kernel keymap
             * (Ctrl+L = 'l'); translate to the control codes fm.c
             * expects — same fix the ga dispatch needed. */
            {
                unsigned char fch = ev.ascii_char;
                if ((ev.modifiers & 0x02u) && fch >= 'a' && fch <= 'z')
                    fch = (unsigned char)(fch - 'a' + 1);
                if (sprach_fm_key(&ctx, fch)) {
                    continue;
                }
            }

            sprach_mode_key(&ctx, ev.ascii_char);
        }
#ifdef SPRACH_FPS_DIAG
        fpsdiag_ms_kbd += musr_sc_uptime() - t_kbd;
        }
#endif

        /* ── Mouse ── */
#ifdef SPRACH_FPS_DIAG
        {
            uint32_t t_ms = musr_sc_uptime();
            sprach_handle_mouse(&ctx);
            fpsdiag_ms_mouse += musr_sc_uptime() - t_ms;
        }
#else
        sprach_handle_mouse(&ctx);
#endif

        /* ── Frame pacing.  The syscall ISR (quantum-gated yield)
         * hands the CPU to other processes once the 1 ms quantum
         * expires, so fairness no longer depends on this sleep;
         * 5 ms keeps the poll cadence high (input latency low)
         * while still hlt-idling between polls. ── */
#ifdef SPRACH_FPS_DIAG
        fpsdiag_ms_loop += musr_sc_uptime() - fpsdiag_t0;
        fpsdiag_t0 = musr_sc_uptime();   /* reset per-frame */
#endif
        m4k_sleep(5);
    }
}
