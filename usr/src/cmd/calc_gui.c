/*
 * ==== CALC — Draft-Faithful Landscape Graphical Calculator ====
 * M4KK1 4P1 - usr/src/cmd/calc_gui.c
 * Description: Standalone Copland client matching the 2026-12 manuscript
 *              landscape layout (B2A8B114...jpg, 416x220):
 *   - Left pane: 4x5 keypad (7 8 9 DEL AC / 4 5 6 * / / 1 2 3 + - /
 *     0 . 10^x Ans =) or 5x5 Hex+Bitwise keypad in Programmer mode.
 *   - Right pane: hamburger mode menu (Std / Sci / Func / Frac / Prog),
 *     natural 2D fraction expression renderer (e.g. 0 + 0 + 650/2 = 325
 *     with horizontal vinculum bar), Scientific fixed-point math (sin,
 *     cos, tan, sqrt, ln, x^y, pi — pure 32-bit, no libm, no __divdi3),
 *     Function evaluator f(x), and live Programmer base converter
 *     (HEX 16 / DEC 10 / OCT 8 / BIN 2 + AND/OR/XOR/NOT/SHL/SHR).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"
#include "../lib/libcopland.h"
#include "../lib/sf_symbols.h"

int out_fd = 1;
char cwd[256] = "/";

/* ── Window geometry (exact draft landscape: 416 x 220) ── */
#define CA_W           416
#define CA_H           220
#define CA_TITLE_H     UA_TITLE_H

/* Modes */
#define CA_MODE_STD    0
#define CA_MODE_SCI    1
#define CA_MODE_FUNC   2
#define CA_MODE_FRAC   3
#define CA_MODE_PROG   4
#define CA_NUM_MODES   5

static int ca_mode = CA_MODE_STD;
static int ca_menu_open = 0;

/* Fixed-point scale: 4 decimal digits */
#define CA_FP          10000
#define CA_PI_FP       31416

/* Colors */
#define CA_COL_TITLE   UA_WINDOW_TITLE
#define CA_COL_BODY    UA_WINDOW_BG
#define CA_COL_DISP    UA_WELL
#define CA_COL_TEXT    UA_LABEL
#define CA_COL_BTN     UA_FILL3
#define CA_COL_BTNOP   UA_BLUE
#define CA_COL_BTNFN   UA_FILL2
#define CA_COL_HIST    UA_LABEL3

/* ── Expression, Ans & history ── */
#define CA_EXPR_MAX    64
#define CA_HIST_MAX    12

static char expr[CA_EXPR_MAX] = "0+0+650/2";
static int expr_len = 9;
static char result_str[32] = "325";
static char ans_str[32] = "325";
static int error_flag = 0;
static int fresh_sample = 1;  /* first digit replaces default manuscript sample */
static int32_t func_x_fp = 2 * CA_FP; /* x value for Function mode */

static char history[CA_HIST_MAX][CA_EXPR_MAX];
static int hist_count = 0;
static int hist_browse = -1;

/* ── Programmer mode state ── */
static uint32_t prog_val = 325u;
static uint32_t prog_acc = 0u;
static int prog_op = 0;      /* 0=none, 1=AND, 2=OR, 3=XOR, 4=SHL, 5=SHR, 6=+, 7=- */
static int prog_base = 10;   /* 2, 8, 10, 16 */
static int prog_new_entry = 1;

/* Pointer feedback */
static int ca_hover_r = -1, ca_hover_c = -1;
static int ca_press_r = -1, ca_press_c = -1;

/* ── CALC key mailbox (keep CA_MAILBOX_BASE & CA_MAILBOX_MAGIC) ── */
#define CA_MAILBOX_BASE   0x04042000u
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

#define CA_MOUSE_ADDR 0x04030000u
struct ca_mouse_ev {
	volatile uint32_t seq;
	volatile int32_t  x, y;
	volatile uint32_t buttons;
};

static uint32_t *ca_buf;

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

/* ── Drawing helpers ── */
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
	unsigned char uc = (unsigned char)ch;
	if (uc < 32 || uc > 126 || x < 0 || y < 0 ||
	    x + 5 > CA_W || y + 7 > CA_H)
		return;
	const uint8_t *g = ca_font5x7[uc - 32];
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

static void ca_str_bold(int x, int y, const char *s, uint32_t c)
{
	for (int i = 0; s && s[i]; i++) {
		ca_char(x + i * 6, y, s[i], c);
		ca_char(x + i * 6 + 1, y, s[i], c);
	}
}

static void ca_str_clip(int x, int y, const char *s, int maxch, uint32_t c)
{
	for (int i = 0; s && s[i] && i < maxch; i++)
		ca_char(x + i * 6, y, s[i], c);
}

static void ca_char2(int x, int y, char ch, uint32_t c)
{
	unsigned char uc = (unsigned char)ch;
	if (uc < 32 || uc > 126) return;
	const uint8_t *g = ca_font5x7[uc - 32];
	for (int col = 0; col < 5; col++) {
		uint8_t bits = g[col];
		for (int row = 0; row < 7; row++)
			if (bits & (1u << row))
				ca_rect(x + col * 2, y + row * 2, 2, 2, c);
	}
}

static void ca_str2(int x, int y, const char *s, uint32_t c)
{
	for (int i = 0; s && s[i]; i++)
		ca_char2(x + i * 12, y, s[i], c);
}

static void ca_itoa(int v, char *out)
{
	char tmp[16];
	int neg = v < 0;
	uint32_t uv = neg ? (uint32_t)(-(v + 1)) + 1u : (uint32_t)v;
	int i = 0;
	do { tmp[i++] = (char)('0' + uv % 10u); uv /= 10u; } while (uv);
	int o = 0;
	if (neg) out[o++] = '-';
	while (i > 0) out[o++] = tmp[--i];
	out[o] = '\0';
}

static void ca_u32_base(uint32_t v, int base, char *out)
{
	static const char hex[] = "0123456789ABCDEF";
	char tmp[36];
	int i = 0;
	do {
		tmp[i++] = hex[v % (uint32_t)base];
		v /= (uint32_t)base;
	} while (v > 0 && i < 34);
	int o = 0;
	while (i > 0)
		out[o++] = tmp[--i];
	out[o] = '\0';
}

/* ══════════════ Pure 32-bit Fixed-Point Math (NO libm, NO __divdi3) ══════════════ */
static int p_err;

static uint32_t ca_udiv64_32(uint32_t hi, uint32_t lo, uint32_t d)
{
	if (d == 0) { p_err = 1; return 0; }
	uint32_t rem = hi % d;
	uint32_t q = 0;
	for (int i = 31; i >= 0; i--) {
		int top = (int)((rem >> 31) & 1u);
		rem = (rem << 1) | ((lo >> i) & 1u);
		q <<= 1;
		if (top || rem >= d) {
			rem -= d;
			q |= 1u;
		}
	}
	return q;
}

static uint32_t ca_umuldiv(uint32_t a, uint32_t b, uint32_t d)
{
	if (d == 0) { p_err = 1; return 0; }
	uint32_t a0 = a & 0xFFFFu, a1 = a >> 16;
	uint32_t b0 = b & 0xFFFFu, b1 = b >> 16;
	uint32_t p0 = a0 * b0;
	uint32_t p1 = a0 * b1;
	uint32_t p2 = a1 * b0;
	uint32_t p3 = a1 * b1;
	uint32_t mid = (p0 >> 16) + (p1 & 0xFFFFu) + (p2 & 0xFFFFu);
	uint32_t lo = (p0 & 0xFFFFu) | ((mid & 0xFFFFu) << 16);
	uint32_t hi = p3 + (p1 >> 16) + (p2 >> 16) + (mid >> 16);
	if (hi >= d) { p_err = 1; return 0; }
	return ca_udiv64_32(hi, lo, d);
}

static int32_t ca_fp_mul(int32_t a, int32_t b)
{
	int neg = 0;
	uint32_t ua, ub;
	if (a < 0) { neg ^= 1; ua = (uint32_t)(-a); } else ua = (uint32_t)a;
	if (b < 0) { neg ^= 1; ub = (uint32_t)(-b); } else ub = (uint32_t)b;
	uint32_t r = ca_umuldiv(ua, ub, CA_FP);
	if (r > 0x70000000u) { p_err = 1; return 0; }
	return neg ? -(int32_t)r : (int32_t)r;
}

static int32_t ca_fp_div(int32_t a, int32_t b)
{
	if (b == 0) { p_err = 1; return 0; }
	int neg = 0;
	uint32_t ua, ub;
	if (a < 0) { neg ^= 1; ua = (uint32_t)(-a); } else ua = (uint32_t)a;
	if (b < 0) { neg ^= 1; ub = (uint32_t)(-b); } else ub = (uint32_t)b;
	uint32_t r = ca_umuldiv(ua, CA_FP, ub);
	if (r > 0x70000000u) { p_err = 1; return 0; }
	return neg ? -(int32_t)r : (int32_t)r;
}

static void ca_fp_fmt(int32_t v, char *out)
{
	int neg = v < 0;
	uint32_t uv = neg ? (uint32_t)(-v) : (uint32_t)v;
	uint32_t ip = uv / CA_FP;
	uint32_t fp = uv % CA_FP;
	int o = 0;
	if (neg && uv > 0)
		out[o++] = '-';
	char ib[16];
	ca_itoa((int)ip, ib);
	for (int i = 0; ib[i]; i++)
		out[o++] = ib[i];
	if (fp > 0) {
		out[o++] = '.';
		char fb[4];
		fb[0] = (char)('0' + (fp / 1000u) % 10u);
		fb[1] = (char)('0' + (fp / 100u) % 10u);
		fb[2] = (char)('0' + (fp / 10u) % 10u);
		fb[3] = (char)('0' + fp % 10u);
		int end = 4;
		while (end > 0 && fb[end - 1] == '0')
			end--;
		for (int i = 0; i < end; i++)
			out[o++] = fb[i];
	}
	out[o] = '\0';
}

/* 91-entry quarter-wave sine LUT (0..90 deg, scale = 10000) */
static const int16_t ca_sin90[91] = {
	    0,   175,   349,   523,   698,   872,  1045,  1219,  1392,  1564,
	 1736,  1908,  2079,  2250,  2419,  2588,  2756,  2924,  3090,  3256,
	 3420,  3584,  3746,  3907,  4067,  4226,  4384,  4540,  4695,  4848,
	 5000,  5150,  5299,  5446,  5592,  5736,  5878,  6018,  6157,  6293,
	 6428,  6561,  6691,  6820,  6947,  7071,  7193,  7314,  7431,  7547,
	 7660,  7771,  7880,  7986,  8090,  8192,  8290,  8387,  8480,  8572,
	 8660,  8746,  8829,  8910,  8988,  9063,  9135,  9205,  9272,  9336,
	 9397,  9455,  9511,  9563,  9613,  9659,  9703,  9744,  9781,  9816,
	 9848,  9877,  9903,  9925,  9945,  9962,  9976,  9986,  9994,  9998,
	10000
};

static int32_t ca_fp_sin_deg(int32_t deg_fp)
{
	int32_t period = 360 * CA_FP;
	deg_fp %= period;
	if (deg_fp < 0) deg_fp += period;
	int neg = 0;
	if (deg_fp >= 180 * CA_FP) { deg_fp -= 180 * CA_FP; neg = 1; }
	if (deg_fp > 90 * CA_FP) deg_fp = 180 * CA_FP - deg_fp;
	int idx = deg_fp / CA_FP;
	int frac = deg_fp % CA_FP;
	if (idx >= 90) return neg ? -CA_FP : CA_FP;
	int32_t r = ca_sin90[idx] + ((ca_sin90[idx + 1] - ca_sin90[idx]) * frac) / CA_FP;
	return neg ? -r : r;
}

static int32_t ca_fp_cos_deg(int32_t deg_fp)
{
	return ca_fp_sin_deg(deg_fp + 90 * CA_FP);
}

static int32_t ca_fp_tan_deg(int32_t deg_fp)
{
	int32_t s = ca_fp_sin_deg(deg_fp);
	int32_t c = ca_fp_cos_deg(deg_fp);
	if (c == 0) { p_err = 1; return 0; }
	return ca_fp_div(s, c);
}

static int32_t ca_fp_sqrt(int32_t x)
{
	if (x < 0) { p_err = 1; return 0; }
	if (x == 0) return 0;
	uint32_t ux = (uint32_t)x;
	uint32_t g = ux > 100000u ? 10000u : (ux < 1u ? 1u : ux);
	for (int i = 0; i < 24; i++) {
		uint32_t q = ca_umuldiv(ux, CA_FP, g);
		uint32_t ng = (g + q) >> 1;
		if (ng == g || ng + 1u == g || g + 1u == ng) break;
		g = ng ? ng : 1u;
	}
	return (int32_t)g;
}

static int32_t ca_fp_ln(int32_t x)
{
	if (x <= 0) { p_err = 1; return 0; }
	int k = 0;
	int32_t m = x;
	while (m >= 2 * CA_FP) { m >>= 1; k++; }
	while (m < CA_FP)      { m <<= 1; k--; }
	int32_t u = ca_fp_div(m - CA_FP, m + CA_FP);
	int32_t u2 = ca_fp_mul(u, u);
	int32_t term = u, sum = u;
	term = ca_fp_mul(term, u2); sum += term / 3;
	term = ca_fp_mul(term, u2); sum += term / 5;
	term = ca_fp_mul(term, u2); sum += term / 7;
	return k * 6931 + 2 * sum;
}

static int32_t ca_fp_exp(int32_t x)
{
	if (x > 10 * CA_FP || x < -10 * CA_FP) { p_err = 1; return 0; }
	int neg = 0;
	if (x < 0) { neg = 1; x = -x; }
	int shifts = 0;
	while (x > CA_FP / 4 && shifts < 8) { x >>= 1; shifts++; }
	int32_t x2 = ca_fp_mul(x, x);
	int32_t x3 = ca_fp_mul(x2, x);
	int32_t x4 = ca_fp_mul(x3, x);
	int32_t r = CA_FP + x + x2 / 2 + x3 / 6 + x4 / 24;
	while (shifts-- > 0) r = ca_fp_mul(r, r);
	if (neg) r = ca_fp_div(CA_FP, r);
	return r;
}

static int32_t ca_fp_pow(int32_t base, int32_t exp)
{
	if (exp == 0) return CA_FP;
	if (base == 0) {
		if (exp < 0) { p_err = 1; return 0; }
		return 0;
	}
	if (exp % CA_FP == 0) {
		int e = exp / CA_FP;
		int neg = e < 0;
		if (neg) e = -e;
		if (e > 30) { p_err = 1; return 0; }
		int32_t r = CA_FP;
		for (int i = 0; i < e && !p_err; i++) r = ca_fp_mul(r, base);
		if (neg && !p_err) r = ca_fp_div(CA_FP, r);
		return r;
	}
	if (base < 0) { p_err = 1; return 0; }
	int32_t l = ca_fp_ln(base);
	if (p_err) return 0;
	return ca_fp_exp(ca_fp_mul(exp, l));
}

/* ══════════════ Recursive-descent parser ══════════════ */
static const char *p_src;
static int32_t p_expr(void);

static void p_skip(void) { while (*p_src == ' ') p_src++; }

static int p_match(const char *kw)
{
	const char *s = p_src;
	while (*kw) {
		if (*s != *kw) return 0;
		s++; kw++;
	}
	p_src = s;
	return 1;
}

static int32_t p_number(void)
{
	p_skip();
	if (!((*p_src >= '0' && *p_src <= '9') || *p_src == '.')) {
		p_err = 1;
		return 0;
	}
	int32_t ip = 0;
	while (*p_src >= '0' && *p_src <= '9') {
		if (ip > 200000) { p_err = 1; return 0; }
		ip = ip * 10 + (*p_src - '0');
		p_src++;
	}
	int32_t fp = 0, scale = CA_FP / 10;
	if (*p_src == '.') {
		p_src++;
		while (*p_src >= '0' && *p_src <= '9') {
			if (scale > 0) { fp += (*p_src - '0') * scale; scale /= 10; }
			p_src++;
		}
	}
	return ip * CA_FP + fp;
}

static int32_t p_factor(void)
{
	p_skip();
	if (*p_src == '-') { p_src++; return -p_factor(); }
	if (*p_src == '+') { p_src++; return p_factor(); }
	if (p_match("pi"))   return CA_PI_FP;
	if (p_match("sin"))  return ca_fp_sin_deg(p_factor());
	if (p_match("cos"))  return ca_fp_cos_deg(p_factor());
	if (p_match("tan"))  return ca_fp_tan_deg(p_factor());
	if (p_match("sqrt")) return ca_fp_sqrt(p_factor());
	if (p_match("ln"))   return ca_fp_ln(p_factor());
	if (*p_src == 'r') { p_src++; return ca_fp_sqrt(p_factor()); }
	if (*p_src == 'x') { p_src++; return func_x_fp; }
	if (*p_src == '(') {
		p_src++;
		int32_t v = p_expr();
		p_skip();
		if (*p_src == ')') p_src++;
		return v;
	}
	return p_number();
}

static int32_t p_power(void)
{
	int32_t v = p_factor();
	p_skip();
	if (*p_src == '^') { p_src++; return ca_fp_pow(v, p_power()); }
	return v;
}

static int32_t p_term(void)
{
	int32_t v = p_power();
	for (;;) {
		p_skip();
		if (*p_src == '*') { p_src++; v = ca_fp_mul(v, p_power()); }
		else if (*p_src == '/') { p_src++; v = ca_fp_div(v, p_power()); }
		else if (*p_src == '%') {
			p_src++;
			int32_t d = p_power();
			if (d == 0) { p_err = 1; return 0; }
			v = v % d;
		} else break;
	}
	return v;
}

static int32_t p_expr(void)
{
	int32_t v = p_term();
	for (;;) {
		p_skip();
		if (*p_src == '+') { p_src++; v = v + p_term(); }
		else if (*p_src == '-') { p_src++; v = v - p_term(); }
		else break;
	}
	return v;
}

static int32_t ca_eval(const char *s, int *ok)
{
	p_src = s;
	p_err = 0;
	int32_t v = p_expr();
	p_skip();
	if (*p_src != 0) p_err = 1;
	*ok = !p_err;
	return v;
}

static void ca_push_hist(void)
{
	if (expr_len == 0) return;
	if (hist_count < CA_HIST_MAX) {
		musr_strncpy(history[hist_count++], expr, CA_EXPR_MAX - 1);
	} else {
		for (int i = 0; i < CA_HIST_MAX - 1; i++)
			musr_strncpy(history[i], history[i + 1], CA_EXPR_MAX - 1);
		musr_strncpy(history[CA_HIST_MAX - 1], expr, CA_EXPR_MAX - 1);
	}
}

static void ca_expr_append(const char *s)
{
	while (*s && expr_len < CA_EXPR_MAX - 1)
		expr[expr_len++] = *s++;
	expr[expr_len] = '\0';
}

static void ca_live_eval(void)
{
	if (expr_len == 0) {
		musr_strncpy(result_str, "0", 2);
		error_flag = 0;
		return;
	}
	int ok = 0;
	int32_t v = ca_eval(expr, &ok);
	if (ok) {
		ca_fp_fmt(v, result_str);
		error_flag = 0;
	}
}

static void ca_compute(void)
{
	if (expr_len == 0) return;
	ca_push_hist();
	hist_browse = -1;
	int ok = 0;
	int32_t v = ca_eval(expr, &ok);
	if (ok) {
		ca_fp_fmt(v, result_str);
		musr_strncpy(ans_str, result_str, sizeof(ans_str) - 1);
		error_flag = 0;
		fresh_sample = 1;
	} else {
		musr_strncpy(result_str, "ERROR", 6);
		error_flag = 1;
	}
}

/* ── Programmer operations ── */
static void prog_apply_op(void)
{
	if (prog_op == 0) return;
	if (prog_op == 1) prog_val = prog_acc & prog_val;
	else if (prog_op == 2) prog_val = prog_acc | prog_val;
	else if (prog_op == 3) prog_val = prog_acc ^ prog_val;
	else if (prog_op == 4) prog_val = prog_acc << (prog_val & 31u);
	else if (prog_op == 5) prog_val = prog_acc >> (prog_val & 31u);
	else if (prog_op == 6) prog_val = prog_acc + prog_val;
	else if (prog_op == 7) prog_val = prog_acc - prog_val;
	prog_op = 0;
	prog_new_entry = 1;
}

static void prog_digit(int d)
{
	if (d < 0 || d >= prog_base) return;
	if (prog_new_entry) { prog_val = (uint32_t)d; prog_new_entry = 0; }
	else prog_val = prog_val * (uint32_t)prog_base + (uint32_t)d;
}

static void prog_set_op(int op)
{
	if (!prog_new_entry && prog_op != 0) prog_apply_op();
	prog_acc = prog_val;
	prog_op = op;
	prog_new_entry = 1;
}

static void ca_key(unsigned char ch)
{
	if (ch == 0x09) {
		ca_mode = (ca_mode + 1) % CA_NUM_MODES;
		ca_menu_open = 0;
		if (ca_mode == CA_MODE_FUNC) {
			musr_strncpy(expr, "x^2+2*x+1", CA_EXPR_MAX - 1);
			expr_len = ca_strlen(expr);
			fresh_sample = 0;
			ca_live_eval();
		}
		return;
	}

	if (ca_mode == CA_MODE_PROG) {
		if (ch >= '0' && ch <= '9') { prog_digit(ch - '0'); return; }
		if (ch >= 'a' && ch <= 'f') { prog_digit(10 + ch - 'a'); return; }
		if (ch >= 'A' && ch <= 'F') { prog_digit(10 + ch - 'A'); return; }
		if (ch == '\b' || ch == 0x7F) { prog_val /= (uint32_t)prog_base; return; }
		if (ch == 0x1B) { prog_val = 0; prog_acc = 0; prog_op = 0; prog_new_entry = 1; return; }
		if (ch == '&') { prog_set_op(1); return; }
		if (ch == '|') { prog_set_op(2); return; }
		if (ch == '^') { prog_set_op(3); return; }
		if (ch == '<') { prog_set_op(4); return; }
		if (ch == '>') { prog_set_op(5); return; }
		if (ch == '+') { prog_set_op(6); return; }
		if (ch == '-') { prog_set_op(7); return; }
		if (ch == '~') { prog_val = ~prog_val; prog_new_entry = 1; return; }
		if (ch == '\r' || ch == '\n' || ch == '=') { prog_apply_op(); return; }
		return;
	}

	if (ch == '\r' || ch == '\n' || ch == '=') { ca_compute(); return; }
	if (ch == 0x1B || ch == 'c' || ch == 'C') {
		expr[0] = '\0'; expr_len = 0;
		musr_strncpy(result_str, "0", 2);
		error_flag = 0; fresh_sample = 0;
		return;
	}
	if (ch == '\b' || ch == 0x7F) {
		if (expr_len > 0) expr[--expr_len] = '\0';
		fresh_sample = 0;
		ca_live_eval();
		return;
	}
	if (ch == 's') { if (fresh_sample) { expr_len = 0; expr[0] = '\0'; fresh_sample = 0; } ca_expr_append("sin("); return; }
	if (ch == 'o') { if (fresh_sample) { expr_len = 0; expr[0] = '\0'; fresh_sample = 0; } ca_expr_append("cos("); return; }
	if (ch == 't') { if (fresh_sample) { expr_len = 0; expr[0] = '\0'; fresh_sample = 0; } ca_expr_append("tan("); return; }
	if (ch == 'l') { if (fresh_sample) { expr_len = 0; expr[0] = '\0'; fresh_sample = 0; } ca_expr_append("ln("); return; }
	if (ch == 'p') { if (fresh_sample) { expr_len = 0; expr[0] = '\0'; fresh_sample = 0; } ca_expr_append("pi"); ca_live_eval(); return; }

	if ((ch >= '0' && ch <= '9') || ch == '.' || ch == 'x') {
		if (fresh_sample) {
			expr[0] = '\0';
			expr_len = 0;
			fresh_sample = 0;
		}
		if (expr_len < CA_EXPR_MAX - 1) {
			expr[expr_len++] = (char)ch;
			expr[expr_len] = '\0';
		}
		ca_live_eval();
		return;
	}
	if (ch == '+' || ch == '-' || ch == '*' || ch == '/' ||
	    ch == '(' || ch == ')' || ch == '%' || ch == '^' || ch == 'r') {
		if (fresh_sample) {
			/* Chain operator onto Ans */
			expr[0] = '\0';
			expr_len = 0;
			ca_expr_append(ans_str);
			fresh_sample = 0;
		}
		if (expr_len < CA_EXPR_MAX - 1) {
			expr[expr_len++] = (char)ch;
			expr[expr_len] = '\0';
		}
		ca_live_eval();
	}
}

/* ══════════════ Exact Draft Landscape Keypad Grids ══════════════ */
/* Draft B2A8B114...jpg:
 *   7   8   9  DEL  AC
 *   4   5   6   *    /
 *   1   2   3   +    -
 *   0   .  10^x Ans  =
 */
static const char *const grid_draft[4][5] = {
	{ "7",  "8",  "9",    "DEL", "AC" },
	{ "4",  "5",  "6",    "*",   "/"  },
	{ "1",  "2",  "3",    "+",   "-"  },
	{ "0",  ".",  "10^x", "Ans", "="  },
};

static const char *const grid_prog[5][5] = {
	{ "A",  "B",  "C",   "DEL", "AC"  },
	{ "D",  "E",  "F",   "AND", "OR"  },
	{ "7",  "8",  "9",   "XOR", "NOT" },
	{ "4",  "5",  "6",   "SHL", "SHR" },
	{ "1",  "2",  "3",   "0",   "="   },
};

#define CA_KEY_X  8
#define CA_KEY_Y  28

static void ca_grid_dims(int *rows, int *cols, int *bw, int *bh, int *gx, int *gy)
{
	if (ca_mode == CA_MODE_PROG) {
		*rows = 5; *cols = 5;
		*bw = 36; *bh = 33; *gx = 5; *gy = 4;
	} else {
		*rows = 4; *cols = 5;
		*bw = 36; *bh = 41; *gx = 5; *gy = 6;
	}
}

static const char *ca_grid_label(int r, int c)
{
	if (ca_mode == CA_MODE_PROG)
		return grid_prog[r][c];
	return grid_draft[r][c];
}

static int ca_prog_digit_enabled(const char *lbl)
{
	if (!lbl || lbl[1] != '\0') return 1;
	if (lbl[0] >= '0' && lbl[0] <= '9') return (lbl[0] - '0') < prog_base;
	if (lbl[0] >= 'A' && lbl[0] <= 'F') return (10 + lbl[0] - 'A') < prog_base;
	return 1;
}

static void ca_button_action(const char *lbl)
{
	if (!lbl || !lbl[0]) return;
	if (ca_mode == CA_MODE_PROG) {
		if (!ca_prog_digit_enabled(lbl)) return;
		if (musr_strcmp(lbl, "DEL") == 0) { prog_val /= (uint32_t)prog_base; return; }
		if (musr_strcmp(lbl, "AC") == 0)  { prog_val = 0; prog_acc = 0; prog_op = 0; prog_new_entry = 1; return; }
		if (musr_strcmp(lbl, "AND") == 0) { prog_set_op(1); return; }
		if (musr_strcmp(lbl, "OR") == 0)  { prog_set_op(2); return; }
		if (musr_strcmp(lbl, "XOR") == 0) { prog_set_op(3); return; }
		if (musr_strcmp(lbl, "SHL") == 0) { prog_set_op(4); return; }
		if (musr_strcmp(lbl, "SHR") == 0) { prog_set_op(5); return; }
		if (musr_strcmp(lbl, "NOT") == 0) { prog_val = ~prog_val; prog_new_entry = 1; return; }
		ca_key((unsigned char)lbl[0]);
		return;
	}
	if (musr_strcmp(lbl, "DEL") == 0) { ca_key(0x7F); return; }
	if (musr_strcmp(lbl, "AC") == 0)  { ca_key('C'); return; }
	if (musr_strcmp(lbl, "10^x") == 0) {
		if (fresh_sample) { expr[0] = '\0'; expr_len = 0; fresh_sample = 0; }
		ca_expr_append("*10^");
		return;
	}
	if (musr_strcmp(lbl, "Ans") == 0) {
		if (fresh_sample) { expr[0] = '\0'; expr_len = 0; fresh_sample = 0; }
		ca_expr_append(ans_str);
		ca_live_eval();
		return;
	}
	ca_key((unsigned char)lbl[0]);
}

static void ca_grid_hit(int32_t px, int32_t py, int *r, int *c)
{
	int rows, cols, bw, bh, gx, gy;
	ca_grid_dims(&rows, &cols, &bw, &bh, &gx, &gy);
	int rr = -1, cc = -1;
	if (px >= CA_KEY_X && py >= CA_KEY_Y) {
		cc = (px - CA_KEY_X) / (bw + gx);
		rr = (py - CA_KEY_Y) / (bh + gy);
		if (cc < 0 || cc >= cols || rr < 0 || rr >= rows) {
			rr = -1; cc = -1;
		} else {
			int x0 = CA_KEY_X + cc * (bw + gx);
			int y0 = CA_KEY_Y + rr * (bh + gy);
			if (px >= x0 + bw || py >= y0 + bh) { rr = -1; cc = -1; }
		}
	}
	if (r) *r = rr;
	if (c) *c = cc;
}

static int ca_mouse(int32_t *x, int32_t *y, uint32_t *buttons)
{
	static uint32_t seen;
	volatile struct ca_mouse_ev *m =
		(volatile struct ca_mouse_ev *)CA_MOUSE_ADDR;
	if (m->seq == seen) return 0;
	seen = m->seq;
	if (x) *x = m->x;
	if (y) *y = m->y;
	if (buttons) *buttons = m->buttons;
	return 1;
}

/* ══════════════ Natural Expression + Stacked Fraction Renderer ══════════════ */
/* Renders expressions like "0+0+650/2" with inline stacked fractions (num over
 * horizontal vinculum bar over den) matching manuscript B2A8B114...jpg. */
static void ca_draw_natural_expr(int x0, int mid_y, int max_x, const char *s)
{
	int x = x0;
	int i = 0;
	int len = ca_strlen(s);

	while (i < len && x < max_x - 8) {
		/* Check if we are at a numeric numerator followed by '/' and numeric denom */
		if (s[i] >= '0' && s[i] <= '9') {
			int ns = i;
			while (i < len && ((s[i] >= '0' && s[i] <= '9') || s[i] == '.'))
				i++;
			int ne = i;
			if (i < len && s[i] == '/' && i + 1 < len
			    && s[i + 1] >= '0' && s[i + 1] <= '9') {
				i++; /* skip '/' */
				int ds = i;
				while (i < len && ((s[i] >= '0' && s[i] <= '9') || s[i] == '.'))
					i++;
				int de = i;
				int nlen = ne - ns;
				int dlen = de - ds;
				int nw = nlen * 6;
				int dw = dlen * 6;
				int fw = (nw > dw ? nw : dw) + 6;
				if (x + fw > max_x)
					break;
				/* Draw numerator centered above vinculum */
				for (int k = 0; k < nlen; k++)
					ca_str_bold(x + (fw - nw) / 2 + k * 6, mid_y - 12,
					            (char[2]){ s[ns + k], 0 }, CA_COL_TEXT);
				/* Horizontal vinculum bar */
				ca_rect(x, mid_y, fw, 2, CA_COL_TEXT);
				/* Draw denominator centered below vinculum */
				for (int k = 0; k < dlen; k++)
					ca_str_bold(x + (fw - dw) / 2 + k * 6, mid_y + 5,
					            (char[2]){ s[ds + k], 0 }, CA_COL_TEXT);
				x += fw + 4;
				continue;
			}
			/* Plain number token */
			for (int k = ns; k < ne && x < max_x - 8; k++) {
				ca_char2(x, mid_y - 6, s[k], CA_COL_TEXT);
				x += 12;
			}
			continue;
		}
		/* Operator or function letter */
		char ch = s[i++];
		if (ch == '+' || ch == '-' || ch == '*' || ch == '/') {
			if (x + 14 > max_x) break;
			ca_char2(x + 2, mid_y - 6, ch, UA_LABEL2);
			x += 14;
		} else {
			if (x + 7 > max_x) break;
			ca_str_bold(x, mid_y - 3, (char[2]){ ch, 0 }, CA_COL_TEXT);
			x += 7;
		}
	}
}

/* ══════════════ Main Render ══════════════ */
#define CA_DISP_X  216
#define CA_DISP_Y  28
#define CA_DISP_W  192
#define CA_DISP_H  184

static const char *const mode_short[CA_NUM_MODES] = {
	"Std", "Sci", "Func", "Frac", "Prog"
};
static const char *const mode_full[CA_NUM_MODES] = {
	"Standard", "Scientific", "Function f(x)", "Fraction", "Prog 2/8/10/16"
};

static const char *const sci_chips[2][4] = {
	{ "sin", "cos", "tan", "sqrt" },
	{ "ln",  "pi",  "^",   "("    },
};
static const char *const func_chips[4] = {
	"x^2", "2*x+1", "x-1", "x+1"
};

static void ca_render(struct copland_shm *shm, int slot)
{
	ca_rect(0, 0, CA_W, CA_H, CA_COL_BODY);

	/* Titlebar: OS X 10.9 Mavericks Aqua + glossy 3D traffic lights */
	int dark = (int)ua_theme_id();
	ua_aqua_titlebar(ca_buf, CA_W, CA_H, 0, 0, CA_W, CA_TITLE_H);
	for (int i = 0; i < 3; i++)
		ua_traffic_light(ca_buf, CA_W, CA_H, UA_TRAFFIC_X0 + i * UA_TRAFFIC_GAP,
		                 UA_TRAFFIC_Y, UA_TRAFFIC_R, i);
	if (!dark)
		ca_str((CA_W - 60) / 2, (CA_TITLE_H - 7) / 2 + 1, "Calculator", 0x00FFFFFFu);
	ca_str_bold((CA_W - 60) / 2, (CA_TITLE_H - 7) / 2, "Calculator",
	            dark ? UA_LABEL : 0x003E4044u);

	/* ── LEFT PANE: Keypad Grid ── */
	int rows, cols, bw, bh, gx, gy;
	ca_grid_dims(&rows, &cols, &bw, &bh, &gx, &gy);
	for (int r = 0; r < rows; r++) {
		for (int c = 0; c < cols; c++) {
			int x = CA_KEY_X + c * (bw + gx), y = CA_KEY_Y + r * (bh + gy);
			const char *lbl = ca_grid_label(r, c);
			int disabled = (ca_mode == CA_MODE_PROG) && !ca_prog_digit_enabled(lbl);
			int pressed = !disabled && (r == ca_press_r && c == ca_press_c);
			uint32_t top = dark ? 0x0040444Cu : 0x00FEFEFEu;
			uint32_t bot = dark ? 0x002E3138u : 0x00E2E4EAu;
			uint32_t rim = UA_SEP, fg = disabled ? UA_LABEL4 : UA_LABEL;
			int spec = dark ? 35 : 190;

			if (disabled) {
				top = bot = UA_FILL4; spec = 0;
			} else if (pressed) {
				top = UA_AQUA_TOP; bot = UA_BLUE_PRESSED; rim = 0x001E4A88u;
				fg = UA_LABEL_ON_BLUE; spec = 90;
			} else if (musr_strcmp(lbl, "=") == 0) {
				top = UA_AQUA_HI; bot = UA_AQUA_BOT; rim = 0x0024589Au;
				fg = UA_LABEL_ON_BLUE; spec = 130;
			} else if (musr_strcmp(lbl, "AC") == 0 || musr_strcmp(lbl, "DEL") == 0) {
				top = 0x00FFB340u; bot = 0x00D87600u; rim = 0x00B86000u;
				fg = UA_LABEL_ON_BLUE; spec = 130;
			} else if (musr_strcmp(lbl, "+") == 0 || musr_strcmp(lbl, "-") == 0 ||
			           musr_strcmp(lbl, "*") == 0 || musr_strcmp(lbl, "/") == 0 ||
			           musr_strcmp(lbl, "AND") == 0 || musr_strcmp(lbl, "OR") == 0 ||
			           musr_strcmp(lbl, "XOR") == 0 || musr_strcmp(lbl, "NOT") == 0 ||
			           musr_strcmp(lbl, "SHL") == 0 || musr_strcmp(lbl, "SHR") == 0) {
				top = dark ? 0x00343840u : 0x00ECEEF2u;
				bot = dark ? 0x00262930u : 0x00D2D5DCu;
				rim = UA_SEP_STRONG;
			}
			ua_fill_round_grad(ca_buf, CA_W, CA_H, x, y, bw, bh, UA_R_CONTROL,
			                   top, bot, rim, spec);
			if (!disabled && !pressed && r == ca_hover_r && c == ca_hover_c)
				ua_stroke_round(ca_buf, CA_W, CA_H, x, y, bw, bh, UA_R_CONTROL, UA_BLUE);
			ca_str(x + (bw - ca_strlen(lbl) * 6) / 2, y + (bh - 7) / 2, lbl, fg);
		}
	}

	/* ── RIGHT PANE: Display & Mode Area ── */
	ua_fill_round(ca_buf, CA_W, CA_H, CA_DISP_X, CA_DISP_Y, CA_DISP_W, CA_DISP_H, UA_R_CARD, CA_COL_DISP);
	ua_stroke_round(ca_buf, CA_W, CA_H, CA_DISP_X, CA_DISP_Y, CA_DISP_W, CA_DISP_H, UA_R_CARD, UA_SEP);

	/* Top bar inside display: [≡] mode switcher + mode label */
	ua_fill_round_grad(ca_buf, CA_W, CA_H, CA_DISP_X + 6, CA_DISP_Y + 6, 22, 18, 4,
	                   ca_menu_open ? UA_AQUA_HI : (dark ? 0x00383C44u : 0x00FEFEFEu),
	                   ca_menu_open ? UA_AQUA_BOT : (dark ? 0x002A2D34u : 0x00DCDFE6u),
	                   ca_menu_open ? 0x0024589Au : UA_SEP, 110);
	for (int b = 0; b < 3; b++)
		ca_rect(CA_DISP_X + 11, CA_DISP_Y + 10 + b * 4, 12, 2,
		        ca_menu_open ? UA_LABEL_ON_BLUE : UA_LABEL);
	ca_str_bold(CA_DISP_X + 34, CA_DISP_Y + 11, mode_short[ca_mode], UA_BLUE);
	if (ca_mode == CA_MODE_FUNC) {
		char xb[16];
		xb[0] = 'x'; xb[1] = '=';
		ca_fp_fmt(func_x_fp, xb + 2);
		ca_str(CA_DISP_X + CA_DISP_W - ca_strlen(xb) * 6 - 8,
		       CA_DISP_Y + 11, xb, UA_LABEL2);
	} else if (ca_mode == CA_MODE_PROG) {
		const char *bn = prog_base == 16 ? "HEX" : (prog_base == 10 ? "DEC" : (prog_base == 8 ? "OCT" : "BIN"));
		ca_str(CA_DISP_X + CA_DISP_W - 28, CA_DISP_Y + 11, bn, UA_LABEL2);
	} else {
		ca_str(CA_DISP_X + CA_DISP_W - 44, CA_DISP_Y + 11, "DEG", UA_LABEL3);
	}
	ua_hline(ca_buf, CA_W, CA_H, CA_DISP_X + 6, CA_DISP_Y + 28,
	         CA_DISP_W - 12, UA_SEP);

	if (ca_mode == CA_MODE_PROG) {
		/* Live 4-base conversion readout: HEX(16), DEC(10), OCT(8), BIN(2) */
		static const int bases[4] = { 16, 10, 8, 2 };
		static const char *const btags[4] = { "HEX", "DEC", "OCT", "BIN" };
		for (int i = 0; i < 4; i++) {
			int ry = CA_DISP_Y + 34 + i * 35;
			int active = (prog_base == bases[i]);
			ua_fill_round_grad(ca_buf, CA_W, CA_H, CA_DISP_X + 6, ry, CA_DISP_W - 12, 30, 5,
			                   active ? UA_BLUE_TINT : UA_WINDOW_BG,
			                   active ? UA_BLUE_TINT2 : UA_FILL4, active ? UA_BLUE : UA_SEP, active ? 90 : 0);
			if (active)
				ca_rect(CA_DISP_X + 6, ry + 3, 3, 24, UA_BLUE);
			ca_str_bold(CA_DISP_X + 14, ry + 4, btags[i],
			            active ? UA_BLUE : UA_LABEL2);
			char vb[36];
			if (bases[i] == 2) {
				int o = 0;
				for (int b = 15; b >= 0; b--) {
					vb[o++] = (prog_val & (1u << b)) ? '1' : '0';
					if (b > 0 && (b % 4) == 0) vb[o++] = ' ';
				}
				vb[o] = '\0';
			} else if (bases[i] == 16) {
				vb[0] = '0'; vb[1] = 'x';
				ca_u32_base(prog_val, 16, vb + 2);
			} else {
				ca_u32_base(prog_val, bases[i], vb);
			}
			ca_str_clip(CA_DISP_X + 14, ry + 17, vb, 28,
			            active ? CA_COL_TEXT : UA_LABEL2);
		}
	} else {
		int expr_mid_y = CA_DISP_Y + 76;

		/* Optional quick chips for Scientific or Function mode */
		if (ca_mode == CA_MODE_SCI) {
			for (int r = 0; r < 2; r++) {
				for (int c = 0; c < 4; c++) {
					int cx = CA_DISP_X + 6 + c * 46, cy = CA_DISP_Y + 33 + r * 21;
					ua_fill_round_grad(ca_buf, CA_W, CA_H, cx, cy, 42, 18, 4,
					                   dark ? 0x00383C44u : 0x00FEFEFEu,
					                   dark ? 0x002A2D34u : 0x00DFE2E8u, UA_SEP, dark ? 30 : 180);
					ca_str(cx + (42 - ca_strlen(sci_chips[r][c]) * 6) / 2, cy + 5, sci_chips[r][c], UA_LABEL);
				}
			}
			expr_mid_y = CA_DISP_Y + 102;
		} else if (ca_mode == CA_MODE_FUNC) {
			for (int c = 0; c < 4; c++) {
				int cx = CA_DISP_X + 6 + c * 46, cy = CA_DISP_Y + 34;
				ua_fill_round_grad(ca_buf, CA_W, CA_H, cx, cy, 42, 18, 4,
				                   dark ? 0x00383C44u : 0x00FEFEFEu,
				                   dark ? 0x002A2D34u : 0x00DFE2E8u, UA_SEP, dark ? 30 : 180);
				ca_str(cx + (42 - ca_strlen(func_chips[c]) * 6) / 2, cy + 5, func_chips[c], UA_LABEL);
			}
			ca_str(CA_DISP_X + 8, CA_DISP_Y + 58, "f(x) =", UA_LABEL2);
			expr_mid_y = CA_DISP_Y + 96;
		}

		/* Natural expression with inline stacked fraction bar */
		if (expr_len > 0)
			ca_draw_natural_expr(CA_DISP_X + 10, expr_mid_y,
			                     CA_DISP_X + CA_DISP_W - 8, expr);
		else
			ca_str2(CA_DISP_X + 12, expr_mid_y - 6, "0", UA_LABEL3);

		/* Result line ("= 325") right-aligned near bottom of display */
		{
			char rb[36];
			rb[0] = '='; rb[1] = ' ';
			musr_strncpy(rb + 2, result_str, sizeof(rb) - 3);
			int rlen = ca_strlen(rb);
			if (rlen <= 14) {
				ca_str2(CA_DISP_X + CA_DISP_W - 10 - rlen * 12,
				        CA_DISP_Y + CA_DISP_H - 36,
				        rb, error_flag ? UA_RED : UA_BLUE);
			} else {
				ca_str_bold(CA_DISP_X + CA_DISP_W - 10 - rlen * 6,
				            CA_DISP_Y + CA_DISP_H - 30,
				            rb, error_flag ? UA_RED : UA_BLUE);
			}
		}

		/* Subtle Ans footer */
		{
			char ab[28];
			ab[0] = 'A'; ab[1] = 'n'; ab[2] = 's'; ab[3] = ':'; ab[4] = ' ';
			musr_strncpy(ab + 5, ans_str, sizeof(ab) - 6);
			ca_str_clip(CA_DISP_X + 8, CA_DISP_Y + CA_DISP_H - 12, ab, 28, UA_LABEL3);
		}
	}

	/* Floating mode menu dropdown when [≡] is clicked */
	if (ca_menu_open) {
		int mx = CA_DISP_X + 6;
		int my = CA_DISP_Y + 28;
		int mw = 136;
		int mh = CA_NUM_MODES * 22 + 8;
		ua_fill_round_a(ca_buf, CA_W, CA_H, mx + 2, my + 2, mw, mh,
		                UA_R_MENU, 0x00000000u, 70);
		ua_fill_round(ca_buf, CA_W, CA_H, mx, my, mw, mh,
		              UA_R_MENU, UA_MAT_MENU);
		ua_stroke_round(ca_buf, CA_W, CA_H, mx, my, mw, mh,
		                UA_R_MENU, UA_SEP_STRONG);
		for (int m = 0; m < CA_NUM_MODES; m++) {
			int iy = my + 4 + m * 22;
			if (m == ca_mode) {
				ua_fill_round_grad(ca_buf, CA_W, CA_H, mx + 4, iy, mw - 8, 20, 4,
				                   UA_AQUA_TOP, UA_AQUA_BOT, 0x00245AA0u, 110);
				sf_draw(ca_buf, CA_W, CA_H, mx + mw - 18, iy + 3,
				        SF_CHECKMARK, UA_LABEL_ON_BLUE);
			}
			ca_str(mx + 10, iy + 6, mode_full[m],
			       m == ca_mode ? UA_LABEL_ON_BLUE : UA_LABEL);
		}
	}

	/* Publish damage */
	shm->surfaces[slot].buffer_ptr = (uint32_t)(uintptr_t)ca_buf;
	shm->surfaces[slot].dmg_x = shm->surfaces[slot].x;
	shm->surfaces[slot].dmg_y = shm->surfaces[slot].y;
	shm->surfaces[slot].dmg_w = shm->surfaces[slot].w;
	shm->surfaces[slot].dmg_h = shm->surfaces[slot].h;
	shm->dirty = 1;
}

/* ══════════════ Main ══════════════ */
void _start(void)
{
	ca_buf = m4k_surface_pixels(CA_W, CA_H);
	ser_puts("[CALC] calculator starting\n");

	struct copland_shm *shm = copland_shm_get();
	if (!shm || shm->magic != COPLAND_SHM_MAGIC) {
		ser_puts("[CALC] copland not ready\n");
		m4k_exit(1);
	}

	ca_mb->magic = CA_MAILBOX_MAGIC;
	ca_mb->write_idx = 0;
	ca_mb->read_idx = 0;

	if (copland_cmd_push(shm, COPLAND_CMD_CREATE_SURFACE,
	                     180, 120, CA_W, CA_H, (int32_t)CA_COL_TITLE,
	                     COPLAND_SURF_VISIBLE) != 0) {
		ser_puts("[CALC] cmd ring full\n");
		m4k_exit(1);
	}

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
	shm->surfaces[my_slot].radius = UA_R_WINDOW;
	shm->surfaces[my_slot].shadow = 6;
	ser_puts("[CALC] surface ready\n");

	int need_render = 1;
	uint32_t last_theme = shm_ui_theme();
	uint32_t prev_btns = 0;

	for (;;) {
		if (!copland_client_alive(shm, &my_slot, (uint32_t)(uintptr_t)ca_buf))
			m4k_exit(0);

		if (shm_ui_theme() != last_theme) {
			last_theme = shm_ui_theme();
			need_render = 1;
		}

		while (ca_mb->read_idx != ca_mb->write_idx) {
			unsigned char ch = ca_mb->buf[ca_mb->read_idx];
			ca_mb->read_idx = (ca_mb->read_idx + 1) % CA_MAILBOX_SIZE;
			ca_key(ch);
			need_render = 1;
		}

		/* Pointer events */
		{
			int32_t mx = 0, my = 0;
			uint32_t btns = 0;
			if (ca_mouse(&mx, &my, &btns)) {
				int hr = -1, hc = -1;
				ca_grid_hit(mx, my, &hr, &hc);
				if (hr != ca_hover_r || hc != ca_hover_c) {
					ca_hover_r = hr;
					ca_hover_c = hc;
					need_render = 1;
				}
				if ((btns & 1u) && !(prev_btns & 1u)) {
					/* Open mode dropdown intercepts first */
					if (ca_menu_open) {
						int dx = CA_DISP_X + 6;
						int dy = CA_DISP_Y + 28;
						if (mx >= dx && mx < dx + 136
						    && my >= dy + 4 && my < dy + 4 + CA_NUM_MODES * 22) {
							int m = (my - (dy + 4)) / 22;
							if (m >= 0 && m < CA_NUM_MODES) {
								ca_mode = m;
								if (ca_mode == CA_MODE_FUNC) {
									musr_strncpy(expr, "x^2+2*x+1", CA_EXPR_MAX - 1);
									expr_len = ca_strlen(expr);
									fresh_sample = 0;
									ca_live_eval();
								} else if (ca_mode == CA_MODE_FRAC) {
									musr_strncpy(expr, "0+0+650/2", CA_EXPR_MAX - 1);
									expr_len = ca_strlen(expr);
									fresh_sample = 1;
									ca_live_eval();
								}
							}
						}
						ca_menu_open = 0;
						need_render = 1;
					} else if (mx >= CA_DISP_X + 6 && mx < CA_DISP_X + 80
					           && my >= CA_DISP_Y + 4 && my < CA_DISP_Y + 26) {
						/* Hamburger [≡] or mode label opens dropdown */
						ca_menu_open = 1;
						need_render = 1;
					} else if (ca_mode == CA_MODE_PROG
					           && mx >= CA_DISP_X + 6 && mx < CA_DISP_X + CA_DISP_W - 6
					           && my >= CA_DISP_Y + 34 && my < CA_DISP_Y + 174) {
						static const int bases[4] = { 16, 10, 8, 2 };
						int row = (my - (CA_DISP_Y + 34)) / 35;
						if (row >= 0 && row < 4) {
							prog_base = bases[row];
							need_render = 1;
						}
					} else if (ca_mode == CA_MODE_SCI
					           && mx >= CA_DISP_X + 6 && mx < CA_DISP_X + CA_DISP_W - 6
					           && my >= CA_DISP_Y + 33 && my < CA_DISP_Y + 74) {
						int r = (my - (CA_DISP_Y + 33)) / 21;
						int c = (mx - (CA_DISP_X + 6)) / 46;
						if (r >= 0 && r < 2 && c >= 0 && c < 4) {
							const char *sc = sci_chips[r][c];
							if (fresh_sample && sc[0] != '^') {
								expr[0] = '\0'; expr_len = 0; fresh_sample = 0;
							}
							if (musr_strcmp(sc, "sin") == 0) ca_expr_append("sin(");
							else if (musr_strcmp(sc, "cos") == 0) ca_expr_append("cos(");
							else if (musr_strcmp(sc, "tan") == 0) ca_expr_append("tan(");
							else if (musr_strcmp(sc, "sqrt") == 0) ca_expr_append("sqrt(");
							else if (musr_strcmp(sc, "ln") == 0) ca_expr_append("ln(");
							else if (musr_strcmp(sc, "pi") == 0) { ca_expr_append("pi"); ca_live_eval(); }
							else if (musr_strcmp(sc, "^") == 0) ca_expr_append("^");
							else if (musr_strcmp(sc, "(") == 0) ca_expr_append(")");
							need_render = 1;
						}
					} else if (ca_mode == CA_MODE_FUNC
					           && mx >= CA_DISP_X + 6 && mx < CA_DISP_X + CA_DISP_W - 6
					           && my >= CA_DISP_Y + 34 && my < CA_DISP_Y + 54) {
						int c = (mx - (CA_DISP_X + 6)) / 46;
						if (c == 0) {
							musr_strncpy(expr, "x^2", CA_EXPR_MAX - 1);
							expr_len = ca_strlen(expr); fresh_sample = 0;
						} else if (c == 1) {
							musr_strncpy(expr, "2*x+1", CA_EXPR_MAX - 1);
							expr_len = ca_strlen(expr); fresh_sample = 0;
						} else if (c == 2) {
							func_x_fp -= CA_FP;
						} else if (c == 3) {
							func_x_fp += CA_FP;
						}
						ca_live_eval();
						need_render = 1;
					} else if (hr >= 0 && hc >= 0) {
						ca_press_r = hr;
						ca_press_c = hc;
						ca_button_action(ca_grid_label(hr, hc));
						need_render = 1;
					}
				} else if (!(btns & 1u) && ca_press_r >= 0) {
					ca_press_r = -1;
					ca_press_c = -1;
					need_render = 1;
				}
				prev_btns = btns;
			}
		}

		if (need_render) {
			ca_render(shm, my_slot);
			need_render = 0;
		}
		m4k_sleep(6);
	}
}
