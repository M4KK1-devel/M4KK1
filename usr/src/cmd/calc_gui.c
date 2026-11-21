/*
 * ==== CALC — Graphical Calculator ====
 * M4KK1 4P1 - calc_gui.c
 * Description: Four-operation calculator with parentheses,
 *              operator precedence, and an input history.
 *
 * A standalone Copland client (same model as /bin/fm): owns a pixel
 * buffer, receives keyboard events through the CALC key mailbox that
 * Sprach fills, and renders a display area plus a 4-column button
 * grid (clickless — keys typed directly, grid shows the layout).
 *
 * Keyboard: digits, + - * / ( ) . C CE =, Backspace, Enter ==,
 *           ArrowUp/Down walk the history.
 *
 * Integer arithmetic per spec (int); parentheses are tracked in the
 * expression string and evaluated by a recursive-descent parser.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"
#include "../lib/libcopland.h"
#include "../lib/ui_apple.h"

/* Globals required by m4sh.h */
int out_fd = 1;
char cwd[256] = "/";

/* ── Window geometry ── */
#define CA_W           260
#define CA_H           340
/* Must equal UA_TITLE_H: the WM hit-tests a client window's top
 * 20 px for the traffic lights, so a client that paints a shorter
 * header would put its own glyphs under the close target. */
#define CA_TITLE_H     UA_TITLE_H
#define CA_DISP_H      60

/* Colors (BGRA) */
#define CA_COL_TITLE   UA_WINDOW_TITLE
#define CA_COL_BODY    UA_WINDOW_BG
#define CA_COL_DISP    UA_WELL
#define CA_COL_TEXT    UA_LABEL
#define CA_COL_BTN     UA_FILL3
#define CA_COL_BTNOP   UA_BLUE
#define CA_COL_BTNFN   UA_FILL2
#define CA_COL_HIST    UA_LABEL3

/* ── Expression & history ── */
#define CA_EXPR_MAX    64
#define CA_HIST_MAX    16

static char expr[CA_EXPR_MAX];
static int expr_len = 0;
static char result_str[32] = "0";
static int error_flag = 0;       /* 1 = syntax error shown */

static char history[CA_HIST_MAX][CA_EXPR_MAX];
static int hist_count = 0;
static int hist_browse = -1;     /* -1 = live entry */

/* ── CALC key mailbox (Sprach writes, calc reads) ── */
#define CA_MAILBOX_BASE   0x00630000u
#define CA_MAILBOX_MAGIC  0x43414C31u   /* "CAL1" */
#define CA_MAILBOX_SIZE   64

struct ca_mailbox {
    uint32_t magic;
    uint32_t write_idx;
    uint32_t read_idx;
    unsigned char buf[CA_MAILBOX_SIZE];
};
static volatile struct ca_mailbox *ca_mb =
    (volatile struct ca_mailbox *)CA_MAILBOX_BASE;

/* ── Pixel buffer ── */
static uint32_t ca_buf[CA_W * CA_H];

/* ══════════════ tiny 5x7 font ══════════════ */
static const uint8_t ca_font5x7[96][5] = {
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

/* ── drawing helpers ── */
static void ca_rect(int x, int y, int w, int h, uint32_t c)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > CA_W) w = CA_W - x;
    if (y + h > CA_H) h = CA_H - y;
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++)
            ca_buf[yy * CA_W + xx] = c;
}

static void ca_char(int x, int y, char ch, uint32_t c)
{
    if (ch < 32 || ch > 126 || x < 0 || y < 0 ||
        x + 5 > CA_W || y + 7 > CA_H)
        return;
    const uint8_t *g = ca_font5x7[ch - 32];
    for (int col = 0; col < 5; col++) {
        uint8_t bits = g[col];
        for (int row = 0; row < 7; row++)
            if (bits & (1u << row))
                ca_buf[(y + row) * CA_W + x + col] = c;
    }
}

static int ca_strlen(const char *s)
{
    int n = 0;
    while (s && s[n]) n++;
    return n;
}

static void ca_str(int x, int y, const char *s, uint32_t c)
{
    for (int i = 0; s && s[i]; i++)
        ca_char(x + i * 6, y, s[i], c);
}

static void ca_str_clip(int x, int y, const char *s, int maxch, uint32_t c)
{
    for (int i = 0; s && s[i] && i < maxch; i++)
        ca_char(x + i * 6, y, s[i], c);
}

static void ca_itoa(int v, char *out)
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

/* ── 2x scale font for the display ── */
static void ca_char2(int x, int y, char ch, uint32_t c)
{
    if (ch < 32 || ch > 126) return;
    const uint8_t *g = ca_font5x7[ch - 32];
    for (int col = 0; col < 5; col++) {
        uint8_t bits = g[col];
        for (int row = 0; row < 7; row++)
            if (bits & (1u << row)) {
                ca_rect(x + col * 2, y + row * 2, 2, 2, c);
            }
    }
}

static void ca_str2(int x, int y, const char *s, uint32_t c)
{
    for (int i = 0; s && s[i]; i++)
        ca_char2(x + i * 12, y, s[i], c);
}

/* ══════════════ recursive-descent integer parser ══════════════ */
/*
 * Grammar (classic precedence climbing):
 *   expr   := term (('+'|'-') term)*
 *   term   := factor (('*'|'/') factor)*
 *   factor := '-' factor | '(' expr ')' | number
 * Division by zero reports an error (error_flag).
 */
static const char *p_src;
static int p_err;

/* ── integer helpers for the extended operator set ── */

static int ca_isqrt(int v)
{
    /* integer sqrt, v >= 0 else error */
    if (v < 0) { p_err = 1; return 0; }
    int r = 0, odd = 1;
    while (v >= odd) {
        v -= odd;
        odd += 2;
        r++;
    }
    return r;
}

static int ca_ipow(int b, int e)
{
    if (e < 0) { p_err = 1; return 0; }
    int r = 1;
    while (e-- > 0) {
        /* overflow guard: |r*b| must stay under 2^30 */
        if (b != 0 && (r > (1 << 30) / (b < 0 ? -b : b))) {
            p_err = 1;
            return 0;
        }
        r *= b;
    }
    return r;
}

static int p_expr(void);

static void p_skip(void)
{
    while (*p_src == ' ') p_src++;
}

static int p_number(void)
{
    int v = 0;
    p_skip();
    if (!(*p_src >= '0' && *p_src <= '9')) {
        p_err = 1;
        return 0;
    }
    while (*p_src >= '0' && *p_src <= '9') {
        v = v * 10 + (*p_src - '0');
        p_src++;
    }
    return v;
}

static int p_factor(void)
{
    p_skip();
    if (*p_src == '-') {
        p_src++;
        return -p_factor();
    }
    if (*p_src == 'r') {            /* r<expr> = sqrt(expr) */
        p_src++;
        int v = ca_isqrt(p_factor());
        return v;
    }
    if (*p_src == '(') {
        p_src++;
        int v = p_expr();
        p_skip();
        if (*p_src != ')') {
            p_err = 1;
            return 0;
        }
        p_src++;
        return v;
    }
    return p_number();
}

static int p_power(void)
{
    int v = p_factor();
    p_skip();
    if (*p_src == '^') {
        p_src++;
        return ca_ipow(v, p_power());   /* right-assoc */
    }
    return v;
}

static int p_term(void)
{
    int v = p_power();
    for (;;) {
        p_skip();
        if (*p_src == '*') {
            p_src++;
            v = v * p_power();
        } else if (*p_src == '/') {
            p_src++;
            int d = p_power();
            if (d == 0) { p_err = 1; return 0; }
            v = v / d;
        } else if (*p_src == '%') {
            p_src++;
            int d = p_power();
            if (d == 0) { p_err = 1; return 0; }
            v = v % d;
        } else break;
    }
    return v;
}

static int p_expr(void)
{
    int v = p_term();
    for (;;) {
        p_skip();
        if (*p_src == '+') {
            p_src++;
            v = v + p_term();
        } else if (*p_src == '-') {
            p_src++;
            v = v - p_term();
        } else break;
    }
    return v;
}

static int ca_eval(const char *s, int *ok)
{
    p_src = s;
    p_err = 0;
    int v = p_expr();
    p_skip();
    if (*p_src != 0) p_err = 1;   /* trailing garbage */
    *ok = !p_err;
    return v;
}

/* ══════════════ key handling ══════════════ */
static void ca_push_hist(void)
{
    if (expr_len == 0) return;
    if (hist_count < CA_HIST_MAX) {
        musr_strncpy(history[hist_count], expr, CA_EXPR_MAX - 1);
        hist_count++;
    } else {
        for (int i = 0; i < CA_HIST_MAX - 1; i++)
            musr_strncpy(history[i], history[i + 1], CA_EXPR_MAX - 1);
        musr_strncpy(history[CA_HIST_MAX - 1], expr, CA_EXPR_MAX - 1);
    }
}

static void ca_compute(void)
{
    if (expr_len == 0) return;
    ca_push_hist();
    hist_browse = -1;
    int ok;
    int v = ca_eval(expr, &ok);
    if (ok) {
        ca_itoa(v, result_str);
        error_flag = 0;
        /* result becomes the next entry start (continuous math) */
        expr_len = 0;
        expr[0] = 0;
        musr_strncpy(expr, result_str, CA_EXPR_MAX - 1);
        expr_len = ca_strlen(expr);
    } else {
        musr_strncpy(result_str, "ERROR", 6);
        error_flag = 1;
    }
}

static void ca_hist_walk(int older)
{
    if (hist_count == 0) return;
    if (older) {
        if (hist_browse < 0)
            hist_browse = hist_count - 1;
        else if (hist_browse > 0)
            hist_browse--;
    } else {
        if (hist_browse >= 0)
            hist_browse++;
        if (hist_browse >= hist_count)
            hist_browse = -1;   /* back to live */
    }
    if (hist_browse < 0) {
        expr[0] = 0;
        expr_len = 0;
    } else {
        musr_strncpy(expr, history[hist_browse], CA_EXPR_MAX - 1);
        expr_len = ca_strlen(expr);
    }
}

static void ca_key(unsigned char ch)
{
    if (ch == '\r' || ch == '\n' || ch == '=') {
        ca_compute();
        return;
    }
    if (ch == 0x1B) {                 /* Esc = C (clear all) */
        expr[0] = 0; expr_len = 0;
        result_str[0] = '0'; result_str[1] = 0;
        error_flag = 0;
        return;
    }
    if (ch == '\b' || ch == 0x7F) {
        if (expr_len > 0) expr[--expr_len] = 0;
        return;
    }
    if (ch == 0x11) {                 /* Ctrl-Q raw up: history older */
        ca_hist_walk(1);
        return;
    }
    if (ch == 0x12) {                 /* Ctrl-R: history newer */
        ca_hist_walk(0);
        return;
    }
    if (ch == 'c' || ch == 'C') {     /* C: clear */
        expr[0] = 0; expr_len = 0;
        musr_strncpy(result_str, "0", 2);
        error_flag = 0;
        return;
    }
    if (ch == 'e' || ch == 'E') {     /* CE: clear entry only */
        expr[0] = 0; expr_len = 0;
        return;
    }
    if ((ch >= '0' && ch <= '9') || ch == '+' || ch == '-' ||
        ch == '*' || ch == '/' || ch == '(' || ch == ')' ||
        ch == '.' || ch == '%' || ch == '^' || ch == 'r') {
        if (expr_len < CA_EXPR_MAX - 1) {
            expr[expr_len++] = ch;
            expr[expr_len] = 0;
        }
    }
}

/* ── Pointer event cell (shared, fixed address) ──
 * Same layout sprach publishes for every guiapp client; see
 * GA_MOUSE_ADDR in guiapp.h.  Declared locally because this file does
 * not include guiapp.h (it owns its own surface plumbing). */
#define CA_MOUSE_ADDR 0x006F0000u
struct ca_mouse_ev {
    volatile uint32_t seq;
    volatile int32_t  x, y;
    volatile uint32_t buttons;
};

static int ca_mouse(int32_t *x, int32_t *y, uint32_t *buttons)
{
    static uint32_t seen;
    volatile struct ca_mouse_ev *m =
        (volatile struct ca_mouse_ev *)CA_MOUSE_ADDR;

    if (m->seq == seen)
        return 0;
    seen = m->seq;
    if (x) *x = m->x;
    if (y) *y = m->y;
    if (buttons) *buttons = m->buttons;
    return 1;
}

/* Map a grid button label to the keystroke it stands for.  Every
 * button is advertised as a key, so a click and a keystroke must take
 * exactly the same path — otherwise the two input methods drift. */
static void ca_button(const char *lbl)
{
    if (!lbl || !lbl[0])
        return;
    if (lbl[0] == 'C' && !lbl[1]) {          /* C: clear all */
        ca_key('C');
        return;
    }
    if (lbl[0] == 'C' && lbl[1] == 'E') {    /* CE: clear entry */
        ca_key('E');
        return;
    }
    if (lbl[0] == 'B' && lbl[1] == 'K') {    /* BK: backspace */
        ca_key(0x7F);
        return;
    }
    if (lbl[0] == '=' && !lbl[1]) {
        ca_key('=');
        return;
    }
    ca_key((unsigned char)lbl[0]);
}

/* ══════════════ rendering ══════════════ */
static const char *const ca_grid[6][4] = {
    { "C",  "CE", "(",  ")" },
    { "7",  "8",  "9",  "/" },
    { "4",  "5",  "6",  "*" },
    { "1",  "2",  "3",  "-" },
    { "0",  ".",  "=",  "+" },
    { "%",  "r",  "^",  "BK" },
};
#define CA_GRID_X 8
#define CA_GRID_Y (CA_TITLE_H + CA_DISP_H + 6)
#define CA_BTN_W  ((CA_W - 8 * 2 - 3 * 6) / 4)
#define CA_BTN_H  36

static void ca_render(struct copland_shm *shm, int slot)
{
    ca_rect(0, 0, CA_W, CA_H, CA_COL_BODY);
    /* System chrome: light titlebar, one hairline, three traffic
     * lights at the left, centred title.  Same geometry as every
     * other window -- the WM owns the click targets. */
    ca_rect(0, 0, CA_W, CA_TITLE_H, CA_COL_TITLE);
    ua_hline(ca_buf, CA_W, CA_H, 0, CA_TITLE_H - 1, CA_W, UA_SEP);
    ua_disc(ca_buf, CA_W, CA_H, UA_TRAFFIC_X0, UA_TRAFFIC_Y,
            UA_TRAFFIC_R, UA_TL_CLOSE, UA_TL_CLOSE_RIM);
    ua_disc(ca_buf, CA_W, CA_H, UA_TRAFFIC_X0 + UA_TRAFFIC_GAP,
            UA_TRAFFIC_Y, UA_TRAFFIC_R, UA_TL_MIN, UA_TL_MIN_RIM);
    ua_disc(ca_buf, CA_W, CA_H, UA_TRAFFIC_X0 + 2 * UA_TRAFFIC_GAP,
            UA_TRAFFIC_Y, UA_TRAFFIC_R, UA_TL_MAX, UA_TL_MAX_RIM);
    ca_str((CA_W - 10 * 6) / 2, (CA_TITLE_H - 7) / 2, "Calculator",
           UA_LABEL2);

    /* display: history hint (top, small) + expression/result (2x) */
    ua_fill_round(ca_buf, CA_W, CA_H, 6, CA_TITLE_H + 4, CA_W - 12,
                  CA_DISP_H - 8, UA_R_CARD, CA_COL_DISP);
    if (hist_browse >= 0) {
        char tag[CA_EXPR_MAX + 8];
        tag[0] = 0;
        musr_strncpy(tag + 0, "hist ", 6);
        musr_strncpy(tag + 5, history[hist_browse],
                     sizeof(tag) - 6);
        ca_str_clip(8, CA_TITLE_H + 6, tag, (CA_W - 20) / 6,
                    CA_COL_HIST);
    } else if (hist_count > 0) {
        ca_str_clip(8, CA_TITLE_H + 6, history[hist_count - 1],
                    (CA_W - 20) / 6, CA_COL_HIST);
    }
    /* big right-aligned result / live expression */
    {
        const char *big = error_flag ? result_str :
                          (expr_len ? expr : result_str);
        int len = ca_strlen(big);
        int maxch = (CA_W - 24) / 12;
        int show = len > maxch ? len - maxch : 0;
        ca_str2(CA_W - 12 - (len - show) * 12,
                CA_TITLE_H + CA_DISP_H - 26,
                big + show, error_flag ? UA_RED : CA_COL_TEXT);
    }

    /* button grid */
    for (int r = 0; r < 6; r++) {
        for (int c = 0; c < 4; c++) {
            int x = CA_GRID_X + c * (CA_BTN_W + 6);
            int y = CA_GRID_Y + r * (CA_BTN_H + 6);
            const char *lbl = ca_grid[r][c];
            uint32_t bg = CA_COL_BTN;
            if (lbl[0] == '/' || lbl[0] == '*' ||
                (lbl[0] == '+' && !lbl[1]) ||
                (lbl[0] == '-' && !lbl[1]))
                bg = CA_COL_BTNOP;
            else if (lbl[0] == 'C' || (lbl[0] == '(' ) ||
                     (lbl[0] == ')' ))
                bg = CA_COL_BTNFN;
            ua_fill_round(ca_buf, CA_W, CA_H, x, y, CA_BTN_W,
                          CA_BTN_H, UA_R_CARD, bg);
            int lw = ca_strlen(lbl) * 6;
            ca_str(x + (CA_BTN_W - lw) / 2, y + (CA_BTN_H - 7) / 2,
                   lbl, (bg == CA_COL_BTNOP) ? UA_LABEL_ON_BLUE
                                             : UA_LABEL);
        }
    }

    /* hint line */
    ca_str(6, CA_H - 12, "click or type; Ctrl-Q/R = history",
           CA_COL_HIST);

    /* publish */
    shm->surfaces[slot].buffer_ptr = (uint32_t)(uintptr_t)ca_buf;
    shm->surfaces[slot].dmg_x = shm->surfaces[slot].x;
    shm->surfaces[slot].dmg_y = shm->surfaces[slot].y;
    shm->surfaces[slot].dmg_w = shm->surfaces[slot].w;
    shm->surfaces[slot].dmg_h = shm->surfaces[slot].h;
    shm->dirty = 1;
}

/* ══════════════ main ══════════════ */
void _start(void)
{
    ser_puts("[CALC] calculator starting\n");

    struct copland_shm *shm = copland_shm_get();
    if (!shm || shm->magic != COPLAND_SHM_MAGIC) {
        ser_puts("[CALC] copland not ready\n");
        m4k_exit(1);
    }

    /* Register our key mailbox */
    ca_mb->magic = CA_MAILBOX_MAGIC;
    ca_mb->write_idx = 0;
    ca_mb->read_idx = 0;

    musr_strncpy(result_str, "0", 2);

    /* Create our surface */
    if (copland_cmd_push(shm, COPLAND_CMD_CREATE_SURFACE,
                         200, 100, CA_W, CA_H, (int32_t)CA_COL_TITLE,
                         COPLAND_SURF_VISIBLE) != 0) {
        ser_puts("[CALC] cmd ring full\n");
        m4k_exit(1);
    }

    /* Wait for Copland to allocate our slot (260-wide surface) */
    int guard = 0;
    int my_slot = -1;
    while (guard++ < 200000) {
        m4k_yield();
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
            if (shm->surfaces[i].in_use &&
                !shm->surfaces[i].buffer_ptr &&
                shm->surfaces[i].w == CA_W) {
                my_slot = i;
                break;
            }
        if (my_slot >= 0) break;
    }
    if (my_slot < 0) {
        ser_puts("[CALC] surface allocation timeout\n");
        m4k_exit(1);
    }
    shm->surfaces[my_slot].buffer_ptr = (uint32_t)(uintptr_t)ca_buf;
    ser_puts("[CALC] surface ready\n");

    int need_render = 1;
    for (;;) {
        if (!copland_client_alive(shm, &my_slot, (uint32_t)(uintptr_t)ca_buf))
            m4k_exit(0);   /* WM closed us */

        while (ca_mb->read_idx != ca_mb->write_idx) {
            unsigned char ch = ca_mb->buf[ca_mb->read_idx];
            ca_mb->read_idx =
                (ca_mb->read_idx + 1) % CA_MAILBOX_SIZE;
            ca_key(ch);
            need_render = 1;
        }

        /* Pointer: a click inside the button grid replays the button's
         * keystroke.  The grid had no hit-test before, so every button
         * was drawn decoration; typing was the only way in. */
        {
            int32_t mx = 0, my = 0;
            uint32_t btns = 0;
            if (ca_mouse(&mx, &my, &btns) && (btns & 1)) {
                int c = (mx - CA_GRID_X) / (CA_BTN_W + 6);
                int r = (my - CA_GRID_Y) / (CA_BTN_H + 6);
                if (mx >= CA_GRID_X && my >= CA_GRID_Y &&
                    c >= 0 && c < 4 && r >= 0 && r < 6) {
                    int gx = CA_GRID_X + c * (CA_BTN_W + 6);
                    int gy = CA_GRID_Y + r * (CA_BTN_H + 6);
                    if (mx < gx + CA_BTN_W && my < gy + CA_BTN_H) {
                        ca_button(ca_grid[r][c]);
                        need_render = 1;
                    }
                }
            }
        }

        if (need_render) {
            ca_render(shm, my_slot);
            need_render = 0;
        }
        /* hlt-sleep instead of bare yield: a yield-only loop re-queues
         * the process immediately and, once a dozen GUI apps are
         * resident, the scheduler lap between returns starves the WM
         * (measured: desktop-wide 1 FPS).  5 ms poll cadence keeps
         * key latency imperceptible. */
        m4k_sleep(5);
    }
}
