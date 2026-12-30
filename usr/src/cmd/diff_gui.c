/*
 * ==== DIFF — Side-by-Side File Diff Viewer ====
 * M4KK1 4P1 - usr/src/cmd/diff_gui.c
 * Description: Week 2 Dev Suite Diff GUI (draft 1.jpg).
 *              Side-by-side line-level diff viewer with synchronized mouse
 *              wheel scrolling (ga_mouse_ex), color-coded ADD/DEL/CHG/SAME
 *              rows, quick system file-pair presets, and optional
 *              /tmp/.m4_diff_pair handoff ("left\nright").
 *              Uses Week 2 monochrome 3-dot chrome (no macOS traffic lights).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"

int out_fd = 1;
char cwd[256] = "/";

#define DF_W          524
#define DF_H          360
#define DF_MB_ADDR    0x0405D000u
#define DF_MB_MAGIC   0x44494631u   /* "DIF1" */

#define DF_MAX_LINES  64
#define DF_LINE_MAX   52
#define DF_VIS_ROWS   17
#define DF_ROW_H      14

#define DF_ST_SAME    0
#define DF_ST_CHG     1
#define DF_ST_DEL     2
#define DF_ST_ADD     3

static struct ga_app app = {
	.w = DF_W, .h = DF_H,
	.mb_addr = DF_MB_ADDR, .mb_magic = DF_MB_MAGIC,
	.title = "Diff",
};

static char left_path[64] = "/etc/m4kk1.conf";
static char right_path[64] = "/etc/installed.cfg";
static char left_lines[DF_MAX_LINES][DF_LINE_MAX];
static char right_lines[DF_MAX_LINES][DF_LINE_MAX];
static int left_cnt, right_cnt;

struct df_row {
	int lno;        /* 1-based, 0 if empty */
	int rno;        /* 1-based, 0 if empty */
	int st;         /* DF_ST_* */
};

static struct df_row rows[DF_MAX_LINES * 2];
static int row_cnt;
static int scroll_off;
static int stat_add, stat_del, stat_chg;
static int preset_idx;
static char status_msg[64] = "Side-by-side diff ready (wheel or j/k to scroll)";
static char io_buf[2048];

static void df_copy(char *dst, const char *src, int cap)
{
	int i = 0;
	if (!dst || cap <= 0)
		return;
	while (src && src[i] && i < cap - 1) {
		dst[i] = src[i];
		i++;
	}
	dst[i] = '\0';
}

static void df_append(char *dst, const char *src, int cap)
{
	int i = ga_strlen(dst);
	int j = 0;
	while (src && src[j] && i < cap - 1)
		dst[i++] = src[j++];
	dst[i] = '\0';
}

static int df_load_lines(const char *path, char out[DF_MAX_LINES][DF_LINE_MAX])
{
	int fd = musr_sc_open(path, O_RDONLY);
	if (fd < 0)
		return 0;
	int n = musr_sc_read(fd, io_buf, (int)sizeof(io_buf) - 1);
	musr_sc_close(fd);
	if (n <= 0)
		return 0;
	io_buf[n] = '\0';

	int cnt = 0;
	int pos = 0;
	while (pos < n && cnt < DF_MAX_LINES) {
		int li = 0;
		while (pos < n && io_buf[pos] != '\n' && io_buf[pos] != '\r') {
			if (li < DF_LINE_MAX - 1) {
				char c = io_buf[pos];
				out[cnt][li++] = (c >= 32 && c < 127) ? c : ' ';
			}
			pos++;
		}
		out[cnt][li] = '\0';
		while (pos < n && (io_buf[pos] == '\n' || io_buf[pos] == '\r'))
			pos++;
		cnt++;
	}
	return cnt;
}

static void df_compute(void)
{
	left_cnt = df_load_lines(left_path, left_lines);
	right_cnt = df_load_lines(right_path, right_lines);

	if (left_cnt == 0 && right_cnt == 0) {
		/* Explicitly report missing inputs instead of silently fabricating sample diffs (R3-11) */
		df_copy(left_lines[0], "(left file unreadable or empty)", DF_LINE_MAX);
		left_cnt = 1;
		df_copy(right_lines[0], "(right file unreadable or empty)", DF_LINE_MAX);
		right_cnt = 1;
	}

	row_cnt = 0;
	stat_add = stat_del = stat_chg = 0;
	int i = 0, j = 0;
	while ((i < left_cnt || j < right_cnt) && row_cnt < DF_MAX_LINES * 2) {
		if (i < left_cnt && j < right_cnt) {
			if (musr_strcmp(left_lines[i], right_lines[j]) == 0) {
				rows[row_cnt].lno = i + 1;
				rows[row_cnt].rno = j + 1;
				rows[row_cnt].st = DF_ST_SAME;
				row_cnt++;
				i++;
				j++;
			} else if (i + 1 < left_cnt &&
				   musr_strcmp(left_lines[i + 1], right_lines[j]) == 0) {
				rows[row_cnt].lno = i + 1;
				rows[row_cnt].rno = 0;
				rows[row_cnt].st = DF_ST_DEL;
				row_cnt++;
				stat_del++;
				i++;
			} else if (j + 1 < right_cnt &&
				   musr_strcmp(left_lines[i], right_lines[j + 1]) == 0) {
				rows[row_cnt].lno = 0;
				rows[row_cnt].rno = j + 1;
				rows[row_cnt].st = DF_ST_ADD;
				row_cnt++;
				stat_add++;
				j++;
			} else {
				rows[row_cnt].lno = i + 1;
				rows[row_cnt].rno = j + 1;
				rows[row_cnt].st = DF_ST_CHG;
				row_cnt++;
				stat_chg++;
				i++;
				j++;
			}
		} else if (i < left_cnt) {
			rows[row_cnt].lno = i + 1;
			rows[row_cnt].rno = 0;
			rows[row_cnt].st = DF_ST_DEL;
			row_cnt++;
			stat_del++;
			i++;
		} else {
			rows[row_cnt].lno = 0;
			rows[row_cnt].rno = j + 1;
			rows[row_cnt].st = DF_ST_ADD;
			row_cnt++;
			stat_add++;
			j++;
		}
	}
	scroll_off = 0;

	char msg[64], num[12];
	msg[0] = '\0';
	df_append(msg, "Diff: +", (int)sizeof(msg));
	ga_itoa(stat_add, num); df_append(msg, num, (int)sizeof(msg));
	df_append(msg, " added, -", (int)sizeof(msg));
	ga_itoa(stat_del, num); df_append(msg, num, (int)sizeof(msg));
	df_append(msg, " deleted, ~", (int)sizeof(msg));
	ga_itoa(stat_chg, num); df_append(msg, num, (int)sizeof(msg));
	df_append(msg, " modified", (int)sizeof(msg));
	df_copy(status_msg, msg, (int)sizeof(status_msg));
}

static void df_select_preset(int idx)
{
	preset_idx = idx % 3;
	if (preset_idx == 0) {
		df_copy(left_path, "/etc/m4kk1.conf", (int)sizeof(left_path));
		df_copy(right_path, "/etc/installed.cfg", (int)sizeof(right_path));
	} else if (preset_idx == 1) {
		df_copy(left_path, "/etc/passwd.db", (int)sizeof(left_path));
		df_copy(right_path, "/export/cfg/passwd.db", (int)sizeof(right_path));
	} else {
		df_copy(left_path, "/etc/todo.db", (int)sizeof(left_path));
		df_copy(right_path, "/etc/pkgmgr.db", (int)sizeof(right_path));
	}
	df_compute();
}

static void df_poll_handoff(void)
{
	int fd = musr_sc_open("/tmp/.m4_diff_pair", O_RDONLY);
	if (fd < 0)
		return;
	char b[140];
	int n = musr_sc_read(fd, b, (int)sizeof(b) - 1);
	musr_sc_close(fd);
	musr_sc_unlink("/tmp/.m4_diff_pair");
	if (n <= 0)
		return;
	b[n] = '\0';
	int sep = -1;
	for (int i = 0; i < n; i++) {
		if (b[i] == '\n' || b[i] == '|') {
			sep = i;
			break;
		}
	}
	if (sep > 0 && sep + 1 < n) {
		b[sep] = '\0';
		char *r = b + sep + 1;
		int rl = ga_strlen(r);
		while (rl > 0 && (r[rl - 1] == '\n' || r[rl - 1] == '\r'))
			r[--rl] = '\0';
		df_copy(left_path, b, (int)sizeof(left_path));
		df_copy(right_path, r, (int)sizeof(right_path));
	}
}

/* Monochrome 3-dot Week 2 window chrome (zero macOS traffic lights) */
static void df_chrome(const char *title)
{
	int st = ga_stride(&app);
	int cy = GA_TITLE_H / 2;
	ga_rect(&app, 0, 0, app.w, GA_TITLE_H, UA_WINDOW_TITLE);
	ga_rect(&app, 0, GA_TITLE_H - 1, app.w, 1, UA_SEP);
	ua_disc(app.buf, st, app.h, UA_TRAFFIC_X0, cy, UA_TRAFFIC_R,
		UA_WINDOW_TITLE, UA_LABEL2);
	ua_disc(app.buf, st, app.h, UA_TRAFFIC_X0 + UA_TRAFFIC_GAP, cy,
		UA_TRAFFIC_R, UA_WINDOW_TITLE, UA_LABEL2);
	ua_disc(app.buf, st, app.h, UA_TRAFFIC_X0 + UA_TRAFFIC_GAP * 2, cy,
		UA_TRAFFIC_R, UA_WINDOW_TITLE, UA_LABEL2);
	int tw = ga_strlen(title) * 6;
	ga_str(&app, (app.w - tw) / 2, cy - 3, title, UA_LABEL2);
}

static void render(void)
{
	int st = ga_stride(&app);
	ga_rect(&app, 0, 0, app.w, app.h, UA_WINDOW_BG);
	df_chrome("Diff - Side-by-Side Compare");

	/* Top toolbar */
	int ty = GA_TITLE_H + 5;
	ga_button_state(&app, 8, ty, 78, 20, "Conf Diff",
			preset_idx == 0 ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	ga_button_state(&app, 90, ty, 78, 20, "Passwd",
			preset_idx == 1 ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	ga_button_state(&app, 172, ty, 78, 20, "Todo/Pkg",
			preset_idx == 2 ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	ga_button_state(&app, 258, ty, 56, 20, "Swap", GA_BTN_NORMAL, 0);
	ga_button_state(&app, 318, ty, 64, 20, "Reload", GA_BTN_NORMAL, 0);

	/* Summary pill on right */
	char sum[32], num[8];
	sum[0] = '\0';
	df_append(sum, "+", 32); ga_itoa(stat_add, num); df_append(sum, num, 32);
	df_append(sum, " -", 32); ga_itoa(stat_del, num); df_append(sum, num, 32);
	df_append(sum, " ~", 32); ga_itoa(stat_chg, num); df_append(sum, num, 32);
	ga_str_bold(&app, app.w - ga_strlen(sum) * 6 - 10, ty + 6, sum, UA_BLUE);

	/* Dual pane headers */
	int hy = ty + 25;
	int half = (app.w - 20) / 2;
	int lx0 = 8;
	int rx0 = lx0 + half + 4;
	ga_rect(&app, lx0, hy, half, 18, UA_SIDEBAR);
	ga_rect(&app, rx0, hy, half, 18, UA_SIDEBAR);
	ua_hline(app.buf, st, app.h, lx0, hy + 18, app.w - 16, UA_SEP);
	ga_str_clip(&app, lx0 + 6, hy + 5, left_path, (half - 12) / 6, UA_LABEL);
	ga_str_clip(&app, rx0 + 6, hy + 5, right_path, (half - 12) / 6, UA_LABEL);

	/* Side-by-side diff rows */
	int by = hy + 19;
	int bh = DF_VIS_ROWS * DF_ROW_H + 4;
	ua_fill_round(app.buf, st, app.h, lx0, by, half, bh, 4, UA_WELL);
	ua_fill_round(app.buf, st, app.h, rx0, by, half, bh, 4, UA_WELL);
	ua_stroke_round(app.buf, st, app.h, lx0, by, half, bh, 4, UA_SEP);
	ua_stroke_round(app.buf, st, app.h, rx0, by, half, bh, 4, UA_SEP);

	int max_cols = (half - 34) / 6;
	int dark = (shm_ui_theme() != 0);
	uint32_t bg_add = dark ? 0x00163822u : 0x00DDF7E4u;
	uint32_t bg_del = dark ? 0x003D1A1Cu : 0x00FDE2E2u;
	uint32_t bg_chg = dark ? 0x00383016u : 0x00FFF3CDu;

	for (int r = 0; r < DF_VIS_ROWS; r++) {
		int idx = scroll_off + r;
		if (idx >= row_cnt)
			break;
		int ry = by + 2 + r * DF_ROW_H;
		struct df_row *dr = &rows[idx];
		uint32_t lbg = UA_WELL, rbg = UA_WELL;
		char lmk = ' ', rmk = ' ';
		if (dr->st == DF_ST_DEL) { lbg = bg_del; lmk = '-'; }
		else if (dr->st == DF_ST_ADD) { rbg = bg_add; rmk = '+'; }
		else if (dr->st == DF_ST_CHG) {
			lbg = bg_chg; rbg = bg_chg;
			lmk = '~'; rmk = '~';
		}

		if (lbg != UA_WELL)
			ga_rect(&app, lx0 + 1, ry, half - 2, DF_ROW_H - 1, lbg);
		if (rbg != UA_WELL)
			ga_rect(&app, rx0 + 1, ry, half - 2, DF_ROW_H - 1, rbg);

		if (dr->lno > 0) {
			char ln[8];
			ga_itoa(dr->lno, ln);
			ga_str(&app, lx0 + 4, ry + 3, ln, UA_LABEL3);
			ga_char(&app, lx0 + 20, ry + 3, lmk,
				dr->st == DF_ST_DEL ? UA_RED : UA_ORANGE);
			ga_str_clip(&app, lx0 + 28, ry + 3,
				    left_lines[dr->lno - 1], max_cols, UA_LABEL);
		}
		if (dr->rno > 0) {
			char rn[8];
			ga_itoa(dr->rno, rn);
			ga_str(&app, rx0 + 4, ry + 3, rn, UA_LABEL3);
			ga_char(&app, rx0 + 20, ry + 3, rmk,
				dr->st == DF_ST_ADD ? UA_GREEN : UA_ORANGE);
			ga_str_clip(&app, rx0 + 28, ry + 3,
				    right_lines[dr->rno - 1], max_cols, UA_LABEL);
		}
	}

	/* Status footer */
	int fy = app.h - 20;
	ga_rect(&app, 0, fy, app.w, 20, UA_STATUS_BAR);
	ua_hline(app.buf, st, app.h, 0, fy, app.w, UA_SEP);
	ga_str_clip(&app, 10, fy + 6, status_msg, (app.w - 20) / 6, UA_LABEL2);
}

static void handle_click(int lx, int ly)
{
	int ty = GA_TITLE_H + 5;
	if (ga_in(lx, ly, 8, ty, 78, 20)) {
		df_select_preset(0);
	} else if (ga_in(lx, ly, 90, ty, 78, 20)) {
		df_select_preset(1);
	} else if (ga_in(lx, ly, 172, ty, 78, 20)) {
		df_select_preset(2);
	} else if (ga_in(lx, ly, 258, ty, 56, 20)) {
		char tmp[64];
		df_copy(tmp, left_path, (int)sizeof(tmp));
		df_copy(left_path, right_path, (int)sizeof(left_path));
		df_copy(right_path, tmp, (int)sizeof(right_path));
		df_compute();
	} else if (ga_in(lx, ly, 318, ty, 64, 20)) {
		df_compute();
	}
}

void _start(void)
{
	ser_puts("[DIFF_GUI] starting\n");
	app.stride = DF_W;
	app.buf = ga_surface_pixels(DF_W, DF_H);
	df_poll_handoff();
	df_compute();
	render();
	if (ga_init(&app) != 0) {
		ser_puts("[DIFF_GUI] copland not ready\n");
		m4k_exit(1);
	}
	render();
	ga_flip(&app);
	m4k_yield();
	ser_puts("[DIFF_GUI] surface ready\n");

	uint32_t prev_btn = 0;

	for (;;) {
		if (ga_dead(&app))
			break;
		int dirty = 0;
		if (ga_theme_changed(&app))
			dirty = 1;

		int32_t mx = 0, my = 0;
		uint32_t mbtn = 0;
		int wdz = 0;
		if (ga_mouse_ex(&app, &mx, &my, &mbtn, &wdz)) {
			if ((mbtn & 1u) && !(prev_btn & 1u)) {
				handle_click((int)mx, (int)my);
				dirty = 1;
			}
			prev_btn = mbtn;
			if (wdz != 0) {
				int max_sc = row_cnt > DF_VIS_ROWS ? row_cnt - DF_VIS_ROWS : 0;
				scroll_off += wdz * 2;
				if (scroll_off < 0) scroll_off = 0;
				if (scroll_off > max_sc) scroll_off = max_sc;
				dirty = 1;
			}
		}

		int ch, pend = 0, cx = 0;
		while ((ch = ga_getkey(&app)) >= 0) {
			if (pend == 1) { cx = ch; pend = 2; continue; }
			if (pend == 2) { handle_click(cx, ch); dirty = 1; pend = 0; continue; }
			if (ch == 0xF1 || ch == 0xF2) { pend = 1; continue; }
			if (ch == 'q' || ch == 27) {
				ser_puts("[DIFF_GUI] exit\n");
				m4k_exit(0);
			}
			int max_sc = row_cnt > DF_VIS_ROWS ? row_cnt - DF_VIS_ROWS : 0;
			if (ch == 'j' || ch == 0x81) {
				if (scroll_off < max_sc) { scroll_off++; dirty = 1; }
			} else if (ch == 'k' || ch == 0x80) {
				if (scroll_off > 0) { scroll_off--; dirty = 1; }
			} else if (ch >= '1' && ch <= '3') {
				df_select_preset(ch - '1');
				dirty = 1;
			} else if (ch == 's') {
				handle_click(270, GA_TITLE_H + 10);
				dirty = 1;
			} else if (ch == 'r') {
				df_compute();
				dirty = 1;
			}
		}

		if (dirty) {
			render();
			ga_flip(&app);
		}
		m4k_sleep(80);
	}
	m4k_exit(0);
}
