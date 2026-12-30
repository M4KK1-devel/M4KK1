/*
 * M4KK1 4P1 - usr/src/cmd/office_gui/demos.c
 * Description: Office Demos mode — 4-slide presentation editor + Present mode.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "office.h"

#define DM_SLIDES   4
#define DM_BULLETS  4
#define DM_MAX_TXT  56

struct dm_slide {
	char title[40];
	char bullets[DM_BULLETS][DM_MAX_TXT];
	uint32_t accent;
};

static struct dm_slide dm_slides[DM_SLIDES];
static int dm_cur = 0;
static int dm_field = 0;
int dm_present = 0;

void dm_init_default(void)
{
	memset(dm_slides, 0, sizeof(dm_slides));
	musr_strncpy(dm_slides[0].title, "M4KK1 4P1 OS", 39);
	musr_strncpy(dm_slides[0].bullets[0], "Independent UNIX-like desktop OS", 55);
	musr_strncpy(dm_slides[0].bullets[1], "Copland compositor + Sprach WM", 55);
	musr_strncpy(dm_slides[0].bullets[2], "Persistent YAFS on real ATA disk", 55);
	musr_strncpy(dm_slides[0].bullets[3], "Self-hosted PCC & CCF toolchain", 55);
	dm_slides[0].accent = 0x000A84FFu;

	musr_strncpy(dm_slides[1].title, "Tier III Office Suite", 39);
	musr_strncpy(dm_slides[1].bullets[0], "Write: rich preview & YAFS storage", 55);
	musr_strncpy(dm_slides[1].bullets[1], "Demos: slide editor + Present mode", 55);
	musr_strncpy(dm_slides[1].bullets[2], "Charts: formulas + live bar graph", 55);
	musr_strncpy(dm_slides[1].bullets[3], "Notes: persistent sticky pads", 55);
	dm_slides[1].accent = 0x0034C759u;

	musr_strncpy(dm_slides[2].title, "Web & Core Backends", 39);
	musr_strncpy(dm_slides[2].bullets[0], "Turing Browser: 4 release channels", 55);
	musr_strncpy(dm_slides[2].bullets[1], "Real HTTP/1.0 + HTML rendering", 55);
	musr_strncpy(dm_slides[2].bullets[2], "SysBus IPC: live Notify, Media & Bypass", 55);
	musr_strncpy(dm_slides[2].bullets[3], "Live Compositor Capture & Power Backends", 55);
	dm_slides[2].accent = 0x00FF9500u;

	musr_strncpy(dm_slides[3].title, "Thank You!", 39);
	musr_strncpy(dm_slides[3].bullets[0], "Press Prev/Next or Arrow keys", 55);
	musr_strncpy(dm_slides[3].bullets[1], "Press Esc to exit Present mode", 55);
	musr_strncpy(dm_slides[3].bullets[2], "Edit slides directly in Demos tab", 55);
	musr_strncpy(dm_slides[3].bullets[3], "4P1 Standard - 2026 Edition", 55);
	dm_slides[3].accent = 0x00AF52DEu;
}

void dm_render(void)
{
	struct dm_slide *s = &dm_slides[dm_cur];
	if (dm_present) {
		int py = GA_TITLE_H;
		int ph = off_app.h - py;
		ga_rect(&off_app, 0, py, off_app.w, ph, 0x00161B26u);
		ga_rect(&off_app, 0, py, off_app.w, 8, s->accent);
		ga_str2(&off_app, 36, py + 38, s->title, 0x00FFFFFFu);
		ga_rect(&off_app, 36, py + 64, 160, 3, s->accent);
		for (int i = 0; i < DM_BULLETS; i++) {
			int by = py + 96 + i * 38;
			if (s->bullets[i][0]) {
				ga_rect(&off_app, 42, by + 3, 6, 6, s->accent);
				ga_str(&off_app, 58, by + 2, s->bullets[i], 0x00E5E5EAu);
			}
		}
		int cy = off_app.h - 32;
		for (int i = 0; i < DM_SLIDES; i++) {
			ga_rect(&off_app, 36 + i * 16, cy + 6, 10, 6,
			        i == dm_cur ? s->accent : 0x0048484Au);
		}
		ga_button(&off_app, off_app.w - 216, cy, 62, 20, "Prev", 0);
		ga_button(&off_app, off_app.w - 148, cy, 62, 20, "Next", 0);
		ga_button(&off_app, off_app.w - 80, cy, 68, 20, "Exit", 0);
		return;
	}

	int top = GA_TITLE_H + 34;
	ga_button(&off_app, 10, top, 74, 18, "Present", 1);
	ga_button(&off_app, 92, top, 52, 18, "Prev", 0);
	ga_button(&off_app, 150, top, 52, 18, "Next", 0);
	ga_str(&off_app, 214, top + 5, "Click Title or Bullet to edit", UA_LABEL2);

	int py = top + 24;
	int ph = off_app.h - py - 18;

	for (int i = 0; i < DM_SLIDES; i++) {
		int sy = py + i * 66;
		uint32_t bg = (i == dm_cur) ? UA_BLUE_TINT : UA_WELL;
		ua_fill_round(off_app.buf, ga_stride(&off_app), off_app.h, 10, sy, 124, 58,
		              UA_R_CONTROL, bg);
		ua_stroke_round(off_app.buf, ga_stride(&off_app), off_app.h, 10, sy, 124, 58,
		                UA_R_CONTROL, i == dm_cur ? UA_BLUE : UA_SEP);
		ga_rect(&off_app, 14, sy + 6, 116, 4, dm_slides[i].accent);
		char lbl[12] = "Slide 1";
		lbl[6] = (char)('1' + i);
		ga_str_bold(&off_app, 16, sy + 16, lbl, UA_LABEL);
		ga_str_clip(&off_app, 16, sy + 30, dm_slides[i].title, 18, UA_LABEL2);
	}

	int ex = 146;
	int ew = off_app.w - ex - 10;
	ua_fill_round(off_app.buf, ga_stride(&off_app), off_app.h, ex, py, ew, ph,
	              UA_R_CARD, UA_WELL);
	ua_stroke_round(off_app.buf, ga_stride(&off_app), off_app.h, ex, py, ew, ph,
	                UA_R_CARD, UA_SEP_STRONG);
	ga_rect(&off_app, ex + 1, py + 1, ew - 2, 8, s->accent);

	int ty = py + 18;
	ua_fill_round(off_app.buf, ga_stride(&off_app), off_app.h, ex + 12, ty, ew - 24, 30,
	              UA_R_CONTROL, dm_field == 0 ? UA_WINDOW_BG : UA_FILL4);
	if (dm_field == 0)
		ga_focus_ring(&off_app, ex + 12, ty, ew - 24, 30, UA_R_CONTROL);
	int max_t = (ew - 38) / 12;
	off_draw_str2_clip(ex + 18, ty + 8, s->title, max_t, UA_LABEL);
	if (dm_field == 0) {
		int tl = ga_strlen(s->title);
		if (tl > max_t) tl = max_t;
		ga_rect(&off_app, ex + 18 + tl * 12, ty + 8, 2, 14, UA_BLUE);
	}

	for (int i = 0; i < DM_BULLETS; i++) {
		int by = py + 62 + i * 44;
		int sel = (dm_field == i + 1);
		ua_fill_round(off_app.buf, ga_stride(&off_app), off_app.h, ex + 12, by, ew - 24, 34,
		              UA_R_CONTROL, sel ? UA_WINDOW_BG : UA_FILL4);
		if (sel)
			ga_focus_ring(&off_app, ex + 12, by, ew - 24, 34, UA_R_CONTROL);
		ga_rect(&off_app, ex + 20, by + 14, 5, 5, s->accent);
		int max_b = (ew - 64) / 6;
		ga_str_clip(&off_app, ex + 32, by + 13, s->bullets[i], max_b, UA_LABEL);
		if (sel) {
			int bl = ga_strlen(s->bullets[i]);
			if (bl > max_b) bl = max_b;
			ga_rect(&off_app, ex + 32 + bl * 6, by + 12, 2, 10, UA_BLUE);
		}
	}
	ga_str(&off_app, 10, off_app.h - 13,
	       "Demos: 4 slides | Tab: next field | Click Present for full-screen",
	       UA_LABEL3);
}

int dm_click(int lx, int ly)
{
	if (dm_present) {
		int cy = off_app.h - 32;
		if (ga_in(lx, ly, off_app.w - 216, cy, 62, 20)) {
			if (dm_cur > 0) dm_cur--;
			return 1;
		}
		if (ga_in(lx, ly, off_app.w - 148, cy, 62, 20)) {
			if (dm_cur < DM_SLIDES - 1) dm_cur++;
			return 1;
		}
		if (ga_in(lx, ly, off_app.w - 80, cy, 68, 20)) {
			dm_present = 0;
			return 1;
		}
		return 1;
	}

	int top = GA_TITLE_H + 34;
	if (ga_in(lx, ly, 10, top, 74, 18)) { dm_present = 1; return 1; }
	if (ga_in(lx, ly, 92, top, 52, 18)) {
		if (dm_cur > 0) dm_cur--;
		return 1;
	}
	if (ga_in(lx, ly, 150, top, 52, 18)) {
		if (dm_cur < DM_SLIDES - 1) dm_cur++;
		return 1;
	}
	int py = top + 24;
	for (int i = 0; i < DM_SLIDES; i++) {
		if (ga_in(lx, ly, 10, py + i * 66, 124, 58)) {
			dm_cur = i;
			return 1;
		}
	}
	int ex = 146;
	int ew = off_app.w - ex - 10;
	if (ga_in(lx, ly, ex + 12, py + 18, ew - 24, 30)) {
		dm_field = 0;
		return 1;
	}
	for (int i = 0; i < DM_BULLETS; i++) {
		if (ga_in(lx, ly, ex + 12, py + 62 + i * 44, ew - 24, 34)) {
			dm_field = i + 1;
			return 1;
		}
	}
	return 0;
}

int dm_key(int ch)
{
	if (dm_present) {
		if (ch == ' ' || ch == '\n' || ch == '\r' || ch == '.' || ch == 'n') {
			if (dm_cur < DM_SLIDES - 1) dm_cur++;
		} else if (ch == 8 || ch == ',' || ch == 'p') {
			if (dm_cur > 0) dm_cur--;
		}
		return 1;
	}
	char *dst = (dm_field == 0) ? dm_slides[dm_cur].title
	                            : dm_slides[dm_cur].bullets[dm_field - 1];
	int cap = (dm_field == 0) ? 39 : (DM_MAX_TXT - 1);
	int l = ga_strlen(dst);
	if (ch == '\t' || ch == '\n' || ch == '\r') {
		dm_field = (dm_field + 1) % (DM_BULLETS + 1);
	} else if (ch == 8 || ch == 127) {
		if (l > 0) dst[l - 1] = '\0';
	} else if (ch >= 32 && ch < 127 && l < cap) {
		dst[l] = (char)ch;
		dst[l + 1] = '\0';
	}
	return 1;
}
