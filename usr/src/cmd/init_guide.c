/*
 * ==== INIT — M4KK1 Interactive Tour Guide ====
 * M4KK1 4P1 - usr/src/cmd/init_guide.c
 * Description: Week 2 Init Tour Guide app (draft 1.jpg: "导览 (Tour Guide),
 *              更改名称为 Init"). Guides new users through M4KK1 4P1 desktop,
 *              shortcuts, Files & Bypass, Vioxide/Dev Suite, and M2 Creative
 *              Suite with live quick-launch actions and completion persistence.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"

int out_fd = 1;
char cwd[256] = "/";

#define IG_W          476
#define IG_H          350
#define IG_MB_ADDR    0x04059000u
#define IG_MB_MAGIC   0x494E4931u   /* "INI1" */

#define IG_PAGES      5

static struct ga_app app = {
	.w = IG_W, .h = IG_H,
	.mb_addr = IG_MB_ADDR, .mb_magic = IG_MB_MAGIC,
	.title = "Init - Tour Guide",
};

static int page;
static int visited_mask = 1;
static char os_ver[48] = "M4KK1 4P1";
static char status_msg[56] = "Welcome! Use Next / Back, wheel, or keys 1-5";

static const char *page_titles[IG_PAGES] = {
	"1. Welcome", "2. Shortcuts", "3. Files & Bypass",
	"4. Dev Suite", "5. M2 Suite"
};

static void ig_copy(char *dst, const char *src, int cap)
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

static void ig_load_uname(void)
{
	struct utsname un;
	if (musr_sc_uname(&un) == 0 && un.release[0])
		ig_copy(os_ver, un.release, (int)sizeof(os_ver));
}

static void ig_mark_complete(void)
{
	visited_mask = 0x1F;
	musr_sc_mkdir("/export");
	musr_sc_mkdir("/export/cfg");
	musr_sc_unlink("/export/cfg/init_tour_done");
	int fd = musr_sc_open("/export/cfg/init_tour_done", O_CREAT | O_WRONLY);
	if (fd >= 0) {
		musr_sc_write(fd, "1\n", 2);
		musr_sc_close(fd);
	}
	ig_copy(status_msg, "Tour completed! Saved to /export/cfg/init_tour_done",
		(int)sizeof(status_msg));
}

static void ig_try_launch(const char *bin, const char *label)
{
	int fd = musr_sc_open(bin, O_RDONLY);
	if (fd < 0) {
		ig_copy(status_msg, "App binary not installed yet",
			(int)sizeof(status_msg));
		return;
	}
	musr_sc_close(fd);
	m4k_spawn_proc(bin);
	char m[56];
	int o = 0;
	const char *p = "Launched ";
	while (*p && o < 50) m[o++] = *p++;
	while (*label && o < 54) m[o++] = *label++;
	m[o] = '\0';
	ig_copy(status_msg, m, (int)sizeof(status_msg));
}

static void ig_chrome(const char *title)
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

/* Week 2 exact 1 : 1.25 : 1 geometric | V | mark (12 : 15 : 12) */
static void draw_hero_logo(int cx, int cy)
{
	ga_rect(&app, cx - 23, cy - 20, 12, 40, UA_LABEL);
	for (int r = 0; r < 28; r++) {
		int hw = (28 - r) * 7 / 28;
		ga_rect(&app, cx - hw, cy - 20 + r, hw * 2 + 1, 1, UA_BLUE);
	}
	ga_rect(&app, cx + 11, cy - 20, 12, 40, UA_LABEL);
}

static void draw_key_row(int x, int y, const char *key, const char *desc)
{
	int st = ga_stride(&app);
	ua_fill_round(app.buf, st, app.h, x, y, 86, 20, 5, UA_WINDOW_BG);
	ua_stroke_round(app.buf, st, app.h, x, y, 86, 20, 5, UA_BLUE);
	ga_str_bold(&app, x + 8, y + 6, key, UA_BLUE);
	ga_str(&app, x + 96, y + 6, desc, UA_LABEL);
}

static void render(void)
{
	int st = ga_stride(&app);
	ga_rect(&app, 0, 0, app.w, app.h, UA_WINDOW_BG);
	ig_chrome("Init - M4KK1 Tour Guide");

	/* Step progress pills */
	int py = GA_TITLE_H + 8;
	int pw = (app.w - 32) / IG_PAGES;
	for (int i = 0; i < IG_PAGES; i++) {
		int px = 8 + i * (pw + 4);
		ga_button_state(&app, px, py, pw, 20, page_titles[i],
				i == page ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	}

	/* Main content card */
	int cx = 12, cy = py + 28, cw = app.w - 24, ch = app.h - cy - 58;
	ua_fill_round(app.buf, st, app.h, cx, cy, cw, ch, UA_R_CARD, UA_SIDEBAR);
	ua_stroke_round(app.buf, st, app.h, cx, cy, cw, ch, UA_R_CARD, UA_SEP);

	if (page == 0) {
		draw_hero_logo(cx + cw / 2, cy + 48);
		ga_str2(&app, cx + cw / 2 - 102, cy + 80, "Welcome to M4KK1", UA_LABEL);
		ga_str(&app, cx + 28, cy + 112,
		       "A clean 4P1 UNIX-like OS built for speed, clarity,", UA_LABEL2);
		ga_str(&app, cx + 28, cy + 126,
		       "persistent YAFS storage, and a complete creative suite.", UA_LABEL2);
		char vline[64];
		vline[0] = '\0';
		const char *p = "System release: ";
		int o = 0;
		while (*p) vline[o++] = *p++;
		for (int i = 0; os_ver[i] && o < 60; i++) vline[o++] = os_ver[i];
		vline[o] = '\0';
		ga_str_bold(&app, cx + 28, cy + 154, vline, UA_BLUE);
		ga_str(&app, cx + 28, cy + 174,
		       "Logo metaphor: | V |  (1 : 1.25 : 1) = IV + I = 4P1 / M", UA_LABEL3);
	} else if (page == 1) {
		ga_str_bold(&app, cx + 16, cy + 12, "Essential Global Shortcuts", UA_LABEL);
		draw_key_row(cx + 16, cy + 32, "Sys + R",     "7x4 Launchpad & App Search");
		draw_key_row(cx + 16, cy + 58, "Sys + Space", "Window Overview & 2x2 Desktops");
		draw_key_row(cx + 16, cy + 84, "Alt + Tab",   "Dynamic Capsule App Switcher");
		draw_key_row(cx + 16, cy + 110,"Sys + L",     "Lock Screen & Card-Flip Login");
		draw_key_row(cx + 16, cy + 136,"Sys + T",     "Open Terminal (m4sh)");
		draw_key_row(cx + 16, cy + 162,"Sys + Z",     "Bypass Quick File Transfer");
	} else if (page == 2) {
		ga_str_bold(&app, cx + 16, cy + 14, "Files, Music Coverflow & Local Bypass",
			    UA_LABEL);
		ga_str(&app, cx + 16, cy + 36,
		       "- Multi-tab browser (~/Devel, ~/Music) + 5 color tags", UA_LABEL2);
		ga_str(&app, cx + 16, cy + 54,
		       "- Open ~/Music to browse albums with Coverflow + tracks", UA_LABEL2);
		ga_str(&app, cx + 16, cy + 72,
		       "- Double right-click any file for the compact Bypass ring:", UA_LABEL2);
		ua_fill_round(app.buf, st, app.h, cx + 30, cy + 96, 390, 56, 8, UA_WINDOW_BG);
		ua_stroke_round(app.buf, st, app.h, cx + 30, cy + 96, 390, 56, 8, UA_BLUE);
		ga_str_bold(&app, cx + 48, cy + 110, "[ Terminal ]   [ Archive ]   [ Add to Todo ]",
			    UA_BLUE);
		ga_str(&app, cx + 48, cy + 130,
		       "Instant local actions right around the selected file.", UA_LABEL2);
		ga_button_state(&app, cx + 16, cy + 166, 118, 22, "Launch Files",
				GA_BTN_PRESSED, 0);
	} else if (page == 3) {
		ga_str_bold(&app, cx + 16, cy + 14, "Vioxide (v11de) & Developer Suite",
			    UA_LABEL);
		ga_str(&app, cx + 16, cy + 34,
		       "Vioxide integrates 5 live panes: UI Renderer, Git Graph,", UA_LABEL2);
		ga_str(&app, cx + 16, cy + 48,
		       "Embedded QEMU Debug, Hex/Oct/Bin Viewer, and AI Plugin.", UA_LABEL2);
		ga_button_state(&app, cx + 16, cy + 74, 130, 24, "Open Vioxide", GA_BTN_PRESSED, 0);
		ga_button_state(&app, cx + 156, cy + 74, 130, 24, "Open Wiretrap", GA_BTN_NORMAL, 0);
		ga_button_state(&app, cx + 296, cy + 74, 130, 24, "Open Bench", GA_BTN_NORMAL, 0);
		ga_button_state(&app, cx + 16, cy + 110, 130, 24, "Open QEMU", GA_BTN_NORMAL, 0);
		ga_button_state(&app, cx + 156, cy + 110, 130, 24, "Autonomous", GA_BTN_NORMAL, 0);
		ga_button_state(&app, cx + 296, cy + 110, 130, 24, "Open Diff", GA_BTN_NORMAL, 0);
		ga_str(&app, cx + 16, cy + 152,
		       "Tip: Self-hosted PCC / CCF compiler runs natively in Terminal.",
		       UA_LABEL3);
	} else {
		ga_str_bold(&app, cx + 16, cy + 14, "M2 Creative Suite (M4KK1 Make)",
			    UA_LABEL);
		ga_str(&app, cx + 16, cy + 34,
		       "All 7 unified creative applications in one lightweight hub:", UA_LABEL2);
		ga_str(&app, cx + 24, cy + 56, "M2ovie     Video editor & effects", UA_LABEL);
		ga_str(&app, cx + 24, cy + 72, "M2edium    Digital painting canvas", UA_LABEL);
		ga_str(&app, cx + 24, cy + 88, "M2ontagem  DAW step sequencer & SB16 audio", UA_LABEL);
		ga_str(&app, cx + 24, cy + 104,"M2atte     Photo grading & exposure", UA_LABEL);
		ga_str(&app, cx + 24, cy + 120,"M2esh      3D wireframe modeling", UA_LABEL);
		ga_str(&app, cx + 24, cy + 136,"M2otif     Vector shape studio", UA_LABEL);
		ga_str(&app, cx + 24, cy + 152,"M2ake      Asset manager & previewer", UA_LABEL);
		ga_button_state(&app, cx + 290, cy + 148, 144, 24, "Launch M2 Suite",
				GA_BTN_PRESSED, 0);
	}

	/* Navigation row + interactive step progress bar */
	int ny = app.h - 48;
	visited_mask |= (1 << page);
	int vcnt = 0;
	for (int k = 0; k < IG_PAGES; k++)
		if (visited_mask & (1 << k)) vcnt++;
	ga_button_state(&app, 12, ny, 78, 22, "< Back",
			page > 0 ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);
	ga_progress(&app, 102, ny + 7, app.w - 230, 8, (vcnt * 1000) / IG_PAGES);
	if (page < IG_PAGES - 1) {
		ga_button_state(&app, app.w - 94, ny, 82, 22, "Next >",
				GA_BTN_PRESSED, 0);
	} else {
		ga_button_state(&app, app.w - 114, ny, 102, 22, "Finish Tour",
				GA_BTN_PRESSED, 0);
	}

	/* Status footer */
	int fy = app.h - 20;
	ga_rect(&app, 0, fy, app.w, 20, UA_STATUS_BAR);
	ua_hline(app.buf, st, app.h, 0, fy, app.w, UA_SEP);
	ga_str_clip(&app, 10, fy + 6, status_msg, (app.w - 20) / 6, UA_LABEL2);
}

static void handle_click(int lx, int ly)
{
	int py = GA_TITLE_H + 8;
	int pw = (app.w - 32) / IG_PAGES;
	for (int i = 0; i < IG_PAGES; i++) {
		int px = 8 + i * (pw + 4);
		if (ga_in(lx, ly, px, py, pw, 20)) {
			page = i;
			return;
		}
	}

	int cx = 12, cy = py + 28;
	if (page == 2 && ga_in(lx, ly, cx + 16, cy + 166, 118, 22)) {
		ig_try_launch("/bin/fm", "Files");
		return;
	}
	if (page == 3) {
		if (ga_in(lx, ly, cx + 16, cy + 74, 130, 24))
			ig_try_launch("/bin/altr", "Vioxide");
		else if (ga_in(lx, ly, cx + 156, cy + 74, 130, 24))
			ig_try_launch("/bin/wiretrap_gui", "Wiretrap");
		else if (ga_in(lx, ly, cx + 296, cy + 74, 130, 24))
			ig_try_launch("/bin/bench_gui", "Bench");
		else if (ga_in(lx, ly, cx + 16, cy + 110, 130, 24))
			ig_try_launch("/bin/qemu_gui", "QEMU-Forked");
		else if (ga_in(lx, ly, cx + 156, cy + 110, 130, 24))
			ig_try_launch("/bin/autonomous", "Autonomous");
		else if (ga_in(lx, ly, cx + 296, cy + 110, 130, 24))
			ig_try_launch("/bin/diff_gui", "Diff");
		return;
	}
	if (page == 4 && ga_in(lx, ly, cx + 290, cy + 148, 144, 24)) {
		ig_try_launch("/bin/m2_suite_gui", "M2 Suite");
		return;
	}

	int ny = app.h - 48;
	if (ga_in(lx, ly, 12, ny, 78, 22) && page > 0) {
		page--;
		return;
	}
	if (page < IG_PAGES - 1 && ga_in(lx, ly, app.w - 94, ny, 82, 22)) {
		page++;
		return;
	}
	if (page == IG_PAGES - 1 && ga_in(lx, ly, app.w - 114, ny, 102, 22)) {
		ig_mark_complete();
		return;
	}
}

void _start(void)
{
	ser_puts("[INIT_GUIDE] starting\n");
	app.stride = IG_W;
	app.buf = ga_surface_pixels(IG_W, IG_H);
	ig_load_uname();
	render();
	if (ga_init(&app) != 0) {
		ser_puts("[INIT_GUIDE] copland not ready\n");
		m4k_exit(1);
	}
	render();
	ga_flip(&app);
	m4k_yield();
	ser_puts("[INIT_GUIDE] surface ready\n");

	uint32_t prev_btn = 0;

	for (;;) {
		if (ga_dead(&app))
			break;
		int dirty = 0;
		if (ga_theme_changed(&app))
			dirty = 1;

		int32_t mx = 0, my = 0;
		uint32_t mbtn = 0;
		if (ga_mouse(&mx, &my, &mbtn)) {
			if ((mbtn & 1u) && !(prev_btn & 1u)) {
				handle_click((int)mx, (int)my);
				dirty = 1;
			}
			prev_btn = mbtn;
		}
		{
			int wdz = ga_mouse_wheel_for(&app);
			if (wdz != 0) {
				int np = page + (wdz > 0 ? 1 : -1);
				if (np >= 0 && np < IG_PAGES && np != page) {
					page = np;
					dirty = 1;
				}
			}
		}

		int ch, pend = 0, cx = 0;
		while ((ch = ga_getkey(&app)) >= 0) {
			if (pend == 1) { cx = ch; pend = 2; continue; }
			if (pend == 2) { handle_click(cx, ch); dirty = 1; pend = 0; continue; }
			if (ch == 0xF1 || ch == 0xF2) { pend = 1; continue; }
			if (ch == 'q' || ch == 27) {
				ser_puts("[INIT_GUIDE] exit\n");
				m4k_exit(0);
			}
			if (ch >= '1' && ch <= '5') {
				page = ch - '1';
				dirty = 1;
			} else if (ch == '.' || ch == ' ' || ch == '\n' || ch == '\r') {
				if (page + 1 < IG_PAGES) page++;
				else ig_mark_complete();
				dirty = 1;
			} else if (ch == ',' || ch == 8) {
				if (page > 0) page--;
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
