/*
 * M4KK1 4P1 - terminal.c
 * Description: Graphical terminal emulator hosting a real m4sh child
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * Architecture (true fork + exec + pipes):
 *
 *   Sprach (WM)                    terminal (this)               m4shg
 *   ─────────────                  ───────────────────           ─────────
 *   keystrokes ──> term_mailbox ──> drain mailbox,
 *                                   write byte ──> pipe_in ──> fd 0 read
 *                                   read pipe_out <───────────── fd 1 write
 *                                   paint 80x25 grid
 *                                   surface->dirty = 1
 *
 * The terminal forks; the child creates a pipe, dup2's it onto
 * fd 0/1, then m4k_spawn("/bin/m4shg") — the 4P1 exec (in-place ELF
 * replace) of the pipe-redirected graphical shell, linked at
 * 0x1000000 so it never overlaps the live serial shell at 0x800000.
 *
 * Ownership split with Sprach is unchanged from the mailbox era
 * (see skill m4kk1-graphics-stack): Sprach owns the keyboard and
 * chrome clicks, the terminal owns its surface pixel buffer.
 *
 * 80x25 grid, 8x16 cells (kernel font_8x16 glyph table copied here so
 * the terminal stays self-contained), scrollback via PageUp/PageDown
 * (0x01/0x02 private keycodes from the E0-extension keyboard path),
 * ANSI color/filter for the shell's escape sequences.
 */

#include "../lib/libcopland.h"
#include "../lib/musr_inline.h"
#include "../lib/musr_memmove.h"
#include "../lib/ui_apple.h"
#include "m4sh.h"

/* Globals required by the m4sh.h ABI (unused here) */
int out_fd = 1;
char cwd[256] = "/";

/* ── Window geometry (must match Sprach's TERM_WIN_* constants) ── */

#define TERM_W          680
#define TERM_H          456
#define TERM_TITLE_H    UA_TITLE_H

#define TERM_COLS       80
#define TERM_ROWS       25
#define TERM_CHAR_W     8
#define TERM_CHAR_H     16
#define TERM_ORIGIN_X   ((TERM_W - TERM_COLS * TERM_CHAR_W) / 2)
#define TERM_ORIGIN_Y   (TERM_TITLE_H + 6)

/* Scrollback: rows kept above the visible screen */
#define TERM_SCROLLBACK 500

/* ── Colors (BGRA) ── */

#define TCOL_TITLE      0x00303060
#define TCOL_BODY       0x00101828
#define TCOL_TEXT       0x00E5ECFA
#define TCOL_PROMPT     0x005DEAC1
#define TCOL_ERR        0x00FF7D88

/* Scrollbar: track a shade lighter than the body so the margin reads as
 * a gutter, thumb light enough to see against it at 10 px wide. */
#define TCOL_SB_TRACK   0x00181C26
#define TCOL_SB_THUMB   0x00707888
#define TCOL_SB_EDGE    0x00C8D4E4

/* ── Pixel buffer (surface arena; Copland blits this via
 * surface->buffer_ptr) ──
 * Maximized work area under the 24px bar + 48px dock = 800x528. */

/* Client pixel buffer.  Stride is TERM_BUF_W (800), NOT TERM_W (680):
 * the extra headroom serves the maximized geometry (800x528 work
 * area, set by Sprach's sprach_term_toggle_max).  The buffer stride
 * is announced to Copland via copland_surface.buffer_stride — see
 * the blit path in copland.c and m4k_gfx_blit_stride(). */
#define TERM_BUF_W      800
#define TERM_BUF_H      546

/* Arena slot, allocated first thing in _start. */
static uint32_t *term_buf;

/* ── 8x16 font (same table as kernel font_8x16.c, 0x20..0x7E) ── */

#define FONT_CHARS 95
#define FONT_W 8
#define FONT_H 16

#define M4K_UI_MONO
#define M4K_UI_CLIENT
#include "../lib/ui_text.h"

/* ── xterm-256 palette ──
 * Values use the same 0xAARRGGBB layout as TCOL_* above
 * (TCOL_PROMPT 0x005DEAC1 = rgb(0,224,96)).  Indices 0-15 are the
 * standard colors, 16-231 the 6x6x6 cube (steps 0/95/135/175/215/255),
 * 232-255 a grayscale ramp 8..238. */

static const uint32_t term_256_rgb[256] = {
	0x00101828, 0x00F07288, 0x0049DBA2, 0x00FFC278, 0x007AABFF, 0x00C997F7,
	0x0059D4E7, 0x00D2DCEB, 0x009CAAC1, 0x00FF8791, 0x006CF6C4, 0x00FFDE92,
	0x008EC7FF, 0x00E1ABFF, 0x0086F6FF, 0x00FFFFFF, 0x00000000, 0x0000005F,
	0x00000087, 0x000000AF, 0x000000D7, 0x000000FF, 0x00005F00, 0x00005F5F,
	0x00005F87, 0x00005FAF, 0x00005FD7, 0x00005FFF, 0x00008700, 0x0000875F,
	0x00008787, 0x000087AF, 0x000087D7, 0x000087FF, 0x0000AF00, 0x0000AF5F,
	0x0000AF87, 0x0000AFAF, 0x0000AFD7, 0x0000AFFF, 0x0000D700, 0x0000D75F,
	0x0000D787, 0x0000D7AF, 0x0000D7D7, 0x0000D7FF, 0x0000FF00, 0x0000FF5F,
	0x0000FF87, 0x0000FFAF, 0x0000FFD7, 0x0000FFFF, 0x005F0000, 0x005F005F,
	0x005F0087, 0x005F00AF, 0x005F00D7, 0x005F00FF, 0x005F5F00, 0x005F5F5F,
	0x005F5F87, 0x005F5FAF, 0x005F5FD7, 0x005F5FFF, 0x005F8700, 0x005F875F,
	0x005F8787, 0x005F87AF, 0x005F87D7, 0x005F87FF, 0x005FAF00, 0x005FAF5F,
	0x005FAF87, 0x005FAFAF, 0x005FAFD7, 0x005FAFFF, 0x005FD700, 0x005FD75F,
	0x005FD787, 0x005FD7AF, 0x005FD7D7, 0x005FD7FF, 0x005FFF00, 0x005FFF5F,
	0x005FFF87, 0x005FFFAF, 0x005FFFD7, 0x005FFFFF, 0x00870000, 0x0087005F,
	0x00870087, 0x008700AF, 0x008700D7, 0x008700FF, 0x00875F00, 0x00875F5F,
	0x00875F87, 0x00875FAF, 0x00875FD7, 0x00875FFF, 0x00878700, 0x0087875F,
	0x00878787, 0x008787AF, 0x008787D7, 0x008787FF, 0x0087AF00, 0x0087AF5F,
	0x0087AF87, 0x0087AFAF, 0x0087AFD7, 0x0087AFFF, 0x0087D700, 0x0087D75F,
	0x0087D787, 0x0087D7AF, 0x0087D7D7, 0x0087D7FF, 0x0087FF00, 0x0087FF5F,
	0x0087FF87, 0x0087FFAF, 0x0087FFD7, 0x0087FFFF, 0x00AF0000, 0x00AF005F,
	0x00AF0087, 0x00AF00AF, 0x00AF00D7, 0x00AF00FF, 0x00AF5F00, 0x00AF5F5F,
	0x00AF5F87, 0x00AF5FAF, 0x00AF5FD7, 0x00AF5FFF, 0x00AF8700, 0x00AF875F,
	0x00AF8787, 0x00AF87AF, 0x00AF87D7, 0x00AF87FF, 0x00AFAF00, 0x00AFAF5F,
	0x00AFAF87, 0x00AFAFAF, 0x00AFAFD7, 0x00AFAFFF, 0x00AFD700, 0x00AFD75F,
	0x00AFD787, 0x00AFD7AF, 0x00AFD7D7, 0x00AFD7FF, 0x00AFFF00, 0x00AFFF5F,
	0x00AFFF87, 0x00AFFFAF, 0x00AFFFD7, 0x00AFFFFF, 0x00D70000, 0x00D7005F,
	0x00D70087, 0x00D700AF, 0x00D700D7, 0x00D700FF, 0x00D75F00, 0x00D75F5F,
	0x00D75F87, 0x00D75FAF, 0x00D75FD7, 0x00D75FFF, 0x00D78700, 0x00D7875F,
	0x00D78787, 0x00D787AF, 0x00D787D7, 0x00D787FF, 0x00D7AF00, 0x00D7AF5F,
	0x00D7AF87, 0x00D7AFAF, 0x00D7AFD7, 0x00D7AFFF, 0x00D7D700, 0x00D7D75F,
	0x00D7D787, 0x00D7D7AF, 0x00D7D7D7, 0x00D7D7FF, 0x00D7FF00, 0x00D7FF5F,
	0x00D7FF87, 0x00D7FFAF, 0x00D7FFD7, 0x00D7FFFF, 0x00FF0000, 0x00FF005F,
	0x00FF0087, 0x00FF00AF, 0x00FF00D7, 0x00FF00FF, 0x00FF5F00, 0x00FF5F5F,
	0x00FF5F87, 0x00FF5FAF, 0x00FF5FD7, 0x00FF5FFF, 0x00FF8700, 0x00FF875F,
	0x00FF8787, 0x00FF87AF, 0x00FF87D7, 0x00FF87FF, 0x00FFAF00, 0x00FFAF5F,
	0x00FFAF87, 0x00FFAFAF, 0x00FFAFD7, 0x00FFAFFF, 0x00FFD700, 0x00FFD75F,
	0x00FFD787, 0x00FFD7AF, 0x00FFD7D7, 0x00FFD7FF, 0x00FFFF00, 0x00FFFF5F,
	0x00FFFF87, 0x00FFFFAF, 0x00FFFFD7, 0x00FFFFFF, 0x00080808, 0x00121212,
	0x001C1C1C, 0x00262626, 0x00303030, 0x003A3A3A, 0x00444444, 0x004E4E4E,
	0x00585858, 0x00626262, 0x006C6C6C, 0x00767676, 0x00808080, 0x008A8A8A,
	0x00949494, 0x009E9E9E, 0x00A8A8A8, 0x00B2B2B2, 0x00BCBCBC, 0x00C6C6C6,
	0x00D0D0D0, 0x00DADADA, 0x00E4E4E4, 0x00EEEEEE,
};

/* ── Character grid + scrollback ── */

typedef struct {
    char ch;
    uint16_t attr;         /* bit15 set: xterm-256 index in low byte;
                            * else ATTR_* palette above */
    uint16_t bg;           /* background, same encoding as attr:
                            * ATTR_256|idx, else ATTR_TEXT = default */
} term_cell_t;

#define ATTR_TEXT   0
#define ATTR_PROMPT 1
#define ATTR_ERR    2
#define ATTR_256    0x8000  /* OR'ed with palette index 0..255 */

static term_cell_t term_lines[TERM_ROWS + TERM_SCROLLBACK][TERM_COLS];
static int term_top = 0;   /* first visible row; history accumulates
                            * ABOVE it as term_top grows */
static int term_row = 0;                 /* cursor row (screen space) */
static int term_col = 0;                 /* cursor column */
static int term_scrollback = 0;          /* >0: viewport raised rows */
static int last_scrollback = 0;          /* damage: viewport moved? */

/* ── Row-granular damage tracking ──
 * Which viewport rows changed since the last render.  -1 = none.
 * The main loop turns this into a tight dmg rect so Copland
 * re-composites one text row instead of the whole window per key. */
static int dmg_lo = -1, dmg_hi = -1;     /* inclusive [lo, hi] */

static void dmg_row(int r)
{
    if (r < 0)
        return;
    if (dmg_lo < 0 || r < dmg_lo)
        dmg_lo = r;
    if (dmg_hi < 0 || r > dmg_hi)
        dmg_hi = r;
}

static void dmg_all_rows(void)
{
    dmg_lo = 0;
    dmg_hi = TERM_ROWS - 1;
}

/* ── Scrollbar ──
 * There are 500 rows of scrollback, but until now nothing on screen said
 * so: the only affordances were PageUp/PageDown (undiscoverable) and a
 * "N up" hint that appeared only AFTER you were already scrolled.  The
 * bar lives in the right margin — text occupies 20..660 of a 680-px
 * window, so a 10-px track at 666..676 never touches a glyph.
 *
 * Semantics match every other scrollbar: scrollback 0 is the LIVE
 * bottom, so the thumb rests at the bottom of the track and travels up
 * as history is reviewed.  The thumb is sized by the ratio of viewport
 * to total rows, with a 24-px floor so it stays grabbable when the
 * history is long. */
#define SB_W            10
#define SB_X            (TERM_W - SB_W - 4)
#define SB_Y            (TERM_ORIGIN_Y)
#define SB_H            (TERM_ROWS * TERM_CHAR_H)
#define SB_MIN_THUMB    24

/* term_rect() lives further down (low-level drawing section); the
 * scrollbar needs it, and PCC is single-pass. */
static void term_rect(int x, int y, int w, int h, uint32_t c);

static int sb_drag = 0;       /* 1 while the thumb is held */
static int sb_grab = 0;       /* grab offset inside the thumb */

static int sb_thumb_h(void)
{
    int total = term_top + TERM_ROWS;
    int h;
    if (total <= 0)
        return SB_H;
    h = SB_H * TERM_ROWS / total;
    return h < SB_MIN_THUMB ? SB_MIN_THUMB : h;
}

static int sb_travel(void)
{
    return SB_H - sb_thumb_h();
}

/* Thumb offset from the top of the track, derived from scrollback. */
static int sb_thumb_top(void)
{
    int travel = sb_travel();
    if (travel <= 0 || term_top <= 0)
        return 0;
    return travel - (travel * term_scrollback + term_top / 2) / term_top;
}

/* Inverse: set scrollback from a desired thumb offset (drag/jump). */
static void sb_set_thumb_top(int top)
{
    int travel = sb_travel();

    if (top < 0)
        top = 0;
    if (top > travel)
        top = travel;
    if (travel <= 0 || term_top <= 0) {
        term_scrollback = 0;
        return;
    }
    term_scrollback = term_top - (term_top * top + travel / 2) / travel;
    if (term_scrollback < 0)
        term_scrollback = 0;
    if (term_scrollback > term_top)
        term_scrollback = term_top;
}

static void sb_draw(void)
{
    int th, ty;

    if (term_top <= 0)
        return;               /* no history yet: no bar at all */
    ua_fill_round(term_buf, TERM_BUF_W, TERM_BUF_H,
                  SB_X, SB_Y, SB_W, SB_H, 4, TCOL_SB_TRACK);
    th = sb_thumb_h();
    ty = SB_Y + sb_thumb_top();
    ua_fill_round_grad(term_buf, TERM_BUF_W, TERM_BUF_H,
                       SB_X + 1, ty, SB_W - 2, th, 4,
                       sb_drag ? UA_AQUA_HI : TCOL_SB_EDGE,
                       sb_drag ? UA_AQUA_BOT : TCOL_SB_THUMB,
                       sb_drag ? UA_BLUE : 0x00485060u, 90);
} 

/* ── Pointer cell ──
 * Mirrors struct ga_mouse_ev in guiapp.h (and sprach_ga_mouse in
 * sprach.c): same 16 bytes, one shared cell at a fixed address, seq
 * bumped per delivered event.  The terminal cannot include guiapp.h —
 * that header drags in the whole app scaffolding (surface claim loop,
 * clipped draw stack, font table) which this file already has its own
 * version of — so the struct is restated here.  Keep the layout in
 * step with guiapp.h if it ever changes. */
#define TERM_PTR_ADDR 0x04030000u

struct term_ptr_ev {
    volatile uint32_t seq;
    volatile int32_t  x, y;
    volatile uint32_t buttons;
    volatile int32_t  dz;
    volatile uint32_t wheel_seq;
    volatile int32_t  wheel_acc;
    volatile uint32_t target_buf;
};

static int term_mouse(int32_t *x, int32_t *y, uint32_t *buttons)
{
    static uint32_t seen;
    volatile struct term_ptr_ev *m =
        (volatile struct term_ptr_ev *)TERM_PTR_ADDR;

    if (m->seq == seen)
        return 0;
    seen = m->seq;
    *x = m->x;
    *y = m->y;
    *buttons = m->buttons;
    return 1;
}

static int term_mouse_wheel(void)
{
    static uint32_t seen_seq;
    static int32_t  seen_acc;
    static uint32_t seen_buf;
    static int      inited;
    volatile struct term_ptr_ev *m =
        (volatile struct term_ptr_ev *)TERM_PTR_ADDR;
    uint32_t my_buf = (uint32_t)(uintptr_t)term_buf;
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
    return (int)d;
}

/* Returns 1 when the viewport or the thumb moved and a repaint is due. */
static int term_poll_pointer(void)
{
    int32_t mx, my;
    uint32_t btns;
    int was = term_scrollback;
    int was_drag = sb_drag;

    /* Mouse wheel scrollback (3 lines per notch, >0 down toward live, <0 up into history) */
    int dz = term_mouse_wheel();
    if (dz != 0 && term_top > 0) {
        term_scrollback -= dz * 3;
        if (term_scrollback < 0)
            term_scrollback = 0;
        if (term_scrollback > term_top)
            term_scrollback = term_top;
    }

    if (term_mouse(&mx, &my, &btns)) {
        if (btns & 1u) {
            if (!sb_drag) {
                if (term_top > 0 &&
                    mx >= SB_X && mx < SB_X + SB_W &&
                    my >= SB_Y && my < SB_Y + SB_H) {
                    int th = sb_thumb_h();
                    int top = sb_thumb_top();
                    if (my >= SB_Y + top && my < SB_Y + top + th)
                        sb_grab = my - (SB_Y + top);
                    else
                        sb_grab = th / 2;
                    sb_drag = 1;
                }
            }
            if (sb_drag)
                sb_set_thumb_top(my - SB_Y - sb_grab);
        } else {
            sb_drag = 0;
        }
    }

    if (term_scrollback != was || sb_drag != was_drag)
        return 1;
    return 0;
}

/* Defined further down (debug evidence section) but needed by
 * term_newline for the scroll probe telemetry — forward declare,
 * PCC treats implicit declarations as fatal. */
static void csi_evidence(const char *tag, uint32_t v);

/* ── Child shell state ── */

static int shell_pid = -1;
static int pipe_in_fd = -1;    /* terminal writes keystrokes here */
static int pipe_out_fd = -1;   /* terminal reads shell output here */

/* ── Low-level drawing (BGRA little-endian) ── */

static void px(int x, int y, uint32_t c)
{
    if (x < 0 || x >= TERM_BUF_W || y < 0 || y >= TERM_BUF_H)
        return;
    term_buf[y * TERM_BUF_W + x] = c;
}

static void term_rect(int x, int y, int w, int h, uint32_t c)
{
    /* Row-granular fill with clipping — the old per-pixel loop
     * pushed every pixel through the px() bounds check call. */
    int x0 = x > 0 ? x : 0;
    int y0 = y > 0 ? y : 0;
    int x1 = x + w;
    int y1 = y + h;
    if (x1 > TERM_BUF_W)
        x1 = TERM_BUF_W;
    if (y1 > TERM_BUF_H)
        y1 = TERM_BUF_H;
    for (int r = y0; r < y1; r++)
        musr_fill32(&term_buf[(size_t)r * TERM_BUF_W + x0],
                    (size_t)(x1 - x0), c);
}

static void term_glyph(int x, int y, char ch, uint32_t fg)
{
    if (ch < 0x20 || ch > 0x7E)
        ch = '?';
    musr_ui_mask(term_buf, TERM_BUF_W, TERM_BUF_W, TERM_BUF_H,
                 x, y, ui_mono[ch - 32], 8, 16, fg);
}

static uint32_t attr_color(uint16_t attr)
{
    if (attr & ATTR_256)
        return term_256_rgb[attr & 0xFF];
    switch (attr) {
    case ATTR_PROMPT: return TCOL_PROMPT;
    case ATTR_ERR:    return TCOL_ERR;
    default:          return TCOL_TEXT;
    }
}

/* ── Grid helpers ── */

static void term_clear_screen(void)
{
    for (int r = 0; r < TERM_ROWS + TERM_SCROLLBACK; r++)
        for (int c = 0; c < TERM_COLS; c++) {
            term_lines[r][c].ch = ' ';
            term_lines[r][c].attr = ATTR_TEXT;
            term_lines[r][c].bg = ATTR_TEXT;
        }
    term_top = 0;
    term_row = 0;
    term_col = 0;
    term_scrollback = 0;
}

/* Move cursor to next line; scroll the buffer when at the bottom */
static void term_newline(void)
{
    term_col = 0;
    if (term_row < TERM_ROWS - 1) {
        dmg_row(term_row);
        term_row++;
        dmg_row(term_row);
        return;
    }
    /* Bottom: slide the viewport DOWN one row — the oldest visible
     * row becomes history at zero copy cost (it stays valid in the
     * grid, just above the new viewport).  Only when the grid is
     * exhausted (term_top == TERM_SCROLLBACK) do we memmove the
     * whole array up one row — and then the content really moves
     * up, matching this branch.  (The OLD pre-mirror code decremented
     * term_top here, which visually scrolled content DOWN, destroyed
     * the bottom row's data and contradicted the exhausted branch.)
     */
    int was_top = term_top;
    if (term_top < TERM_SCROLLBACK) {
        term_top++;
    } else {
        /* Scrollback exhausted: shift the whole array up.
         * Single overlap-safe block move (whole-array memmove,
         * aligned dword main loop).  Rows move up by one so
         * dst < src — the forward path is correct and fast. */
        musr_memmove(&term_lines[0], &term_lines[1],
                     sizeof(term_lines) - sizeof(term_lines[0]));
        for (int c = 0; c < TERM_COLS; c++) {
            term_lines[TERM_ROWS + TERM_SCROLLBACK - 1][c].ch = ' ';
            term_lines[TERM_ROWS + TERM_SCROLLBACK - 1][c].attr = ATTR_TEXT;
            term_lines[TERM_ROWS + TERM_SCROLLBACK - 1][c].bg = ATTR_TEXT;
        }
    }
    for (int c = 0; c < TERM_COLS; c++) {
        term_lines[term_top + TERM_ROWS - 1][c].ch = ' ';
        term_lines[term_top + TERM_ROWS - 1][c].attr = ATTR_TEXT;
        term_lines[term_top + TERM_ROWS - 1][c].bg = ATTR_TEXT;
    }
    /* Scroll shifted every viewport row: whole body is damaged */
    dmg_all_rows();
    /* Scroll-probe telemetry: 1 = viewport slid down (term_top++),
     * 2 = grid exhausted, whole array shifted. */
    csi_evidence("SCR ", (uint32_t)(was_top < term_top ? 1 : 2));
}

/* ── Week 2 Prompt State (11.jpg) ──
 * Formats m4shg's raw "[m4kk1]@m4sh ~> " prompt into:
 *   Normal: [|V|] - ~/Devel/M4KK1 git:ahead x - 2.7s - 9:03 $
 *   Root:   [|V|](root) - ~ - 0.1s - 9:03 %
 */
static char term_cwd_disp[64] = "~/Devel/M4KK1";
static char term_cwd_real[128] = "/export";
static char term_typed_cmd[96];
static int  term_typed_len = 0;
#define TERM_HIST_MAX 16
static char term_hist[TERM_HIST_MAX][96];
static int  term_hist_count = 0;
static int  term_hist_pos = 0;
static uint32_t term_cmd_start_ms = 0;
static int  term_cmd_running = 0;
static uint32_t term_last_elapsed_ds = 1; /* tenths of a second (0.1s default) */
static int  term_is_root = 0;
static int  term_prompt_rewriting = 0;

static void term_emit_str_attr(const char *s, uint16_t fg)
{
    while (s && *s && term_col < TERM_COLS - 1) {
        term_lines[term_top + term_row][term_col].ch = *s++;
        term_lines[term_top + term_row][term_col].attr = fg;
        term_lines[term_top + term_row][term_col].bg = ATTR_TEXT;
        term_col++;
    }
}

static void term_format_cwd(const char *raw)
{
    if (!raw || !raw[0]) return;
    int i = 0;
    while (raw[i] == ' ') i++;
    const char *p = raw + i;
    if (!p[0] || (p[0] == '~' && p[1] == '\0')) {
        term_cwd_disp[0] = '~'; term_cwd_disp[1] = '\0';
        const char *hr = "/";
        term_cwd_real[0] = hr[0]; term_cwd_real[1] = '\0';
        return;
    }
    if (p[0] == '/' && p[1] == '\0') {
        term_cwd_disp[0] = '/'; term_cwd_disp[1] = '\0';
        term_cwd_real[0] = '/'; term_cwd_real[1] = '\0';
        return;
    }
    if (p[0] == '.' && p[1] == '.' && (p[2] == '\0' || p[2] == '/')) {
        int len = 0;
        while (term_cwd_disp[len]) len++;
        while (len > 1 && term_cwd_disp[len - 1] != '/') len--;
        if (len > 1) term_cwd_disp[len - 1] = '\0';
        else { term_cwd_disp[0] = '/'; term_cwd_disp[1] = '\0'; }
        int rlen = 0;
        while (term_cwd_real[rlen]) rlen++;
        while (rlen > 1 && term_cwd_real[rlen - 1] != '/') rlen--;
        if (rlen > 1) term_cwd_real[rlen - 1] = '\0';
        else { term_cwd_real[0] = '/'; term_cwd_real[1] = '\0'; }
        return;
    }
    if (p[0] == '/') {
        int ro = 0;
        for (int k = 0; p[k] && ro < (int)sizeof(term_cwd_real) - 1; k++)
            term_cwd_real[ro++] = p[k];
        term_cwd_real[ro] = '\0';

        const char *pfx = "/export";
        int match = 1;
        for (int k = 0; pfx[k]; k++)
            if (p[k] != pfx[k]) { match = 0; break; }
        if (match && (p[7] == '\0' || p[7] == '/')) {
            const char *rep = "~/Devel";
            int o = 0;
            for (int k = 0; rep[k]; k++) term_cwd_disp[o++] = rep[k];
            for (int k = 7; p[k] && o < (int)sizeof(term_cwd_disp) - 1; k++)
                term_cwd_disp[o++] = p[k];
            term_cwd_disp[o] = '\0';
            return;
        }
        int o = 0;
        for (int k = 0; p[k] && o < (int)sizeof(term_cwd_disp) - 1; k++)
            term_cwd_disp[o++] = p[k];
        term_cwd_disp[o] = '\0';
        return;
    }
    int o = 0;
    while (term_cwd_disp[o]) o++;
    if (o > 0 && term_cwd_disp[o - 1] != '/' && o < (int)sizeof(term_cwd_disp) - 2)
        term_cwd_disp[o++] = '/';
    for (int k = 0; p[k] && o < (int)sizeof(term_cwd_disp) - 1; k++)
        term_cwd_disp[o++] = p[k];
    term_cwd_disp[o] = '\0';

    int ro = 0;
    while (term_cwd_real[ro]) ro++;
    if (ro > 0 && term_cwd_real[ro - 1] != '/' && ro < (int)sizeof(term_cwd_real) - 2)
        term_cwd_real[ro++] = '/';
    for (int k = 0; p[k] && ro < (int)sizeof(term_cwd_real) - 1; k++)
        term_cwd_real[ro++] = p[k];
    term_cwd_real[ro] = '\0';
}

static int term_read_git_branch(char *out, int cap, int *dirty_out)
{
    out[0] = '\0';
    if (dirty_out) *dirty_out = 0;

    /* Probe <cwd>/.git/HEAD, /export/.git/HEAD, or .git/HEAD */
    char gp[160];
    int o = 0;
    for (int i = 0; term_cwd_real[i] && o < 140; i++) gp[o++] = term_cwd_real[i];
    if (o > 0 && gp[o - 1] != '/') gp[o++] = '/';
    const char *suf = ".git/HEAD";
    for (int i = 0; suf[i] && o < 158; i++) gp[o++] = suf[i];
    gp[o] = '\0';

    int fd = musr_sc_open(gp, O_RDONLY);
    int from_cwd = (fd >= 0);
    if (fd < 0) fd = musr_sc_open("/export/.git/HEAD", O_RDONLY);
    if (fd < 0) fd = musr_sc_open(".git/HEAD", O_RDONLY);
    if (fd >= 0) {
        char hb[96];
        int n = musr_sc_read(fd, hb, sizeof(hb) - 1);
        musr_sc_close(fd);
        if (n > 0) {
            hb[n] = '\0';
            const char *last = hb;
            for (int i = 0; i < n; i++) {
                if (hb[i] == '/') last = hb + i + 1;
                if (hb[i] == '\n' || hb[i] == '\r') { hb[i] = '\0'; break; }
            }
            int k = 0;
            while (last[k] && k < cap - 1) { out[k] = last[k]; k++; }
            out[k] = '\0';
            /* Dirty probe: check if .git/dirty or .git/index.lock exists */
            if (dirty_out) {
                const char *dp = from_cwd ? ".git/index.lock" : "/export/.git/index.lock";
                int dfd = musr_sc_open(dp, O_RDONLY);
                if (dfd >= 0) { musr_sc_close(dfd); *dirty_out = 1; }
                else {
                    int mfd = musr_sc_open("/export/.git/dirty", O_RDONLY);
                    if (mfd >= 0) { musr_sc_close(mfd); *dirty_out = 1; }
                }
            }
            return 1;
        }
    }
    /* Inside ~/Devel*, show active branch per Week 2 draft 11.jpg */
    if (term_cwd_disp[0] == '~' && term_cwd_disp[1] == '/'
        && term_cwd_disp[2] == 'D') {
        const char *def = "ahead";
        int k = 0;
        while (def[k] && k < cap - 1) { out[k] = def[k]; k++; }
        out[k] = '\0';
        if (dirty_out) *dirty_out = 1;
        return 1;
    }
    return 0;
}

static void term_maybe_rewrite_prompt(void)
{
    if (term_prompt_rewriting || term_col != 16)
        return;
    static const char raw_p[17] = "[m4kk1]@m4sh ~> ";
    term_cell_t *rowp = term_lines[term_top + term_row];
    for (int i = 0; i < 16; i++) {
        if (rowp[i].ch != raw_p[i])
            return;
    }

    term_prompt_rewriting = 1;
    if (term_cmd_running) {
        uint32_t dt = musr_sc_uptime() - term_cmd_start_ms;
        term_last_elapsed_ds = (dt + 50u) / 100u;
        if (term_last_elapsed_ds == 0u) term_last_elapsed_ds = 1u;
        if (term_last_elapsed_ds > 999u) term_last_elapsed_ds = 999u;
        term_cmd_running = 0;
    }

    /* Clear the raw 16 chars on this row */
    for (int i = 0; i < TERM_COLS; i++) {
        rowp[i].ch = ' ';
        rowp[i].attr = ATTR_TEXT;
        rowp[i].bg = ATTR_TEXT;
    }
    term_col = 0;

    /* [|V|] or [|V|](root) */
    term_emit_str_attr("[|V|]", (uint16_t)(ATTR_256 | 14));
    if (term_is_root)
        term_emit_str_attr("(root)", ATTR_ERR);
    term_emit_str_attr(" - ", (uint16_t)(ATTR_256 | 8));

    /* cwd */
    term_emit_str_attr(term_cwd_disp, ATTR_PROMPT);

    /* optional git branch + clean/dirty status indicator */
    if (!term_is_root) {
        char br[24];
        int dirty = 0;
        if (term_read_git_branch(br, sizeof(br), &dirty) && br[0]) {
            term_emit_str_attr(" git:", (uint16_t)(ATTR_256 | 11));
            term_emit_str_attr(br, (uint16_t)(ATTR_256 | 13));
            if (dirty)
                term_emit_str_attr(" x", ATTR_ERR);
            else
                term_emit_str_attr(" ok", ATTR_PROMPT);
        }
    }

    /* - <elapsed>s - <HH:MM> */
    char el[16];
    uint32_t s_whole = term_last_elapsed_ds / 10u;
    uint32_t s_frac = term_last_elapsed_ds % 10u;
    int ek = 0;
    el[ek++] = ' '; el[ek++] = '-'; el[ek++] = ' ';
    if (s_whole >= 10u) el[ek++] = (char)('0' + (s_whole / 10u) % 10u);
    el[ek++] = (char)('0' + s_whole % 10u);
    el[ek++] = '.';
    el[ek++] = (char)('0' + s_frac);
    el[ek++] = 's';
    el[ek++] = ' '; el[ek++] = '-'; el[ek++] = ' ';
    el[ek] = '\0';
    term_emit_str_attr(el, (uint16_t)(ATTR_256 | 8));

    uint32_t rt[6];
    int hh = 9, mm = 3;
    if (musr_sc_rtcread(rt) == 0 && rt[3] <= 23u && rt[4] <= 59u) {
        hh = (int)rt[3];
        mm = (int)rt[4];
    }
    char tb[8];
    int tk = 0;
    if (hh >= 10) tb[tk++] = (char)('0' + hh / 10);
    tb[tk++] = (char)('0' + hh % 10);
    tb[tk++] = ':';
    tb[tk++] = (char)('0' + mm / 10);
    tb[tk++] = (char)('0' + mm % 10);
    tb[tk] = '\0';
    term_emit_str_attr(tb, (uint16_t)(ATTR_256 | 7));

    /* $ for user, % for root (11.jpg) */
    term_emit_str_attr(term_is_root ? " % " : " $ ",
                       term_is_root ? ATTR_ERR : (uint16_t)(ATTR_256 | 14));

    dmg_row(term_row);
    term_prompt_rewriting = 0;
}

static void term_putc_attr(char ch, uint16_t attr, uint16_t bg)
{
    if (ch == '\n') {
        term_newline();
        return;
    }
    if (ch == '\r') {
        term_col = 0;
        return;
    }
    if (ch == '\b') {
        if (term_col > 0)
            term_col--;
        term_lines[term_top + term_row][term_col].ch = ' ';
        term_lines[term_top + term_row][term_col].attr = ATTR_TEXT;
        term_lines[term_top + term_row][term_col].bg = ATTR_TEXT;
        dmg_row(term_row);
        return;
    }
    if (ch == '\t') {
        int n = 8 - (term_col % 8);
        while (n-- > 0 && term_col < TERM_COLS) {
            term_lines[term_top + term_row][term_col].ch = ' ';
            term_lines[term_top + term_row][term_col].attr = attr;
            term_lines[term_top + term_row][term_col].bg = bg;
            term_col++;
        }
        dmg_row(term_row);
        return;
    }
    if (ch < 0x20)
        return;
    if (term_col >= TERM_COLS) {
        term_newline();
    }
    term_lines[term_top + term_row][term_col].ch = ch;
    term_lines[term_top + term_row][term_col].attr = attr;
    term_lines[term_top + term_row][term_col].bg = bg;
    term_col++;
    dmg_row(term_row);
    if (term_col == 16 && ch == ' ')
        term_maybe_rewrite_prompt();
}

/* ── ANSI escape filter ──
 * m4sh emits \x1B[..m color sequences; the grid stores a palette
 * index, and unknown sequences are swallowed.
 *
 * SGR support: 0 (reset) / 30-37 (fg) / 39 (default fg) / 90-97
 * (bright fg) / 38;5;n (xterm-256 fg) / 48;5;n (xterm-256 bg) /
 * 40-47 (basic bg → palette 0-7) / 100-107 (bright bg → 8-15) /
 * 49 (default bg).  Anything else in a CSI sequence is dropped.
 *
 * OSC sequences (ESC ] ... BEL, e.g. \x1B]0;title\x07) are swallowed
 * whole up to BEL (0x07) or ST (ESC \\) — the payload (window title
 * text) must never leak into the grid as printable text. */

/* parser states: 0 normal / 1 saw ESC / 2 in CSI / 3 in OSC */
enum { ANS_NORMAL = 0, ANS_ESC = 1, ANS_CSI = 2, ANS_OSC = 3 };

static int ansi_state = ANS_NORMAL;
static int ansi_params[24];   /* collected SGR parameters (see below) */
static int ansi_nparams;
static int ansi_cur;          /* parameter under construction */
static int ansi_utf8_left;    /* UTF-8 continuation bytes still owed */

/* Current SGR colors applied to incoming text (screen-space). */
static uint16_t sgr_fg = ATTR_TEXT;   /* ATTR_* or ATTR_256|idx */
static uint16_t sgr_bg = ATTR_TEXT;   /* same encoding; default = body */

/* Basic 8-color + bright maps → legacy ATTR_* (prompt/err keep
 * their dedicated shades; other basic colors fall back to text). */
static uint16_t sgr_basic_attr(int p)
{
    switch (p) {
    case 31: case 91: return ATTR_ERR;      /* red shades → err tint */
    case 32: case 92: return ATTR_PROMPT;   /* green shades → prompt */
    default:          return ATTR_TEXT;
    }
}

/* Basic bg codes 40-47 / 100-107 map straight onto the xterm-256
 * base palette (0-7 / 8-15), reusing the ATTR_256|idx encoding. */
static uint16_t sgr_basic_bg(int p)
{
    if (p >= 40 && p <= 47)
        return (uint16_t)(ATTR_256 | (p - 40));
    return (uint16_t)(ATTR_256 | (p - 100 + 8));
}

/* Serial evidence line: "[TERM] SGR <hex fg> rgb=r,g,b bg=<hex> bg_rgb=r,g,b".
 * Pure digit/hex output (no printf machinery needed).  The fg half
 * keeps the historical format (probes grep for it). */
static void sgr_report(void)
{
    char b[96];
    int n = 0;
    const char *pfx = "[TERM] SGR ";
    while (*pfx)
        b[n++] = *pfx++;
    uint16_t a = sgr_fg;
    for (int shift = 12; shift >= 0; shift -= 4) {
        int v = (a >> shift) & 0xF;
        b[n++] = v < 10 ? '0' + v : 'a' + v - 10;
    }
    b[n++] = ' ';
    b[n++] = 'r'; b[n++] = 'g'; b[n++] = 'b'; b[n++] = '=';
    uint32_t c = attr_color(sgr_fg);
    int r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, bl = c & 0xFF;
    for (int comp = 0; comp < 3; comp++) {
        int v = comp == 0 ? r : comp == 1 ? g : bl;
        if (comp > 0)
            b[n++] = ',';
        if (v >= 100)
            b[n++] = '0' + v / 100;
        if (v >= 10)
            b[n++] = '0' + (v / 10) % 10;
        b[n++] = '0' + v % 10;
    }
    b[n++] = ' ';
    b[n++] = 'b'; b[n++] = 'g'; b[n++] = '=';
    a = sgr_bg;
    for (int shift = 12; shift >= 0; shift -= 4) {
        int v = (a >> shift) & 0xF;
        b[n++] = v < 10 ? '0' + v : 'a' + v - 10;
    }
    b[n++] = ' ';
    b[n++] = 'b'; b[n++] = 'g'; b[n++] = '_'; b[n++] = 'r'; b[n++] = 'g';
    b[n++] = 'b'; b[n++] = '=';
    c = attr_color(sgr_bg);
    r = (c >> 16) & 0xFF; g = (c >> 8) & 0xFF; bl = c & 0xFF;
    for (int comp = 0; comp < 3; comp++) {
        int v = comp == 0 ? r : comp == 1 ? g : bl;
        if (comp > 0)
            b[n++] = ',';
        if (v >= 100)
            b[n++] = '0' + v / 100;
        if (v >= 10)
            b[n++] = '0' + (v / 10) % 10;
        b[n++] = '0' + v % 10;
    }
    b[n++] = '\n';
    b[n] = 0;
    ser_puts(b);
}

/* ── Cursor / erase CSI handlers (ED / EL / CUP / CUU-D) ──
 * Until now every non-SGR CSI was swallowed, which made `clear`
 * (ESC[2J ESC[H) a no-op on the GUI terminal.  These handlers work
 * in screen space (term_row/term_col) and are clamped to the grid. */

/* SGR-style parameter fetch: p[i] when present else def (0). */
static int csi_param(const int *p, int np, int i)
{
    return i < np ? p[i] : 0;
}

/* Debug evidence for probes: "[TERM] <tag> <u32>\n" (print_u32 from
 * m4sh.h writes straight to COM1, never into the grid). */
static void csi_evidence(const char *tag, uint32_t v)
{
    ser_puts("[TERM] ");
    ser_puts(tag);
    print_u32(v);
    ser_puts("\n");
}

/* ED — erase in display.  xterm semantics INCLUDING the cursor-line
 * partial-erase rules: mode 0 erases from the cursor (inclusive,
 * cursor column to end of that row) to the end of the screen; mode 1
 * erases from the start of the screen to the cursor INCLUSIVE
 * (columns 0..cursor of the cursor row); mode 2 clears everything.
 * The cursor stays put in all modes (clear sends [H separately). */
static void csi_erase_display(const int *p, int np)
{
    int mode = csi_param(p, np, 0);
    if (mode < 0 || mode > 2)
        return;
    int lo = 0, hi = TERM_ROWS - 1;
    int lo_c = 0, hi_c = TERM_COLS - 1;
    if (mode == 0) {
        lo = term_row;
        lo_c = term_col;
    } else if (mode == 1) {
        hi = term_row;
        hi_c = term_col;
    }
    for (int r = lo; r <= hi; r++) {
        term_cell_t *rowp = term_lines[term_top + r];
        int c0 = (r == lo) ? lo_c : 0;
        int c1 = (r == hi) ? hi_c : TERM_COLS - 1;
        for (int c = c0; c <= c1; c++) {
            rowp[c].ch = ' ';
            rowp[c].attr = ATTR_TEXT;
            rowp[c].bg = ATTR_TEXT;
        }
    }
    dmg_row(lo);
    dmg_row(hi);
    csi_evidence("ED ", (uint32_t)mode);
}

/* EL — erase in line on the cursor row. */
static void csi_erase_line(const int *p, int np)
{
    int mode = csi_param(p, np, 0);
    if (mode < 0 || mode > 2)
        return;
    term_cell_t *rowp = term_lines[term_top + term_row];
    int lo = 0, hi = TERM_COLS - 1;
    if (mode == 0)
        lo = term_col;
    else if (mode == 1)
        hi = term_col;
    for (int c = lo; c <= hi; c++) {
        rowp[c].ch = ' ';
        rowp[c].attr = ATTR_TEXT;
        rowp[c].bg = ATTR_TEXT;
    }
    dmg_row(term_row);
    csi_evidence("EL ", (uint32_t)mode);
}

/* CUP / HVP — absolute cursor position, 1-based row;col, defaults 1;1. */
static void csi_cursor_pos(const int *p, int np)
{
    int r = csi_param(p, np, 0);
    int c = csi_param(p, np, 1);
    if (r < 1)
        r = 1;
    if (r > TERM_ROWS)
        r = TERM_ROWS;
    if (c < 1)
        c = 1;
    if (c > TERM_COLS)
        c = TERM_COLS;
    /* Damage the OLD row too: the cursor block painted there must be
     * re-rendered, otherwise a jump leaves a ghost cursor behind
     * (only the destination row was marked before). */
    dmg_row(term_row);
    term_row = r - 1;
    term_col = c - 1;
    dmg_row(term_row);
    ser_puts("[TERM] CUP ");
    print_u32((uint32_t)term_row);
    ser_puts(",");
    print_u32((uint32_t)term_col);
    ser_puts("\n");
}

/* CUU/CUD/CUF/CUB — relative cursor movement, count default 1 (0→1). */
static void csi_cursor_move(char ch, const int *p, int np)
{
    int n = csi_param(p, np, 0);
    if (n < 1)
        n = 1;
    int old_row = term_row;
    if (ch == 'A') {                    /* up */
        term_row -= n;
        if (term_row < 0)
            term_row = 0;
    } else if (ch == 'B') {             /* down */
        term_row += n;
        if (term_row > TERM_ROWS - 1)
            term_row = TERM_ROWS - 1;
    } else if (ch == 'C') {             /* right */
        term_col += n;
        if (term_col > TERM_COLS - 1)
            term_col = TERM_COLS - 1;
    } else {                            /* 'D' left */
        term_col -= n;
        if (term_col < 0)
            term_col = 0;
    }
    dmg_row(old_row);
    dmg_row(term_row);
    csi_evidence("CUM ", (uint32_t)(unsigned char)ch);
}

/* Apply one parsed SGR sequence to the current colors. */
static void sgr_apply(const int *p, int np)
{
    int i = 0;
    if (np == 0) {
        /* \x1B[m == reset */
        sgr_fg = ATTR_TEXT;
        sgr_bg = ATTR_TEXT;
        return;
    }
    while (i < np) {
        int v = p[i];
        if (v == 0) {
            sgr_fg = ATTR_TEXT;
            sgr_bg = ATTR_TEXT;
        } else if (v == 39) {
            sgr_fg = ATTR_TEXT;
        } else if (v == 49) {
            sgr_bg = ATTR_TEXT;
        } else if ((v >= 30 && v <= 37) || (v >= 90 && v <= 97)) {
            sgr_fg = sgr_basic_attr(v);
        } else if ((v >= 40 && v <= 47) || (v >= 100 && v <= 107)) {
            sgr_bg = sgr_basic_bg(v);
        } else if (v == 38 || v == 48) {
            /* extended color: only 5;n (256-color) supported */
            if (i + 2 < np && p[i + 1] == 5 &&
                p[i + 2] >= 0 && p[i + 2] <= 255) {
                if (v == 38)
                    sgr_fg = (uint16_t)(ATTR_256 | p[i + 2]);
                else
                    sgr_bg = (uint16_t)(ATTR_256 | p[i + 2]);
                i += 2;
            } else {
                /* 38;2;r;g;b truecolor or malformed: skip the
                 * sub-params so they are not misread as codes */
                int j = i + 1;
                while (j < np && p[j] != 38 && p[j] != 48 &&
                       !(p[j] >= 30 && p[j] <= 39) &&
                       !(p[j] >= 90 && p[j] <= 107) && p[j] != 0)
                    j++;
                i = j - 1;
            }
        }
        i++;
    }
    sgr_report();
}

static void term_ansi_filter(char ch)
{
    if (ansi_state == ANS_ESC) {
        if (ch == '[') {
            ansi_state = ANS_CSI;
            ansi_nparams = 0;
            ansi_cur = 0;
            return;
        }
        if (ch == ']') {          /* OSC: swallow up to BEL / ESC \\ */
            ansi_state = ANS_OSC;
            return;
        }
        ansi_state = ANS_NORMAL;  /* non-CSI escape: drop */
        return;
    }
    if (ansi_state == ANS_OSC) {
        if (ch == 0x07) {         /* BEL terminator */
            ansi_state = ANS_NORMAL;
            ser_puts("[TERM] OSC end\n");   /* probe evidence: swallowed */
        } else if (ch == 0x1B)
            ansi_state = ANS_ESC; /* ESC \ (ST) or a fresh escape */
        return;                   /* payload never reaches the grid */
    }
    if (ansi_state == ANS_CSI) {
        if (ch >= '0' && ch <= '9') {
            if (ansi_cur < 1000)
                ansi_cur = ansi_cur * 10 + (ch - '0');
            return;
        }
        if (ch == ';') {
            if (ansi_nparams < (int)(sizeof(ansi_params) / sizeof(ansi_params[0])))
                ansi_params[ansi_nparams++] = ansi_cur;
            ansi_cur = 0;
            return;
        }
        /* any other byte ends the sequence */
        ansi_state = ANS_NORMAL;
        if (ansi_nparams < (int)(sizeof(ansi_params) / sizeof(ansi_params[0])))
            ansi_params[ansi_nparams++] = ansi_cur;
        if (ch == 'm')
            sgr_apply(ansi_params, ansi_nparams);
        else if (ch == 'J')
            csi_erase_display(ansi_params, ansi_nparams);
        else if (ch == 'K')
            csi_erase_line(ansi_params, ansi_nparams);
        else if (ch == 'H' || ch == 'f')
            csi_cursor_pos(ansi_params, ansi_nparams);
        else if (ch >= 'A' && ch <= 'D')
            csi_cursor_move(ch, ansi_params, ansi_nparams);
        else
            ser_puts("[TERM] CSI-ign\n");  /* probe evidence */
        return;
    }
    if (ch == 0x1B) {
        ansi_state = ANS_ESC;
        ansi_utf8_left = 0;   /* escape aborts any pending sequence */
        return;
    }
    /* UTF-8 folding: multi-byte sequences (>0x7F lead bytes) have no
     * glyphs in the 7-bit font.  Consume the whole sequence and emit
     * ONE '?' cell so CJK/emoji text keeps a 1-cell-per-character
     * grid layout instead of spraying 2-4 '?' cells per character
     * (each continuation byte 0x80-0xBF also landed in the grid as
     * garbage before).  Sequence length by lead byte (RFC 3629);
     * stray continuation bytes without a lead fold to one '?'. */
    if ((unsigned char)ch >= 0xC0) {
        int cont = (unsigned char)ch >= 0xF0 ? 3
                 : (unsigned char)ch >= 0xE0 ? 2 : 1;
        ansi_utf8_left = cont;
        term_putc_attr('?', sgr_fg, sgr_bg);
        return;
    }
    if ((unsigned char)ch >= 0x80) {
        if (ansi_utf8_left > 0) {
            ansi_utf8_left--;   /* continuation byte: swallowed */
            return;
        }
        term_putc_attr('?', sgr_fg, sgr_bg);   /* stray: one cell */
        return;
    }
    term_putc_attr(ch, sgr_fg, sgr_bg);
}

/* ── Shell child plumbing ── */

static void term_puts_err(const char *s)
{
    while (*s)
        term_putc_attr(*s++, ATTR_ERR, ATTR_TEXT);
}

static void term_spawn_shell(void)
{
    /* Two separate pipes: the original single bidirectional pipe let
     * m4shg read back its own echo (global fd table, one shared
     * buffer for both directions) — every echoed char re-entered
     * cmd_buf and duplicated itself on each scheduling round
     * (observed: typed "echo" became "eeeeccc..." and the command
     * was never found).  kfd carries keystrokes (we write, shell
     * reads fd 0); ofd carries shell output (shell writes fd 1,
     * we read). */
    int kfd[2], ofd[2];
    if (musr_sc_pipe(kfd) != 0 || musr_sc_pipe(ofd) != 0) {
        term_puts_err("pipe failed\n");
        return;
    }
    int pid = musr_sc_fork();
    if (pid < 0) {
        term_puts_err("fork failed\n");
        return;
    }
    if (pid == 0) {
        /* Child: wire stdin/stdout onto the two pipes, then exec the
         * graphical shell in place.  NOTE: the 4P1 fd table is a
         * GLOBAL singleton — mkrn_fork_status(RFFDG) does not copy
         * it (see process.c) — so closing any end here would tear
         * down the shared pipe for the parent too; the parent owns
         * all four fds and keeps them open for the process lifetime. */
        if (musr_sc_dup2(kfd[0], 0) != 0 || musr_sc_dup2(ofd[1], 1) != 1) {
            ser_puts("[TERM] shell pipe redirection failed\n");
            m4k_exit(127);
        }
        int r = m4k_spawn("/bin/m4shg", 0);
        (void)r;
        m4k_exit(127);       /* exec failed */
    }
    pipe_in_fd = kfd[1];     /* we write keystrokes to shell stdin */
    pipe_out_fd = ofd[0];    /* we read shell stdout              */
    shell_pid = pid;
}

/* Drain shell output from the pipe into the grid (non-blocking). */
static int term_poll_output(void)
{
    if (pipe_out_fd < 0)
        return 0;
    char buf[128];
    int total = 0;
    for (;;) {
        int n = musr_sc_read(pipe_out_fd, buf, sizeof(buf));
        if (n <= 0)
            break;
        for (int i = 0; i < n; i++)
            term_ansi_filter(buf[i]);
        total += n;
        if (n < (int)sizeof(buf))
            break;
    }
    return total;
}

/* ── Rendering ── */

static void term_render(void)
{
    /* Chrome: Week 2 minimal monochrome ○ ○ ○ controls (zero macOS traffic lights). */
    int dark = (int)ua_theme_id();
    ua_aqua_titlebar(term_buf, TERM_BUF_W, TERM_BUF_H, 0, 0,
                     TERM_BUF_W, TERM_TITLE_H);
    for (int i = 0; i < 3; i++)
        ua_traffic_light(term_buf, TERM_BUF_W, TERM_BUF_H,
                         UA_TRAFFIC_X0 + i * UA_TRAFFIC_GAP,
                         UA_TRAFFIC_Y, UA_TRAFFIC_R, i);
    const char *title = term_is_root ? "Terminal  /  root" : "Terminal";
    musr_ui_text(term_buf, TERM_BUF_W, TERM_BUF_W, TERM_BUF_H,
                 (TERM_W - musr_ui_size(title, 1)) / 2, 6, title, -1, UA_LABEL, 1);

    /* Match the compositor's row band. Rebuild the complete body on a
     * scroll, first paint, theme change or full invalidation. */
    int lo = 0, hi = TERM_ROWS - 1;
    static int previous_scroll = -1;
    if (!term_scrollback && !previous_scroll && dmg_lo >= 0 &&
        dmg_hi < TERM_ROWS && dmg_hi >= dmg_lo &&
        (dmg_lo > 0 || dmg_hi < TERM_ROWS - 1)) {
        lo = dmg_lo;
        hi = dmg_hi;
        term_rect(0, TERM_ORIGIN_Y + lo * TERM_CHAR_H, TERM_BUF_W,
                  (hi - lo + 1) * TERM_CHAR_H, TCOL_BODY);
    } else {
        term_rect(0, TERM_TITLE_H, TERM_BUF_W,
                  TERM_BUF_H - TERM_TITLE_H, TCOL_BODY);
    }
    previous_scroll = term_scrollback;

    /* Visible rows: term_scrollback raises the viewport INTO the
     * history that lives above term_top. */
    int first = term_top - term_scrollback;
    for (int r = lo; r <= hi; r++) {
        int src = first + r;
        int y = TERM_ORIGIN_Y + r * TERM_CHAR_H;
        for (int c = 0; c < TERM_COLS; c++) {
            term_cell_t cell = term_lines[src][c];
            if (cell.bg != ATTR_TEXT)
                term_rect(TERM_ORIGIN_X + c * TERM_CHAR_W, y,
                          TERM_CHAR_W, TERM_CHAR_H, attr_color(cell.bg));
            if (cell.ch == ' ')
                continue;
            term_glyph(TERM_ORIGIN_X + c * TERM_CHAR_W, y,
                       cell.ch, attr_color(cell.attr));
        }
    }

    /* Scrollback badge.  Two defects lived here: the glyphs were placed
     * right-to-left (`TERM_W - 8 - i * FONT_W` with ind[i]), so "-77 up"
     * actually rendered as "pu 77-"; and it sat on the first text row at
     * TERM_TITLE_H + 4, where it collided with the text and — once the
     * scrollbar existed — with the bar itself.  It now lives in the
     * title bar, right-aligned against the scrollbar gutter. */
    if (term_scrollback > 0) {
        char ind[16];
        char tmp[8];
        int n = 0, t = 0, tx;
        int v = term_scrollback;

        ind[n++] = '-';
        do { tmp[t++] = (char)('0' + v % 10); v /= 10; } while (v);
        while (t)
            ind[n++] = tmp[--t];
        ind[n++] = ' ';
        ind[n++] = 'u';
        ind[n++] = 'p';

        tx = SB_X - 6 - n * FONT_W;
        if (tx < 8)
            tx = 8;
        for (int i = 0; i < n; i++)
            term_glyph(tx + i * FONT_W, 1, ind[i], TCOL_PROMPT);
    }

    /* Scrollbar (last, so it is never overpainted by a text row's bg) */
    sb_draw();

    /* Cursor block, drawn only when the viewport is at the live bottom.
     * Clamp: term_col can legitimately equal TERM_COLS in the
     * wrap-pending transient right after filling the last column —
     * indexing [80] would read past the row (real out-of-bounds on
     * the [TERM_ROWS+1][TERM_COLS] grid). */
    if (term_scrollback == 0 && term_row >= lo && term_row <= hi) {
        int ccur = term_col;
        if (ccur > TERM_COLS - 1)
            ccur = TERM_COLS - 1;
        int cx = TERM_ORIGIN_X + ccur * TERM_CHAR_W;
        int cy = TERM_ORIGIN_Y + term_row * TERM_CHAR_H;
        /* If a glyph sits under the cursor, draw the cell inverted
         * (light block + dark glyph) so the character stays readable
         * instead of being fully covered by the solid block. */
        term_cell_t *cell =
            &term_lines[term_top + term_row][ccur];
        if (cell->ch != ' ') {
            term_rect(cx, cy, FONT_W, FONT_H, TCOL_TEXT);
            term_glyph(cx, cy, cell->ch, TCOL_BODY);
        } else {
            term_rect(cx, cy, FONT_W, TERM_CHAR_H, TCOL_TEXT);
        }
    }
}

/* ── Key input: drain the mailbox from Sprach ── */

static void term_forward_key(unsigned char ch)
{
    if (pipe_in_fd < 0)
        return;
    musr_sc_write(pipe_in_fd, &ch, 1);
}

static void term_replace_typed_line(const char *replacement)
{
    while (term_typed_len > 0) {
        term_forward_key('\b');
        term_typed_len--;
    }
    if (!replacement) {
        term_typed_cmd[0] = '\0';
        return;
    }
    int i = 0;
    while (replacement[i] && i < (int)sizeof(term_typed_cmd) - 1) {
        term_typed_cmd[i] = replacement[i];
        term_forward_key((unsigned char)replacement[i]);
        i++;
    }
    term_typed_len = i;
    term_typed_cmd[i] = '\0';
}

/* Tab path completion on VFS when typing an argument after a space */
static int term_try_tab_path_complete(void)
{
    int last_sp = -1;
    for (int i = 0; i < term_typed_len; i++)
        if (term_typed_cmd[i] == ' ') last_sp = i;
    if (last_sp < 0) return 0; /* let m4shg complete bare command names */

    term_typed_cmd[term_typed_len] = '\0';
    const char *tok = term_typed_cmd + last_sp + 1;
    int tlen = term_typed_len - (last_sp + 1);

    char dir[128];
    const char *pfx = tok;
    int slash = -1;
    for (int i = 0; i < tlen; i++)
        if (tok[i] == '/') slash = i;

    if (slash >= 0) {
        int dlen = (slash == 0) ? 1 : slash;
        if (dlen > 126) dlen = 126;
        for (int i = 0; i < dlen; i++) dir[i] = tok[i];
        dir[dlen] = '\0';
        pfx = tok + slash + 1;
    } else {
        int i = 0;
        while (term_cwd_real[i] && i < 126) { dir[i] = term_cwd_real[i]; i++; }
        dir[i] = '\0';
        if (!dir[0]) { dir[0] = '/'; dir[1] = '\0'; }
    }

    int plen = 0;
    while (pfx[plen]) plen++;

    int fd = musr_sc_open(dir, O_RDONLY);
    if (fd < 0) return 0;
    static struct dirent dbuf[48];
    int n = musr_sc_getdents(fd, dbuf, 48);
    musr_sc_close(fd);
    if (n <= 0) return 0;
    if (n > 48) n = 48;

    int match_idx = -1, matches = 0;
    for (int i = 0; i < n; i++) {
        if (dbuf[i].name[0] == '.' && plen == 0) continue;
        int ok = 1;
        for (int k = 0; k < plen; k++) {
            if (dbuf[i].name[k] != pfx[k]) { ok = 0; break; }
        }
        if (ok) {
            match_idx = i;
            matches++;
        }
    }
    if (matches == 1 && match_idx >= 0) {
        const char *mname = dbuf[match_idx].name;
        for (int k = plen; mname[k] && term_typed_len < (int)sizeof(term_typed_cmd) - 2; k++) {
            term_typed_cmd[term_typed_len++] = mname[k];
            term_forward_key((unsigned char)mname[k]);
        }
        if (dbuf[match_idx].type == 2 && term_typed_len < (int)sizeof(term_typed_cmd) - 2) {
            term_typed_cmd[term_typed_len++] = '/';
            term_forward_key('/');
        }
        term_typed_cmd[term_typed_len] = '\0';
        return 1;
    }
    return 0;
}

static void term_handle_key(unsigned char ch)
{
    if (ch == 0x01) {           /* PageUp: scroll up one page */
        int max_sb = term_top;   /* history rows above the viewport */
        if (term_scrollback < max_sb) {
            term_scrollback += TERM_ROWS;
            if (term_scrollback > max_sb)
                term_scrollback = max_sb;
            dmg_all_rows();     /* whole viewport shifted */
        }
        return;
    }
    if (ch == 0x02) {           /* PageDown: scroll back down */
        if (term_scrollback > 0) {
            term_scrollback -= TERM_ROWS;
            if (term_scrollback < 0)
                term_scrollback = 0;
            dmg_all_rows();
        }
        return;
    }
    /* Up/Down command history (0x1E/0x10 = prev, 0x1F/0x0E = next) */
    if (ch == 0x1E || ch == 0x10) {
        if (term_hist_count > 0 && term_hist_pos > 0) {
            term_hist_pos--;
            term_replace_typed_line(term_hist[term_hist_pos]);
        }
        return;
    }
    if (ch == 0x1F || ch == 0x0E) {
        if (term_hist_pos < term_hist_count) {
            term_hist_pos++;
            if (term_hist_pos == term_hist_count)
                term_replace_typed_line("");
            else
                term_replace_typed_line(term_hist[term_hist_pos]);
        }
        return;
    }
    /* Tab path completion when completing a path argument */
    if (ch == '\t') {
        if (term_try_tab_path_complete())
            return;
        term_forward_key('\t');
        return;
    }
    /* Ctrl+V (0x16): paste system clipboard into shell stdin (M2) */
    if (ch == 0x16) {
        static char pbuf[512];
        int pn = m4k_clipboard_get(pbuf, sizeof(pbuf) - 1, 0, 0);
        if (pn > 0) {
            if (term_scrollback) {
                term_scrollback = 0;
                dmg_all_rows();
                term_render();
            }
            for (int pi = 0; pi < pn; pi++)
                term_forward_key((unsigned char)pbuf[pi]);
        }
        return;
    }
    /* Any typed key snaps the viewport to the live bottom */
    if (term_scrollback) {
        term_scrollback = 0;
        dmg_all_rows();
        term_render();
    }
    /* Track command history, timing, cd, and su/exit for Week 2 prompt metadata */
    if (ch == '\r' || ch == '\n') {
        term_typed_cmd[term_typed_len] = '\0';
        if (term_typed_len > 0) {
            if (term_hist_count < TERM_HIST_MAX) {
                musr_strncpy(term_hist[term_hist_count++], term_typed_cmd, 95);
            } else {
                for (int i = 1; i < TERM_HIST_MAX; i++)
                    musr_strncpy(term_hist[i - 1], term_hist[i], 95);
                musr_strncpy(term_hist[TERM_HIST_MAX - 1], term_typed_cmd, 95);
            }
            term_hist_pos = term_hist_count;
        }
        term_cmd_start_ms = musr_sc_uptime();
        term_cmd_running = 1;
        if (term_typed_len >= 2 && term_typed_cmd[0] == 'c'
            && term_typed_cmd[1] == 'd'
            && (term_typed_len == 2 || term_typed_cmd[2] == ' ')) {
            term_format_cwd(term_typed_len > 2 ? term_typed_cmd + 3 : "~");
        } else if (term_typed_len >= 2 && term_typed_cmd[0] == 's'
                   && term_typed_cmd[1] == 'u'
                   && (term_typed_len == 2 || term_typed_cmd[2] == ' ')) {
            term_is_root = 1;
            term_format_cwd("~");
        } else if (term_typed_len == 4 && term_typed_cmd[0] == 'e'
                   && term_typed_cmd[1] == 'x' && term_typed_cmd[2] == 'i'
                   && term_typed_cmd[3] == 't' && term_is_root) {
            term_is_root = 0;
        }
        term_typed_len = 0;
    } else if (ch == '\b' || ch == 0x7F) {
        if (term_typed_len > 0) term_typed_len--;
    } else if (ch >= 0x20 && ch < 0x7F && term_typed_len < (int)sizeof(term_typed_cmd) - 1) {
        term_typed_cmd[term_typed_len++] = (char)ch;
    }
    term_forward_key(ch);
}

/* ── Entry point ── */

void _start(void)
{
    term_buf = m4k_surface_pixels(TERM_BUF_W, TERM_BUF_H);
    struct copland_shm *shm = copland_shm_get();
    struct term_mailbox *mb = (struct term_mailbox *)TERM_MAILBOX_BASE;

    /* Announce ourselves to Sprach (keyboard forwarding target) */
    mb->magic = TERM_MAILBOX_MAGIC;
    mb->write_idx = 0;
    mb->read_idx = 0;

    /* Create our window surface (Copland composites by slot order) */
    if (copland_cmd_push(shm, COPLAND_CMD_CREATE_SURFACE,
                         60, 40, TERM_W, TERM_H, (int32_t)TCOL_BODY,
                         COPLAND_SURF_VISIBLE) != 0) {
        ser_puts("[TERM] cmd ring full\n");
        m4k_exit(1);
    }

    /* Wait for Copland to process the create command: our surface is
     * the one matching our exact geometry with no buffer attached
     * yet.  Waiting on raw in-use counts is fragile when other
     * clients create/free surfaces concurrently. */
    int guard = 0;
    int my_slot = -1;
    while (guard++ < 2000000) {
        /* Yield to Copland WITHOUT consuming keyboard events —
         * m4k_get_keyboard_event() drains the kernel key buffer and
         * would steal the WM's keystrokes (Sprach forwards keys to us
         * through the mailbox, never through the kernel buffer). */
        m4k_yield();
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
            if (shm->surfaces[i].in_use && !shm->surfaces[i].buffer_ptr &&
                shm->surfaces[i].w == TERM_W &&
                shm->surfaces[i].h == TERM_H) {
                my_slot = i;
                break;
            }
        }
        if (my_slot >= 0)
            break;
    }
    if (my_slot < 0) {
        ser_puts("[TERM] no surface slot\n");
        m4k_exit(1);
    }

    /* Own the buffer: Sprach never repaints this surface */
    shm->surfaces[my_slot].buffer_ptr = (uint32_t)(uintptr_t)term_buf;
    /* Announce the backing-store row stride: term_buf is 800 px wide
     * (serves the maximized geometry too), the window is 680 px.
     * Copland's blit path samples the source with this pitch;
     * without it every composite sheared the image by 120 px/row
     * (ghost sliver bands on SGR-coloured rows). */
    shm->surfaces[my_slot].buffer_stride = TERM_BUF_W;
    shm->surfaces[my_slot].radius = 12;
    shm->surfaces[my_slot].shadow = 6;
    /* M2: opt terminal into live WM corner-drag resize (800x528 max) */
    shm->surfaces[my_slot].min_w = 360;
    shm->surfaces[my_slot].min_h = 220;
    shm->surfaces[my_slot].max_w = TERM_BUF_W;
    shm->surfaces[my_slot].max_h = 528;
    shm->surfaces[my_slot].flags |= COPLAND_SURF_RESIZABLE;

    /* Announce our geometry so Sprach's poll adopts THIS surface,
     * not some boot demo window that happens to be ≥50x50. */
    mb->surf_w = TERM_W;
    mb->surf_h = TERM_H;

    term_clear_screen();
    term_is_root = (m4k_getuid() == 0);
    term_puts_err("M4KK1 Terminal [|V|]\n");

    /* Fork + exec the real graphical shell */
    term_spawn_shell();

    /* Honor directory handoff from Files New Bypass (7.jpg) if present */
    {
        int cfd = musr_sc_open("/export/cfg/terminal/cd.txt", O_RDONLY);
        if (cfd >= 0) {
            char cdir[96];
            int cn = musr_sc_read(cfd, cdir, sizeof(cdir) - 1);
            musr_sc_close(cfd);
            musr_sc_unlink("/export/cfg/terminal/cd.txt");
            while (cn > 0 && (cdir[cn - 1] == '\n' || cdir[cn - 1] == '\r')) cn--;
            cdir[cn] = '\0';
            if (cn > 0) {
                term_format_cwd(cdir);
                term_forward_key('c');
                term_forward_key('d');
                term_forward_key(' ');
                for (int i = 0; i < cn; i++)
                    term_forward_key((unsigned char)cdir[i]);
                term_forward_key('\n');
            }
        }
    }

    term_render();
    shm->dirty = 1;

    ser_puts("[TERM] terminal ready (slot=");
    print_u32((uint32_t)my_slot);
    ser_puts(")\n");

    /* Main loop */
    uint32_t last_theme = shm_ui_theme();
    for (;;) {
        if (!copland_client_alive(shm, &my_slot, (uint32_t)(uintptr_t)term_buf))
            break;                      /* WM closed us */

        int visible =
            (shm->surfaces[my_slot].flags & COPLAND_SURF_VISIBLE);
        int need_render = 0;
        int full_repaint = 0;
        if (visible && shm_ui_theme() != last_theme) {
            full_repaint = 1;
            dmg_all_rows();
            last_theme = shm_ui_theme();
            need_render = 1;
        }

        if (visible) {
            if (shm->surfaces[my_slot].flags & COPLAND_SURF_RESIZED) {
                full_repaint = 1;
                shm->surfaces[my_slot].flags &= ~COPLAND_SURF_RESIZED;
                dmg_all_rows();
                need_render = 1;
            }
            while (mb->read_idx != mb->write_idx) {
                unsigned char ch = mb->buf[mb->read_idx];
                mb->read_idx = (mb->read_idx + 1) % TERM_MAILBOX_SIZE;
                term_handle_key(ch);
                need_render = 1;
            }
            if (term_poll_output() > 0)
                need_render = 1;
            /* Pointer: the scrollbar is the only mouse target this
             * window has (Sprach owns the chrome), so any movement
             * that changes scrollback or drag state repaints. */
            if (term_poll_pointer()) {
                dmg_all_rows();      /* bar sits beside the text rows */
                need_render = 1;
            }
            if (need_render) {
                term_render();
                /* Row-granular damage: only the text rows that actually
                 * changed since the last render are re-composited (one
                 * 16-px row per keystroke instead of the whole window).
                 * Falls back to the full window when the damage tracker
                 * is empty (first frame), the viewport scrolled, or the
                 * scroll position changed at all — the "-N up" badge
                 * lives in the title bar, which is OUTSIDE this band, so
                 * row damage would leave it behind after scrolling back
                 * to the live bottom. */
                int sb_changed = (term_scrollback != last_scrollback);
                last_scrollback = term_scrollback;
                if (shm->surfaces[my_slot].dmg_w > 0) {
                    /* Preserve pending drag/resize damage across client updates. */
                    shm->dirty = 1;
                } else if (!full_repaint && dmg_lo >= 0 && term_scrollback == 0 && !sb_changed) {
                    shm->surfaces[my_slot].dmg_x =
                        shm->surfaces[my_slot].x;
                    shm->surfaces[my_slot].dmg_y =
                        shm->surfaces[my_slot].y + TERM_ORIGIN_Y +
                        dmg_lo * TERM_CHAR_H;
                    shm->surfaces[my_slot].dmg_w =
                        shm->surfaces[my_slot].w;
                    shm->surfaces[my_slot].dmg_h =
                        (dmg_hi - dmg_lo + 1) * TERM_CHAR_H;
                } else {
                    shm->surfaces[my_slot].dmg_x =
                        shm->surfaces[my_slot].x;
                    shm->surfaces[my_slot].dmg_y =
                        shm->surfaces[my_slot].y;
                    shm->surfaces[my_slot].dmg_w =
                        shm->surfaces[my_slot].w;
                    shm->surfaces[my_slot].dmg_h =
                        shm->surfaces[my_slot].h;
                }
                dmg_lo = dmg_hi = -1;
            }
        }

        /* hlt-sleep instead of bare yield (same fix as calc_gui):
         * the terminal is a permanent desktop resident, and a
         * yield-only loop starves the WM once several GUI apps run
         * (measured 1 FPS desktop-wide with 12 processes). */
        m4k_sleep(need_render ? 5 : 12);
    }

    ser_puts("[TERM] surface gone, killing shell pid=");
    print_u32((uint32_t)(shell_pid > 0 ? shell_pid : 0));
    ser_puts("\n");
    if (shell_pid > 0)
        m4k_kill(shell_pid, 2 /* SIGKILL */);
    m4k_exit(0);
}
