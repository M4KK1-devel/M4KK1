/*
 * ==== EXTRAS — Tier II 5-Tab Extras Suite ====
 * M4KK1 4P1 - usr/src/cmd/extras_gui.c
 * Description: Unified Tier II Extras Suite (2026-12 manuscript):
 *   Tab 0 - Papers:   Document, /etc & /export text and man-page reader
 *   Tab 1 - Albums:   Procedural gallery & screenshot/wallpaper previewer
 *   Tab 2 - Recorder: Audio tone/PCM recorder (writes WAV) & SB16 playback
 *   Tab 3 - Fonts:    System font coverage & size specimen viewer
 *   Tab 4 - Cylinder: .lf dynamic library & process/namespace inspector
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"

int out_fd = 1;
char cwd[256] = "/";

#define EX_W          492
#define EX_H          360
#define EX_MB_ADDR    0x04054000u
#define EX_MB_MAGIC   0x45585431u   /* "EXT1" */

#define EX_TABS       5
#define EX_MAX_DOCS   14
#define EX_PCM_LEN    22050         /* 1.0s @ 22050 Hz 8-bit unsigned */

static struct ga_app app = {
	.w = EX_W, .h = EX_H,
	.mb_addr = EX_MB_ADDR, .mb_magic = EX_MB_MAGIC,
	.title = "Extras Suite",
};

static int tab; /* 0=Papers, 1=Albums, 2=Recorder, 3=Fonts, 4=Cylinder */
static const char *tab_names[EX_TABS] = {
	"Papers", "Albums", "Recorder", "Fonts", "Cylinder"
};
static char status_msg[64] = "Tier II Extras: Papers / Albums / Recorder / Fonts / Cylinder";

/* ── Tab 0: Papers state ── */
static char doc_paths[EX_MAX_DOCS][64];
static char doc_names[EX_MAX_DOCS][24];
static int doc_count;
static int sel_doc;
static int doc_scroll;
static char doc_buf[2048];

/* ── Tab 1: Albums state ── */
static int sel_album;
static const char *album_titles[4] = {
	"M4KK1 Aurora", "Sunset Dunes", "Blueprint Matrix", "SMPTE Color Bars"
};

/* ── Tab 2: Recorder state ── */
static uint8_t rec_pcm[EX_PCM_LEN];
static int rec_has_audio;
static int rec_freq_idx = 2; /* 440 Hz */
static const uint16_t rec_freqs[4] = { 262, 330, 440, 523 };
static const char *rec_freq_names[4] = { "262Hz C4", "330Hz E4", "440Hz A4", "523Hz C5" };
static uint16_t rec_wave[32];

/* ── Tab 3: Fonts state ── */
static int sel_glyph = 'M' - 32; /* 0..94 */

/* ── Tab 4: Cylinder state ── */
static char lib_names[16][32];
static int lib_count;
static struct procinfo cyl_procs[24];
static int cyl_nprocs;
static struct sysinfo cyl_si;
static struct mount_entry cyl_mounts[8];
static int cyl_nmounts;

/* ── string helpers ── */

static void ex_copy(char *dst, const char *src, int cap)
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

static void ex_append(char *dst, const char *src, int cap)
{
	int i = ga_strlen(dst);
	int j = 0;
	while (src && src[j] && i < cap - 1)
		dst[i++] = src[j++];
	dst[i] = '\0';
}

/* ── Tab 0: Papers loader ── */

static void papers_scan_dir(const char *dir, const char *tag)
{
	int fd = musr_sc_open(dir, O_RDONLY);
	if (fd < 0)
		return;
	struct dirent de;
	while (doc_count < EX_MAX_DOCS && musr_sc_getdents(fd, &de, 1) > 0) {
		if (de.name[0] == '.')
			continue;
		char full[64];
		full[0] = '\0';
		ex_append(full, dir, (int)sizeof(full));
		ex_append(full, "/", (int)sizeof(full));
		ex_append(full, de.name, (int)sizeof(full));
		/* Check it is a regular file */
		int tfd = musr_sc_open(full, O_RDONLY);
		if (tfd < 0) continue;
		struct dirent probe;
		int is_dir = (musr_sc_getdents(tfd, &probe, 1) >= 0);
		musr_sc_close(tfd);
		if (is_dir) continue;

		ex_copy(doc_paths[doc_count], full, 64);
		doc_names[doc_count][0] = '\0';
		ex_append(doc_names[doc_count], tag, 24);
		ex_append(doc_names[doc_count], de.name, 24);
		doc_count++;
	}
	musr_sc_close(fd);
}

static void papers_load_doc(int idx)
{
	doc_scroll = 0;
	if (idx == 0) {
		ex_copy(doc_buf,
			"M4KK1 4P1 - PAPERS & MAN READER\n"
			"===============================\n\n"
			"Built-in System Reference:\n"
			"  Sys+R       7x4 Launchpad\n"
			"  Sys+Space   Desktop Overview\n"
			"  Alt+Tab     Dynamic Switcher\n"
			"  Sys+N       Notification Center\n"
			"  Sys+L       Lock Screen\n"
			"  Sys+Z       Bypass Transfer\n\n"
			"Select any file on the left to read\n"
			"live documents from /etc and /export/cfg.",
			(int)sizeof(doc_buf));
		return;
	}
	if (idx < 0 || idx >= doc_count) {
		doc_buf[0] = '\0';
		return;
	}
	int fd = musr_sc_open(doc_paths[idx], O_RDONLY);
	if (fd < 0) {
		ex_copy(doc_buf, "(unable to read file)", (int)sizeof(doc_buf));
		return;
	}
	int n = musr_sc_read(fd, doc_buf, (int)sizeof(doc_buf) - 1);
	musr_sc_close(fd);
	if (n < 0) n = 0;
	doc_buf[n] = '\0';
}

static void papers_init(void)
{
	doc_count = 1;
	ex_copy(doc_paths[0], "builtin://guide", 64);
	ex_copy(doc_names[0], "M4KK1 Guide", 24);
	papers_scan_dir("/etc", "etc/");
	papers_scan_dir("/export/cfg", "cfg/");
	sel_doc = 0;
	papers_load_doc(0);
}

/* ── Tab 2: Recorder synth + WAV save + SB16 play ── */

static void rec_synthesize(void)
{
	uint16_t f = rec_freqs[rec_freq_idx];
	int half = 22050 / (2 * (int)f);
	if (half < 1) half = 1;
	for (int i = 0; i < EX_PCM_LEN; i++) {
		/* Triangle + gentle fade envelope */
		int ph = i % (half * 2);
		int tri = (ph < half) ? (ph * 120 / half - 60)
				      : ((half * 2 - ph) * 120 / half - 60);
		int env = 16 - (i * 10) / EX_PCM_LEN;
		int v = 128 + (tri * env) / 16;
		if (v < 0) v = 0;
		if (v > 255) v = 255;
		rec_pcm[i] = (uint8_t)v;
	}
	for (int b = 0; b < 32; b++) {
		int idx = b * (EX_PCM_LEN / 32);
		int d = (int)rec_pcm[idx] - 128;
		if (d < 0) d = -d;
		int pm = d * 14 + 120;
		if (pm > 1000) pm = 1000;
		rec_wave[b] = (uint16_t)pm;
	}
	rec_has_audio = 1;

	/* Persist canonical 44-byte RIFF WAV header + PCM to /export/rec_01.wav */
	musr_sc_mkdir("/export");
	int fd = musr_sc_open("/export/rec_01.wav", O_CREAT | O_WRONLY | O_TRUNC);
	if (fd >= 0) {
		uint8_t hdr[44];
		uint32_t data_sz = (uint32_t)EX_PCM_LEN;
		uint32_t riff_sz = 36u + data_sz;
		memset(hdr, 0, 44);
		hdr[0] = 'R'; hdr[1] = 'I'; hdr[2] = 'F'; hdr[3] = 'F';
		hdr[4] = (uint8_t)(riff_sz & 0xFFu);
		hdr[5] = (uint8_t)((riff_sz >> 8) & 0xFFu);
		hdr[6] = (uint8_t)((riff_sz >> 16) & 0xFFu);
		hdr[7] = (uint8_t)((riff_sz >> 24) & 0xFFu);
		hdr[8] = 'W'; hdr[9] = 'A'; hdr[10] = 'V'; hdr[11] = 'E';
		hdr[12] = 'f'; hdr[13] = 'm'; hdr[14] = 't'; hdr[15] = ' ';
		hdr[16] = 16; hdr[20] = 1; hdr[22] = 1; /* PCM, mono */
		hdr[24] = (uint8_t)(22050 & 0xFF);
		hdr[25] = (uint8_t)((22050 >> 8) & 0xFF);
		hdr[28] = hdr[24]; hdr[29] = hdr[25];
		hdr[32] = 1; hdr[34] = 8; /* 8-bit */
		hdr[36] = 'd'; hdr[37] = 'a'; hdr[38] = 't'; hdr[39] = 'a';
		hdr[40] = (uint8_t)(data_sz & 0xFFu);
		hdr[41] = (uint8_t)((data_sz >> 8) & 0xFFu);
		hdr[42] = (uint8_t)((data_sz >> 16) & 0xFFu);
		hdr[43] = (uint8_t)((data_sz >> 24) & 0xFFu);
		musr_sc_write(fd, hdr, 44);
		musr_sc_write(fd, rec_pcm, EX_PCM_LEN);
		musr_sc_close(fd);
		ex_copy(status_msg, "Recorded 1.0s PCM -> /export/rec_01.wav",
			(int)sizeof(status_msg));
	} else {
		ex_copy(status_msg, "Recorded 1.0s PCM into memory buffer",
			(int)sizeof(status_msg));
	}
}

static void rec_play(void)
{
	if (!rec_has_audio)
		rec_synthesize();
	m4k_play_pcm(rec_pcm, 8192);
	ex_copy(status_msg, "Played PCM preview via SB16", (int)sizeof(status_msg));
	ser_puts("[EXTRAS] SB16 playback triggered\n");
}

/* ── Tab 4: Cylinder inspector ── */

static void cylinder_refresh(void)
{
	lib_count = 0;
	static const char *dirs[2] = { "/lib", "/usr/lib" };
	for (int d = 0; d < 2; d++) {
		int fd = musr_sc_open(dirs[d], O_RDONLY);
		if (fd < 0) continue;
		struct dirent de;
		while (lib_count < 16 && musr_sc_getdents(fd, &de, 1) > 0) {
			if (de.name[0] == '.') continue;
			ex_copy(lib_names[lib_count], de.name, 32);
			lib_count++;
		}
		musr_sc_close(fd);
	}
	cyl_nprocs = musr_sc_getprocs(cyl_procs, 24);
	if (cyl_nprocs < 0) cyl_nprocs = 0;
	musr_sc_sysinfo(&cyl_si);
	cyl_nmounts = musr_sc_mountinfo(cyl_mounts, 8);
	if (cyl_nmounts < 0) cyl_nmounts = 0;
}

/* ── tab renderers ── */

static void render_papers(int y0, int h)
{
	int st = ga_stride(&app);
	int lw = 128;
	ua_fill_round(app.buf, st, app.h, 8, y0, lw, h, UA_R_CARD, UA_SIDEBAR);
	ua_stroke_round(app.buf, st, app.h, 8, y0, lw, h, UA_R_CARD, UA_SEP);
	ga_str_bold(&app, 14, y0 + 6, "DOCUMENTS", UA_LABEL2);
	for (int i = 0; i < doc_count && i < 11; i++) {
		int ry = y0 + 22 + i * 21;
		if (i == sel_doc)
			ua_fill_round(app.buf, st, app.h, 12, ry, lw - 8, 19, 4, UA_BLUE);
		ga_str_clip(&app, 16, ry + 6, doc_names[i], 18,
			    i == sel_doc ? UA_LABEL_ON_BLUE : UA_LABEL);
	}

	int rx = 8 + lw + 8;
	int rw = app.w - rx - 8;
	ua_fill_round(app.buf, st, app.h, rx, y0, rw, h, UA_R_CARD, UA_WELL);
	ua_stroke_round(app.buf, st, app.h, rx, y0, rw, h, UA_R_CARD, UA_SEP);

	ga_str_clip(&app, rx + 8, y0 + 6, doc_paths[sel_doc], (rw - 94) / 6, UA_BLUE);
	ga_str_clip(&app, rx + 9, y0 + 6, doc_paths[sel_doc], (rw - 94) / 6, UA_BLUE);
	ga_button_state(&app, app.w - 86, y0 + 4, 34, 16, "Up",
			doc_scroll > 0 ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);
	ga_button_state(&app, app.w - 48, y0 + 4, 34, 16, "Dn", GA_BTN_NORMAL, 0);
	ua_hline(app.buf, st, app.h, rx + 4, y0 + 22, rw - 8, UA_SEP);

	/* Render scrolled lines */
	int line = 0, vis = 0, col = 0;
	int max_cols = (rw - 16) / 6;
	int max_vis = (h - 32) / 11;
	for (int i = 0; doc_buf[i] && vis < max_vis; i++) {
		char c = doc_buf[i];
		if (c == '\r') continue;
		if (c == '\n' || col >= max_cols) {
			line++;
			col = 0;
			if (line > doc_scroll) vis++;
			if (c == '\n') continue;
		}
		if (line >= doc_scroll && vis < max_vis)
			ga_char(&app, rx + 8 + col * 6, y0 + 28 + vis * 11, c, UA_LABEL);
		col++;
	}
}

static void draw_album_art(int x, int y, int w, int h, int which)
{
	if (which == 0) {
		/* M4KK1 Aurora */
		for (int yy = 0; yy < h; yy++) {
			uint32_t bg = ua_lerp(0x000E1B33u, 0x001E5164u, yy * 255 / (h ? h : 1));
			ga_rect(&app, x, y + yy, w, 1, bg);
		}
		for (int xx = 0; xx < w; xx += 2) {
			int wave = 24 + ((xx * 7) % 19) - ((xx / 6) % 11);
			ga_rect(&app, x + xx, y + h / 3 + wave / 3, 2, 16, 0x0034C759u);
			ga_rect(&app, x + xx, y + h / 3 + wave / 3 + 12, 2, 10, 0x000A84FFu);
		}
	} else if (which == 1) {
		/* Sunset Dunes */
		for (int yy = 0; yy < h; yy++) {
			uint32_t c = yy < h * 6 / 10
				? ua_lerp(0x002B1B4Au, 0x00FF7B3Au, yy * 255 / (h * 6 / 10 + 1))
				: ua_lerp(0x006B3A2Au, 0x0024140Eu, (yy - h * 6 / 10) * 255 / (h * 4 / 10 + 1));
			ga_rect(&app, x, y + yy, w, 1, c);
		}
		ua_disc(app.buf, ga_stride(&app), app.h, x + w / 2, y + h * 5 / 10,
			h / 6, 0x00FFD166u, 0x00FF9500u);
	} else if (which == 2) {
		/* Blueprint Matrix */
		ga_rect(&app, x, y, w, h, 0x00102A4Cu);
		for (int gx = 0; gx < w; gx += 16)
			ga_rect(&app, x + gx, y, 1, h, 0x001F4B7Cu);
		for (int gy = 0; gy < h; gy += 16)
			ga_rect(&app, x, y + gy, w, 1, 0x001F4B7Cu);
		ua_stroke_round(app.buf, ga_stride(&app), app.h,
				x + w / 4, y + h / 4, w / 2, h / 2, 6, 0x005AC8FAu);
	} else {
		/* SMPTE Color Bars */
		static const uint32_t cols[7] = {
			0x00E0E0E0u, 0x00E0E000u, 0x0000E0E0u, 0x0000D000u,
			0x00D000D0u, 0x00D00000u, 0x000000D0u
		};
		int bw = w / 7;
		for (int i = 0; i < 7; i++)
			ga_rect(&app, x + i * bw, y, bw + 1, h, cols[i]);
	}
}

static void render_albums(int y0, int h)
{
	int st = ga_stride(&app);
	/* Large preview on top */
	int pw = app.w - 24, ph = h - 94;
	ua_fill_round(app.buf, st, app.h, 12, y0, pw, ph, UA_R_CARD, UA_WELL);
	draw_album_art(18, y0 + 6, pw - 12, ph - 26, sel_album);
	ga_str_bold(&app, 18, y0 + ph - 14, album_titles[sel_album], UA_LABEL);

	/* 4 thumbnail cards below */
	int ty = y0 + ph + 8;
	int tw = (app.w - 42) / 4;
	int th = 78;
	for (int i = 0; i < 4; i++) {
		int tx = 12 + i * (tw + 6);
		ua_fill_round(app.buf, st, app.h, tx, ty, tw, th, UA_R_CARD, UA_SIDEBAR);
		draw_album_art(tx + 5, ty + 5, tw - 10, th - 24, i);
		ga_str_clip(&app, tx + 6, ty + th - 14, album_titles[i], (tw - 10) / 6,
			    i == sel_album ? UA_BLUE : UA_LABEL2);
		ua_stroke_round(app.buf, st, app.h, tx, ty, tw, th, UA_R_CARD,
				i == sel_album ? UA_BLUE : UA_SEP);
	}
}

static void render_recorder(int y0, int h)
{
	(void)h;
	ga_str_bold(&app, 14, y0 + 4, "PCM Audio Recorder & SB16 Preview", UA_LABEL);
	ga_str(&app, 14, y0 + 18, "Format: 22050 Hz, 8-bit unsigned mono WAV (/export/rec_01.wav)",
	       UA_LABEL2);

	/* Waveform visualization */
	ga_graph(&app, 14, y0 + 36, app.w - 28, 124, rec_wave,
		 rec_has_audio ? 32 : 0, 32, UA_BLUE, UA_BLUE_TINT);
	if (!rec_has_audio)
		ga_str(&app, 140, y0 + 94, "Click 'Record Tone' to capture PCM", UA_LABEL3);

	/* Frequency selector pills */
	ga_str(&app, 14, y0 + 174, "Test Tone:", UA_LABEL2);
	for (int i = 0; i < 4; i++) {
		ga_button_state(&app, 86 + i * 94, y0 + 168, 88, 22, rec_freq_names[i],
				i == rec_freq_idx ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	}

	/* Transport controls */
	ga_button_state(&app, 14, y0 + 206, 130, 26, "Record Tone (WAV)", GA_BTN_PRESSED, 0);
	ga_button_state(&app, 156, y0 + 206, 130, 26, "Play (SB16)",
			rec_has_audio ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);
}

static void render_fonts(int y0, int h)
{
	int st = ga_stride(&app);
	/* Left: 16x6 ASCII glyph grid */
	int gx = 10, gy = y0, gw = 264, gh = h - 68;
	ua_fill_round(app.buf, st, app.h, gx, gy, gw, gh, UA_R_CARD, UA_WELL);
	ua_stroke_round(app.buf, st, app.h, gx, gy, gw, gh, UA_R_CARD, UA_SEP);
	for (int i = 0; i < 95; i++) {
		int col = i % 16;
		int row = i / 16;
		int cx = gx + 6 + col * 16;
		int cy = gy + 8 + row * 31;
		if (i == sel_glyph)
			ua_fill_round(app.buf, st, app.h, cx - 2, cy - 3, 14, 14, 3, UA_BLUE);
		ga_char(&app, cx + 2, cy, (char)(32 + i),
			i == sel_glyph ? UA_LABEL_ON_BLUE : UA_LABEL);
	}

	/* Right: inspect the actual desktop coverage mask */
	int ix = gx + gw + 10;
	int iw = app.w - ix - 10;
	ua_fill_round(app.buf, st, app.h, ix, gy, iw, gh, UA_R_CARD, UA_SIDEBAR);
	ua_stroke_round(app.buf, st, app.h, ix, gy, iw, gh, UA_R_CARD, UA_SEP);

	char title[24], num[12];
	title[0] = '\0';
	ex_append(title, "Glyph '", 24);
	char cbuf[2] = { (char)(32 + sel_glyph), '\0' };
	ex_append(title, cbuf, 24);
	ex_append(title, "' (#", 24);
	ga_itoa(32 + sel_glyph, num);
	ex_append(title, num, 24);
	ex_append(title, ")", 24);
	ga_str_bold(&app, ix + 10, gy + 8, title, UA_LABEL);

	const uint8_t *bits = ui_body[sel_glyph];
	int cell = (gh - 56) / 16;
	if (cell > (iw - 8) / 16) cell = (iw - 8) / 16;
	int mx0 = ix + (iw - 16 * cell) / 2;
	for (int i = 0; i < 256; i++) {
		int coverage = (bits[i/2] >> ((i & 1) ? 0 : 4)) & 15;
		ga_rect(&app, mx0 + (i%16)*cell, gy+28+(i/16)*cell,
			cell, cell, ua_blend(UA_WINDOW_BG, UA_LABEL, coverage*17));
	}
	ga_str(&app, ix + 10, gy + gh - 20, "Adwaita Sans   12 px", UA_LABEL2);

	/* Bottom specimen strip */
	int sy = gy + gh + 8;
	ua_fill_round(app.buf, st, app.h, 10, sy, app.w - 20, 56, UA_R_CARD, UA_SIDEBAR);
	ga_str2(&app, 18, sy + 8, "M4KK1 4P1 Typography", UA_LABEL);
	ga_str(&app, 18, sy + 30, "The quick brown fox jumps over the lazy dog 0123456789",
	       UA_LABEL2);
}

static void render_cylinder(int y0, int h)
{
	int st = ga_stride(&app);
	int lw = 196;
	/* Left: .lf Dynamic Libraries & Mounts */
	ua_fill_round(app.buf, st, app.h, 8, y0, lw, h, UA_R_CARD, UA_SIDEBAR);
	ua_stroke_round(app.buf, st, app.h, 8, y0, lw, h, UA_R_CARD, UA_SEP);
	ga_str_bold(&app, 16, y0 + 8, "DYNAMIC LIBS (.lf)", UA_LABEL2);
	ua_hline(app.buf, st, app.h, 12, y0 + 22, lw - 8, UA_SEP);

	if (lib_count == 0) {
		ga_str(&app, 16, y0 + 30, "(no .lf files in /lib)", UA_LABEL3);
		ga_str(&app, 16, y0 + 44, "Loader: ldso.c (.lf/.m4ll)", UA_LABEL2);
	} else {
		for (int i = 0; i < lib_count && i < 8; i++)
			ga_str_clip(&app, 16, y0 + 28 + i * 14, lib_names[i], 28, UA_LABEL);
	}

	int my = y0 + 150;
	ua_hline(app.buf, st, app.h, 12, my, lw - 8, UA_SEP);
	ga_str_bold(&app, 16, my + 6, "NAMESPACES / MOUNTS", UA_LABEL2);
	for (int i = 0; i < cyl_nmounts && i < 5; i++) {
		char mline[32];
		mline[0] = '\0';
		ex_append(mline, cyl_mounts[i].target, 32);
		ex_append(mline, " (", 32);
		ex_append(mline, cyl_mounts[i].fstype, 32);
		ex_append(mline, ")", 32);
		ga_str_clip(&app, 16, my + 22 + i * 14, mline, 28, UA_LABEL2);
	}

	/* Right: Active Processes / Containers */
	int rx = 8 + lw + 8;
	int rw = app.w - rx - 8;
	ua_fill_round(app.buf, st, app.h, rx, y0, rw, h, UA_R_CARD, UA_WELL);
	ua_stroke_round(app.buf, st, app.h, rx, y0, rw, h, UA_R_CARD, UA_SEP);
	ga_str_bold(&app, rx + 10, y0 + 8, "CONTAINERS & PROCESSES", UA_LABEL2);
	ga_button_state(&app, app.w - 76, y0 + 4, 62, 16, "Refresh", GA_BTN_NORMAL, 0);
	ua_hline(app.buf, st, app.h, rx + 4, y0 + 24, rw - 8, UA_SEP);

	for (int i = 0; i < cyl_nprocs && i < 14; i++) {
		char line[48], num[12];
		line[0] = '\0';
		ex_append(line, "#", 48);
		ga_itoa((int)cyl_procs[i].pid, num);
		ex_append(line, num, 48);
		ex_append(line, "  ", 48);
		ex_append(line, cyl_procs[i].name, 48);
		ga_str_clip(&app, rx + 10, y0 + 30 + i * 15, line, 32, UA_LABEL);

		ga_itoa((int)cyl_procs[i].mem_kb, num);
		ex_append(num, "K", 12);
		ga_str(&app, rx + rw - 44, y0 + 30 + i * 15, num, UA_LABEL2);
	}

	/* Memory summary footer inside right card */
	char mems[44], num[12];
	mems[0] = '\0';
	ex_append(mems, "RAM Free: ", 44);
	ga_itoa((int)(cyl_si.free_ram / 1024u), num);
	ex_append(mems, num, 44);
	ex_append(mems, " KB  Procs: ", 44);
	ga_itoa((int)cyl_si.process_count, num);
	ex_append(mems, num, 44);
	ga_str(&app, rx + 10, y0 + h - 16, mems, UA_BLUE);
}

static void extras_load_initial_tab(void)
{
	char b[8];
	int fd = musr_sc_open("/tmp/.m4_extras_tab", O_RDONLY);
	if (fd < 0)
		return;
	int n = musr_sc_read(fd, b, (int)sizeof(b) - 1);
	musr_sc_close(fd);
	musr_sc_unlink("/tmp/.m4_extras_tab");
	if (n > 0 && b[0] >= '0' && b[0] <= '4') {
		tab = b[0] - '0';
		app.title = tab_names[tab];
	}
}

static void render(void)
{
	int st = ga_stride(&app);
	ga_rect(&app, 0, 0, app.w, app.h, UA_WINDOW_BG);
	app.title = tab_names[tab];
	ga_chrome(&app, tab_names[tab]);

	/* 5-tab bar */
	int ty = GA_TITLE_H + 6;
	int tw = (app.w - 32) / EX_TABS;
	for (int i = 0; i < EX_TABS; i++) {
		int tx = 8 + i * (tw + 4);
		ga_button_state(&app, tx, ty, tw, 22, tab_names[i],
				i == tab ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	}

	int cy = ty + 28;
	int ch = app.h - cy - 26;
	if (tab == 0) render_papers(cy, ch);
	else if (tab == 1) render_albums(cy, ch);
	else if (tab == 2) render_recorder(cy, ch);
	else if (tab == 3) render_fonts(cy, ch);
	else render_cylinder(cy, ch);

	/* Bottom status bar */
	int fy = app.h - 22;
	ga_rect(&app, 0, fy, app.w, 22, UA_STATUS_BAR);
	ua_hline(app.buf, st, app.h, 0, fy, app.w, UA_SEP);
	ga_str_clip(&app, 10, fy + 7, status_msg, (app.w - 20) / 6, UA_LABEL2);
}

/* ── click handling ── */

static void handle_click(int lx, int ly)
{
	int ty = GA_TITLE_H + 6;
	int tw = (app.w - 32) / EX_TABS;
	for (int i = 0; i < EX_TABS; i++) {
		int tx = 8 + i * (tw + 4);
		if (ga_in(lx, ly, tx, ty, tw, 22)) {
			tab = i;
			if (tab == 4) cylinder_refresh();
			return;
		}
	}

	int cy = ty + 28;
	int ch = app.h - cy - 26;

	if (tab == 0) {
		if (ga_in(lx, ly, 8, cy + 22, 128, ch - 22)) {
			int idx = (ly - (cy + 22)) / 21;
			if (idx >= 0 && idx < doc_count) {
				sel_doc = idx;
				papers_load_doc(idx);
			}
		} else if (ga_in(lx, ly, app.w - 86, cy + 4, 34, 16)) {
			if (doc_scroll > 0) doc_scroll--;
		} else if (ga_in(lx, ly, app.w - 48, cy + 4, 34, 16)) {
			doc_scroll++;
		}
	} else if (tab == 1) {
		int ph = ch - 94;
		int y_thumb = cy + ph + 8;
		int tw4 = (app.w - 42) / 4;
		for (int i = 0; i < 4; i++) {
			int tx = 12 + i * (tw4 + 6);
			if (ga_in(lx, ly, tx, y_thumb, tw4, 78)) {
				sel_album = i;
				ex_copy(status_msg, album_titles[i], (int)sizeof(status_msg));
			}
		}
	} else if (tab == 2) {
		for (int i = 0; i < 4; i++) {
			if (ga_in(lx, ly, 86 + i * 94, cy + 168, 88, 22))
				rec_freq_idx = i;
		}
		if (ga_in(lx, ly, 14, cy + 206, 130, 26))
			rec_synthesize();
		else if (ga_in(lx, ly, 156, cy + 206, 130, 26))
			rec_play();
	} else if (tab == 3) {
		int gx = 10, gy = cy, gw = 264, gh = ch - 68;
		if (ga_in(lx, ly, gx + 4, gy + 4, gw - 8, gh - 8)) {
			int c = (lx - (gx + 6)) / 16;
			int r = (ly - (gy + 8)) / 31;
			if (c >= 0 && c < 16 && r >= 0 && r < 6 && r * 16 + c < 95)
				sel_glyph = r * 16 + c;
		}
	} else if (tab == 4) {
		if (ga_in(lx, ly, app.w - 76, cy + 4, 62, 16)) {
			cylinder_refresh();
			ex_copy(status_msg, "Cylinder refreshed /lib & processes",
				(int)sizeof(status_msg));
		}
	}
}

void _start(void)
{
	ser_puts("[EXTRAS] starting\n");
	app.stride = EX_W;
	app.buf = ga_surface_pixels(EX_W, EX_H);
	extras_load_initial_tab();
	papers_init();
	cylinder_refresh();
	/* Paint initial frame BEFORE ga_init exposes buffer_ptr (zero black flash) */
	render();
	if (ga_init(&app) != 0) {
		ser_puts("[EXTRAS] copland not ready\n");
		m4k_exit(1);
	}
	render();
	ga_flip(&app);
	m4k_yield();
	ser_puts("[EXTRAS] surface ready\n");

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

		int ch;
		int pend = 0, cx = 0;
		while ((ch = ga_getkey(&app)) >= 0) {
			if (pend == 1) { cx = ch; pend = 2; continue; }
			if (pend == 2) {
				handle_click(cx, ch);
				dirty = 1;
				pend = 0;
				continue;
			}
			if (ch == 0xF1 || ch == 0xF2) { pend = 1; continue; }
			if (ch == 'q' || ch == 27) {
				ser_puts("[EXTRAS] exit\n");
				m4k_exit(0);
			}
			if (ch >= '1' && ch <= '5') {
				tab = ch - '1';
				if (tab == 4) cylinder_refresh();
				dirty = 1;
			} else if (ch == ',' || ch == '.') {
				tab = (ch == ',') ? (tab + EX_TABS - 1) % EX_TABS
						  : (tab + 1) % EX_TABS;
				if (tab == 4) cylinder_refresh();
				dirty = 1;
			} else if (tab == 2 && ch == 'r') {
				rec_synthesize();
				dirty = 1;
			} else if (tab == 2 && ch == 'p') {
				rec_play();
				dirty = 1;
			} else if (tab == 3 && ch >= 32 && ch <= 126) {
				sel_glyph = ch - 32;
				dirty = 1;
			}
		}

		if (dirty) {
			render();
			ga_flip(&app);
		}
		m4k_sleep(50);
	}
	m4k_exit(0);
}
