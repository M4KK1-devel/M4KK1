/*
 * M4KK1 4P1 - usr/src/cmd/office_gui/main.c
 * Description: Office Suite entry point, top tab bar, and event loop.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "office.h"

int out_fd = 1;
char cwd[256] = "/";

struct ga_app off_app = {
	.w = OFF_W, .h = OFF_H,
	.mb_addr = OFF_MB_ADDR, .mb_magic = OFF_MB_MAGIC,
	.title = "M4KK1 Office",
};

int off_cur_mode = MODE_WRITE;
char off_status_msg[64];

static const char *mode_titles[4] = { "Write", "Demos", "Charts", "Notes" };

void off_set_status(const char *s)
{
	musr_strncpy(off_status_msg, s, sizeof(off_status_msg) - 1);
	off_status_msg[sizeof(off_status_msg) - 1] = '\0';
}

void off_draw_str2_clip(int x, int y, const char *s, int max_chars, uint32_t c)
{
	for (int i = 0; s && s[i] && i < max_chars; i++)
		ga_char2(&off_app, x + i * 12, y, s[i], c);
}

static void load_startup_tab(void)
{
	int fd = musr_sc_open("/tmp/.m4_office_tab", O_RDONLY);
	if (fd < 0)
		return;
	char ch = 0;
	int n = musr_sc_read(fd, &ch, 1);
	musr_sc_close(fd);
	musr_sc_unlink("/tmp/.m4_office_tab");
	if (n == 1 && ch >= '0' && ch <= '3')
		off_cur_mode = ch - '0';
}

static void render_top_tabs(void)
{
	int ty = GA_TITLE_H + 4;
	ga_rect(&off_app, 0, GA_TITLE_H, off_app.w, 28, UA_SIDEBAR);
	ga_rect(&off_app, 0, GA_TITLE_H + 28, off_app.w, 1, UA_SEP);
	for (int i = 0; i < 4; i++) {
		int tx = 10 + i * 74;
		ga_button_state(&off_app, tx, ty, 68, 20, mode_titles[i],
		                off_cur_mode == i ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	}
	ga_str_clip(&off_app, 320, ty + 6, off_status_msg, 40, UA_LABEL3);
}

static void render(void)
{
	ga_rect(&off_app, 0, 0, off_app.w, off_app.h, UA_WINDOW_BG);
	ga_chrome(&off_app, mode_titles[off_cur_mode & 3]);
	if (!(off_cur_mode == MODE_DEMOS && dm_present))
		render_top_tabs();
	if (off_cur_mode == MODE_WRITE)
		wr_render();
	else if (off_cur_mode == MODE_DEMOS)
		dm_render();
	else if (off_cur_mode == MODE_CHARTS)
		ch_render();
	else
		nt_render();
}

static void handle_click(int lx, int ly)
{
	if (off_cur_mode == MODE_DEMOS && dm_present) {
		(void)dm_click(lx, ly);
		return;
	}

	int ty = GA_TITLE_H + 4;
	for (int i = 0; i < 4; i++) {
		if (ga_in(lx, ly, 10 + i * 74, ty, 68, 20)) {
			off_cur_mode = i;
			ch_editing = 0;
			return;
		}
	}

	if (off_cur_mode == MODE_WRITE)
		wr_click(lx, ly);
	else if (off_cur_mode == MODE_DEMOS)
		(void)dm_click(lx, ly);
	else if (off_cur_mode == MODE_CHARTS)
		ch_click(lx, ly);
	else
		nt_click(lx, ly);
}

static void handle_key(int ch)
{
	if (ch == 27) {
		if (off_cur_mode == MODE_DEMOS && dm_present) {
			dm_present = 0;
			return;
		}
		if (off_cur_mode == MODE_CHARTS && ch_editing) {
			ch_editing = 0;
			return;
		}
		ser_puts("[OFFICE] exit\n");
		m4k_exit(0);
	}
	if (off_cur_mode == MODE_DEMOS && dm_present) {
		(void)dm_key(ch);
		return;
	}
	if (ch == 19) { /* Ctrl+S quick save */
		if (off_cur_mode == MODE_WRITE) wr_save();
		else if (off_cur_mode == MODE_CHARTS) ch_save_csv();
		else if (off_cur_mode == MODE_NOTES) nt_save_cur();
		return;
	}
	if (off_cur_mode == MODE_WRITE)
		wr_key(ch);
	else if (off_cur_mode == MODE_DEMOS)
		(void)dm_key(ch);
	else if (off_cur_mode == MODE_CHARTS)
		(void)ch_key(ch);
	else
		nt_key(ch);
}

void _start(void)
{
	ser_puts("[OFFICE] starting\n");
	load_startup_tab();
	off_app.title = mode_titles[off_cur_mode & 3];
	off_app.stride = 640;
	off_app.buf = ga_surface_pixels(640, 480);
	if (ga_init(&off_app) != 0) {
		ser_puts("[OFFICE] copland not ready\n");
		m4k_exit(1);
	}
	ga_bind_source(off_app);
	ga_enable_resize(&off_app, OFF_W, OFF_H, 640, 480);

	if (wr_load() < 0)
		wr_init_default();
	dm_init_default();
	ch_init_default();
	nt_load_all();
	off_set_status("Ready");

	render();
	ga_flip(&off_app);
	ser_puts("[OFFICE] ready\n");

	uint32_t prev_btn = 0;
	for (;;) {
		if (ga_dead(&off_app))
			break;
		int dirty = 0;
		if (ga_sync_resize(&off_app) || ga_theme_changed(&off_app))
			dirty = 1;

		int32_t mx = 0, my = 0;
		uint32_t mb = 0;
		if (ga_mouse(&mx, &my, &mb)) {
			if ((mb & 1u) && !(prev_btn & 1u)) {
				handle_click((int)mx, (int)my);
				dirty = 1;
			}
			prev_btn = mb;
		}

		int ch;
		int pend = 0, cx = 0;
		while ((ch = ga_getkey(&off_app)) >= 0) {
			if (pend == 1) { cx = ch; pend = 2; continue; }
			if (pend == 2) {
				handle_click(cx, ch);
				dirty = 1;
				pend = 0;
				continue;
			}
			if (ch == 0xF1 || ch == 0xF2) { pend = 1; continue; }
			handle_key(ch);
			dirty = 1;
		}

		if (dirty) {
			render();
			ga_flip(&off_app);
		}
		m4k_sleep(32);
	}
	m4k_exit(0);
}
