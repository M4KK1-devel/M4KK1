/*
 * M4KK1 4P1 - usr/src/cmd/office_gui/notes.c
 * Description: Office Notes mode — persistent sticky note pad (/export/notes/).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "office.h"

#define NT_MAX   8
#define NT_LINES 14
#define NT_COLS  56

struct sticky_note {
	int used;
	int color_idx;
	char title[24];
	char lines[NT_LINES][NT_COLS + 1];
};

static struct sticky_note nt_notes[NT_MAX];
static int nt_cur = 0;
static int nt_row = 0;
static int nt_edit_title = 0;

static const uint32_t nt_hdr_cols[4] = {
	0x00FFCC00u, 0x005AC8FAu, 0x0034C759u, 0x00FF9F9Au
};

static void nt_note_path(int idx, char *out, int cap)
{
	musr_strncpy(out, "/export/notes/note0.txt", (size_t)(cap - 1));
	out[cap - 1] = '\0';
	if (idx >= 0 && idx < NT_MAX)
		out[18] = (char)('0' + idx);
}

static void nt_save_one(int idx)
{
	if (idx < 0 || idx >= NT_MAX || !nt_notes[idx].used)
		return;
	musr_sc_mkdir("/export");
	musr_sc_mkdir("/export/notes");
	char path[40];
	nt_note_path(idx, path, sizeof(path));
	int fd = musr_sc_open(path, O_CREAT | O_WRONLY | O_TRUNC);
	if (fd < 0) {
		off_set_status("Notes: save failed");
		return;
	}
	char hdr[4];
	hdr[0] = (char)('0' + (nt_notes[idx].color_idx & 3));
	hdr[1] = '|';
	musr_sc_write(fd, hdr, 2);
	musr_sc_write(fd, nt_notes[idx].title, ga_strlen(nt_notes[idx].title));
	musr_sc_write(fd, "\n", 1);
	int last = NT_LINES - 1;
	while (last > 0 && nt_notes[idx].lines[last][0] == '\0')
		last--;
	for (int i = 0; i <= last; i++) {
		int l = ga_strlen(nt_notes[idx].lines[i]);
		if (l > 0)
			musr_sc_write(fd, nt_notes[idx].lines[i], l);
		musr_sc_write(fd, "\n", 1);
	}
	musr_sc_close(fd);
	off_set_status("Saved note to /export/notes/");
}

void nt_save_cur(void) { nt_save_one(nt_cur); }

void nt_load_all(void)
{
	memset(nt_notes, 0, sizeof(nt_notes));
	int found = 0;
	for (int i = 0; i < NT_MAX; i++) {
		char path[40];
		nt_note_path(i, path, sizeof(path));
		int fd = musr_sc_open(path, O_RDONLY);
		if (fd < 0) continue;
		static char raw[1024];
		int n = musr_sc_read(fd, raw, (int)sizeof(raw) - 1);
		musr_sc_close(fd);
		if (n <= 0) continue;
		raw[n] = '\0';
		nt_notes[i].used = 1;
		found++;
		int p = 0;
		if (n >= 2 && raw[1] == '|' && raw[0] >= '0' && raw[0] <= '3') {
			nt_notes[i].color_idx = raw[0] - '0';
			p = 2;
		}
		int ti = 0;
		while (p < n && raw[p] != '\n' && raw[p] != '\r') {
			if (ti < 23) nt_notes[i].title[ti++] = raw[p];
			p++;
		}
		nt_notes[i].title[ti] = '\0';
		while (p < n && (raw[p] == '\n' || raw[p] == '\r')) p++;
		int r = 0, c = 0;
		while (p < n && r < NT_LINES) {
			if (raw[p] == '\r') { p++; continue; }
			if (raw[p] == '\n') {
				nt_notes[i].lines[r][c] = '\0';
				r++; c = 0;
			} else if (c < NT_COLS && raw[p] >= 32 && raw[p] < 127) {
				nt_notes[i].lines[r][c++] = raw[p];
			}
			p++;
		}
	}
	if (!found) {
		nt_notes[0].used = 1;
		nt_notes[0].color_idx = 0;
		musr_strncpy(nt_notes[0].title, "Quick Note", 23);
		musr_strncpy(nt_notes[0].lines[0], "Welcome to M4KK1 Notes!", NT_COLS);
		musr_strncpy(nt_notes[0].lines[1], "Click + New to add a sticky note.", NT_COLS);
		musr_strncpy(nt_notes[0].lines[2], "All notes persist in /export/notes/.", NT_COLS);

		nt_notes[1].used = 1;
		nt_notes[1].color_idx = 1;
		musr_strncpy(nt_notes[1].title, "Release Checklist", 23);
		musr_strncpy(nt_notes[1].lines[0], "- Build ISO cleanly", NT_COLS);
		musr_strncpy(nt_notes[1].lines[1], "- Verify 60 FPS desktop", NT_COLS);
		musr_strncpy(nt_notes[1].lines[2], "- Test Write, Demos, Charts, Notes", NT_COLS);
	}
	nt_cur = 0;
	nt_row = 0;
}

void nt_render(void)
{
	int top = GA_TITLE_H + 34;
	ga_button(&off_app, 10, top, 54, 18, "+ New", 0);
	ga_button(&off_app, 70, top, 50, 18, "Save", 0);
	ga_button(&off_app, 126, top, 46, 18, "Del", 0);
	ga_str(&off_app, 184, top + 5, "Color:", UA_LABEL2);
	for (int i = 0; i < 4; i++) {
		int cx = 228 + i * 22;
		ga_rect(&off_app, cx, top + 2, 16, 14, nt_hdr_cols[i]);
		if (nt_notes[nt_cur].color_idx == i)
			ua_stroke_round(off_app.buf, ga_stride(&off_app), off_app.h,
			                cx - 2, top, 20, 18, 3, UA_BLUE);
	}

	int py = top + 24;
	int ph = off_app.h - py - 18;

	ua_fill_round(off_app.buf, ga_stride(&off_app), off_app.h, 10, py, 148, ph,
	              UA_R_CONTROL, UA_SIDEBAR);
	int y = py + 6;
	for (int i = 0; i < NT_MAX; i++) {
		if (!nt_notes[i].used) continue;
		int sel = (i == nt_cur);
		ua_fill_round(off_app.buf, ga_stride(&off_app), off_app.h, 14, y, 140, 26,
		              UA_R_CONTROL, sel ? UA_WINDOW_BG : UA_FILL4);
		if (sel)
			ga_focus_ring(&off_app, 14, y, 140, 26, UA_R_CONTROL);
		ga_rect(&off_app, 18, y + 6, 4, 14, nt_hdr_cols[nt_notes[i].color_idx & 3]);
		ga_str_clip(&off_app, 28, y + 9, nt_notes[i].title, 18, UA_LABEL);
		y += 32;
	}

	int ex = 168;
	int ew = off_app.w - ex - 10;
	struct sticky_note *n = &nt_notes[nt_cur];
	ua_fill_round(off_app.buf, ga_stride(&off_app), off_app.h, ex, py, ew, ph,
	              UA_R_CARD, UA_WINDOW_BG);
	ua_stroke_round(off_app.buf, ga_stride(&off_app), off_app.h, ex, py, ew, ph,
	                UA_R_CARD, UA_SEP_STRONG);
	ga_rect(&off_app, ex + 1, py + 1, ew - 2, 24, nt_hdr_cols[n->color_idx & 3]);
	ga_str_bold(&off_app, ex + 10, py + 9, n->title, 0x001D1D1Fu);
	if (nt_edit_title) {
		int tx = ex + 10 + ga_strlen(n->title) * 6;
		if (tx < ex + ew - 10)
			ga_rect(&off_app, tx, py + 8, 2, 10, 0x001D1D1Fu);
	}

	for (int r = 0; r < NT_LINES; r++) {
		int ry = py + 32 + r * 16;
		if (ry + 12 >= py + ph) break;
		if (!nt_edit_title && r == nt_row)
			ga_rect(&off_app, ex + 6, ry - 2, ew - 12, 13, UA_BLUE_TINT);
		ga_str_clip(&off_app, ex + 10, ry, n->lines[r], (ew - 20) / 6, UA_LABEL);
		if (!nt_edit_title && r == nt_row) {
			int cx = ex + 10 + ga_strlen(n->lines[r]) * 6;
			if (cx < ex + ew - 10)
				ga_rect(&off_app, cx, ry, 2, 9, UA_BLUE);
		}
	}
	ga_str(&off_app, 10, off_app.h - 13,
	       "Notes: click header to rename or line to type | /export/notes/",
	       UA_LABEL3);
}

void nt_click(int lx, int ly)
{
	int top = GA_TITLE_H + 34;
	if (ga_in(lx, ly, 10, top, 54, 18)) {
		for (int i = 0; i < NT_MAX; i++) {
			if (!nt_notes[i].used) {
				memset(&nt_notes[i], 0, sizeof(nt_notes[i]));
				nt_notes[i].used = 1;
				nt_notes[i].color_idx = i & 3;
				musr_strncpy(nt_notes[i].title, "Note 1", 23);
				nt_notes[i].title[5] = (char)('1' + i);
				nt_cur = i;
				nt_row = 0;
				nt_save_one(i);
				return;
			}
		}
		off_set_status("Max 8 notes reached");
		return;
	}
	if (ga_in(lx, ly, 70, top, 50, 18)) { nt_save_one(nt_cur); return; }
	if (ga_in(lx, ly, 126, top, 46, 18)) {
		char path[40];
		nt_note_path(nt_cur, path, sizeof(path));
		musr_sc_unlink(path);
		int cnt = 0;
		for (int i = 0; i < NT_MAX; i++) if (nt_notes[i].used) cnt++;
		if (cnt > 1) {
			nt_notes[nt_cur].used = 0;
			for (int i = 0; i < NT_MAX; i++)
				if (nt_notes[i].used) { nt_cur = i; break; }
		} else {
			memset(nt_notes[nt_cur].lines, 0, sizeof(nt_notes[nt_cur].lines));
		}
		nt_row = 0;
		off_set_status("Deleted note");
		return;
	}
	for (int i = 0; i < 4; i++) {
		if (ga_in(lx, ly, 228 + i * 22, top, 18, 18)) {
			nt_notes[nt_cur].color_idx = i;
			nt_save_one(nt_cur);
			return;
		}
	}
	int py = top + 24;
	int y = py + 6;
	for (int i = 0; i < NT_MAX; i++) {
		if (!nt_notes[i].used) continue;
		if (ga_in(lx, ly, 14, y, 140, 26)) {
			nt_cur = i;
			nt_row = 0;
			return;
		}
		y += 32;
	}
	int ex = 168;
	if (lx >= ex && ly >= py && ly < py + 26) {
		nt_edit_title = 1;
		return;
	}
	if (lx >= ex && ly >= py + 30) {
		nt_edit_title = 0;
		int r = (ly - py - 32) / 16;
		if (r >= 0 && r < NT_LINES)
			nt_row = r;
	}
}

void nt_key(int ch)
{
	if (nt_edit_title) {
		char *t = nt_notes[nt_cur].title;
		int l = ga_strlen(t);
		if (ch == '\n' || ch == '\r') {
			nt_edit_title = 0;
			nt_save_one(nt_cur);
		} else if (ch == 8 || ch == 127) {
			if (l > 0) t[l - 1] = '\0';
		} else if (ch >= 32 && ch < 127 && l < 22) {
			t[l] = (char)ch;
			t[l + 1] = '\0';
		}
		return;
	}
	char *line = nt_notes[nt_cur].lines[nt_row];
	int l = ga_strlen(line);
	if (ch == '\n' || ch == '\r') {
		if (nt_row < NT_LINES - 1) nt_row++;
	} else if (ch == 8 || ch == 127) {
		if (l > 0) line[l - 1] = '\0';
		else if (nt_row > 0) nt_row--;
	} else if (ch >= 32 && ch < 127 && l < NT_COLS) {
		line[l] = (char)ch;
		line[l + 1] = '\0';
	}
}
