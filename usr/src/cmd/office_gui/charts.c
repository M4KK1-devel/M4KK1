/*
 * M4KK1 4P1 - usr/src/cmd/office_gui/charts.c
 * Description: Office Charts mode — 6x8 spreadsheet, formula engine, bar graph.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "office.h"

#define CH_ROWS 6
#define CH_COLS 8
#define CH_CELL_MAX 20

static char ch_raw[CH_ROWS][CH_COLS][CH_CELL_MAX];
static int ch_val[CH_ROWS][CH_COLS];
static int ch_is_num[CH_ROWS][CH_COLS];
static int ch_sel_r = 1;
static int ch_sel_c = 1;
int ch_editing = 0;
static char ch_edit_buf[CH_CELL_MAX];

static int ch_parse_ref(const char *s, int *out_r, int *out_c)
{
	if (!s || !s[0] || !s[1])
		return 0;
	char c = s[0];
	if (c >= 'a' && c <= 'z')
		c = (char)(c - 'a' + 'A');
	if (c < 'A' || c >= 'A' + CH_COLS)
		return 0;
	if (s[1] < '1' || s[1] >= '1' + CH_ROWS)
		return 0;
	*out_c = c - 'A';
	*out_r = s[1] - '1';
	return 1;
}

static int ch_eval_cell(int r, int c, int depth);

static int ch_eval_range(const char *arg, int is_avg, int depth)
{
	int r1, c1, r2, c2;
	if (!ch_parse_ref(arg, &r1, &c1))
		return 0;
	const char *colon = arg;
	while (*colon && *colon != ':' && *colon != ')')
		colon++;
	if (*colon != ':')
		return ch_eval_cell(r1, c1, depth + 1);
	if (!ch_parse_ref(colon + 1, &r2, &c2))
		return 0;
	if (r1 > r2) { int t = r1; r1 = r2; r2 = t; }
	if (c1 > c2) { int t = c1; c1 = c2; c2 = t; }
	int sum = 0, cnt = 0;
	for (int rr = r1; rr <= r2; rr++) {
		for (int cc = c1; cc <= c2; cc++) {
			sum += ch_eval_cell(rr, cc, depth + 1);
			cnt++;
		}
	}
	if (is_avg && cnt > 0)
		return sum / cnt;
	return sum;
}

static int ch_eval_cell(int r, int c, int depth)
{
	if (depth > 8 || r < 0 || r >= CH_ROWS || c < 0 || c >= CH_COLS)
		return 0;
	const char *s = ch_raw[r][c];
	if (!s[0])
		return 0;
	if (s[0] != '=') {
		if ((s[0] >= '0' && s[0] <= '9') ||
		    (s[0] == '-' && s[1] >= '0' && s[1] <= '9'))
			return musr_atoi(s);
		return 0;
	}
	const char *p = s + 1;
	if ((p[0] == 'S' || p[0] == 's') && (p[1] == 'U' || p[1] == 'u') &&
	    (p[2] == 'M' || p[2] == 'm') && p[3] == '(')
		return ch_eval_range(p + 4, 0, depth);
	if ((p[0] == 'A' || p[0] == 'a') && (p[1] == 'V' || p[1] == 'v') &&
	    (p[2] == 'G' || p[2] == 'g') && p[3] == '(')
		return ch_eval_range(p + 4, 1, depth);

	int lhs = 0, rr, cc;
	if (ch_parse_ref(p, &rr, &cc)) {
		lhs = ch_eval_cell(rr, cc, depth + 1);
		p += 2;
	} else {
		lhs = musr_atoi(p);
		if (*p == '-') p++;
		while (*p >= '0' && *p <= '9') p++;
	}
	while (*p == ' ') p++;
	if (*p == '+' || *p == '-' || *p == '*' || *p == '/') {
		char op = *p++;
		while (*p == ' ') p++;
		int rhs = ch_parse_ref(p, &rr, &cc) ? ch_eval_cell(rr, cc, depth + 1)
		                                    : musr_atoi(p);
		if (op == '+') return lhs + rhs;
		if (op == '-') return lhs - rhs;
		if (op == '*') return lhs * rhs;
		if (op == '/' && rhs != 0) return lhs / rhs;
	}
	return lhs;
}

static void ch_recalc_all(void)
{
	for (int r = 0; r < CH_ROWS; r++) {
		for (int c = 0; c < CH_COLS; c++) {
			const char *s = ch_raw[r][c];
			if (s[0] == '=' || (s[0] >= '0' && s[0] <= '9') ||
			    (s[0] == '-' && s[1] >= '0' && s[1] <= '9')) {
				ch_is_num[r][c] = 1;
				ch_val[r][c] = ch_eval_cell(r, c, 0);
			} else {
				ch_is_num[r][c] = 0;
				ch_val[r][c] = 0;
			}
		}
	}
}

void ch_init_default(void)
{
	memset(ch_raw, 0, sizeof(ch_raw));
	static const char *seed[CH_ROWS][CH_COLS] = {
		{ "Item",  "Q1", "Q2", "Q3", "Q4", "Total",        "Avg",          "Goal" },
		{ "FPS",   "42", "55", "64", "75", "=SUM(B2:E2)",  "=AVG(B2:E2)",  "60" },
		{ "Apps",  "12", "18", "24", "32", "=SUM(B3:E3)",  "=AVG(B3:E3)",  "30" },
		{ "Tests", "20", "35", "48", "60", "=SUM(B4:E4)",  "=AVG(B4:E4)",  "50" },
		{ "Users", "15", "28", "40", "52", "=SUM(B5:E5)",  "=AVG(B5:E5)",  "45" },
		{ "Sum", "=SUM(B2:B5)", "=SUM(C2:C5)", "=SUM(D2:D5)", "=SUM(E2:E5)",
		         "=SUM(B6:E6)", "=AVG(B6:E6)", "=SUM(H2:H5)" },
	};
	for (int r = 0; r < CH_ROWS; r++)
		for (int c = 0; c < CH_COLS; c++)
			musr_strncpy(ch_raw[r][c], seed[r][c], CH_CELL_MAX - 1);
	ch_recalc_all();
}

void ch_save_csv(void)
{
	musr_sc_mkdir("/export");
	musr_sc_mkdir("/export/docs");
	int fd = musr_sc_open("/export/docs/sheet.csv",
	                      O_CREAT | O_WRONLY | O_TRUNC);
	if (fd < 0) {
		off_set_status("Charts: save failed");
		return;
	}
	for (int r = 0; r < CH_ROWS; r++) {
		for (int c = 0; c < CH_COLS; c++) {
			if (c > 0) musr_sc_write(fd, ",", 1);
			int l = ga_strlen(ch_raw[r][c]);
			if (l > 0) musr_sc_write(fd, ch_raw[r][c], l);
		}
		musr_sc_write(fd, "\n", 1);
	}
	musr_sc_close(fd);
	off_set_status("Saved /export/docs/sheet.csv");
}

void ch_render(void)
{
	int top = GA_TITLE_H + 34;
	char ref[6] = { (char)('A' + ch_sel_c), (char)('1' + ch_sel_r), '\0' };
	ua_fill_round(off_app.buf, ga_stride(&off_app), off_app.h, 10, top, 36, 20,
	              UA_R_CONTROL, UA_FILL3);
	ga_str_bold(&off_app, 20, top + 6, ref, UA_BLUE);

	int fw = off_app.w - 178;
	ua_fill_round(off_app.buf, ga_stride(&off_app), off_app.h, 52, top, fw, 20,
	              UA_R_CONTROL, UA_WINDOW_BG);
	ua_stroke_round(off_app.buf, ga_stride(&off_app), off_app.h, 52, top, fw, 20,
	                UA_R_CONTROL, ch_editing ? UA_BLUE : UA_SEP_STRONG);
	const char *fstr = ch_editing ? ch_edit_buf : ch_raw[ch_sel_r][ch_sel_c];
	ga_str_clip(&off_app, 58, top + 6, fstr, (fw - 12) / 6, UA_LABEL);
	if (ch_editing) {
		int cx = 58 + ga_strlen(ch_edit_buf) * 6;
		if (cx < 52 + fw - 6)
			ga_rect(&off_app, cx, top + 5, 2, 10, UA_BLUE);
	}
	ga_button(&off_app, off_app.w - 120, top, 52, 20, "Apply", ch_editing);
	ga_button(&off_app, off_app.w - 62, top, 52, 20, "Save", 0);

	int gx = 10, gy = top + 26, rhw = 22;
	int cw = (off_app.w - 20 - rhw) / CH_COLS;
	int rh = 19;

	ga_rect(&off_app, gx, gy, rhw + cw * CH_COLS, 16, UA_SIDEBAR);
	for (int c = 0; c < CH_COLS; c++) {
		char ch[2] = { (char)('A' + c), 0 };
		ga_str_bold(&off_app, gx + rhw + c * cw + cw / 2 - 3, gy + 4, ch, UA_LABEL2);
	}
	gy += 16;

	for (int r = 0; r < CH_ROWS; r++) {
		int ry = gy + r * rh;
		ga_rect(&off_app, gx, ry, rhw, rh, UA_SIDEBAR);
		char rn[2] = { (char)('1' + r), 0 };
		ga_str(&off_app, gx + 7, ry + 6, rn, UA_LABEL2);
		for (int c = 0; c < CH_COLS; c++) {
			int cx = gx + rhw + c * cw;
			int sel = (r == ch_sel_r && c == ch_sel_c);
			uint32_t bg = sel ? UA_BLUE_TINT : (r == 0 ? UA_FILL4 : UA_WINDOW_BG);
			ga_rect(&off_app, cx, ry, cw, rh, bg);
			ga_rect(&off_app, cx, ry + rh - 1, cw, 1, UA_SEP);
			ga_rect(&off_app, cx + cw - 1, ry, 1, rh, UA_SEP);
			if (sel) {
				ga_rect(&off_app, cx, ry, cw, 2, UA_BLUE);
				ga_rect(&off_app, cx, ry + rh - 2, cw, 2, UA_BLUE);
				ga_rect(&off_app, cx, ry, 2, rh, UA_BLUE);
				ga_rect(&off_app, cx + cw - 2, ry, 2, rh, UA_BLUE);
			}
			if (ch_is_num[r][c]) {
				char nb[16];
				ga_itoa(ch_val[r][c], nb);
				uint32_t col = (ch_raw[r][c][0] == '=') ? UA_BLUE : UA_LABEL;
				ga_str_clip(&off_app, cx + 4, ry + 6, nb, (cw - 6) / 6, col);
			} else {
				ga_str_clip(&off_app, cx + 4, ry + 6, ch_raw[r][c], (cw - 6) / 6,
				            r == 0 ? UA_LABEL : UA_LABEL2);
			}
		}
	}

	int by = gy + CH_ROWS * rh + 10;
	int bh = off_app.h - by - 16;
	ua_fill_round(off_app.buf, ga_stride(&off_app), off_app.h, 10, by, off_app.w - 20, bh,
	              UA_R_CARD, UA_WELL);
	ua_stroke_round(off_app.buf, ga_stride(&off_app), off_app.h, 10, by, off_app.w - 20, bh,
	                UA_R_CARD, UA_SEP);
	ga_str_bold(&off_app, 18, by + 6, "Live Bar Chart (Row Totals B..E & Summary)",
	            UA_LABEL);

	static const uint32_t bar_cols[4] = {
		0x000A84FFu, 0x0034C759u, 0x00FF9500u, 0x00AF52DEu
	};
	int vals[8];
	const char *lbls[8];
	for (int i = 0; i < 4; i++) {
		vals[i] = ch_val[1 + i][5];
		lbls[i] = ch_raw[1 + i][0][0] ? ch_raw[1 + i][0] : "Row";
		vals[4 + i] = ch_val[5][1 + i];
		lbls[4 + i] = ch_raw[0][1 + i][0] ? ch_raw[0][1 + i] : "Col";
	}
	int maxv = 10;
	for (int i = 0; i < 8; i++)
		if (vals[i] > maxv) maxv = vals[i];

	int chart_y0 = by + 30;
	int chart_h = bh - 50;
	if (chart_h < 20) chart_h = 20;
	int slot_w = (off_app.w - 48) / 8;
	for (int i = 0; i < 8; i++) {
		int v = vals[i] < 0 ? 0 : vals[i];
		int h = v * chart_h / maxv;
		if (h < 3 && v > 0) h = 3;
		int bx = 24 + i * slot_w + 8;
		int bw = slot_w - 16;
		if (bw < 12) bw = 12;
		ga_rect(&off_app, bx, chart_y0 + chart_h - h, bw, h, bar_cols[i & 3]);
		char vb[12];
		ga_itoa(vals[i], vb);
		ga_str_clip(&off_app, bx, chart_y0 + chart_h - h - 9, vb, 6, UA_LABEL2);
		ga_str_clip(&off_app, bx, chart_y0 + chart_h + 4, lbls[i], 6, UA_LABEL);
	}
	ga_str(&off_app, 10, off_app.h - 13,
	       "Click cell, type number or =SUM(B2:E2) / =AVG(B2:E2), Enter",
	       UA_LABEL3);
}

void ch_click(int lx, int ly)
{
	int top = GA_TITLE_H + 34;
	if (ga_in(lx, ly, off_app.w - 62, top, 52, 20)) {
		if (ch_editing) {
			musr_strncpy(ch_raw[ch_sel_r][ch_sel_c], ch_edit_buf, CH_CELL_MAX - 1);
			ch_editing = 0;
			ch_recalc_all();
		}
		ch_save_csv();
		return;
	}
	if (ga_in(lx, ly, off_app.w - 120, top, 52, 20) && ch_editing) {
		musr_strncpy(ch_raw[ch_sel_r][ch_sel_c], ch_edit_buf, CH_CELL_MAX - 1);
		ch_editing = 0;
		ch_recalc_all();
		off_set_status("Cell updated");
		return;
	}
	if (ga_in(lx, ly, 52, top, off_app.w - 178, 20) && !ch_editing) {
		musr_strncpy(ch_edit_buf, ch_raw[ch_sel_r][ch_sel_c], CH_CELL_MAX - 1);
		ch_editing = 1;
		return;
	}
	int gx = 10, gy = top + 26 + 16, rhw = 22;
	int cw = (off_app.w - 20 - rhw) / CH_COLS;
	int rh = 19;
	if (lx >= gx + rhw && ly >= gy && ly < gy + CH_ROWS * rh) {
		int c = (lx - gx - rhw) / cw;
		int r = (ly - gy) / rh;
		if (r >= 0 && r < CH_ROWS && c >= 0 && c < CH_COLS) {
			if (ch_editing) {
				musr_strncpy(ch_raw[ch_sel_r][ch_sel_c], ch_edit_buf, CH_CELL_MAX - 1);
				ch_recalc_all();
			}
			ch_sel_r = r;
			ch_sel_c = c;
			musr_strncpy(ch_edit_buf, ch_raw[r][c], CH_CELL_MAX - 1);
			ch_editing = 1;
		}
	}
}

int ch_key(int ch)
{
	if (!ch_editing && ch >= 32 && ch < 127) {
		ch_edit_buf[0] = (char)ch;
		ch_edit_buf[1] = '\0';
		ch_editing = 1;
		return 1;
	}
	if (ch_editing) {
		int l = ga_strlen(ch_edit_buf);
		if (ch == '\n' || ch == '\r') {
			musr_strncpy(ch_raw[ch_sel_r][ch_sel_c], ch_edit_buf, CH_CELL_MAX - 1);
			ch_editing = 0;
			ch_recalc_all();
			if (ch_sel_r < CH_ROWS - 1) ch_sel_r++;
			off_set_status("Recalculated");
		} else if (ch == '\t') {
			musr_strncpy(ch_raw[ch_sel_r][ch_sel_c], ch_edit_buf, CH_CELL_MAX - 1);
			ch_editing = 0;
			ch_recalc_all();
			ch_sel_c = (ch_sel_c + 1) % CH_COLS;
		} else if (ch == 8 || ch == 127) {
			if (l > 0) ch_edit_buf[l - 1] = '\0';
		} else if (ch >= 32 && ch < 127 && l < CH_CELL_MAX - 1) {
			ch_edit_buf[l] = (char)ch;
			ch_edit_buf[l + 1] = '\0';
		}
	}
	return 1;
}
