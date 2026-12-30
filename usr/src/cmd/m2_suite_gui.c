/*
 * ==== M2 SUITE — M4KK1 Make Creative Suite (7-in-1 Studio) ====
 * M4KK1 4P1 - usr/src/cmd/m2_suite_gui.c
 * Description: Week 2 M2 Creative Suite (draft 1.jpg):
 *   Tab 0 - M2ake:     Unified asset hub & studio launcher
 *   Tab 1 - M2ovie:    Video editor & timeline (DaVinci/AE class)
 *   Tab 2 - M2edium:   Interactive digital painting canvas (Photoshop class)
 *   Tab 3 - M2ontagem: DAW 4x8 step sequencer & SB16 playback (FL/Audition)
 *   Tab 4 - M2atte:    Photo grading with Exposure/Contrast/Warmth (Lightroom)
 *   Tab 5 - M2esh:     3D wireframe modeler with integer rotation (Blender)
 *   Tab 6 - M2otif:    Vector shape & bezier node studio (Illustrator)
 * Reads optional /tmp/.m4_m2_tab (0..6) on startup to open directly to a tool.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"

int out_fd = 1;
char cwd[256] = "/";

#define M2_W          592
#define M2_H          400
#define M2_MB_ADDR    0x0405C000u
#define M2_MB_MAGIC   0x4D325331u   /* "M2S1" */

#define M2_TABS       7

static struct ga_app app = {
	.w = M2_W, .h = M2_H,
	.mb_addr = M2_MB_ADDR, .mb_magic = M2_MB_MAGIC,
	.title = "M2 Suite",
};

static int tab;
static const char *tab_names[M2_TABS] = {
	"M2ake", "M2ovie", "M2edium", "M2ontagem", "M2atte", "M2esh", "M2otif"
};
static char status_msg[64] = "M2 Creative Suite (M4KK1 Make) - Keys 1-7 switch studio";

/* Tab 0 (M2ake): asset scan */
static char assets[10][28];
static int asset_cnt;

/* Tab 1 (M2ovie): timeline */
static int mv_frame = 24;
static int mv_grade; /* 0=Natural, 1=Cinema, 2=Noir */

/* Tab 2 (M2edium): interactive paint canvas (52x30 cells) */
#define PT_CW 52
#define PT_CH 30
static uint8_t paint_grid[PT_CH][PT_CW];
static int paint_col = 1;
static const uint32_t paint_pal[6] = {
	0x00FFFFFFu, 0x000A84FFu, 0x0034C759u,
	0x00FF9500u, 0x00FF3B30u, 0x001D1D1Fu
};

/* Tab 3 (M2ontagem): 4x8 DAW step sequencer */
static uint8_t daw_pat[4][8] = {
	{ 1, 0, 0, 0, 1, 0, 0, 0 }, /* Kick */
	{ 0, 0, 1, 0, 0, 0, 1, 0 }, /* Snare */
	{ 1, 1, 1, 1, 1, 1, 1, 1 }, /* HiHat */
	{ 1, 0, 0, 1, 0, 1, 0, 0 }, /* Synth */
};
static const char *daw_tracks[4] = { "Kick", "Snare", "HiHat", "Synth" };
static uint8_t daw_pcm[8192];

/* Tab 4 (M2atte): Lightroom photo grading (-4..+4) */
static int mt_exp;
static int mt_con;
static int mt_warm;

/* Tab 5 (M2esh): 3D wireframe rotation (0..15 angle steps) */
static int m3_shape; /* 0=Cube, 1=Pyramid */
static int m3_ry = 2;
static int m3_rx = 2;

/* Tab 6 (M2otif): vector studio */
static int mf_shape; /* 0=Logo |V|, 1=Badge, 2=Vector Star */
static int mf_pal = 1;

static void m2_copy(char *dst, const char *src, int cap)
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

static void m2_append(char *dst, const char *src, int cap)
{
	int i = ga_strlen(dst);
	int j = 0;
	while (src && src[j] && i < cap - 1)
		dst[i++] = src[j++];
	dst[i] = '\0';
}

static void m2_load_tab_handoff(void)
{
	char b[8];
	int fd = musr_sc_open("/tmp/.m4_m2_tab", O_RDONLY);
	if (fd < 0)
		return;
	int n = musr_sc_read(fd, b, (int)sizeof(b) - 1);
	musr_sc_close(fd);
	musr_sc_unlink("/tmp/.m4_m2_tab");
	if (n > 0 && b[0] >= '0' && b[0] <= '6')
		tab = b[0] - '0';
}

static void m2_scan_assets(void)
{
	asset_cnt = 0;
	static const char *dirs[2] = { "/export/assets", "/export" };
	for (int d = 0; d < 2; d++) {
		int fd = musr_sc_open(dirs[d], O_RDONLY);
		if (fd < 0) continue;
		struct dirent de;
		while (asset_cnt < 10 && musr_sc_getdents(fd, &de, 1) > 0) {
			if (de.name[0] == '.') continue;
			m2_copy(assets[asset_cnt++], de.name, 28);
		}
		musr_sc_close(fd);
	}
	if (asset_cnt == 0) {
		m2_copy(assets[0], "project.m2v", 28);
		m2_copy(assets[1], "artwork.ppm", 28);
		m2_copy(assets[2], "beat.wav", 28);
		m2_copy(assets[3], "mesh.obj", 28);
		m2_copy(assets[4], "logo.svg", 28);
		asset_cnt = 5;
	}
}

static int m2_open_write_clean(const char *path)
{
	musr_sc_mkdir("/export");
	musr_sc_mkdir("/export/assets");
	musr_sc_unlink(path);
	return musr_sc_open(path, O_CREAT | O_WRONLY);
}

static void m2_save_active_studio(void)
{
	int fd = -1;
	if (tab == 1) {
		/* M2ovie: .m2v timeline project */
		fd = m2_open_write_clean("/export/assets/project.m2v");
		if (fd >= 0) {
			char b[48], num[12];
			b[0] = '\0';
			m2_append(b, "M2V1\nframe=", 48);
			ga_itoa(mv_frame, num); m2_append(b, num, 48);
			m2_append(b, "\ngrade=", 48);
			ga_itoa(mv_grade, num); m2_append(b, num, 48);
			m2_append(b, "\n", 48);
			musr_sc_write(fd, b, ga_strlen(b));
			musr_sc_close(fd);
			m2_copy(status_msg, "Saved /export/assets/project.m2v", 64);
		}
	} else if (tab == 2) {
		/* M2edium: real PPM (P6 binary RGB) image */
		fd = m2_open_write_clean("/export/assets/artwork.ppm");
		if (fd >= 0) {
			const char *hdr = "P6\n52 30\n255\n";
			musr_sc_write(fd, hdr, ga_strlen(hdr));
			uint8_t rowbuf[PT_CW * 3];
			for (int r = 0; r < PT_CH; r++) {
				for (int c = 0; c < PT_CW; c++) {
					uint32_t col = paint_pal[paint_grid[r][c] % 6];
					rowbuf[c * 3 + 0] = (uint8_t)((col >> 16) & 0xFFu);
					rowbuf[c * 3 + 1] = (uint8_t)((col >> 8) & 0xFFu);
					rowbuf[c * 3 + 2] = (uint8_t)(col & 0xFFu);
				}
				musr_sc_write(fd, rowbuf, PT_CW * 3);
			}
			musr_sc_close(fd);
			m2_copy(status_msg, "Saved /export/assets/artwork.ppm (P6)", 64);
		}
	} else if (tab == 3) {
		/* M2ontagem: real 44-byte RIFF WAV audio */
		fd = m2_open_write_clean("/export/assets/beat.wav");
		if (fd >= 0) {
			uint8_t hdr[44];
			memset(hdr, 0, 44);
			hdr[0] = 'R'; hdr[1] = 'I'; hdr[2] = 'F'; hdr[3] = 'F';
			hdr[4] = 0x24; hdr[5] = 0x20; /* 8228 = 36 + 8192 */
			hdr[8] = 'W'; hdr[9] = 'A'; hdr[10] = 'V'; hdr[11] = 'E';
			hdr[12] = 'f'; hdr[13] = 'm'; hdr[14] = 't'; hdr[15] = ' ';
			hdr[16] = 16; hdr[20] = 1; hdr[22] = 1;
			hdr[24] = 0x22; hdr[25] = 0x56; /* 22050 Hz */
			hdr[28] = 0x22; hdr[29] = 0x56;
			hdr[32] = 1; hdr[34] = 8;
			hdr[36] = 'd'; hdr[37] = 'a'; hdr[38] = 't'; hdr[39] = 'a';
			hdr[40] = 0x00; hdr[41] = 0x20; /* 8192 */
			musr_sc_write(fd, hdr, 44);
			musr_sc_write(fd, daw_pcm, 8192);
			musr_sc_close(fd);
			m2_copy(status_msg, "Exported /export/assets/beat.wav", 64);
		}
	} else if (tab == 4) {
		/* M2atte: photo grade preset */
		fd = m2_open_write_clean("/export/assets/grade.m2a");
		if (fd >= 0) {
			char b[48], num[12];
			b[0] = '\0';
			m2_append(b, "exp=", 48); ga_itoa(mt_exp, num); m2_append(b, num, 48);
			m2_append(b, " con=", 48); ga_itoa(mt_con, num); m2_append(b, num, 48);
			m2_append(b, " warm=", 48); ga_itoa(mt_warm, num); m2_append(b, num, 48);
			m2_append(b, "\n", 48);
			musr_sc_write(fd, b, ga_strlen(b));
			musr_sc_close(fd);
			m2_copy(status_msg, "Saved /export/assets/grade.m2a", 64);
		}
	} else if (tab == 5) {
		/* M2esh: real Wavefront .obj */
		fd = m2_open_write_clean("/export/assets/mesh.obj");
		if (fd >= 0) {
			const char *obj = m3_shape == 0
				? "# M4KK1 M2esh Cube\nv -1 -1 -1\nv 1 -1 -1\nv 1 1 -1\nv -1 1 -1\nv -1 -1 1\nv 1 -1 1\nv 1 1 1\nv -1 1 1\nf 1 2 3 4\nf 5 6 7 8\n"
				: "# M4KK1 M2esh Pyramid\nv 0 1 0\nv -1 -1 -1\nv 1 -1 -1\nv 1 -1 1\nv -1 -1 1\nf 1 2 3\nf 1 3 4\nf 1 4 5\nf 1 5 2\n";
			musr_sc_write(fd, obj, ga_strlen(obj));
			musr_sc_close(fd);
			m2_copy(status_msg, "Exported /export/assets/mesh.obj", 64);
		}
	} else if (tab == 6) {
		/* M2otif: real .svg vector file (1:1.25:1 |V|) */
		fd = m2_open_write_clean("/export/assets/logo.svg");
		if (fd >= 0) {
			const char *svg =
				"<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 112 82\">"
				"<rect x=\"6\" y=\"6\" width=\"28\" height=\"70\" fill=\"#1d1d1f\"/>"
				"<polygon points=\"38,6 73,6 55.5,58\" fill=\"#0a84ff\"/>"
				"<rect x=\"77\" y=\"6\" width=\"28\" height=\"70\" fill=\"#1d1d1f\"/>"
				"</svg>\n";
			musr_sc_write(fd, svg, ga_strlen(svg));
			musr_sc_close(fd);
			m2_copy(status_msg, "Exported /export/assets/logo.svg", 64);
		}
	}
	m2_scan_assets();
}

static void m2_init_paint(void)
{
	memset(paint_grid, 0, (int)sizeof(paint_grid));
	/* Seed a crisp M4KK1 | V | stroke on canvas */
	for (int r = 7; r < 22; r++) {
		for (int c = 14; c < 19; c++) paint_grid[r][c] = 5;
		for (int c = 32; c < 37; c++) paint_grid[r][c] = 5;
	}
	for (int r = 0; r < 11; r++) {
		int hw = (11 - r) * 5 / 11;
		for (int c = 25 - hw; c <= 25 + hw; c++)
			paint_grid[7 + r][c] = 1;
	}
}

static void m2_daw_play(void)
{
	/* Synthesize 8 steps into 8192 PCM samples and play via SB16 */
	for (int s = 0; s < 8; s++) {
		int base = s * 1024;
		for (int i = 0; i < 1024; i++) {
			int mix = 0;
			if (daw_pat[0][s] && i < 400)
				mix += ((i / 18) & 1) ? 35 : -35;
			if (daw_pat[1][s] && i < 280)
				mix += (((i * 37 + s * 13) & 31) - 16) * 2;
			if (daw_pat[2][s] && i < 140)
				mix += (((i * 73) & 15) - 8) * 2;
			if (daw_pat[3][s])
				mix += ((i / (26 + (s % 4) * 5)) & 1) ? 24 : -24;
			int v = 128 + mix;
			if (v < 0) v = 0;
			if (v > 255) v = 255;
			daw_pcm[base + i] = (uint8_t)v;
		}
	}
	m4k_play_pcm(daw_pcm, 8192);
	m2_copy(status_msg, "M2ontagem: Played 8-step pattern via SB16",
		(int)sizeof(status_msg));
}

/* Integer Bresenham line for 3D wireframe (M2esh) & vectors (M2otif) */
static void m2_line(int x0, int y0, int x1, int y1, uint32_t col)
{
	int dx = x1 > x0 ? (x1 - x0) : (x0 - x1);
	int sx = x0 < x1 ? 1 : -1;
	int dy = -(y1 > y0 ? (y1 - y0) : (y0 - y1));
	int sy = y0 < y1 ? 1 : -1;
	int err = dx + dy;
	for (int steps = 0; steps < 600; steps++) {
		ga_rect(&app, x0, y0, 2, 2, col);
		if (x0 == x1 && y0 == y1) break;
		int e2 = err * 2;
		if (e2 >= dy) { err += dy; x0 += sx; }
		if (e2 <= dx) { err += dx; y0 += sy; }
	}
}

static void m2_chrome(const char *title)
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

/* ── Tab 0: M2ake Hub ── */
static void render_m2ake(int y0, int h)
{
	int st = ga_stride(&app);
	static const char *desc[6] = {
		"Video & VFX", "Digital Paint", "DAW & Audio",
		"Photo Grade", "3D Modeling", "Vector Art"
	};
	static const uint32_t cols[6] = {
		0x000A84FFu, 0x0034C759u, 0x00FF9500u,
		0x005AC8FAu, 0x00AF52DEu, 0x00FF3B30u
	};

	ga_str_bold(&app, 12, y0 + 2, "M2 CREATIVE SUITE (CLICK TO OPEN STUDIO)", UA_LABEL2);
	int cw = 122, ch = 88;
	for (int i = 0; i < 6; i++) {
		int cx = 12 + (i % 3) * (cw + 8);
		int cy = y0 + 18 + (i / 3) * (ch + 8);
		ua_fill_round(app.buf, st, app.h, cx, cy, cw, ch, UA_R_CARD, UA_SIDEBAR);
		ua_stroke_round(app.buf, st, app.h, cx, cy, cw, ch, UA_R_CARD, UA_SEP);
		ua_fill_round(app.buf, st, app.h, cx + 10, cy + 10, 32, 26, 6, cols[i]);
		ga_str_bold(&app, cx + 18, cy + 19, "M2", UA_LABEL_ON_BLUE);
		ga_str_bold(&app, cx + 10, cy + 44, tab_names[i + 1], UA_LABEL);
		ga_str(&app, cx + 10, cy + 62, desc[i], UA_LABEL2);
	}

	/* Right column: Unified /export Asset Library */
	int ax = 406, aw = app.w - ax - 12;
	ua_fill_round(app.buf, st, app.h, ax, y0 + 18, aw, h - 22, UA_R_CARD, UA_WELL);
	ua_stroke_round(app.buf, st, app.h, ax, y0 + 18, aw, h - 22, UA_R_CARD, UA_SEP);
	ga_str_bold(&app, ax + 10, y0 + 26, "ASSET LIBRARY", UA_LABEL2);
	ua_hline(app.buf, st, app.h, ax + 6, y0 + 40, aw - 12, UA_SEP);
	for (int i = 0; i < asset_cnt && i < 10; i++)
		ga_str_clip(&app, ax + 10, y0 + 48 + i * 18, assets[i], (aw - 20) / 6,
			    UA_LABEL);
}

/* ── Tab 1: M2ovie Video Editor ── */
static void render_m2ovie(int y0, int h)
{
	int st = ga_stride(&app);
	int pv_h = h - 116;
	ua_fill_round(app.buf, st, app.h, 12, y0, app.w - 24, pv_h, UA_R_CARD, 0x00131822u);
	uint32_t c1 = mv_grade == 1 ? 0x00163042u : (mv_grade == 2 ? 0x00242424u : 0x001D3557u);
	uint32_t c2 = mv_grade == 1 ? 0x009E5B34u : (mv_grade == 2 ? 0x00606060u : 0x003B6E8Cu);
	for (int yy = 12; yy < pv_h - 24; yy += 2)
		ga_rect(&app, 24, y0 + yy, app.w - 48, 2,
			ua_lerp(c1, c2, yy * 255 / (pv_h > 1 ? pv_h : 1)));
	int ox = 60 + (mv_frame * 4) % (app.w - 160);
	ua_disc(app.buf, st, app.h, ox, y0 + pv_h / 2 - 8, 18, UA_BLUE, UA_LABEL_ON_DARK);
	ga_str_bold(&app, 24, y0 + pv_h - 16, "M2ovie Viewport  1920x1080 @ 60fps",
		    UA_LABEL_ON_DARK);

	/* Controls & Timeline */
	int ty = y0 + pv_h + 6;
	ga_button_state(&app, 12, ty, 64, 20, "< Frame", GA_BTN_NORMAL, 0);
	ga_button_state(&app, 80, ty, 64, 20, "Frame >", GA_BTN_NORMAL, 0);
	ga_button_state(&app, 158, ty, 68, 20, "Natural",
			mv_grade == 0 ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	ga_button_state(&app, 230, ty, 68, 20, "Cinema",
			mv_grade == 1 ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	ga_button_state(&app, 302, ty, 58, 20, "Noir",
			mv_grade == 2 ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);

	int tl_y = ty + 26;
	ua_fill_round(app.buf, st, app.h, 12, tl_y, app.w - 24, 78, UA_R_CARD, UA_SIDEBAR);
	ga_str(&app, 18, tl_y + 10, "V2", UA_LABEL2);
	ua_fill_round(app.buf, st, app.h, 44, tl_y + 6, 180, 16, 4, UA_BLUE);
	ua_fill_round(app.buf, st, app.h, 240, tl_y + 6, 200, 16, 4, 0x005AC8FAu);
	ga_str(&app, 18, tl_y + 32, "V1", UA_LABEL2);
	ua_fill_round(app.buf, st, app.h, 44, tl_y + 28, 490, 16, 4, UA_GREEN);
	ga_str(&app, 18, tl_y + 54, "A1", UA_LABEL2);
	ua_fill_round(app.buf, st, app.h, 44, tl_y + 50, 380, 16, 4, UA_ORANGE);

	int ph_x = 44 + (mv_frame * 5) % 500;
	ga_rect(&app, ph_x, tl_y + 2, 2, 74, UA_RED);
}

/* ── Tab 2: M2edium Paint Studio ── */
static void render_m2edium(int y0, int h)
{
	int st = ga_stride(&app);
	(void)h;
	/* Left palette & tools */
	ga_str_bold(&app, 14, y0 + 4, "PALETTE", UA_LABEL2);
	for (int i = 0; i < 6; i++) {
		int py = y0 + 20 + i * 28;
		ua_fill_round(app.buf, st, app.h, 14, py, 44, 22, 5, paint_pal[i]);
		ua_stroke_round(app.buf, st, app.h, 14, py, 44, 22, 5,
				paint_col == i ? UA_BLUE : UA_SEP_STRONG);
		if (paint_col == i)
			ua_stroke_round(app.buf, st, app.h, 12, py - 2, 48, 26, 6, UA_BLUE);
	}
	ga_button_state(&app, 12, y0 + 200, 56, 22, "Clear", GA_BTN_NORMAL, 0);
	ga_button_state(&app, 12, y0 + 228, 56, 22, "Reset", GA_BTN_NORMAL, 0);

	/* Interactive pixel canvas (52x30 @ 9px per cell = 468x270) */
	int cx = 80, cy = y0 + 4;
	ua_stroke_round(app.buf, st, app.h, cx - 2, cy - 2,
			PT_CW * 9 + 4, PT_CH * 9 + 4, 4, UA_SEP_STRONG);
	for (int r = 0; r < PT_CH; r++) {
		for (int c = 0; c < PT_CW; c++) {
			uint32_t col = paint_pal[paint_grid[r][c] % 6];
			ga_rect(&app, cx + c * 9, cy + r * 9, 9, 9, col);
		}
	}
}

/* ── Tab 3: M2ontagem DAW Step Sequencer ── */
static void render_m2ontagem(int y0, int h)
{
	int st = ga_stride(&app);
	(void)h;
	ga_str_bold(&app, 14, y0 + 6, "M2ontagem DAW - 4-Track Step Sequencer (120 BPM)",
		    UA_LABEL);
	ga_button_state(&app, app.w - 134, y0 + 2, 120, 22, "Play (SB16)",
			GA_BTN_PRESSED, 0);

	static const uint32_t tcol[4] = {
		UA_ACCENT(0), UA_ORANGE, UA_GREEN, 0x00AF52DEu
	};
	int gx = 84, gy = y0 + 36, cw = 58, ch = 40;
	for (int t = 0; t < 4; t++) {
		int ry = gy + t * (ch + 10);
		ga_str_bold(&app, 16, ry + 16, daw_tracks[t], tcol[t]);
		for (int s = 0; s < 8; s++) {
			int sx = gx + s * (cw + 4);
			uint32_t bg = daw_pat[t][s] ? tcol[t] : UA_FILL3;
			ua_fill_round(app.buf, st, app.h, sx, ry, cw, ch, 6, bg);
			ua_stroke_round(app.buf, st, app.h, sx, ry, cw, ch, 6, UA_SEP_STRONG);
		}
	}
	ga_str(&app, 16, y0 + 244,
	       "Click pads to toggle notes, then click Play (SB16) to audition.",
	       UA_LABEL2);
}

/* ── Tab 4: M2atte Photo Grading ── */
static void render_m2atte(int y0, int h)
{
	int st = ga_stride(&app);
	/* Left graded photo preview */
	int px = 12, py = y0 + 4, pw = 360, ph = h - 12;
	for (int yy = 0; yy < ph; yy += 2) {
		int sky = yy < ph * 6 / 10;
		int r = sky ? 45 + yy / 2 : 30 + (yy - ph * 6 / 10) / 3;
		int g = sky ? 85 + yy / 3 : 60 + (yy - ph * 6 / 10) / 4;
		int b = sky ? 140 + yy / 4 : 90;
		r += mt_exp * 18 + mt_warm * 14;
		g += mt_exp * 18;
		b += mt_exp * 18 - mt_warm * 14;
		r = 128 + ((r - 128) * (10 + mt_con * 2)) / 10;
		g = 128 + ((g - 128) * (10 + mt_con * 2)) / 10;
		b = 128 + ((b - 128) * (10 + mt_con * 2)) / 10;
		if (r < 0) r = 0;
		if (r > 255) r = 255;
		if (g < 0) g = 0;
		if (g > 255) g = 255;
		if (b < 0) b = 0;
		if (b > 255) b = 255;
		ga_rect(&app, px, py + yy, pw, 2,
			((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b);
	}
	/* Mountain silhouette */
	for (int x = 0; x < pw; x++) {
		int h1 = 68 - ((x - 120) < 0 ? (120 - x) : (x - 120)) / 2;
		int h2 = 54 - ((x - 250) < 0 ? (250 - x) : (x - 250)) / 2;
		int mh = h1 > h2 ? h1 : h2;
		if (mh > 0)
			ga_rect(&app, px + x, py + ph * 6 / 10 - mh, 1, mh, 0x001D2634u);
	}
	ua_stroke_round(app.buf, st, app.h, px, py, pw, ph, UA_R_CARD, UA_SEP_STRONG);

	/* Right adjustment sliders */
	int rx = px + pw + 12, rw = app.w - rx - 12;
	ua_fill_round(app.buf, st, app.h, rx, py, rw, ph, UA_R_CARD, UA_SIDEBAR);
	ua_stroke_round(app.buf, st, app.h, rx, py, rw, ph, UA_R_CARD, UA_SEP);
	ga_str_bold(&app, rx + 10, py + 10, "DEVELOP CONTROLS", UA_LABEL2);

	const char *lbl[3] = { "Exposure", "Contrast", "Warmth" };
	int vals[3] = { mt_exp, mt_con, mt_warm };
	for (int i = 0; i < 3; i++) {
		int sy = py + 38 + i * 62;
		char vstr[8];
		ga_itoa(vals[i], vstr);
		ga_str_bold(&app, rx + 10, sy, lbl[i], UA_LABEL);
		ga_str(&app, rx + rw - 28, sy, vstr, UA_BLUE);
		ga_progress(&app, rx + 10, sy + 14, rw - 20, 8, (vals[i] + 4) * 125);
		ga_button_state(&app, rx + 10, sy + 28, 72, 20, "-", GA_BTN_NORMAL, 0);
		ga_button_state(&app, rx + rw - 82, sy + 28, 72, 20, "+", GA_BTN_NORMAL, 0);
	}
	ga_button_state(&app, rx + 10, py + ph - 32, rw - 20, 22, "Reset Grade",
			GA_BTN_NORMAL, 0);
}

/* ── Tab 5: M2esh 3D Wireframe Modeler ── */
static void render_m2esh(int y0, int h)
{
	int st = ga_stride(&app);
	static const int cos16[16] = {
		100, 92, 71, 38, 0, -38, -71, -92, -100, -92, -71, -38, 0, 38, 71, 92
	};
	static const int sin16[16] = {
		0, 38, 71, 92, 100, 92, 71, 38, 0, -38, -71, -92, -100, -92, -71, -38
	};
	int vx = 12, vy = y0 + 4, vw = app.w - 168, vh = h - 12;
	ua_fill_round(app.buf, st, app.h, vx, vy, vw, vh, UA_R_CARD, 0x00151820u);
	ua_stroke_round(app.buf, st, app.h, vx, vy, vw, vh, UA_R_CARD, UA_SEP_STRONG);

	/* 3D grid floor */
	for (int g = 0; g < 7; g++)
		ga_rect(&app, vx + 30, vy + vh - 72 + g * 10, vw - 60, 1, 0x00242B38u);

	int cy_s = sin16[m3_ry & 15], cy_c = cos16[m3_ry & 15];
	int cx_s = sin16[m3_rx & 15], cx_c = cos16[m3_rx & 15];
	int ocx = vx + vw / 2, ocy = vy + vh / 2 - 8;

	if (m3_shape == 0) {
		/* Wireframe Cube (8 verts, 12 edges) */
		static const int cv[8][3] = {
			{-65,-65,-65},{65,-65,-65},{65,65,-65},{-65,65,-65},
			{-65,-65, 65},{65,-65, 65},{65,65, 65},{-65,65, 65}
		};
		static const int ce[12][2] = {
			{0,1},{1,2},{2,3},{3,0},{4,5},{5,6},
			{6,7},{7,4},{0,4},{1,5},{2,6},{3,7}
		};
		int px[8], py[8];
		for (int i = 0; i < 8; i++) {
			int x1 = (cv[i][0] * cy_c - cv[i][2] * cy_s) / 100;
			int z1 = (cv[i][0] * cy_s + cv[i][2] * cy_c) / 100;
			int y2 = (cv[i][1] * cx_c - z1 * cx_s) / 100;
			int z2 = (cv[i][1] * cx_s + z1 * cx_c) / 100;
			int sc = 280 + z2;
			px[i] = ocx + (x1 * 260) / (sc > 60 ? sc : 60);
			py[i] = ocy + (y2 * 260) / (sc > 60 ? sc : 60);
		}
		for (int e = 0; e < 12; e++)
			m2_line(px[ce[e][0]], py[ce[e][0]],
				px[ce[e][1]], py[ce[e][1]],
				e < 4 ? UA_BLUE : (e < 8 ? UA_GREEN : 0x005AC8FAu));
	} else {
		/* Wireframe Pyramid (5 verts, 8 edges) */
		static const int pv[5][3] = {
			{0,-78,0},{-70,60,-70},{70,60,-70},{70,60,70},{-70,60,70}
		};
		static const int pe[8][2] = {
			{0,1},{0,2},{0,3},{0,4},{1,2},{2,3},{3,4},{4,1}
		};
		int px[5], py[5];
		for (int i = 0; i < 5; i++) {
			int x1 = (pv[i][0] * cy_c - pv[i][2] * cy_s) / 100;
			int z1 = (pv[i][0] * cy_s + pv[i][2] * cy_c) / 100;
			int y2 = (pv[i][1] * cx_c - z1 * cx_s) / 100;
			int z2 = (pv[i][1] * cx_s + z1 * cx_c) / 100;
			int sc = 280 + z2;
			px[i] = ocx + (x1 * 260) / (sc > 60 ? sc : 60);
			py[i] = ocy + (y2 * 260) / (sc > 60 ? sc : 60);
		}
		for (int e = 0; e < 8; e++)
			m2_line(px[pe[e][0]], py[pe[e][0]],
				px[pe[e][1]], py[pe[e][1]],
				e < 4 ? UA_ORANGE : UA_BLUE);
	}

	/* Right transform panel */
	int rx = vx + vw + 10, rw = app.w - rx - 12;
	ua_fill_round(app.buf, st, app.h, rx, vy, rw, vh, UA_R_CARD, UA_SIDEBAR);
	ua_stroke_round(app.buf, st, app.h, rx, vy, rw, vh, UA_R_CARD, UA_SEP);
	ga_str_bold(&app, rx + 10, vy + 10, "M2ESH 3D", UA_LABEL2);
	ga_button_state(&app, rx + 10, vy + 32, rw - 20, 22, "Rotate Y +", GA_BTN_PRESSED, 0);
	ga_button_state(&app, rx + 10, vy + 60, rw - 20, 22, "Rotate X +", GA_BTN_NORMAL, 0);
	ga_button_state(&app, rx + 10, vy + 94, rw - 20, 22,
			m3_shape == 0 ? "Mesh: Cube" : "Mesh: Pyramid", GA_BTN_NORMAL, 0);
}

/* ── Tab 6: M2otif Vector Studio ── */
static void render_m2otif(int y0, int h)
{
	int st = ga_stride(&app);
	int vx = 12, vy = y0 + 4, vw = app.w - 168, vh = h - 12;
	ua_fill_round(app.buf, st, app.h, vx, vy, vw, vh, UA_R_CARD, 0x00FFFFFFu);
	ua_stroke_round(app.buf, st, app.h, vx, vy, vw, vh, UA_R_CARD, UA_SEP_STRONG);

	int cx = vx + vw / 2, cy = vy + vh / 2;
	uint32_t col = paint_pal[mf_pal % 6];
	if (mf_shape == 0) {
		/* Exact M4KK1 1:1.25:1 vector emblem (24:30:24) + anchor handles */
		ga_rect(&app, cx - 45, cy - 42, 24, 84, 0x001D1D1Fu);
		for (int r = 0; r < 60; r++) {
			int hw = (60 - r) * 15 / 60;
			ga_rect(&app, cx - hw, cy - 42 + r, hw * 2, 1, col);
		}
		ga_rect(&app, cx + 21, cy - 42, 24, 84, 0x001D1D1Fu);
		ua_stroke_round(app.buf, st, app.h, cx - 55, cy - 52, 110, 104, 2, UA_BLUE);
		ga_rect(&app, cx - 58, cy - 55, 6, 6, UA_BLUE);
		ga_rect(&app, cx + 52, cy - 55, 6, 6, UA_BLUE);
		ga_rect(&app, cx - 58, cy + 49, 6, 6, UA_BLUE);
		ga_rect(&app, cx + 52, cy + 49, 6, 6, UA_BLUE);
	} else {
		/* Geometric vector badge */
		ua_disc(app.buf, st, app.h, cx, cy, 56, col, 0x001D1D1Fu);
		ua_fill_round(app.buf, st, app.h, cx - 32, cy - 32, 64, 64, 12, 0x00FFFFFFu);
		m2_line(cx - 24, cy, cx, cy - 24, col);
		m2_line(cx, cy - 24, cx + 24, cy, col);
		m2_line(cx + 24, cy, cx, cy + 24, col);
		m2_line(cx, cy + 24, cx - 24, cy, col);
	}

	int rx = vx + vw + 10, rw = app.w - rx - 12;
	ua_fill_round(app.buf, st, app.h, rx, vy, rw, vh, UA_R_CARD, UA_SIDEBAR);
	ua_stroke_round(app.buf, st, app.h, rx, vy, rw, vh, UA_R_CARD, UA_SEP);
	ga_str_bold(&app, rx + 10, vy + 10, "M2OTIF VECTOR", UA_LABEL2);
	ga_button_state(&app, rx + 10, vy + 32, rw - 20, 22, "Shape: |V| Logo",
			mf_shape == 0 ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	ga_button_state(&app, rx + 10, vy + 60, rw - 20, 22, "Shape: Badge",
			mf_shape == 1 ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	ga_button_state(&app, rx + 10, vy + 94, rw - 20, 22, "Cycle Fill",
			GA_BTN_NORMAL, 0);
}

static void render(void)
{
	int st = ga_stride(&app);
	ga_rect(&app, 0, 0, app.w, app.h, UA_WINDOW_BG);
	app.title = tab_names[tab];
	m2_chrome(tab_names[tab]);

	/* 7-tab studio bar */
	int ty = GA_TITLE_H + 5;
	int tw = (app.w - 36) / M2_TABS;
	for (int i = 0; i < M2_TABS; i++) {
		int tx = 8 + i * (tw + 3);
		ga_button_state(&app, tx, ty, tw, 22, tab_names[i],
				i == tab ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	}

	int cy = ty + 28;
	int ch = app.h - cy - 24;
	if (tab == 0) render_m2ake(cy, ch);
	else if (tab == 1) render_m2ovie(cy, ch);
	else if (tab == 2) render_m2edium(cy, ch);
	else if (tab == 3) render_m2ontagem(cy, ch);
	else if (tab == 4) render_m2atte(cy, ch);
	else if (tab == 5) render_m2esh(cy, ch);
	else render_m2otif(cy, ch);

	/* Status footer + Save Asset button */
	int fy = app.h - 22;
	ga_rect(&app, 0, fy, app.w, 22, UA_STATUS_BAR);
	ua_hline(app.buf, st, app.h, 0, fy, app.w, UA_SEP);
	ga_str_clip(&app, 10, fy + 7, status_msg, (app.w - 110) / 6, UA_LABEL2);
	if (tab > 0)
		ga_button_state(&app, app.w - 92, fy + 2, 84, 18, "Save Asset",
				GA_BTN_PRESSED, 0);
	else
		ga_button_state(&app, app.w - 92, fy + 2, 84, 18, "Rescan",
				GA_BTN_NORMAL, 0);
}

static void handle_click(int lx, int ly)
{
	if (ly >= app.h - 22 && lx >= app.w - 92) {
		if (tab > 0) m2_save_active_studio();
		else {
			m2_scan_assets();
			m2_copy(status_msg, "Rescanned /export/assets/", 64);
		}
		return;
	}
	int ty = GA_TITLE_H + 5;
	int tw = (app.w - 36) / M2_TABS;
	for (int i = 0; i < M2_TABS; i++) {
		int tx = 8 + i * (tw + 3);
		if (ga_in(lx, ly, tx, ty, tw, 22)) {
			tab = i;
			return;
		}
	}

	int cy = ty + 28;
	int ch = app.h - cy - 24;

	if (tab == 0) {
		int cw = 122, rh = 88;
		for (int i = 0; i < 6; i++) {
			int cx = 12 + (i % 3) * (cw + 8);
			int y = cy + 18 + (i / 3) * (rh + 8);
			if (ga_in(lx, ly, cx, y, cw, rh)) {
				tab = i + 1;
				return;
			}
		}
	} else if (tab == 1) {
		int ty1 = cy + (ch - 116) + 6;
		if (ga_in(lx, ly, 12, ty1, 64, 20)) { if (mv_frame > 0) mv_frame -= 4; }
		else if (ga_in(lx, ly, 80, ty1, 64, 20)) { mv_frame += 4; }
		else if (ga_in(lx, ly, 158, ty1, 68, 20)) { mv_grade = 0; }
		else if (ga_in(lx, ly, 230, ty1, 68, 20)) { mv_grade = 1; }
		else if (ga_in(lx, ly, 302, ty1, 58, 20)) { mv_grade = 2; }
	} else if (tab == 2) {
		for (int i = 0; i < 6; i++)
			if (ga_in(lx, ly, 14, cy + 20 + i * 28, 44, 22))
				paint_col = i;
		if (ga_in(lx, ly, 12, cy + 200, 56, 22))
			memset(paint_grid, 0, (int)sizeof(paint_grid));
		else if (ga_in(lx, ly, 12, cy + 228, 56, 22))
			m2_init_paint();
		else if (ga_in(lx, ly, 80, cy + 4, PT_CW * 9, PT_CH * 9)) {
			int c = (lx - 80) / 9;
			int r = (ly - (cy + 4)) / 9;
			if (c >= 0 && c < PT_CW && r >= 0 && r < PT_CH)
				paint_grid[r][c] = (uint8_t)paint_col;
		}
	} else if (tab == 3) {
		if (ga_in(lx, ly, app.w - 134, cy + 2, 120, 22)) {
			m2_daw_play();
			return;
		}
		int gx = 84, gy = cy + 36, cw = 58, ph = 40;
		for (int t = 0; t < 4; t++) {
			int ry = gy + t * (ph + 10);
			for (int s = 0; s < 8; s++) {
				int sx = gx + s * (cw + 4);
				if (ga_in(lx, ly, sx, ry, cw, ph))
					daw_pat[t][s] = !daw_pat[t][s];
			}
		}
	} else if (tab == 4) {
		int rx = 384, rw = app.w - rx - 12, py = cy + 4, ph = ch - 12;
		int *pv[3] = { &mt_exp, &mt_con, &mt_warm };
		for (int i = 0; i < 3; i++) {
			int sy = py + 38 + i * 62;
			if (ga_in(lx, ly, rx + 10, sy + 28, 72, 20) && *pv[i] > -4)
				(*pv[i])--;
			if (ga_in(lx, ly, rx + rw - 82, sy + 28, 72, 20) && *pv[i] < 4)
				(*pv[i])++;
		}
		if (ga_in(lx, ly, rx + 10, py + ph - 32, rw - 20, 22)) {
			mt_exp = mt_con = mt_warm = 0;
		}
	} else if (tab == 5) {
		int rx = app.w - 146, rw = app.w - rx - 12, vy = cy + 4;
		if (ga_in(lx, ly, rx + 10, vy + 32, rw - 20, 22))
			m3_ry = (m3_ry + 1) & 15;
		else if (ga_in(lx, ly, rx + 10, vy + 60, rw - 20, 22))
			m3_rx = (m3_rx + 1) & 15;
		else if (ga_in(lx, ly, rx + 10, vy + 94, rw - 20, 22))
			m3_shape = !m3_shape;
	} else if (tab == 6) {
		int rx = app.w - 146, rw = app.w - rx - 12, vy = cy + 4;
		if (ga_in(lx, ly, rx + 10, vy + 32, rw - 20, 22)) mf_shape = 0;
		else if (ga_in(lx, ly, rx + 10, vy + 60, rw - 20, 22)) mf_shape = 1;
		else if (ga_in(lx, ly, rx + 10, vy + 94, rw - 20, 22))
			mf_pal = (mf_pal + 1) % 6;
	}
}

void _start(void)
{
	ser_puts("[M2_SUITE] starting\n");
	app.stride = M2_W;
	app.buf = ga_surface_pixels(M2_W, M2_H);
	m2_load_tab_handoff();
	m2_scan_assets();
	m2_init_paint();
	render();
	if (ga_init(&app) != 0) {
		ser_puts("[M2_SUITE] copland not ready\n");
		m4k_exit(1);
	}
	render();
	ga_flip(&app);
	m4k_yield();
	ser_puts("[M2_SUITE] surface ready\n");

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
			if ((mbtn & 1u) && (!(prev_btn & 1u) || tab == 2)) {
				handle_click((int)mx, (int)my);
				dirty = 1;
			}
			prev_btn = mbtn;
		}
		{
			int wdz = ga_mouse_wheel_for(&app);
			if (wdz != 0) {
				if (tab == 0) {
					tab = (tab + (wdz > 0 ? 1 : M2_TABS - 1)) % M2_TABS;
				} else if (tab == 1) {
					mv_frame += wdz * 4;
					if (mv_frame < 0) mv_frame = 0;
				} else if (tab == 2) {
					paint_col = (paint_col + (wdz > 0 ? 1 : 5)) % 6;
				} else if (tab == 4) {
					mt_exp += (wdz > 0 ? -1 : 1);
					if (mt_exp < -4) mt_exp = -4;
					if (mt_exp > 4) mt_exp = 4;
				} else if (tab == 5) {
					m3_ry = (m3_ry + wdz) & 15;
				} else if (tab == 6) {
					mf_pal = (mf_pal + (wdz > 0 ? 1 : 5)) % 6;
				} else {
					tab = (tab + (wdz > 0 ? 1 : M2_TABS - 1)) % M2_TABS;
				}
				dirty = 1;
			}
		}

		int ch, pend = 0, cx = 0;
		while ((ch = ga_getkey(&app)) >= 0) {
			if (pend == 1) { cx = ch; pend = 2; continue; }
			if (pend == 2) { handle_click(cx, ch); dirty = 1; pend = 0; continue; }
			if (ch == 0xF1 || ch == 0xF2) { pend = 1; continue; }
			if (ch == 'q' || ch == 27) {
				ser_puts("[M2_SUITE] exit\n");
				m4k_exit(0);
			}
			if (ch >= '1' && ch <= '7') {
				tab = ch - '1';
				dirty = 1;
			} else if (ch == 's' && tab > 0) {
				m2_save_active_studio();
				dirty = 1;
			} else if (tab == 3 && ch == ' ') {
				m2_daw_play();
				dirty = 1;
			} else if (tab == 5 && ch == 'r') {
				m3_ry = (m3_ry + 1) & 15;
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
