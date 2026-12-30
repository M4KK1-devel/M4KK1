/*
 * M4KK1 4P1 - usr/src/cmd/pref_gui/main.c
 * Description: Week 2 System Preferences entry point, shared 21-item 5-group
 *              state, and event loop.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "pref.h"

int out_fd = 1;
char cwd[256] = "/";

struct ga_app app = {
	.w = PF_W, .h = PF_H,
	.mb_addr = PF_MB_ADDR, .mb_magic = PF_MB_MAGIC,
	.title = "Preferences",
};

int tab = PF_IT_APPEAR;     /* default to Appearance (12.jpg / 15.jpg) */
int nav_scroll = 0;
int pane_scroll = 0;
int wp_theme;
char wp_dyn_name[48];
int ui_dark;
int mouse_speed = 3;
int sound_vol = 6;
int sound_mute;
char account_name[16] = "makk1";
char input_tmp[16];
uint32_t anim_tick;
char pf_status[64] = "Persists to /etc/m4kk1.conf";

struct pf_m4k_cfg cfg;

char m4v_files[PF_MAX_M4V][32];
int m4v_count;

uint32_t st_total_kb;
uint32_t st_used_kb;
uint32_t st_free_kb;
uint32_t st_prog_kb;
uint32_t st_dl_kb;
uint32_t st_files_kb;
uint32_t ram_total_kb;
uint32_t ram_used_kb;
char mount_src[32] = "ATA 0 (YAFS /)";

uint32_t net_up;
uint32_t net_ip;
uint32_t net_mask;
uint32_t net_gw;

int rename_mode;
int rename_len;

/* Exact 12.jpg 5-group sidebar items */
const struct pf_nav_item nav_items[PF_ITEMS] = {
	/* Group 0 */
	{ "User",                0 },
	{ "Config Files",        0 },
	/* Group 1 */
	{ "Appearance",          1 },
	{ "Quick Control",       1 },
	{ "Notification",        1 },
	{ "Search",              1 },
	{ "Region & Lang",       1 },
	{ "Date, Time & Temp",   1 },
	/* Group 2 */
	{ "Network",             2 },
	{ "Bluetooth",           2 },
	{ "Proxy",               2 },
	{ "Power",               2 },
	{ "Display",             2 },
	{ "Mouse & Touchpad",    2 },
	{ "Wacom Tablet",        2 },
	{ "Printer",             2 },
	/* Group 3 */
	{ "Dev & Automation",    3 },
	{ "SSH",                 3 },
	{ "Privacy & Invis",     3 },
	/* Group 4 */
	{ "Detail Preference",   4 },
	{ "This Machine",        4 }
};

const struct pf_wall_stop pf_wall[PF_NSTATIC] = {
	UA_WALLPAPER_TABLE
};

const char *const dyn_labels[PF_NDYN_BUILTIN] = {
	"Aurora", "Wave", "Solar"
};

const char *const dyn_keys[PF_NDYN_BUILTIN] = {
	"aurora", "wave", "solar"
};

static void pf_ensure_dir(const char *path)
{
	int fd = musr_sc_open(path, 0);
	if (fd >= 0) {
		musr_sc_close(fd);
		return;
	}
	musr_sc_mkdir(path);
}

void _start(void)
{
	ser_puts("[PREF] starting (Week 2 Settings)\n");
	app.stride = 640;
	app.buf = ga_surface_pixels(640, 480);
	if (ga_init(&app) != 0) {
		ser_puts("[PREF] copland not ready\n");
		m4k_exit(1);
	}
	ga_enable_resize(&app, PF_W, PF_H, 640, 480);
	pf_ensure_dir("/etc");
	pf_ensure_dir("/export");
	pf_ensure_dir("/export/cfg");
	pf_ensure_dir("/export/cfg/pref");
	pf_ensure_dir("/export/wallpapers");

	m4kk1_conf_defaults();
	scan_wallpapers();
	load_all();
	m4kk1_conf_load();
	poll_storage();
	poll_network();
	shm_set_ui_theme((uint32_t)ui_dark);
	ser_puts("[PREF] surface ready\n");

	pf_render();
	ga_flip(&app);

	uint32_t prev_btns = 0;

	for (;;) {
		if (ga_dead(&app)) break;
		int ch;
		int dirty = 0;

		if (ga_sync_resize(&app) || ga_theme_changed(&app)) {
			ui_dark = (int)shm_ui_theme();
			dirty = 1;
		}

		{
			int32_t mx = 0, my = 0, dz = 0;
			uint32_t btns = 0;
			if (ga_mouse_ex(&app, &mx, &my, &btns, &dz)) {
				if ((btns & 1) && !(prev_btns & 1)) {
					pf_click((int)mx, (int)my);
					dirty = 1;
				}
				if (dz != 0 && pf_wheel((int)mx, (int)my, (int)dz))
					dirty = 1;
				prev_btns = btns;
			}
		}

		int pend = 0, cx = 0;
		while ((ch = ga_getkey(&app)) >= 0) {
			if (pend == 1) { cx = ch; pend = 2; continue; }
			if (pend == 2) { pf_click(cx, ch); dirty = 1; pend = 0; continue; }
			if (ch == 0xF1 || ch == 0xF2) { pend = 1; continue; }
			pf_handle_key(ch, &dirty);
		}

		if (dirty) {
			pf_render();
			if (rename_mode) {
				int ry = app.h - 28;
				ga_rect(&app, PF_TAB_W + 10, ry, app.w - PF_TAB_W - 20, 18, UA_WELL);
				ua_stroke_round(app.buf, ga_stride(&app), app.h,
				                PF_TAB_W + 10, ry, app.w - PF_TAB_W - 20, 18,
				                4, UA_BLUE);
				ga_str(&app, PF_TAB_W + 14, ry + 5, "Rename: ", UA_LABEL2);
				input_tmp[rename_len] = '\0';
				ga_str(&app, PF_TAB_W + 64, ry + 5, input_tmp, UA_LABEL);
				ga_char(&app, PF_TAB_W + 64 + rename_len * 6, ry + 5, '_', UA_BLUE);
			}
			ga_flip(&app);
		}
		m4k_sleep(35);
	}
	m4k_exit(0);
}
