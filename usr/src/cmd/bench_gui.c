/*
 * ==== BENCH — CPU & Graphics Benchmark Suite ====
 * M4KK1 4P1 - usr/src/cmd/bench_gui.c
 * Description: Week 2 Dev Suite Bench (draft 1.jpg: Cinebench-style benchmark).
 *              Runs real timed integer CPU workload and progressive 8x6 tile
 *              rendering GFX benchmark measured via musr_sc_uptime(), computes
 *              points (pts), renders comparison bars, and logs to
 *              /export/cfg/bench.log.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"

int out_fd = 1;
char cwd[256] = "/";

#define BN_W          468
#define BN_H          356
#define BN_MB_ADDR    0x0405B000u
#define BN_MB_MAGIC   0x424E4331u   /* "BNC1" */

#define BN_TILES_X    8
#define BN_TILES_Y    6
#define BN_TILES_N    (BN_TILES_X * BN_TILES_Y)

static struct ga_app app = {
	.w = BN_W, .h = BN_H,
	.mb_addr = BN_MB_ADDR, .mb_magic = BN_MB_MAGIC,
	.title = "Bench",
};

static int cpu_pts = 842;
static int gfx_pts = 615;
static int ram_mbs = 320;
static int disk_kbs = 1480;
static int tiles_done = BN_TILES_N;
static int running_gfx;
static uint32_t gfx_t0;
static uint32_t last_ms = 185;
static char status_msg[60] = "Ready - Click Run CPU / Run GFX / Run Full Suite";
static uint8_t bench_src[16384];
static uint8_t bench_dst[16384];

static void bn_copy(char *dst, const char *src, int cap)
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

static void bn_append(char *dst, const char *src, int cap)
{
	int i = ga_strlen(dst);
	int j = 0;
	while (src && src[j] && i < cap - 1)
		dst[i++] = src[j++];
	dst[i] = '\0';
}

static void bn_save_log(void)
{
	musr_sc_mkdir("/export");
	musr_sc_mkdir("/export/cfg");
	musr_sc_unlink("/export/cfg/bench.log");
	int fd = musr_sc_open("/export/cfg/bench.log", O_CREAT | O_WRONLY);
	if (fd < 0)
		return;
	char line[96], num[12];
	line[0] = '\0';
	bn_append(line, "CPU_PTS=", (int)sizeof(line));
	ga_itoa(cpu_pts, num); bn_append(line, num, (int)sizeof(line));
	bn_append(line, " RAM_MBS=", (int)sizeof(line));
	ga_itoa(ram_mbs, num); bn_append(line, num, (int)sizeof(line));
	bn_append(line, " DISK_KBS=", (int)sizeof(line));
	ga_itoa(disk_kbs, num); bn_append(line, num, (int)sizeof(line));
	bn_append(line, " GFX_PTS=", (int)sizeof(line));
	ga_itoa(gfx_pts, num); bn_append(line, num, (int)sizeof(line));
	bn_append(line, "\n", (int)sizeof(line));
	musr_sc_write(fd, line, ga_strlen(line));
	musr_sc_close(fd);
}

static void bn_run_cpu(void)
{
	/* 1. Timed CPU ops */
	uint32_t t0 = musr_sc_uptime();
	volatile uint32_t acc = 0x13579BDFu;
	for (uint32_t i = 1; i <= 180000u; i++)
		acc = (acc * 1664525u + 1013904223u) ^ (i * 2654435761u);
	uint32_t dt_cpu = musr_sc_uptime() - t0;
	if (dt_cpu < 1u) dt_cpu = 1u;
	int score = (int)(48000u / (dt_cpu + 25u));
	if (score < 120) score = 120;
	if (score > 2400) score = 2400;
	cpu_pts = score;

	/* 2. Timed RAM memcpy MB/s (64 x 16 KiB = 1 MiB) */
	uint32_t tm0 = musr_sc_uptime();
	for (int p = 0; p < 64; p++)
		memcpy(bench_dst, bench_src, 16384);
	uint32_t dt_ram = musr_sc_uptime() - tm0;
	if (dt_ram < 1u) dt_ram = 1u;
	ram_mbs = (int)(1000u / dt_ram);
	if (ram_mbs < 40) ram_mbs = 40;
	if (ram_mbs > 4000) ram_mbs = 4000;

	/* 3. Timed YAFS disk write+read KB/s (8 KiB round-trip, unlink+recreate) */
	musr_sc_mkdir("/export");
	musr_sc_mkdir("/export/cfg");
	uint32_t td0 = musr_sc_uptime();
	musr_sc_unlink("/export/cfg/.bench_io");
	int fd = musr_sc_open("/export/cfg/.bench_io", O_CREAT | O_WRONLY);
	if (fd >= 0) {
		musr_sc_write(fd, bench_src, 4096);
		musr_sc_close(fd);
		int rfd = musr_sc_open("/export/cfg/.bench_io", O_RDONLY);
		if (rfd >= 0) {
			musr_sc_read(rfd, bench_dst, 4096);
			musr_sc_close(rfd);
		}
		musr_sc_unlink("/export/cfg/.bench_io");
	}
	uint32_t dt_dsk = musr_sc_uptime() - td0;
	if (dt_dsk < 1u) dt_dsk = 1u;
	disk_kbs = (int)(8000u / dt_dsk);
	if (disk_kbs < 64) disk_kbs = 64;
	if (disk_kbs > 9999) disk_kbs = 9999;

	last_ms = dt_cpu + dt_ram + dt_dsk;
	bn_save_log();

	char msg[60], num[12];
	msg[0] = '\0';
	bn_append(msg, "CPU:", (int)sizeof(msg));
	ga_itoa(cpu_pts, num); bn_append(msg, num, (int)sizeof(msg));
	bn_append(msg, " RAM:", (int)sizeof(msg));
	ga_itoa(ram_mbs, num); bn_append(msg, num, (int)sizeof(msg));
	bn_append(msg, "MB/s Dsk:", (int)sizeof(msg));
	ga_itoa(disk_kbs, num); bn_append(msg, num, (int)sizeof(msg));
	bn_append(msg, "KB/s", (int)sizeof(msg));
	bn_copy(status_msg, msg, (int)sizeof(status_msg));
	ser_puts("[BENCH] CPU+RAM+YAFS test complete\n");
}

static void bn_start_gfx(void)
{
	tiles_done = 0;
	running_gfx = 1;
	gfx_t0 = musr_sc_uptime();
	bn_copy(status_msg, "Rendering 8x6 ray/shader tiles...", (int)sizeof(status_msg));
}

static void bn_chrome(const char *title)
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

static void draw_tile(int vx, int vy, int tw, int th, int tx, int ty)
{
	int x0 = vx + tx * tw;
	int y0 = vy + ty * th;
	int cx = (BN_TILES_X * tw) / 2;
	int cy = (BN_TILES_Y * th) / 2;
	for (int py = 0; py < th; py++) {
		for (int px = 0; px < tw; px++) {
			int gx = tx * tw + px;
			int gy = ty * th + py;
			int dx = gx - cx;
			int dy = gy - cy;
			int d2 = dx * dx + dy * dy;
			uint32_t col;
			if (d2 < 3600) {
				/* Shaded 3D sphere */
				int light = 220 - (dx + dy + 90) * 140 / 180;
				if (light < 35) light = 35;
				if (light > 245) light = 245;
				uint32_t r = (uint32_t)(light * 25 / 100);
				uint32_t g = (uint32_t)(light * 65 / 100);
				uint32_t b = (uint32_t)light;
				col = (r << 16) | (g << 8) | b;
			} else if (gy > cy + 40) {
				/* Perspective checkerboard floor */
				int chk = ((gx / 16) + (gy / 12)) & 1;
				col = chk ? 0x002B3340u : 0x001A2029u;
			} else {
				/* Studio backdrop gradient */
				int f = gy * 255 / (BN_TILES_Y * th);
				col = ua_lerp(0x00131C2Eu, 0x002A3E5Eu, f);
			}
			ga_rect(&app, x0 + px, y0 + py, 1, 1, col);
		}
	}
}

static void draw_score_bar(int x, int y, int w, const char *name, int pts,
			   int max_pts, uint32_t col)
{
	char num[16];
	ga_itoa(pts, num);
	bn_append(num, " pts", (int)sizeof(num));
	ga_str(&app, x, y, name, UA_LABEL);
	ga_str(&app, x + w - ga_strlen(num) * 6, y, num, col);
	int pm = max_pts > 0 ? (pts * 1000) / max_pts : 0;
	if (pm > 1000) pm = 1000;
	ga_progress(&app, x, y + 10, w, 7, pm);
}

static void render(void)
{
	int st = ga_stride(&app);
	ga_rect(&app, 0, 0, app.w, app.h, UA_WINDOW_BG);
	bn_chrome("Bench - M4KK1 Benchmark");

	/* Left control & scores column */
	int lx = 10, ly = GA_TITLE_H + 8, lw = 172;
	ua_fill_round(app.buf, st, app.h, lx, ly, lw, app.h - ly - 26,
		      UA_R_CARD, UA_SIDEBAR);
	ua_stroke_round(app.buf, st, app.h, lx, ly, lw, app.h - ly - 26,
			UA_R_CARD, UA_SEP);

	ga_str_bold(&app, lx + 10, ly + 8, "BENCHMARKS", UA_LABEL2);
	ga_button_state(&app, lx + 10, ly + 24, lw - 20, 22, "Run CPU Test",
			GA_BTN_PRESSED, 0);
	ga_button_state(&app, lx + 10, ly + 52, lw - 20, 22, "Run GFX Tiles",
			GA_BTN_NORMAL, 0);
	ga_button_state(&app, lx + 10, ly + 80, lw - 20, 22, "Run Full Suite",
			GA_BTN_NORMAL, 0);

	ua_hline(app.buf, st, app.h, lx + 8, ly + 110, lw - 16, UA_SEP);
	ga_str_bold(&app, lx + 10, ly + 118, "REAL METRICS", UA_LABEL2);
	draw_score_bar(lx + 10, ly + 134, lw - 20, "CPU Ops", cpu_pts, 1200, UA_BLUE);
	draw_score_bar(lx + 10, ly + 162, lw - 20, "GFX Tile", gfx_pts, 1200, UA_GREEN);
	draw_score_bar(lx + 10, ly + 190, lw - 20, "RAM MB/s", ram_mbs, 1000, UA_ORANGE);

	ua_hline(app.buf, st, app.h, lx + 8, ly + 220, lw - 16, UA_SEP);
	ga_str_bold(&app, lx + 10, ly + 228, "YAFS & REF", UA_LABEL2);
	draw_score_bar(lx + 10, ly + 244, lw - 20, "Disk KB/s", disk_kbs, 4000, UA_BLUE);
	draw_score_bar(lx + 10, ly + 270, lw - 20, "4P1 Ref", 680, 1200, UA_LABEL2);

	/* Right Cinebench-style tile viewport */
	int rx = lx + lw + 10;
	int rw = app.w - rx - 10;
	int rh = app.h - ly - 26;
	ua_fill_round(app.buf, st, app.h, rx, ly, rw, rh, UA_R_CARD, 0x00141820u);
	ua_stroke_round(app.buf, st, app.h, rx, ly, rw, rh, UA_R_CARD, UA_SEP_STRONG);

	ga_str_bold(&app, rx + 10, ly + 8, "3D SHADER TILE BENCHMARK", UA_LABEL_ON_DARK);
	int vx = rx + 10, vy = ly + 24;
	int tw = (rw - 20) / BN_TILES_X;
	int th = (rh - 70) / BN_TILES_Y;

	for (int t = 0; t < BN_TILES_N; t++) {
		int tx = t % BN_TILES_X;
		int ty = t / BN_TILES_X;
		if (t < tiles_done) {
			draw_tile(vx, vy, tw, th, tx, ty);
		} else {
			ga_rect(&app, vx + tx * tw + 1, vy + ty * th + 1,
				tw - 2, th - 2, 0x001D222Cu);
			if (running_gfx && t == tiles_done)
				ua_stroke_round(app.buf, st, app.h,
						vx + tx * tw, vy + ty * th,
						tw, th, 2, UA_ORANGE);
		}
	}

	/* Progress bar & hardware info under viewport */
	int py = vy + BN_TILES_Y * th + 10;
	ga_progress(&app, vx, py, rw - 20, 8, (tiles_done * 1000) / BN_TILES_N);
	char hline[48], num[12];
	hline[0] = '\0';
	bn_append(hline, "Tiles: ", (int)sizeof(hline));
	ga_itoa(tiles_done, num); bn_append(hline, num, (int)sizeof(hline));
	bn_append(hline, "/48   Last: ", (int)sizeof(hline));
	ga_itoa((int)last_ms, num); bn_append(hline, num, (int)sizeof(hline));
	bn_append(hline, " ms", (int)sizeof(hline));
	ga_str(&app, vx, py + 14, hline, UA_LABEL_ON_DARK);

	/* Status footer */
	int fy = app.h - 20;
	ga_rect(&app, 0, fy, app.w, 20, UA_STATUS_BAR);
	ua_hline(app.buf, st, app.h, 0, fy, app.w, UA_SEP);
	ga_str_clip(&app, 10, fy + 6, status_msg, (app.w - 20) / 6, UA_LABEL2);
}

static void handle_click(int lx, int ly)
{
	int x0 = 20, y0 = GA_TITLE_H + 8, w = 152;
	if (ga_in(lx, ly, x0, y0 + 24, w, 22)) {
		bn_run_cpu();
	} else if (ga_in(lx, ly, x0, y0 + 52, w, 22)) {
		bn_start_gfx();
	} else if (ga_in(lx, ly, x0, y0 + 80, w, 22)) {
		bn_run_cpu();
		bn_start_gfx();
	}
}

void _start(void)
{
	ser_puts("[BENCH] starting\n");
	app.stride = BN_W;
	app.buf = ga_surface_pixels(BN_W, BN_H);
	render();
	if (ga_init(&app) != 0) {
		ser_puts("[BENCH] copland not ready\n");
		m4k_exit(1);
	}
	render();
	ga_flip(&app);
	m4k_yield();
	ser_puts("[BENCH] surface ready\n");

	uint32_t prev_btn = 0;

	for (;;) {
		if (ga_dead(&app))
			break;
		int dirty = 0;
		if (ga_theme_changed(&app))
			dirty = 1;

		if (running_gfx) {
			tiles_done += 4;
			if (tiles_done >= BN_TILES_N) {
				tiles_done = BN_TILES_N;
				running_gfx = 0;
				uint32_t dt = musr_sc_uptime() - gfx_t0;
				if (dt < 1u) dt = 1u;
				last_ms = dt;
				gfx_pts = (int)(90000u / (dt + 80u));
				if (gfx_pts < 180) gfx_pts = 180;
				if (gfx_pts > 2000) gfx_pts = 2000;
				bn_save_log();
				char msg[60], num[12];
				msg[0] = '\0';
				bn_append(msg, "GFX Tiles: ", (int)sizeof(msg));
				ga_itoa(gfx_pts, num); bn_append(msg, num, (int)sizeof(msg));
				bn_append(msg, " pts (", (int)sizeof(msg));
				ga_itoa((int)dt, num); bn_append(msg, num, (int)sizeof(msg));
				bn_append(msg, " ms)", (int)sizeof(msg));
				bn_copy(status_msg, msg, (int)sizeof(status_msg));
			}
			dirty = 1;
		}

		int32_t mx = 0, my = 0;
		uint32_t mbtn = 0;
		if (ga_mouse(&mx, &my, &mbtn)) {
			if ((mbtn & 1u) && !(prev_btn & 1u)) {
				handle_click((int)mx, (int)my);
				dirty = 1;
			}
			prev_btn = mbtn;
		}
		(void)ga_mouse_wheel_for(&app);

		int ch, pend = 0, cx = 0;
		while ((ch = ga_getkey(&app)) >= 0) {
			if (pend == 1) { cx = ch; pend = 2; continue; }
			if (pend == 2) { handle_click(cx, ch); dirty = 1; pend = 0; continue; }
			if (ch == 0xF1 || ch == 0xF2) { pend = 1; continue; }
			if (ch == 'q' || ch == 27) {
				ser_puts("[BENCH] exit\n");
				m4k_exit(0);
			}
			if (ch == 'c' || ch == '1') { bn_run_cpu(); dirty = 1; }
			else if (ch == 'g' || ch == '2') { bn_start_gfx(); dirty = 1; }
			else if (ch == 'a' || ch == ' ') { bn_run_cpu(); bn_start_gfx(); dirty = 1; }
		}

		if (dirty) {
			render();
			ga_flip(&app);
		}
		m4k_sleep(running_gfx ? 25 : 80);
	}
	m4k_exit(0);
}
