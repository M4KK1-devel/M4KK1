/*
 * ==== AUTONOMOUS — Week 2 Horizontal Blueprint Editor ====
 * M4KK1 4P1 - usr/src/cmd/autonomous_gui.c
 * Description: Week 2 (9.jpg) horizontal node-graph automation editor:
 *              - Left Node Library: Start.1, Start.2, Start.3, NOT.1, XOR.1
 *                miniature draggable/clickable node cards.
 *              - Top Toolbar: < | > history, Save, Run status badge.
 *              - Horizontal Blueprint Canvas (Left -> Right):
 *                  [At 05:20 AM & On Tuesday]
 *                     ├──> [Opened Terminal]  ──> [Run Shell]
 *                     ├──> [Opened Turing]    ──┐
 *                     └──> [Check Calendar] ──┼─(True)──> [Sync & Notify]
 *                                             └─(False)─> (Idle)
 *              - Bottom-Right Minimap + Run (>), Zoom (+/-), Fit ([]) bar.
 *              Persists schedule state to /export/cfg/autonomous.cfg (no O_TRUNC).
 *
 * Contract:
 *   Surface: 484 x 340 (exact width 484; resizable up to 680 x 440)
 *   Mailbox: 0x0404F000u, magic 0x41555431u ("AUT1")
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"

int out_fd = 1;
char cwd[256] = "/";

#define AUT_W         484
#define AUT_H         340
#define AUT_MAX_W     680
#define AUT_MAX_H     440
#define AUT_MB_ADDR   0x0404F000u
#define AUT_MB_MAGIC  0x41555431u   /* "AUT1" */

#define AUT_PAL_W     74
#define AUT_TBAR_H    24
#define AUT_CFG_PATH  "/export/cfg/autonomous.cfg"
#define AUT_LOG_PATH  "/export/cfg/autonomous.log"

static struct ga_app app = {
	.w = AUT_W, .h = AUT_H,
	.mb_addr = AUT_MB_ADDR, .mb_magic = AUT_MB_MAGIC,
	.title = "Autonomous",
};

struct aut_pal_item {
	const char *label;
	uint32_t accent;
};

static const struct aut_pal_item palette[5] = {
	{ "Start.1", 0x000A84FFu },
	{ "Start.2", 0x0032ADE6u },
	{ "Start.3", 0x0030D158u },
	{ "NOT.1",   0x00FF9F0Au },
	{ "XOR.1",   0x00BF5AF2u }
};

struct aut_node {
	int x, y, w, h;
	const char *line1;
	const char *line2;
	uint32_t accent;
	int enabled;
	int fired;
};

/* Exact 9.jpg horizontal blueprint nodes (relative to canvas origin) */
static struct aut_node nodes[6] = {
	/* 0: Left combined trigger gate */
	{ 12,  76, 114, 60, "At 05:20 AM &", "On Tuesday",    0x000A84FFu, 1, 1 },
	/* 1..3: Middle action / check column */
	{ 154, 20, 114, 42, "Opened Terminal", "triggered",   0x0030D158u, 1, 1 },
	{ 154, 82, 114, 42, "Opened Turing",   "triggered",   0x0032ADE6u, 1, 1 },
	{ 154, 144, 114, 48, "Check Calendar", "triggered",   0x00FF9F0Au, 1, 1 },
	/* 4..5: Right output targets */
	{ 300, 24,  96, 40, "Term Ready",      "exit 0",      0x005E5CE6u, 1, 1 },
	{ 300, 102, 96, 44, "Sync & Alert",    "Executed",    0x00BF5AF2u, 1, 1 }
};

static int sel_pal = 0;
static int sel_node = 0;
static int cal_branch = 1;       /* 1 = True branch active, 0 = False branch */
static int zoom_pct = 100;       /* 75..130 */
static int pan_x = 0;            /* horizontal pan offset */
static int pan_y = 0;            /* vertical pan offset */
static int run_count = 1;
static int run_flash = 0;
static char status_msg[56] = "Blueprint ready - click Run (>) or nodes";

static void aut_copy(char *dst, const char *src, int cap)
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

static void aut_append(char *dst, const char *src, int cap)
{
	int i = ga_strlen(dst);
	int j = 0;
	while (src && src[j] && i < cap - 1)
		dst[i++] = src[j++];
	dst[i] = '\0';
}

static void aut_ensure_dir(const char *path)
{
	int fd = musr_sc_open(path, 0);
	if (fd >= 0) {
		musr_sc_close(fd);
		return;
	}
	musr_sc_mkdir(path);
}

static void aut_save_cfg(void)
{
	char buf[256];
	char num[12];
	buf[0] = '\0';
	aut_append(buf, "schedule=weekday_0520\ncal_branch=", 256);
	aut_append(buf, cal_branch ? "true\n" : "false\n", 256);
	aut_append(buf, "runs=", 256);
	ga_itoa(run_count, num);
	aut_append(buf, num, 256);
	aut_append(buf, "\nnodes=", 256);
	for (int i = 0; i < 6; i++)
		aut_append(buf, nodes[i].enabled ? "1" : "0", 256);
	aut_append(buf, "\n", 256);

	aut_ensure_dir("/export");
	aut_ensure_dir("/export/cfg");
	int fd = musr_sc_open(AUT_CFG_PATH, 0x102);
	if (fd < 0)
		fd = musr_sc_open(AUT_CFG_PATH, 0x01);
	if (fd >= 0) {
		musr_sc_write(fd, buf, ga_strlen(buf));
		musr_sc_close(fd);
	}
}

static void aut_run_graph(void)
{
	run_count++;
	run_flash = 3;
	nodes[0].fired = nodes[0].enabled;
	nodes[1].fired = nodes[0].fired && nodes[1].enabled;
	nodes[2].fired = nodes[0].fired && nodes[2].enabled;
	nodes[3].fired = nodes[0].fired && nodes[3].enabled;
	nodes[4].fired = nodes[1].fired && nodes[4].enabled;
	nodes[5].fired = (nodes[2].fired || (nodes[3].fired && cal_branch)) && nodes[5].enabled;

	aut_save_cfg();

	/* Post desktop notification matching 8.jpg ("Autonomous: Executed") */
	{
		struct m4k_bus_notification bn;
		memset(&bn, 0, sizeof(bn));
		bn.id = 9101u;
		bn.flags = M4K_NOTIFY_F_DONE;
		musr_strncpy(bn.app, "Autonomous", sizeof(bn.app) - 1);
		musr_strncpy(bn.title, "Autonomous: Executed", sizeof(bn.title) - 1);
		musr_strncpy(bn.body, cal_branch ? "Weekday 05:20 -> True path OK"
		                                 : "Weekday 05:20 -> False path OK",
		             sizeof(bn.body) - 1);
		(void)m4k_notify_post(&bn);
	}

	char num[12];
	ga_itoa(run_count, num);
	status_msg[0] = '\0';
	aut_append(status_msg, "Executed graph #", 56);
	aut_append(status_msg, num, 56);
	aut_append(status_msg, cal_branch ? " (Calendar=True)" : " (Calendar=False)", 56);
	ser_puts("[AUTO] graph executed\n");
}

/* Draw smooth orthogonal wire from (x0,y0) -> (x1,y1) */
static void draw_wire(int x0, int y0, int x1, int y1, uint32_t col)
{
	int st = ga_stride(&app);
	int mid = (x0 + x1) / 2;
	int lx = x0 < mid ? x0 : mid;
	int lw = x0 < mid ? (mid - x0) : (x0 - mid);
	ua_hline(app.buf, st, app.h, lx, y0, lw + 1, col);
	ua_hline(app.buf, st, app.h, lx, y0 + 1, lw + 1, col);

	int ty = y0 < y1 ? y0 : y1;
	int th = y0 < y1 ? (y1 - y0) : (y0 - y1);
	ua_vline(app.buf, st, app.h, mid, ty, th + 1, col);
	ua_vline(app.buf, st, app.h, mid + 1, ty, th + 1, col);

	int rx = mid < x1 ? mid : x1;
	int rw = mid < x1 ? (x1 - mid) : (mid - x1);
	ua_hline(app.buf, st, app.h, rx, y1, rw + 1, col);
	ua_hline(app.buf, st, app.h, rx, y1 + 1, rw + 1, col);
}

static int scale_v(int v)
{
	return (v * zoom_pct) / 100;
}

static void render(void)
{
	int st = ga_stride(&app);
	int w = app.w, h = app.h;
	int body_y = GA_TITLE_H;
	int can_x = AUT_PAL_W;
	int can_y = body_y + AUT_TBAR_H;
	int can_w = w - can_x;
	int can_h = h - can_y;

	ga_rect(&app, 0, 0, w, h, UA_WINDOW_BG);
	ga_chrome(&app, "Autonomous");

	/* ── Left Node Library Palette (Start.1/2/3, NOT.1, XOR.1) ── */
	ga_rect(&app, 0, body_y, AUT_PAL_W, h - body_y, UA_SIDEBAR);
	ua_vline(app.buf, st, h, AUT_PAL_W - 1, body_y, h - body_y, UA_SEP);
	for (int i = 0; i < 5; i++) {
		int ry = body_y + 8 + i * 58;
		int active = (i == sel_pal);
		ua_fill_round(app.buf, st, h, 8, ry, AUT_PAL_W - 16, 36, 5,
		              active ? UA_BLUE_TINT2 : UA_WELL);
		ua_stroke_round(app.buf, st, h, 8, ry, AUT_PAL_W - 16, 36, 5,
		                active ? palette[i].accent : UA_SEP_STRONG);
		/* Mini node header bar + input/output pin dots */
		ga_rect(&app, 10, ry + 2, AUT_PAL_W - 20, 4, palette[i].accent);
		ua_disc(app.buf, st, h, 8, ry + 18, 2, palette[i].accent, UA_LABEL);
		ua_disc(app.buf, st, h, AUT_PAL_W - 9, ry + 18, 2, palette[i].accent, UA_LABEL);
		ga_str_clip(&app, 12, ry + 40, palette[i].label, 9,
		            active ? UA_LABEL : UA_LABEL2);
	}

	/* ── Top Canvas Toolbar (< | >, Save, Branch, Status) ── */
	ga_rect(&app, can_x, body_y, can_w, AUT_TBAR_H, UA_STATUS_BAR);
	ua_hline(app.buf, st, h, can_x, can_y - 1, can_w, UA_SEP);
	ga_button_state(&app, can_x + 6, body_y + 3, 20, 18, "<", GA_BTN_NORMAL, 0);
	ga_button_state(&app, can_x + 28, body_y + 3, 20, 18, ">", GA_BTN_NORMAL, 0);
	ga_button_state(&app, can_x + 54, body_y + 3, 44, 18, "Save", GA_BTN_NORMAL, 0);
	ga_button_state(&app, can_x + 104, body_y + 3, 86, 18,
	                cal_branch ? "Cal: True" : "Cal: False",
	                cal_branch ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	ga_str_clip(&app, can_x + 198, body_y + 8,
	            run_flash ? "EXECUTED!" : "Weekday 05:20", 16,
	            run_flash ? UA_GREEN : UA_LABEL2);

	/* ── Horizontal Blueprint Canvas (dotted grid) ── */
	ga_rect(&app, can_x, can_y, can_w, can_h, UA_WELL);
	for (int gy = can_y + 12; gy < h - 18; gy += 16)
		for (int gx = can_x + 12; gx < w - 8; gx += 16)
			ga_rect(&app, gx, gy, 1, 1, UA_SEP);

	/* Compute scaled & panned node positions */
	int nx[6], ny[6], nw[6], nh[6];
	for (int i = 0; i < 6; i++) {
		nx[i] = can_x + pan_x + scale_v(nodes[i].x);
		ny[i] = can_y + pan_y + scale_v(nodes[i].y);
		nw[i] = scale_v(nodes[i].w);
		nh[i] = scale_v(nodes[i].h);
	}

	/* Horizontal wires matching 9.jpg */
	uint32_t w_on = run_flash ? UA_GREEN : UA_BLUE;
	uint32_t w_off = UA_SEP_STRONG;
	/* Trigger (0) -> Terminal (1), Turing (2), Check Calendar (3) */
	draw_wire(nx[0] + nw[0], ny[0] + nh[0] / 3,     nx[1], ny[1] + nh[1] / 2,
	          nodes[1].fired ? w_on : w_off);
	draw_wire(nx[0] + nw[0], ny[0] + nh[0] / 2,     nx[2], ny[2] + nh[2] / 2,
	          nodes[2].fired ? w_on : w_off);
	draw_wire(nx[0] + nw[0], ny[0] + (nh[0] * 2) / 3, nx[3], ny[3] + nh[3] / 2,
	          nodes[3].fired ? w_on : w_off);

	/* Terminal (1) -> Term Ready (4) */
	draw_wire(nx[1] + nw[1], ny[1] + nh[1] / 2, nx[4], ny[4] + nh[4] / 2,
	          nodes[4].fired ? w_on : w_off);
	/* Turing (2) -> Sync & Alert (5) */
	draw_wire(nx[2] + nw[2], ny[2] + nh[2] / 2, nx[5], ny[5] + nh[5] / 3,
	          nodes[2].fired ? w_on : w_off);
	/* Check Calendar (3) True -> Sync & Alert (5) */
	draw_wire(nx[3] + nw[3], ny[3] + nh[3] / 3, nx[5], ny[5] + (nh[5] * 2) / 3,
	          (nodes[3].fired && cal_branch) ? UA_GREEN : w_off);
	/* Check Calendar (3) False branch stub */
	draw_wire(nx[3] + nw[3], ny[3] + (nh[3] * 3) / 4, w - 14, ny[3] + (nh[3] * 3) / 4,
	          (nodes[3].fired && !cal_branch) ? UA_ORANGE : w_off);

	/* True / False pin labels on Check Calendar output (9.jpg) */
	ga_str(&app, nx[3] + nw[3] + 4, ny[3] + nh[3] / 3 - 9, "True",
	       cal_branch ? UA_GREEN : UA_LABEL3);
	ga_str(&app, nx[3] + nw[3] + 4, ny[3] + (nh[3] * 3) / 4 - 9, "False",
	       !cal_branch ? UA_ORANGE : UA_LABEL3);

	/* Draw the 6 Blueprint Nodes */
	for (int i = 0; i < 6; i++) {
		int is_sel = (i == sel_node);
		uint32_t bg = nodes[i].enabled ? UA_WINDOW_BG : UA_FILL4;
		uint32_t rim = is_sel ? nodes[i].accent : UA_SEP_STRONG;
		ua_fill_round(app.buf, st, h, nx[i], ny[i], nw[i], nh[i], 6, bg);
		/* Accent header stripe */
		ua_fill_round(app.buf, st, h, nx[i], ny[i], nw[i], 10, 4,
		              nodes[i].enabled ? nodes[i].accent : UA_FILL1);
		ua_stroke_round(app.buf, st, h, nx[i], ny[i], nw[i], nh[i], 6, rim);
		if (is_sel)
			ua_stroke_round(app.buf, st, h, nx[i] - 1, ny[i] - 1,
			                nw[i] + 2, nh[i] + 2, 7, nodes[i].accent);

		/* Connection pin dots */
		if (i > 0)
			ua_disc(app.buf, st, h, nx[i], ny[i] + nh[i] / 2, 3,
			        nodes[i].fired ? UA_GREEN : UA_FILL1, UA_LABEL);
		if (i < 4)
			ua_disc(app.buf, st, h, nx[i] + nw[i], ny[i] + nh[i] / 2, 3,
			        nodes[i].fired ? UA_BLUE : UA_FILL1, UA_LABEL);

		/* Node text lines */
		int maxch = (nw[i] - 10) / 6;
		ga_str_clip(&app, nx[i] + 6, ny[i] + 14, nodes[i].line1, maxch, UA_LABEL);
		ga_str_clip(&app, nx[i] + 6, ny[i] + 27, nodes[i].line2, maxch,
		            nodes[i].fired ? UA_GREEN : UA_LABEL2);
		if (i == 0 && nh[i] >= 50)
			ga_str_clip(&app, nx[i] + 6, ny[i] + 42, "triggered", maxch, UA_BLUE);
	}

	/* ── Bottom-Right Minimap + Run/Zoom Controls (9.jpg) ── */
	int mm_w = 88, mm_h = 36;
	int mm_x = w - mm_w - 8;
	int mm_y = h - mm_h - 36;
	ua_fill_round(app.buf, st, h, mm_x, mm_y, mm_w, mm_h, 4, UA_WINDOW_BG);
	ua_stroke_round(app.buf, st, h, mm_x, mm_y, mm_w, mm_h, 4, UA_SEP_STRONG);
	for (int i = 0; i < 6; i++) {
		int mx = mm_x + 4 + (nodes[i].x * (mm_w - 10)) / 420;
		int my = mm_y + 4 + (nodes[i].y * (mm_h - 10)) / 220;
		ga_rect(&app, mx, my, 12, 5, nodes[i].accent);
	}

	/* Run (>), Zoom (+), Zoom (-), Fit ([]) bar directly under minimap */
	int ctl_y = h - 30;
	ga_button_state(&app, mm_x,      ctl_y, 22, 18, ">",  GA_BTN_PRESSED, 0);
	ga_button_state(&app, mm_x + 24, ctl_y, 20, 18, "+",  GA_BTN_NORMAL,  0);
	ga_button_state(&app, mm_x + 46, ctl_y, 20, 18, "-",  GA_BTN_NORMAL,  0);
	ga_button_state(&app, mm_x + 68, ctl_y, 20, 18, "[]", GA_BTN_NORMAL,  0);

	/* Bottom-left status text inside canvas */
	ga_str_clip(&app, can_x + 8, h - 14, status_msg, (mm_x - can_x - 14) / 6,
	            UA_LABEL2);
}

static void handle_click(int lx, int ly)
{
	int body_y = GA_TITLE_H;
	int can_x = AUT_PAL_W;
	int can_y = body_y + AUT_TBAR_H;
	int mm_w = 88;
	int mm_x = app.w - mm_w - 8;
	int ctl_y = app.h - 30;

	/* Left node palette click */
	if (lx < AUT_PAL_W && ly >= body_y) {
		int idx = (ly - (body_y + 8)) / 58;
		if (idx >= 0 && idx < 5) {
			sel_pal = idx;
			status_msg[0] = '\0';
			aut_append(status_msg, "Palette: ", 56);
			aut_append(status_msg, palette[idx].label, 56);
			aut_append(status_msg, " ready", 56);
		}
		return;
	}

	/* Top toolbar buttons */
	if (ly >= body_y && ly < can_y) {
		if (ga_in(lx, ly, can_x + 54, body_y + 3, 44, 18)) {
			aut_save_cfg();
			aut_copy(status_msg, "Saved to /export/cfg/autonomous.cfg", 56);
			return;
		}
		if (ga_in(lx, ly, can_x + 104, body_y + 3, 86, 18)) {
			cal_branch = !cal_branch;
			aut_run_graph();
			return;
		}
		return;
	}

	/* Bottom-right Run / Zoom / Fit controls */
	if (ga_in(lx, ly, mm_x, ctl_y, 22, 18)) {
		aut_run_graph();
		return;
	}
	if (ga_in(lx, ly, mm_x + 24, ctl_y, 20, 18)) {
		if (zoom_pct < 130) zoom_pct += 5;
		return;
	}
	if (ga_in(lx, ly, mm_x + 46, ctl_y, 20, 18)) {
		if (zoom_pct > 75) zoom_pct -= 5;
		return;
	}
	if (ga_in(lx, ly, mm_x + 68, ctl_y, 20, 18)) {
		zoom_pct = 100;
		pan_x = 0;
		pan_y = 0;
		return;
	}

	/* Blueprint node click: select & toggle enabled */
	for (int i = 0; i < 6; i++) {
		int nx = can_x + pan_x + scale_v(nodes[i].x);
		int ny = can_y + pan_y + scale_v(nodes[i].y);
		int nw = scale_v(nodes[i].w);
		int nh = scale_v(nodes[i].h);
		if (ga_in(lx, ly, nx, ny, nw, nh)) {
			if (sel_node == i)
				nodes[i].enabled = !nodes[i].enabled;
			sel_node = i;
			if (i == 3)
				cal_branch = !cal_branch;
			status_msg[0] = '\0';
			aut_append(status_msg, "Node: ", 56);
			aut_append(status_msg, nodes[i].line1, 56);
			aut_append(status_msg, nodes[i].enabled ? " [ON]" : " [OFF]", 56);
			return;
		}
	}
}

static int handle_wheel(int lx, int ly, int dz)
{
	(void)ly;
	if (dz == 0)
		return 0;
	if (lx < AUT_PAL_W) {
		int np = sel_pal + (dz > 0 ? 1 : -1);
		if (np < 0) np = 0;
		if (np > 4) np = 4;
		if (np == sel_pal)
			return 0;
		sel_pal = np;
		status_msg[0] = '\0';
		aut_append(status_msg, "Palette: ", 56);
		aut_append(status_msg, palette[sel_pal].label, 56);
		aut_append(status_msg, " ready", 56);
		return 1;
	}
	/* Over Blueprint canvas: wheel up zooms in, wheel down zooms out */
	int nz = zoom_pct + (dz < 0 ? 5 : -5);
	if (nz < 75) nz = 75;
	if (nz > 130) nz = 130;
	if (nz == zoom_pct)
		return 0;
	zoom_pct = nz;
	char num[12];
	ga_itoa(zoom_pct, num);
	status_msg[0] = '\0';
	aut_append(status_msg, "Canvas zoom: ", 56);
	aut_append(status_msg, num, 56);
	aut_append(status_msg, "%", 56);
	return 1;
}

void _start(void)
{
	ser_puts("[AUTO] starting (Week 2 Horizontal Blueprint)\n");
	app.stride = AUT_MAX_W;
	app.buf = ga_surface_pixels(AUT_MAX_W, AUT_MAX_H);
	if (ga_init(&app) != 0) {
		ser_puts("[AUTO] copland not ready\n");
		m4k_exit(1);
	}
	ga_enable_resize(&app, AUT_W, AUT_H, AUT_MAX_W, AUT_MAX_H);
	ser_puts("[AUTO] surface ready\n");

	render();
	ga_flip(&app);

	uint32_t prev_btn = 0;
	for (;;) {
		if (ga_dead(&app))
			break;
		int dirty = 0;
		if (ga_sync_resize(&app) || ga_theme_changed(&app))
			dirty = 1;

		int32_t mx = 0, my = 0, dz = 0;
		uint32_t mbtn = 0;
		if (ga_mouse_ex(&app, &mx, &my, &mbtn, &dz)) {
			if ((mbtn & 1u) && !(prev_btn & 1u)) {
				handle_click((int)mx, (int)my);
				dirty = 1;
			}
			if (dz != 0 && handle_wheel((int)mx, (int)my, (int)dz))
				dirty = 1;
			prev_btn = mbtn;
		}

		int ch;
		int pend = 0, cx = 0;
		while ((ch = ga_getkey(&app)) >= 0) {
			if (pend == 1) { cx = ch; pend = 2; continue; }
			if (pend == 2) { handle_click(cx, ch); dirty = 1; pend = 0; continue; }
			if (ch == 0xF1 || ch == 0xF2) { pend = 1; continue; }
			if (ch == 'q' || ch == 27) {
				ser_puts("[AUTO] exit\n");
				m4k_exit(0);
			}
			if (ch == ' ' || ch == 'r' || ch == 'R') {
				aut_run_graph();
				dirty = 1;
			} else if (ch == 't' || ch == 'T') {
				cal_branch = !cal_branch;
				aut_run_graph();
				dirty = 1;
			} else if (ch == '+') {
				if (zoom_pct < 130) { zoom_pct += 5; dirty = 1; }
			} else if (ch == '-') {
				if (zoom_pct > 75) { zoom_pct -= 5; dirty = 1; }
			}
		}

		if (run_flash > 0) {
			run_flash--;
			dirty = 1;
		}
		if (dirty) {
			render();
			ga_flip(&app);
		}
		m4k_sleep(40);
	}
	m4k_exit(0);
}
