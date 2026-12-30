/*
 * M4KK1 4P1 - usr/src/cmd/office_gui/write.c
 * Description: Office Write mode — rich Markdown-style document editor.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "office.h"

#define WR_LINES 22
#define WR_COLS  42

static char wr_buf[WR_LINES][WR_COLS + 1];
static int wr_row = 0;
static int wr_col = 0;

void wr_init_default(void)
{
	static const char *init_lines[] = {
		"# M4KK1 Office",
		"Welcome to **Write** on M4KK1 4P1.",
		"",
		"## Features",
		"- Real **bold** and heading preview",
		"- Saves to /export/docs/doc.txt",
		"- Switch tabs: Write Demos Charts Notes",
		"",
		"Type here or click Save/Load above."
	};
	memset(wr_buf, 0, sizeof(wr_buf));
	for (int i = 0; i < 9; i++)
		musr_strncpy(wr_buf[i], init_lines[i], WR_COLS);
	wr_row = 8;
	wr_col = ga_strlen(wr_buf[8]);
}

void wr_save(void)
{
	musr_sc_mkdir("/export");
	musr_sc_mkdir("/export/docs");
	int fd = musr_sc_open("/export/docs/doc.txt",
	                      O_CREAT | O_WRONLY | O_TRUNC);
	if (fd < 0) {
		off_set_status("Write: save failed (/export/docs/doc.txt)");
		return;
	}
	int last = WR_LINES - 1;
	while (last > 0 && wr_buf[last][0] == '\0')
		last--;
	for (int i = 0; i <= last; i++) {
		int l = ga_strlen(wr_buf[i]);
		if (l > 0)
			musr_sc_write(fd, wr_buf[i], l);
		musr_sc_write(fd, "\n", 1);
	}
	musr_sc_close(fd);
	off_set_status("Saved /export/docs/doc.txt");
	ser_puts("[OFFICE] SAVED /export/docs/doc.txt\n");
}

int wr_load(void)
{
	int fd = musr_sc_open("/export/docs/doc.txt", O_RDONLY);
	if (fd < 0)
		return -1;
	static char raw[2048];
	int n = musr_sc_read(fd, raw, (int)sizeof(raw) - 1);
	musr_sc_close(fd);
	if (n <= 0)
		return -1;
	raw[n] = '\0';
	memset(wr_buf, 0, sizeof(wr_buf));
	int r = 0, c = 0;
	for (int i = 0; i < n && r < WR_LINES; i++) {
		if (raw[i] == '\r')
			continue;
		if (raw[i] == '\n') {
			wr_buf[r][c] = '\0';
			r++;
			c = 0;
		} else if (c < WR_COLS && raw[i] >= 32 && raw[i] < 127) {
			wr_buf[r][c++] = raw[i];
		}
	}
	if (r < WR_LINES)
		wr_buf[r][c] = '\0';
	wr_row = 0;
	wr_col = ga_strlen(wr_buf[0]);
	off_set_status("Loaded /export/docs/doc.txt");
	return 0;
}

static void draw_rich_line(int x, int y, const char *s, int max_chars)
{
	if (s[0] == '#' && s[1] == ' ') {
		off_draw_str2_clip(x, y, s + 2, max_chars / 2, UA_BLUE);
		return;
	}
	if (s[0] == '#' && s[1] == '#' && s[2] == ' ') {
		int lim = max_chars;
		for (int i = 0; s[3 + i] && i < lim; i++) {
			ga_char(&off_app, x + i * 6, y + 2, s[3 + i], UA_LABEL);
			ga_char(&off_app, x + i * 6 + 1, y + 2, s[3 + i], UA_LABEL);
		}
		return;
	}
	int cx = x;
	int bold = 0;
	int drawn = 0;
	const char *p = s;
	if (p[0] == '-' && p[1] == ' ') {
		ga_rect(&off_app, cx + 1, y + 3, 3, 3, UA_BLUE);
		cx += 9;
		p += 2;
		drawn += 2;
	}
	while (*p && drawn < max_chars) {
		if (p[0] == '*' && p[1] == '*') {
			bold = !bold;
			p += 2;
			continue;
		}
		if (bold) {
			ga_char(&off_app, cx, y, *p, UA_LABEL);
			ga_char(&off_app, cx + 1, y, *p, UA_LABEL);
		} else {
			ga_char(&off_app, cx, y, *p, UA_LABEL2);
		}
		cx += 6;
		drawn++;
		p++;
	}
}

void wr_render(void)
{
	int top = GA_TITLE_H + 34;
	ga_button(&off_app, 10, top, 48, 18, "Save", 0);
	ga_button(&off_app, 64, top, 48, 18, "Load", 0);
	ga_button(&off_app, 118, top, 48, 18, "Bold", 0);
	ga_button(&off_app, 172, top, 36, 18, "H1", 0);
	ga_button(&off_app, 214, top, 48, 18, "Clear", 0);
	ga_str(&off_app, 304, top + 5, "Live Formatted Preview", UA_LABEL2);

	int py = top + 24;
	int ph = off_app.h - py - 18;
	int half = (off_app.w - 28) / 2;

	ua_fill_round(off_app.buf, ga_stride(&off_app), off_app.h, 10, py, half, ph,
	              UA_R_CONTROL, UA_WELL);
	ua_stroke_round(off_app.buf, ga_stride(&off_app), off_app.h, 10, py, half, ph,
	                UA_R_CONTROL, UA_SEP_STRONG);
	int vis_rows = (ph - 10) / 13;
	if (vis_rows > WR_LINES) vis_rows = WR_LINES;
	for (int r = 0; r < vis_rows; r++) {
		int ry = py + 6 + r * 13;
		if (r == wr_row)
			ga_rect(&off_app, 12, ry - 1, half - 4, 11, UA_BLUE_TINT);
		ga_str_clip(&off_app, 16, ry, wr_buf[r], (half - 14) / 6, UA_LABEL);
		if (r == wr_row) {
			int cx = 16 + wr_col * 6;
			if (cx < 10 + half - 6)
				ga_rect(&off_app, cx, ry, 2, 9, UA_BLUE);
		}
	}

	int rx = 18 + half;
	ua_fill_round(off_app.buf, ga_stride(&off_app), off_app.h, rx, py, half, ph,
	              UA_R_CONTROL, UA_WINDOW_BG);
	ua_stroke_round(off_app.buf, ga_stride(&off_app), off_app.h, rx, py, half, ph,
	                UA_R_CONTROL, UA_SEP);
	int dy = py + 8;
	for (int r = 0; r < WR_LINES && dy < py + ph - 14; r++) {
		if (wr_buf[r][0] == '#' && wr_buf[r][1] == ' ') {
			draw_rich_line(rx + 8, dy, wr_buf[r], (half - 16) / 6);
			dy += 18;
		} else {
			draw_rich_line(rx + 8, dy, wr_buf[r], (half - 16) / 6);
			dy += 13;
		}
	}
	ga_str(&off_app, 10, off_app.h - 13,
	       "Type to edit | Enter: next line | Path: /export/docs/doc.txt",
	       UA_LABEL3);
}

void wr_click(int lx, int ly)
{
	int top = GA_TITLE_H + 34;
	if (ga_in(lx, ly, 10, top, 48, 18)) { wr_save(); return; }
	if (ga_in(lx, ly, 64, top, 48, 18)) {
		if (wr_load() < 0) off_set_status("No saved doc.txt found");
		return;
	}
	if (ga_in(lx, ly, 118, top, 48, 18)) {
		musr_strncat(wr_buf[wr_row], "**bold**",
		             (size_t)(WR_COLS - ga_strlen(wr_buf[wr_row])));
		wr_col = ga_strlen(wr_buf[wr_row]);
		return;
	}
	if (ga_in(lx, ly, 172, top, 36, 18)) {
		char tmp[WR_COLS + 1];
		tmp[0] = '#'; tmp[1] = ' '; tmp[2] = '\0';
		musr_strncat(tmp, wr_buf[wr_row], WR_COLS - 2);
		musr_strncpy(wr_buf[wr_row], tmp, WR_COLS);
		wr_col = ga_strlen(wr_buf[wr_row]);
		return;
	}
	if (ga_in(lx, ly, 214, top, 48, 18)) {
		memset(wr_buf, 0, sizeof(wr_buf));
		wr_row = 0; wr_col = 0;
		off_set_status("Document cleared");
		return;
	}
	int py = top + 24;
	int half = (off_app.w - 28) / 2;
	if (ga_in(lx, ly, 10, py, half, off_app.h - py - 18)) {
		int r = (ly - py - 6) / 13;
		if (r >= 0 && r < WR_LINES) {
			wr_row = r;
			wr_col = ga_strlen(wr_buf[wr_row]);
		}
	}
}

void wr_key(int ch)
{
	if (ch == '\n' || ch == '\r') {
		if (wr_row < WR_LINES - 1) wr_row++;
		wr_col = ga_strlen(wr_buf[wr_row]);
	} else if (ch == 8 || ch == 127) {
		if (wr_col > 0) {
			wr_col--;
			wr_buf[wr_row][wr_col] = '\0';
		} else if (wr_row > 0) {
			wr_row--;
			wr_col = ga_strlen(wr_buf[wr_row]);
		}
	} else if (ch >= 32 && ch < 127) {
		if (wr_col < WR_COLS) {
			wr_buf[wr_row][wr_col++] = (char)ch;
			wr_buf[wr_row][wr_col] = '\0';
		}
	}
}
