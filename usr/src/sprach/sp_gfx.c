/*
 * M4KK1 4P1 - usr/src/sprach/sp_gfx.c
 * Description: Sprach window manager module (sp_gfx.c).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "sprach_int.h"

/* ── Zig hot-path pixel primitives (docs/zig-standard.md) ──
 * The Zig drawing backend shares the same glyph cache and clipping
 * path as C. Geometry primitives remain accelerated. */
#ifdef USE_ZIG_DRAW
extern void zsp_fill(uint32_t *buf, int n, uint32_t c);
extern void zsp_rect(uint32_t *buf, int bw, int bh, int x, int y,
                     int rw, int rh, uint32_t c);
extern void zsp_px(uint32_t *buf, int bw, int bh, int x, int y,
                   uint32_t c);
extern void zsp_gradient(uint32_t *buf, int bw, int bh, uint32_t top,
                         uint32_t bot, int gbase, int gmax);
#endif

/* ── Copland new-protocol client state (phase 3: WM identity) ──
 *
 * Sprach connects through the same connection table as cptest, but
 * binds copland_compositor FIRST and thereby claims the WM privilege
 * (spec §15).  Its chrome surfaces (menubar, taskbar) live on the
 * new protocol; app windows stay on the legacy shm cmd ring until
 * they are migrated. */
struct cp_conn *sp_conn;
struct cp_objmap sp_map;
static uint8_t sp_reqbuf[CP_MSG_MAX];
struct cp_msgbuf sp_mb;

uint32_t sp_id_comp;       /* compositor object id */
uint32_t sp_id_shm;        /* shm object id */
uint32_t sp_id_pool;       /* pool covering all chrome buffers */
uint32_t sp_id_mb_surf;    /* menubar surface */
uint32_t sp_id_tb_surf;    /* taskbar surface */
uint32_t sp_id_mb_buf;     /* menubar buffer */
uint32_t sp_id_tb_buf;     /* taskbar buffer */
uint8_t  sp_proto_ready;   /* handshake done */

void sp_send(uint32_t obj, uint32_t op)
{
    struct cp_ring r;

    if (cp_msg_finish(&sp_mb) < 0)
        return;
    cp_ring_init(&r, &sp_conn->req_head, &sp_conn->req_tail,
                 sp_conn->req_data, sp_conn->req_size);
    cp_ring_write(&r, sp_reqbuf, sp_mb.len);
}

/* Forward decl: defined later in this file (used by the Preferences
 * panel click handler for the theme-change repaint). */

void sp_req(uint32_t obj, uint32_t op)
{
    cp_msg_start(&sp_mb, sp_reqbuf, sizeof(sp_reqbuf), obj, op);
}

int sp_evt_pop(uint32_t *obj, uint32_t *op, uint32_t *a0)
{
    uint8_t buf[CP_MSG_MAX];
    struct cp_ring r;
    int rc;

    cp_ring_init(&r, &sp_conn->evt_head, &sp_conn->evt_tail,
                 sp_conn->evt_data, sp_conn->evt_size);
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

int sp_wait_evt(uint32_t obj, uint32_t op, int spins)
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
uint32_t focus_seen_mask;   /* new-client one-shot (poll_new_clients) */
int focus_fg_slot = -1;     /* last foreign client we focused (-1 none) */

/* Window pixel buffers live in the surface arena (one 4 MiB slot each)
 * so that Copland — a separate address space under passby — can read
 * them.  Filled in by sprach_alloc_surfaces() from _start(). */
uint32_t *sprach_bufs[SPRACH_WINDOW_COUNT];

/* Per-window maximize backing stores.  A single shared buffer let two
 * maximized windows alias each other's pixels — the second MAX
 * silently repainted the first window's content. */
uint32_t *maximize_bufs[SPRACH_WINDOW_COUNT];

/* Taskbar and menubar share one arena slot (taskbar first, menubar
 * after it): Copland's chrome pool spans [taskbar_buf, menubar_buf end)
 * and both must stay contiguous. */
uint32_t *sp_chrome_slot;
uint32_t *taskbar_buf;
uint32_t *menubar_buf;
/* menubar_buf stays static; its address is passed directly. */
#define SP_TASKBAR_BUF taskbar_buf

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
#define M4K_UI_CLIENT
#include "../lib/ui_text.h"

static void sp_px(uint32_t *buf, int bw, int bh, int x, int y, uint32_t c)
{
#ifdef USE_ZIG_DRAW
    zsp_px(buf, bw, bh, x, y, c);
#else
    if (x >= 0 && x < bw && y >= 0 && y < bh)
        buf[y * bw + x] = c;
#endif
}

void sp_fill(uint32_t *buf, int n, uint32_t c)
{
#ifdef USE_ZIG_DRAW
    zsp_fill(buf, n, c);
#else
    musr_fill32(buf, (size_t)n, c);
#endif
}

void sp_rect(uint32_t *buf, int bw, int bh, int x, int y,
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
void sp_frame(uint32_t *buf, int bw, int bh, int x, int y,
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

void sp_buf_fill(struct sprach_window *w, uint32_t c)
{
    /* rep stosd bulk fill instead of a per-pixel C loop */
    musr_fill32(w->buf, (size_t)(w->w * w->h), c);
}

void sp_buf_rect(struct sprach_window *w, int x, int y,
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

/** Use the same fractional metrics for painting and pointer targets. */
int sp_text_width(const char *s, int bold) {
	return musr_ui_size(s, bold);
}

void sp_draw_str(uint32_t *buf, int bw, int bh, int x, int y,
                 const char *s, uint32_t fg) {
	musr_ui_text(buf, bw, bw, bh, x, y, s, -1, fg, 0);
}

void sp_draw_str_bold(uint32_t *buf, int bw, int bh, int x, int y,
                      const char *s, uint32_t fg) {
	musr_ui_text(buf, bw, bw, bh, x, y, s, -1, fg, 1);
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

/** sp_wall_lerp - linear blend between two 0x00RRGGBB colors (t in 0..255). */
static uint32_t sp_wall_lerp(uint32_t a, uint32_t b, uint32_t t)
{
    uint32_t inv = 255u - t;
    uint32_t r = ((((a >> 16) & 0xFFu) * inv + ((b >> 16) & 0xFFu) * t) / 255u) & 0xFFu;
    uint32_t g = ((((a >> 8) & 0xFFu) * inv + ((b >> 8) & 0xFFu) * t) / 255u) & 0xFFu;
    uint32_t bl = (((a & 0xFFu) * inv + (b & 0xFFu) * t) / 255u) & 0xFFu;
    return (r << 16) | (g << 8) | bl;
}

/* ── Dynamic Wallpaper Engine (2026-12 Manuscript) ──
 * Supports built-in animated themes:
 *   6 = Aurora, 7 = Wave, 8 = Solar, 9+ = Custom .m4v (/export/wallpapers/*.m4v)
 * Paced at ~6 Hz on wall-clock uptime so Sprach stays >= 60 FPS in QEMU. */
static const int8_t sp_sin32[32] = {
    0, 25, 49, 71, 90, 106, 117, 125,
    127, 125, 117, 106, 90, 71, 49, 25,
    0, -25, -49, -71, -90, -106, -117, -125,
    -127, -125, -117, -106, -90, -71, -49, -25
};

struct sp_m4v_kf {
    uint32_t top, bot, accent;
    int x_pct, y_pct, radius;
};

static struct sp_m4v_kf sp_m4v_kfs[8];
static int sp_m4v_frames = 0;
static int sp_m4v_mode = 0;  /* 0=Aurora 1=Orbs 2=Waves 3=Rings */
int sp_m4v_loaded = 0;
uint32_t sp_dyn_phase = 0;
char sp_dyn_m4v_path[64] = "/export/wallpapers/custom.m4v";

static uint32_t sp_parse_hex(const char *s, const char **endp)
{
    uint32_t v = 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        s += 2;
    while (*s) {
        char c = *s;
        if (c >= '0' && c <= '9') v = (v << 4) | (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') v = (v << 4) | (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v = (v << 4) | (uint32_t)(c - 'A' + 10);
        else break;
        s++;
    }
    if (endp) *endp = s;
    return v;
}

static int sp_parse_dec(const char *s, const char **endp)
{
    int v = 0;
    while (*s >= '0' && *s <= '9') {
        v = v * 10 + (*s - '0');
        s++;
    }
    if (endp) *endp = s;
    return v;
}

void sp_m4v_load(const char *path)
{
    static char fbuf[1536];
    const char *p = (path && path[0]) ? path : "/export/wallpapers/custom.m4v";
    int fd = musr_sc_open(p, O_RDONLY);
    sp_m4v_frames = 0;
    sp_m4v_mode = 0;
    sp_m4v_loaded = 0;
    if (fd < 0)
        return;
    int n = musr_sc_read(fd, fbuf, (int)sizeof(fbuf) - 1);
    musr_sc_close(fd);
    if (n <= 4)
        return;
    fbuf[n] = '\0';
    if (fbuf[0] != 'M' || fbuf[1] != '4' || fbuf[2] != 'V' || fbuf[3] != '1')
        return;

    int i = 0;
    while (i < n) {
        int ls = i;
        while (i < n && fbuf[i] != '\n' && fbuf[i] != '\r')
            i++;
        int le = i;
        while (i < n && (fbuf[i] == '\n' || fbuf[i] == '\r'))
            i++;
        if (le <= ls)
            continue;
        fbuf[le] = '\0';
        const char *ln = &fbuf[ls];
        if (ln[0] == 'f' && ln[1] == 'r' && ln[2] == 'a' && ln[3] == 'm' &&
            ln[4] == 'e' && ln[5] == 's' && ln[6] == '=') {
            int f = sp_parse_dec(ln + 7, 0);
            if (f >= 1 && f <= 8) sp_m4v_frames = f;
        } else if (ln[0] == 'm' && ln[1] == 'o' && ln[2] == 'd' &&
                   ln[3] == 'e' && ln[4] == '=') {
            const char *m = ln + 5;
            if (m[0] == 'O') sp_m4v_mode = 1;
            else if (m[0] == 'W') sp_m4v_mode = 2;
            else if (m[0] == 'R') sp_m4v_mode = 3;
            else sp_m4v_mode = 0;
        } else if (ln[0] == 'k' && ln[1] == 'f' && ln[2] >= '0' &&
                   ln[2] <= '7' && ln[3] == '=') {
            int idx = ln[2] - '0';
            const char *q = ln + 4;
            sp_m4v_kfs[idx].top = sp_parse_hex(q, &q);
            if (*q == ',') q++;
            sp_m4v_kfs[idx].bot = sp_parse_hex(q, &q);
            if (*q == ',') q++;
            sp_m4v_kfs[idx].accent = sp_parse_hex(q, &q);
            if (*q == ',') q++;
            sp_m4v_kfs[idx].x_pct = sp_parse_dec(q, &q);
            if (*q == ',') q++;
            sp_m4v_kfs[idx].y_pct = sp_parse_dec(q, &q);
            if (*q == ',') q++;
            sp_m4v_kfs[idx].radius = sp_parse_dec(q, &q);
            if (idx + 1 > sp_m4v_frames)
                sp_m4v_frames = idx + 1;
            sp_m4v_loaded = 1;
        }
    }
}

static void sp_wall_dyn_endpoints(uint32_t theme, uint32_t phase,
                                  uint32_t *top_out, uint32_t *bot_out,
                                  uint32_t *acc_out)
{
    uint32_t s = (uint32_t)(sp_sin32[phase & 31u] + 127); /* 0..254 */
    if (theme == 6) {
        *top_out = sp_wall_lerp(0x000A1B2Eu, 0x00132C38u, s);
        *bot_out = sp_wall_lerp(0x00123A42u, 0x001E564Au, s);
        *acc_out = sp_wall_lerp(0x0024C89Au, 0x0048A0F0u, s);
    } else if (theme == 7) {
        *top_out = sp_wall_lerp(0x000C1E3Eu, 0x00142C54u, s);
        *bot_out = sp_wall_lerp(0x001C4874u, 0x0024608Cu, s);
        *acc_out = sp_wall_lerp(0x0040B0E8u, 0x0060D4F8u, s);
    } else if (theme == 8) {
        *top_out = sp_wall_lerp(0x00261830u, 0x003A1E38u, s);
        *bot_out = sp_wall_lerp(0x006C3A28u, 0x008C5430u, s);
        *acc_out = sp_wall_lerp(0x00F4A042u, 0x00F8C460u, s);
    } else if (sp_m4v_loaded && sp_m4v_frames > 0) {
        uint32_t seg = (phase >> 2) % (uint32_t)sp_m4v_frames;
        uint32_t nxt = (seg + 1u) % (uint32_t)sp_m4v_frames;
        uint32_t sub = (phase & 3u) * 64u;
        *top_out = sp_wall_lerp(sp_m4v_kfs[seg].top, sp_m4v_kfs[nxt].top, sub);
        *bot_out = sp_wall_lerp(sp_m4v_kfs[seg].bot, sp_m4v_kfs[nxt].bot, sub);
        *acc_out = sp_wall_lerp(sp_m4v_kfs[seg].accent, sp_m4v_kfs[nxt].accent, sub);
    } else {
        *top_out = sp_wall_lerp(0x00141A34u, 0x001E284Cu, s);
        *bot_out = sp_wall_lerp(0x002A3C6Au, 0x00385082u, s);
        *acc_out = sp_wall_lerp(0x005A8AF4u, 0x008860F0u, s);
    }
}

void sp_wall_dyn_paint(uint32_t *buf, int w, int h,
                              uint32_t theme, uint32_t phase)
{
    uint32_t top, bot, acc;
    sp_wall_dyn_endpoints(theme, phase, &top, &bot, &acc);
    int band_cy = (h / 2) + ((int)sp_sin32[(phase * 2u) & 31u] * (h / 5)) / 128;
    int band_half = h / 4;
    if (theme >= 9 && sp_m4v_loaded && sp_m4v_frames > 0) {
        uint32_t seg = (phase >> 2) % (uint32_t)sp_m4v_frames;
        band_cy = (sp_m4v_kfs[seg].y_pct * h) / 100;
        if (sp_m4v_kfs[seg].radius > 10)
            band_half = sp_m4v_kfs[seg].radius * 2;
        if (band_half > h / 2) band_half = h / 2;
    }

    for (int y = 0; y < h; y++) {
        uint32_t f = (uint32_t)(WORK_AREA_Y + y) * 255u / (uint32_t)(SCREEN_H - 1);
        uint32_t c = sp_wall_lerp(top, bot, f);
        int dy = y - band_cy;
        if (dy < 0) dy = -dy;
        if (dy < band_half) {
            uint32_t glow = (uint32_t)(band_half - dy) * 96u / (uint32_t)band_half;
            c = sp_wall_lerp(c, acc, glow);
        }
        musr_fill32(&buf[y * w], (size_t)w, c);
    }

    /* Subtle horizontal shimmer crest for Wave/Orbs/Rings without per-pixel cost */
    int cx = (w / 2) + ((int)sp_sin32[(phase + 8u) & 31u] * (w / 3)) / 128;
    if (theme >= 9 && sp_m4v_loaded && sp_m4v_frames > 0) {
        uint32_t seg = (phase >> 2) % (uint32_t)sp_m4v_frames;
        cx = (sp_m4v_kfs[seg].x_pct * w) / 100;
    }
    int rx = (theme == 7 || (theme >= 9 && sp_m4v_mode == 2)) ? 220 : 120;
    int ry = (theme == 7 || (theme >= 9 && sp_m4v_mode == 2)) ? 18 : 64;
    ua_fill_round_a(buf, w, h, cx - rx / 2, band_cy - ry / 2, rx, ry,
                    ry / 2, acc, 42);
}

/** sp_wall_at - wallpaper colour at screen row y. */
uint32_t sp_wall_at(int y)
{
    uint32_t theme = shm_wallpaper_theme();
    uint32_t top, bot, acc, f;

    if (y < 0)
        y = 0;
    if (y >= SCREEN_H)
        y = SCREEN_H - 1;
    if (theme >= 6) {
        sp_wall_dyn_endpoints(theme, sp_dyn_phase, &top, &bot, &acc);
    } else {
        top = sp_wall_themes[theme].top;
        bot = sp_wall_themes[theme].bot;
    }
    f = (uint32_t)y * 255u / (uint32_t)(SCREEN_H - 1);
    return sp_wall_lerp(top, bot, f);
}

/** sp_material - `base` at `op` (0..255) over the wallpaper at row y. */
uint32_t sp_material(int y, uint32_t base, int op)
{
    return ua_blend(sp_wall_at(y), base, op);
}

/** sp_material_span - fill a horizontal run with the material tint. */
void sp_material_span(uint32_t *buf, int bw, int bh, int x, int y,
                             int w, uint32_t base, int op)
{
    ua_span(buf, bw, bh, x, y, w, sp_material(y, base, op), 255);
}

/** sp_draw_brand_logo - M4KK1 geometric |V| system logo:
 * left bar : middle V : right bar = 1 : 1.25 : 1 (IV + I = M), centered at cx. */
void sp_draw_brand_logo(uint32_t *buf, int bw, int bh,
                        int cx, int y, int h, uint32_t bar_col, uint32_t v_col)
{
    if (h < 8) h = 8;
    int bar_w = (h * 33 + 50) / 100;
    if (bar_w < 3) bar_w = 3;
    int v_w = (bar_w * 125 + 50) / 100;
    if (v_w < bar_w + 1) v_w = bar_w + 1;
    int gap = (bar_w >= 8) ? 2 : 1;
    int total_w = bar_w + gap + v_w + gap + bar_w;
    int x0 = cx - total_w / 2;

    /* Left bar (1.0) */
    sp_rect(buf, bw, bh, x0, y, bar_w, h, bar_col);

    /* Middle inverted triangle V (1.25) */
    {
        int vx_mid = x0 + bar_w + gap + v_w / 2;
        int vh = (h > 10) ? h : (h - 1);
        for (int r = 0; r < vh; r++) {
            int span = v_w - (r * (v_w - 1)) / (vh > 1 ? vh - 1 : 1);
            if (span < 1) span = 1;
            sp_rect(buf, bw, bh, vx_mid - span / 2, y + r, span, 1, v_col);
        }
    }

    /* Right bar (1.0) */
    sp_rect(buf, bw, bh, x0 + bar_w + gap + v_w + gap, y, bar_w, h, bar_col);
}

/** sp_brand_mark - Menubar M4KK1 geometric |V| logo (exact 1 : 1.25 : 1). */
void sp_brand_mark(uint32_t *buf, int bw, int bh, int x, int y,
                          uint32_t c)
{
    uint32_t ink = c ? c : (ua_theme_id() ? 0x00F3F4F6u : 0x00111827u);
    sp_draw_brand_logo(buf, bw, bh, x + 8, y, 12, ink, ink);
}

/* ── Wait helper: poll keyboard until Copland creates a surface ── */

/* System tray glyphs: Control Center, Battery (when present), Bell/NowPlaying */
#define TRAY_ICON  16

void sp_icon_control_center(uint32_t *buf, int bw, int bh, int x, int y,
                                   uint32_t col)
{
    /* Exact HTML demo Quick Control 2-slider icon (14x14 centered in 16x16):
     * top track with left knob, bottom track with right knob. */
    sp_rect(buf, bw, bh, x + 2, y + 4, 12, 2, col);
    sp_disc(buf, bw, bh, x + 6, y + 5, 2, col, col);
    sp_rect(buf, bw, bh, x + 2, y + 10, 12, 2, col);
    sp_disc(buf, bw, bh, x + 10, y + 11, 2, col, col);
}

/* Color-coded battery glyph (2026-12 manuscript) rendered via Apple SF Symbol:
 * normal, green = charging, yellow = powersave, red = <=20%. */
void sp_icon_battery(uint32_t *buf, int bw, int bh, int x, int y,
                            int pct, int state)
{
    int dark = (int)ua_theme_id();
    uint32_t col = UA_LABEL;
    int sym = SF_BATTERY_100;
    if (state == 2) { col = 0x0024B84Cu; sym = SF_BATTERY_BOLT; }
    else if (state == 3) { col = 0x00E8A800u; sym = SF_BATTERY_75; }
    else if (state == 4 || pct <= 20) { col = 0x00E0342Au; sym = SF_BATTERY_50; }
    else if (pct <= 55) sym = SF_BATTERY_50;
    else if (pct <= 82) sym = SF_BATTERY_75;
    sf_draw_shadow(buf, bw, bh, x + 1, y + 1, sym, col,
                   dark ? 0x00000000u : 0x00FFFFFFu, dark ? 110 : 175);
}

void sp_icon_bell(uint32_t *buf, int bw, int bh, int x, int y,
                         uint32_t col, int has_badge)
{
    int dark = (int)ua_theme_id();
    sf_draw_shadow(buf, bw, bh, x + 1, y + 1, SF_BELL, col,
                   dark ? 0x00000000u : 0x00FFFFFFu, dark ? 110 : 175);
    if (has_badge)
        ua_disc(buf, bw, bh, x + 12, y + 3, 2, 0x00FF3B30u, 0x00C82018u);
}

void sp_icon_network(uint32_t *buf, int bw, int bh, int x, int y,
                            uint32_t col, int up)
{
    int dark = (int)ua_theme_id();
    sf_draw_shadow(buf, bw, bh, x + 1, y + 1, up ? SF_WIFI : SF_WIFI_SLASH,
                   up ? col : UA_LABEL3,
                   dark ? 0x00000000u : 0x00FFFFFFu, dark ? 110 : 175);
}

/* Crisp rounded glass squircle backing for OS desktop / Launchpad / Mobile icons:
 * soft two-layer ambient drop shadow, subtle frosted translucent plate,
 * 1px top inner specular highlight, and Nordic hairline rim. */
void sp_icon_glass_tile(uint32_t *buf, int bw, int bh,
                        int x, int y, int sz, int r, int sel, int dark)
{
    uint32_t fill = sel ? (dark ? 0x001E3A56u : 0x000EA5E9u)
                        : (dark ? 0x00182230u : 0x00F8FAFCu);
    int fill_a = sel ? (dark ? 156 : 112) : (dark ? 116 : 68);
    uint32_t rim = sel ? 0x0038BDF8u : (dark ? 0x00475569u : 0x00E2E8F0u);

    /* Soft two-layer ambient drop shadow */
    ua_fill_round_a(buf, bw, bh, x + 1, y + 3, sz, sz, r, 0x00060B14u, 38);
    ua_fill_round_a(buf, bw, bh, x, y + 1, sz, sz, r, 0x00060B14u, 52);
    /* Frosted translucent glass squircle body */
    ua_fill_round_a(buf, bw, bh, x, y, sz, sz, r, fill, fill_a);
    /* Subtle top inner specular highlight (glass lip) */
    if (sz > r * 2 + 2)
        ua_span(buf, bw, bh, x + r, y + 1, sz - r * 2, 0x00FFFFFFu,
                sel ? 145 : (dark ? 62 : 138));
    /* Crisp outer rim */
    ua_stroke_round(buf, bw, bh, x, y, sz, sz, r, rim);
}

/* Surface width the file manager claims.  Declared up here because the
 * client registry (which runs before the FM mailbox section) needs it;
 * fm.c's own FM_W must stay in sync. */
