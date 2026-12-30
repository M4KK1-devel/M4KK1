/*
 * ==== MPL4YER — Week 2 Expanded Coverflow & Turntable Media Player ====
 * M4KK1 4P1 - usr/src/cmd/mpl4yer.c
 * Description: Copland client matching Week 2 draft (3.jpg, 430x300):
 *   - Minimal monochrome ○ ○ ○ titlebar controls (zero macOS colored traffic
 *     lights) and 1:1.15:1 |V| glyph.
 *   - Expanded Coverflow View (default, 3.jpg):
 *       * Collapsible left quickbar (< / >) with track thumbnails
 *       * Center top spotlight cone illuminating center prism album cover
 *       * Toggleable plastic jewel-case gloss reflection ([Case] / 'g')
 *       * Interactive pull-out vinyl disc on left of sleeve (click or 'e')
 *       * Lyrics overlay toggle ([Lyric] / 'y')
 *   - 3rd-gen Turntable View toggle ([Deck] / 'v'): spinning vinyl + tonearm.
 *   - Bottom transport bar: Money + elapsed/total scrubber, transport buttons
 *     (|< < || > >|), volume slider wired to real SB16 m4k_audio_play &
 *     bidirectional m4k_media_set_state / m4k_media_poll_cmd bus!
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"
#include "../lib/sf_symbols.h"

int out_fd = 1;
char cwd[256] = "/";

/* width unique per GUI app (exact contract: 430 x 300) */
#define MP_W          430
#define MP_H          300

#define MP_MB_ADDR    0x04049000u
#define MP_MB_MAGIC   0x4D503100u   /* "MP1 " */

#define MP_CHUNK      8192
#define MP_MAX_PCM    (22050 * 24)

#define MP_SIDE_W     102
#define MP_BAR_H      60
#define MP_MAX_TRACKS 12

#define MP_VIEW_COVERFLOW 0
#define MP_VIEW_TURNTABLE 1

static struct ga_app app = {
	.w = MP_W, .h = MP_H,
	.mb_addr = MP_MB_ADDR, .mb_magic = MP_MB_MAGIC,
	.title = "Player",
};

struct mp_track {
	char title[24];
	char artist[20];
	char path[96];
	int synth_id;        /* 0=Money, 1=Time, 2=Breathe, -1=VFS file */
	uint32_t cover_a;
	uint32_t cover_b;
	uint32_t label_col;
};

static struct mp_track playlist[MP_MAX_TRACKS];
static int track_count;
static int playback_error;
static int cur_track;

static uint8_t pcm[MP_MAX_PCM];
static int pcm_len;
static uint32_t cur_sample_rate = 22050u;
static int pos;
static int playing;
static int volume = 6;
static int view_mode = MP_VIEW_COVERFLOW;
static int show_lyrics;
static int gloss_case = 1;       /* Week 2 jewel-case gloss reflection (3.jpg) */
static int quickbar_open = 1;    /* Week 2 collapsible left quickbar (3.jpg) */
static int vinyl_pulled = 1;     /* Week 2 pull-out vinyl disc target (3.jpg) */
static int vinyl_pull_px = 28;   /* Current animated pull-out offset (0..32) */
static int vinyl_deg;

static uint8_t chunk[MP_CHUNK];
static uint16_t bars[8];

/* 91-entry quarter-wave sine table (0..90 deg, scale = 1024) */
static const int16_t mp_sin90[91] = {
	   0,   18,   36,   54,   71,   89,  107,  125,  143,  160,
	 178,  195,  213,  230,  248,  265,  282,  299,  316,  333,
	 350,  367,  384,  400,  416,  433,  449,  465,  481,  496,
	 512,  527,  543,  558,  573,  587,  602,  616,  630,  644,
	 658,  672,  685,  698,  711,  724,  737,  749,  761,  773,
	 784,  796,  807,  818,  828,  839,  849,  859,  868,  878,
	 887,  896,  904,  912,  920,  928,  935,  943,  949,  956,
	 962,  968,  974,  979,  984,  989,  994,  998, 1002, 1005,
	1008, 1011, 1014, 1016, 1018, 1020, 1022, 1023, 1023, 1024,
	1024
};

static int mp_sin(int deg)
{
	deg %= 360;
	if (deg < 0) deg += 360;
	if (deg <= 90) return mp_sin90[deg];
	if (deg <= 180) return mp_sin90[180 - deg];
	if (deg <= 270) return -mp_sin90[deg - 180];
	return -mp_sin90[360 - deg];
}

static int mp_cos(int deg) { return mp_sin(deg + 90); }

static void mp_putpx(int x, int y, uint32_t c)
{
	if (x >= 0 && x < MP_W && y >= 0 && y < MP_H)
		app.buf[y * MP_W + x] = c;
}

static void mp_blendpx(int x, int y, uint32_t c, int alpha)
{
	if (x >= 0 && x < MP_W && y >= 0 && y < MP_H)
		app.buf[y * MP_W + x] = ua_blend(app.buf[y * MP_W + x], c, alpha);
}

static void mp_line(int x0, int y0, int x1, int y1, int thick, uint32_t c)
{
	int dx = x1 - x0, dy = y1 - y0;
	int sx = dx >= 0 ? 1 : -1, sy = dy >= 0 ? 1 : -1;
	if (dx < 0) dx = -dx;
	if (dy < 0) dy = -dy;
	int err = dx - dy;
	for (;;) {
		if (thick <= 1) {
			mp_putpx(x0, y0, c);
		} else {
			int r = thick / 2;
			for (int oy = -r; oy <= r; oy++)
				for (int ox = -r; ox <= r; ox++)
					mp_putpx(x0 + ox, y0 + oy, c);
		}
		if (x0 == x1 && y0 == y1) break;
		int e2 = err * 2;
		if (e2 > -dy) { err -= dy; x0 += sx; }
		if (e2 < dx)  { err += dx; y0 += sy; }
	}
}

static void mp_circle_ring(int cx, int cy, int r, uint32_t c)
{
	int x = r, y = 0, err = 1 - r;
	while (x >= y) {
		mp_putpx(cx + x, cy + y, c); mp_putpx(cx + y, cy + x, c);
		mp_putpx(cx - y, cy + x, c); mp_putpx(cx - x, cy + y, c);
		mp_putpx(cx - x, cy - y, c); mp_putpx(cx - y, cy - x, c);
		mp_putpx(cx + y, cy - x, c); mp_putpx(cx + x, cy - y, c);
		y++;
		if (err < 0) err += 2 * y + 1;
		else { x--; err += 2 * (y - x) + 1; }
	}
}

static int mp_ends_with_ci(const char *s, const char *suf)
{
	int ls = ga_strlen(s), lf = ga_strlen(suf);
	if (ls < lf) return 0;
	for (int i = 0; i < lf; i++) {
		char a = s[ls - lf + i], b = suf[i];
		if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
		if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
		if (a != b) return 0;
	}
	return 1;
}

static void mp_copy_str(char *dst, int cap, const char *src)
{
	int i = 0;
	while (src && src[i] && i < cap - 1) { dst[i] = src[i]; i++; }
	dst[i] = '\0';
}

/* ── Week 2 Minimal Monochrome Titlebar (zero macOS colored traffic lights) ── */
static void mp_chrome(void)
{
	int dark = (int)ua_theme_id();
	int cy = GA_TITLE_H / 2;
	ua_aqua_titlebar(app.buf, MP_W, MP_H, 0, 0, MP_W, GA_TITLE_H);
	for (int i = 0; i < 3; i++) {
		int cx = UA_TRAFFIC_X0 + i * UA_TRAFFIC_GAP;
		ua_disc(app.buf, MP_W, MP_H, cx, cy, UA_TRAFFIC_R,
		        dark ? 0x002B2F38u : 0x00EFEFF3u,
		        dark ? 0x008A92A0u : 0x00727A86u);
	}
	/* Week 2 |V| 1 : 1.25 : 1 mini emblem (bar=3, v=4, bar=3, h=10) + Player */
	int tx = (MP_W - 6 * 6) / 2 + 6;
	int ex = tx - 18;
	int ey = cy - 5;
	uint32_t lc = dark ? UA_LABEL : 0x003E4044u;
	ga_rect(&app, ex, ey, 3, 10, lc);
	for (int r = 0; r < 10; r++) {
		int span = 4 - (r * 3) / 9;
		if (span < 1) span = 1;
		ga_rect(&app, ex + 4 + (4 - span) / 2, ey + r, span, 1, UA_BLUE);
	}
	ga_rect(&app, ex + 9, ey, 3, 10, lc);
	if (!dark) ga_str_bold(&app, tx, cy - 2, "Player", 0x00FFFFFFu);
	ga_str_bold(&app, tx, cy - 3, "Player", lc);
}

/* ── Built-in track synthesizers ── */
static uint16_t rd_le16(const uint8_t *p)
{
	return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd_le32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
	     | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Real RIFF/WAVE + raw PCM decoder (supports 8-bit/16-bit, mono/stereo) */
static int load_pcm_file(const char *path)
{
	int fd = musr_sc_open(path, O_RDONLY);
	if (fd < 0) return -1;
	int n = musr_sc_read(fd, pcm, MP_MAX_PCM);
	musr_sc_close(fd);
	if (n <= 44) return -1;

	cur_sample_rate = 22050u;
	if (pcm[0] == 'R' && pcm[1] == 'I' && pcm[2] == 'F' && pcm[3] == 'F'
	    && pcm[8] == 'W' && pcm[9] == 'A' && pcm[10] == 'V' && pcm[11] == 'E') {
		uint16_t channels = 1, bits = 8;
		uint32_t sr = 22050u;
		int data_off = -1, data_sz = 0;
		int off = 12;
		while (off + 8 <= n) {
			uint32_t csz = rd_le32(pcm + off + 4);
			if (pcm[off] == 'f' && pcm[off + 1] == 'm'
			    && pcm[off + 2] == 't' && pcm[off + 3] == ' '
			    && off + 24 <= n) {
				channels = rd_le16(pcm + off + 10);
				sr = rd_le32(pcm + off + 12);
				bits = rd_le16(pcm + off + 22);
			} else if (pcm[off] == 'd' && pcm[off + 1] == 'a'
			           && pcm[off + 2] == 't' && pcm[off + 3] == 'a') {
				data_off = off + 8;
				data_sz = (int)csz;
				break;
			}
			if (csz > (uint32_t)(n-off-8)) return -1;
			int step = 8 + (int)csz + ((csz & 1u) ? 1 : 0);
			if (step <= 8) break;
			off += step;
		}
		if (data_off < 0 || data_sz <= 0) return -1;
		if (data_sz > n - data_off) data_sz = n - data_off;
		if (data_sz <= 0) return -1;
		if (sr >= 8000u && sr <= 44100u) cur_sample_rate = sr;
		if ((channels != 1 && channels != 2) || (bits != 8 && bits != 16)) return -1;

		int out_n = 0;
		if (bits == 16) {
			int frame = 2 * (int)channels;
			for (int i = 0; i + frame <= data_sz && out_n < MP_MAX_PCM; i += frame) {
				int s0 = (int)(int16_t)rd_le16(pcm + data_off + i);
				if (channels == 2) {
					int s1 = (int)(int16_t)rd_le16(pcm + data_off + i + 2);
					s0 = (s0 + s1) / 2;
				}
				int v = (s0 >> 8) + 128;
				if (v < 0) v = 0;
				if (v > 255) v = 255;
				pcm[out_n++] = (uint8_t)v;
			}
		} else {
			int frame = (int)channels;
			for (int i = 0; i + frame <= data_sz && out_n < MP_MAX_PCM; i += frame) {
				int v = (int)pcm[data_off + i];
				if (channels == 2)
					v = (v + (int)pcm[data_off + i + 1]) / 2;
				pcm[out_n++] = (uint8_t)v;
			}
		}
		pcm_len = out_n;
		pos = 0;
		return out_n > 0 ? 0 : -1;
	}

	if (!mp_ends_with_ci(path, ".pcm")) return -1;
	pcm_len = n;
	pos = 0;
	return 0;
}

static void select_track(int idx, int auto_play)
{
	if (idx < 0 || idx >= track_count) return;
	cur_track = idx;
	playing = 0;
	pcm_len = pos = 0;
	playback_error = load_pcm_file(playlist[idx].path) != 0;
	if (playback_error) return;
	if (auto_play) {
		playing = 1;
		vinyl_pulled = 1;
	}
}

static void add_vfs_track(const char *dir, const char *name)
{
	if (track_count >= MP_MAX_TRACKS) return;
	char full[96];
	int o = 0;
	for (int i = 0; dir[i] && o < 90; i++) full[o++] = dir[i];
	if (o > 0 && full[o - 1] != '/' && o < 90) full[o++] = '/';
	for (int i = 0; name[i] && o < 95; i++) full[o++] = name[i];
	full[o] = '\0';
	for (int i = 0; i < track_count; i++)
		if (playlist[i].path[0] && musr_strcmp(playlist[i].path, full) == 0)
			return;
	struct mp_track *tr = &playlist[track_count++];
	mp_copy_str(tr->title, sizeof(tr->title), name);
	mp_copy_str(tr->artist, sizeof(tr->artist), "VFS Audio");
	mp_copy_str(tr->path, sizeof(tr->path), full);
	tr->synth_id = -1;
	tr->cover_a = 0x001A344Cu;
	tr->cover_b = 0x00346888u;
	tr->label_col = 0x003080C0u;
}

static void scan_vfs_dir(const char *dir)
{
	int fd = musr_sc_open(dir, O_RDONLY);
	if (fd < 0) return;
	static struct dirent dbuf[32];
	int n = musr_sc_getdents(fd, dbuf, 32);
	musr_sc_close(fd);
	if (n <= 0) return;
	if (n > 32) n = 32;
	for (int i = 0; i < n && track_count < MP_MAX_TRACKS; i++) {
		if (dbuf[i].type == 2) continue;
		if (mp_ends_with_ci(dbuf[i].name, ".wav")
		    || mp_ends_with_ci(dbuf[i].name, ".pcm"))
			add_vfs_track(dir, dbuf[i].name);
	}
}

static void init_playlist(void)
{
	track_count = 0;
	scan_vfs_dir("/");
	scan_vfs_dir("/export");
	scan_vfs_dir("/export/music");
	scan_vfs_dir("/usr/share");
}

static void poll_now(void)
{
	int fd = musr_sc_open("/export/cfg/mpl4yer/now.txt", O_RDONLY);
	if (fd < 0) return;
	char b[96];
	int n = musr_sc_read(fd, b, sizeof(b) - 1);
	musr_sc_close(fd);
	if (n <= 0) return;
	musr_sc_unlink("/export/cfg/mpl4yer/now.txt");
	while (n > 0 && (b[n - 1] == '\n' || b[n - 1] == '\r')) n--;
	b[n] = '\0';
	if (n <= 0) return;
	const char *nm = b;
	for (const char *p = b; *p; p++)
		if (*p == '/') nm = p + 1;
	int slot = -1;
	for (int i = 0; i < track_count; i++)
		if (playlist[i].path[0] && musr_strcmp(playlist[i].path, b) == 0) {
			slot = i; break;
		}
	if (slot < 0) {
		slot = (track_count < MP_MAX_TRACKS) ? track_count++ : MP_MAX_TRACKS - 1;
		mp_copy_str(playlist[slot].title, 24, nm);
		mp_copy_str(playlist[slot].artist, 20, "Opened File");
		mp_copy_str(playlist[slot].path, 96, b);
		playlist[slot].synth_id = -1;
		playlist[slot].cover_a = 0x001C2C44u;
		playlist[slot].cover_b = 0x00345680u;
		playlist[slot].label_col = 0x0020508Cu;
	}
	select_track(slot, 1);
}

static void mp_publish_media(void)
{
	struct m4k_bus_media_state st;
	memset(&st, 0, sizeof(st));
	st.active = pcm_len && !playback_error && (playing || pos) ? 1u : 0u;
	st.playing = playing ? 1u : 0u;
	st.volume = (uint32_t)((volume * 100) / 8);
	st.muted = (volume == 0) ? 1u : 0u;
	uint32_t sr = cur_sample_rate ? cur_sample_rate : 22050u;
	st.pos_ms = ((uint32_t)pos / sr) * 1000u + ((uint32_t)pos % sr) * 1000u / sr;
	st.dur_ms = ((uint32_t)pcm_len / sr) * 1000u + ((uint32_t)pcm_len % sr) * 1000u / sr;
	st.sample_rate = sr;
	st.channels = 1u;
	if (cur_track >= 0 && cur_track < track_count) {
		mp_copy_str(st.title, sizeof(st.title), playlist[cur_track].title);
		mp_copy_str(st.artist, sizeof(st.artist), playlist[cur_track].artist);
	}
	(void)m4k_audio_get_spectrum(st.bands);
	(void)m4k_media_set_state(&st);
}

static int play_chunk(void)
{
	int remain = pcm_len - pos;
	if (remain <= 0) return 0;
	int n = remain < MP_CHUNK ? remain : MP_CHUNK;
	int scale = volume * 32;
	for (int i = 0; i < n; i++) {
		int v = ((pcm[pos + i] - 128) * scale >> 8) + 128;
		if (v < 0) v = 0;
		if (v > 255) v = 255;
		chunk[i] = (uint8_t)v;
	}
	if (m4k_audio_play(chunk, (uint32_t)n, cur_sample_rate ? cur_sample_rate : 22050u,
	                   M4K_AUDIO_FMT_U8_MONO) < 0) {
		playing = 0;
		playback_error = 2;
		mp_publish_media();
		return -1;
	}
	pos += n;
	mp_publish_media();
	return n;
}

static void compute_bars(void)
{
	int start = pos;
	for (int b = 0; b < 8; b++) {
		int span = 128, acc = 0, cnt = 0;
		for (int i = 0; i < span; i++) {
			int idx = start + b * span + i;
			if (idx >= pcm_len) break;
			int d = pcm[idx] - 128;
			acc += d < 0 ? -d : d;
			cnt++;
		}
		int lvl = cnt ? acc / cnt : 0;
		int pm = lvl * 26;
		if (pm > 1000) pm = 1000;
		bars[b] = (uint16_t)((bars[b] * 2 + pm) / 3);
	}
}

/* ── Draw Prism Artwork ── */
static void draw_prism_art(int cx, int cy, int r, int deg)
{
	int x0 = cx + (mp_sin(deg) * r) / 1024;
	int y0 = cy - (mp_cos(deg) * r) / 1024;
	int x1 = cx + (mp_sin(deg + 120) * r) / 1024;
	int y1 = cy - (mp_cos(deg + 120) * r) / 1024;
	int x2 = cx + (mp_sin(deg + 240) * r) / 1024;
	int y2 = cy - (mp_cos(deg + 240) * r) / 1024;

	int bx0 = cx - (mp_cos(deg) * (r + 10)) / 1024;
	int by0 = cy - (mp_sin(deg) * (r + 10)) / 1024;
	mp_line(bx0, by0, cx - (mp_cos(deg) * (r / 2)) / 1024,
	        cy - (mp_sin(deg) * (r / 2)) / 1024, 1, 0x00FFFFFFu);

	static const uint32_t spec[5] = {
		0x00FF3B30u, 0x00FF9500u, 0x00FFCC00u, 0x0034C759u, 0x000A84FFu
	};
	for (int s = 0; s < 5; s++) {
		int a = deg + (s - 2) * 8;
		mp_line(cx + (mp_cos(a) * (r / 2)) / 1024,
		        cy + (mp_sin(a) * (r / 2)) / 1024,
		        cx + (mp_cos(a) * (r + 12)) / 1024,
		        cy + (mp_sin(a) * (r + 12)) / 1024, 1, spec[s]);
	}
	mp_line(x0, y0, x1, y1, 1, 0x00E8F0FFu);
	mp_line(x1, y1, x2, y2, 1, 0x00E8F0FFu);
	mp_line(x2, y2, x0, y0, 1, 0x00E8F0FFu);
}

static int cur_side_w(void)
{
	if (view_mode == MP_VIEW_TURNTABLE) return MP_SIDE_W;
	return quickbar_open ? MP_SIDE_W : 22;
}

/* ── Week 2 Collapsible Left Quickbar / Playlist Sidebar (3.jpg) ── */
static void render_quickbar(void)
{
	int body_top = GA_TITLE_H;
	int body_h = MP_H - GA_TITLE_H - MP_BAR_H;
	int sw = cur_side_w();
	int dark = (int)ua_theme_id();

	ua_vgrad_rect(app.buf, MP_W, MP_H, 0, body_top, sw, body_h,
	              dark ? 0x00242830u : 0x00EAEFF5u,
	              dark ? 0x001B1E25u : 0x00DCE3EBu);
	ua_vline(app.buf, MP_W, MP_H, sw, body_top, body_h, UA_SEP);

	if (sw <= 24) {
		/* Collapsed vertical quickbar strip with '>' expand + mini icon dots */
		ua_fill_round(app.buf, MP_W, MP_H, 3, body_top + 4, 16, 16, 4, UA_FILL3);
		ga_char(&app, 8, body_top + 8, '>', UA_LABEL);
		for (int i = 0; i < track_count && i < 6; i++) {
			int ry = body_top + 28 + i * 24;
			ua_fill_round(app.buf, MP_W, MP_H, 4, ry, 14, 14, 3,
			              i == cur_track ? UA_BLUE : playlist[i].cover_b);
		}
		return;
	}

	sf_draw(app.buf, MP_W, MP_H, 5, body_top + 3, SF_MUSIC, UA_BLUE);
	ga_str_bold(&app, 20, body_top + 7, "Tracks", UA_LABEL);
	if (view_mode == MP_VIEW_COVERFLOW) {
		ua_fill_round(app.buf, MP_W, MP_H, sw - 20, body_top + 3, 16, 15, 4, UA_FILL3);
		ga_char(&app, sw - 15, body_top + 7, '<', UA_LABEL2);
	}
	ua_hline(app.buf, MP_W, MP_H, 6, body_top + 20, sw - 12, UA_SEP);

	int max_rows = (body_h - 24) / 26;
	for (int i = 0; i < track_count && i < max_rows; i++) {
		int ry = body_top + 24 + i * 26;
		int active = (i == cur_track);
		if (active)
			ua_fill_round_grad(app.buf, MP_W, MP_H, 4, ry, sw - 8,
			                   23, 5, UA_AQUA_TOP, UA_AQUA_BOT, 0x00245AA0u, 100);
		ua_fill_round(app.buf, MP_W, MP_H, 7, ry + 3, 16, 16, 3,
		              playlist[i].cover_b);
		mp_line(11, ry + 15, 15, ry + 7, 1, 0x00FFFFFFu);
		mp_line(15, ry + 7, 19, ry + 15, 1, 0x00FFFFFFu);
		mp_line(11, ry + 15, 19, ry + 15, 1, 0x005AC8FAu);

		ga_str_clip(&app, 27, ry + 3, playlist[i].title, 11,
		            active ? UA_LABEL_ON_BLUE : UA_LABEL);
		ga_str_clip(&app, 27, ry + 13, playlist[i].artist, 11,
		            active ? 0x00CFE8FFu : UA_LABEL3);
	}
}

/* ── 3rd-gen Turntable View ── */
static void render_turntable(void)
{
	int body_top = GA_TITLE_H;
	int body_h = MP_H - GA_TITLE_H - MP_BAR_H;
	int dx = cur_side_w() + 1;
	int dw = MP_W - dx;

	render_quickbar();

	ga_str(&app, dx + 10, body_top + 7, "Turntable Deck", UA_LABEL2);
	ga_button_state(&app, MP_W - 82, body_top + 3, 74, 17,
	                "Coverflow", GA_BTN_NORMAL, 0);

	ua_fill_round(app.buf, MP_W, MP_H, dx + 10, body_top + 24,
	              dw - 20, body_h - 30, UA_R_CARD, 0x001D2026u);
	ua_stroke_round(app.buf, MP_W, MP_H, dx + 10, body_top + 24,
	                dw - 20, body_h - 30, UA_R_CARD, 0x00343A46u);

	int cx = dx + 126;
	int cy = body_top + 116;
	int vr = 72;

	ua_disc(app.buf, MP_W, MP_H, cx, cy, vr + 4, 0x00929AA6u, 0x00484D58u);
	ua_disc(app.buf, MP_W, MP_H, cx, cy, vr, 0x00141518u, 0x002B2F38u);

	static const int groove_r[8] = { 67, 61, 55, 49, 43, 37, 32, 27 };
	for (int g = 0; g < 8; g++)
		mp_circle_ring(cx, cy, groove_r[g],
		               (g % 2 == 0) ? 0x00242830u : 0x001C1F25u);

	for (int w = 0; w < 2; w++) {
		int a0 = vinyl_deg + w * 180;
		for (int da = -10; da <= 10; da += 5) {
			int ang = a0 + da;
			mp_line(cx + (mp_cos(ang) * 29) / 1024,
			        cy + (mp_sin(ang) * 29) / 1024,
			        cx + (mp_cos(ang) * 68) / 1024,
			        cy + (mp_sin(ang) * 68) / 1024,
			        1, (da == 0) ? 0x004C5464u : 0x00303540u);
		}
	}

	ua_disc(app.buf, MP_W, MP_H, cx, cy, 24,
	        playlist[cur_track].label_col, 0x004E5668u);
	draw_prism_art(cx, cy, 14, vinyl_deg);
	ua_disc(app.buf, MP_W, MP_H, cx, cy, 3, 0x00DCE2ECu, 0x00505662u);

	for (int b = 0; b < 8; b++) {
		int bh = bars[b] * 28 / 1000;
		if (bh < 2) bh = 2;
		ga_rect(&app, dx + 18 + b * 4, body_top + body_h - 12 - bh,
		        3, bh, playing ? UA_BLUE : 0x004A5060u);
	}

	int px = MP_W - 34;
	int py = body_top + 52;
	ua_disc(app.buf, MP_W, MP_H, px, py, 13, 0x00323742u, 0x00646C7Cu);
	ua_disc(app.buf, MP_W, MP_H, px, py, 6, 0x00BCC4D0u, 0x0058606Cu);

	int prog_pm = (pcm_len > 0) ? (pos * 1000 / pcm_len) : 0;
	if (prog_pm > 1000) prog_pm = 1000;
	int arm_deg = (!playing && pos == 0) ? 86 : (108 + (prog_pm * 26) / 1000);
	int arm_len = 94;

	int tx = px - (mp_cos(arm_deg) * 15) / 1024;
	int ty = py - (mp_sin(arm_deg) * 15) / 1024;
	int ex = px + (mp_cos(arm_deg) * (arm_len - 18)) / 1024;
	int ey = py + (mp_sin(arm_deg) * (arm_len - 18)) / 1024;
	int sx = ex + (mp_cos(arm_deg + 16) * 20) / 1024;
	int sy = ey + (mp_sin(arm_deg + 16) * 20) / 1024;

	mp_line(px + 2, py + 3, ex + 2, ey + 3, 2, 0x000A0B0Eu);
	mp_line(tx, ty, px, py, 4, 0x006C7482u);
	mp_line(px, py, ex, ey, 2, 0x00D4DAE4u);
	mp_line(ex, ey, sx, sy, 3, 0x002C3038u);
	ua_disc(app.buf, MP_W, MP_H, sx, sy, 2,
	        playing ? UA_RED : 0x008890A0u, 0x00FFFFFFu);

	ua_disc(app.buf, MP_W, MP_H, MP_W - 24, body_top + body_h - 15, 3,
	        playing ? UA_GREEN : UA_ORANGE, 0x00101216u);
	ga_str(&app, MP_W - 68, body_top + body_h - 18,
	       playing ? "33 RPM" : "PAUSED", 0x009098A8u);
}

/* ── Track lyrics ── */
static const char *const lyrics_money[6] = {
	"Money, get away",
	"Get a good job with more pay",
	"And you're okay",
	"Money, it's a gas",
	"Grab that cash with both hands",
	"And make a stash"
};
static const char *const lyrics_time[6] = {
	"Ticking away the moments",
	"That make up a dull day",
	"Fritter and waste the hours",
	"In an offhand way",
	"Waiting for someone or something",
	"To show you the way"
};
static const char *const lyrics_breathe[6] = {
	"Breathe, breathe in the air",
	"Don't be afraid to care",
	"Leave, but don't leave me",
	"Look around, choose your own ground",
	"Long you live and high you fly",
	"Smiles you'll give and tears you'll cry"
};

/* ── Week 2 Jewel-Case Cover Card + Pull-Out Vinyl + Plastic Gloss (3.jpg) ── */
static void draw_cover_card(int x, int y, int w, int h, int tr_idx, int is_center)
{
	struct mp_track *tr = &playlist[tr_idx];

	/* Interactive pull-out vinyl disc sliding from the LEFT of the center sleeve (3.jpg) */
	if (is_center && vinyl_pull_px > 2) {
		int dr = h / 2 - 4;
		int dcx = x + w / 2 - 22 - vinyl_pull_px;
		int dcy = y + h / 2;
		ua_disc(app.buf, MP_W, MP_H, dcx, dcy, dr, 0x0012141Au, 0x003B4250u);
		mp_circle_ring(dcx, dcy, dr - 5, 0x00242834u);
		mp_circle_ring(dcx, dcy, dr - 11, 0x001E222Cu);
		mp_circle_ring(dcx, dcy, dr - 17, 0x00282E3Cu);
		/* Rotating groove specular sheen */
		int ang = vinyl_deg;
		mp_line(dcx + (mp_cos(ang) * 14) / 1024, dcy + (mp_sin(ang) * 14) / 1024,
		        dcx + (mp_cos(ang) * (dr - 3)) / 1024, dcy + (mp_sin(ang) * (dr - 3)) / 1024,
		        1, 0x004A5468u);
		ua_disc(app.buf, MP_W, MP_H, dcx, dcy, 15, tr->label_col, 0x00525A6Cu);
		ua_disc(app.buf, MP_W, MP_H, dcx, dcy, 3, 0x00DCE2ECu, 0x004A5060u);
	}

	/* Album cover vertical gradient */
	for (int yy = 0; yy < h; yy++) {
		int f = (h > 1) ? (yy * 255 / (h - 1)) : 0;
		uint32_t c = ua_lerp(tr->cover_a, tr->cover_b, f);
		if (!is_center) c = ua_blend(c, 0x00080A10u, 115);
		ga_rect(&app, x, y + yy, w, 1, c);
	}

	/* Artwork inside cover */
	if (tr->synth_id == 0 || tr->synth_id == 1) {
		draw_prism_art(x + w / 2, y + h / 2 - 2, is_center ? 24 : 13,
		               is_center ? (playing ? (vinyl_deg / 6) % 360 : 0) : 0);
	} else if (tr->synth_id == 2) {
		int r0 = is_center ? 26 : 14;
		mp_circle_ring(x + w / 2, y + h / 2, r0, 0x005AC8FAu);
		mp_circle_ring(x + w / 2, y + h / 2, r0 - 6, 0x0034C759u);
		mp_circle_ring(x + w / 2, y + h / 2, r0 - 12, 0x00FFFFFFu);
	} else {
		for (int b = 0; b < 5; b++) {
			int bh = (b == 2 ? 28 : (b == 1 || b == 3 ? 18 : 10));
			if (!is_center) bh = bh * 2 / 3;
			ga_rect(&app, x + w / 2 - 15 + b * 6,
			        y + h / 2 - bh / 2, 4, bh, 0x005AC8FAu);
		}
	}

	/* Toggleable Plastic Jewel-Case Gloss Reflection (3.jpg) */
	if (is_center && gloss_case) {
		/* Left clear plastic spine & hinge notches */
		ua_fill_round_a(app.buf, MP_W, MP_H, x, y, 8, h, 2, 0x00DCE6F6u, 52);
		ua_vline(app.buf, MP_W, MP_H, x + 8, y + 1, h - 2, 0x006C788Cu);
		for (int t = 0; t < 4; t++)
			ga_rect(&app, x + 2, y + 12 + t * 24, 4, 3, 0x00909EB4u);

		/* Crisp diagonal specular gloss sheen across top-left -> middle */
		for (int yy = 1; yy < h - 1; yy++) {
			int sx0 = x + 9;
			int sx1 = x + w - 1 - (yy * 5) / 4;
			if (sx1 > sx0) {
				for (int xx = sx0; xx < sx1; xx++)
					mp_blendpx(xx, y + yy, 0x00FFFFFFu, 36);
			}
			/* Secondary thin bright diagonal streak */
			int bx = x + w - 18 - (yy * 3) / 4;
			if (bx > x + 10 && bx < x + w - 6) {
				for (int k = 0; k < 6 && bx + k < x + w - 1; k++)
					mp_blendpx(bx + k, y + yy, 0x00FFFFFFu, 48);
			}
		}
		ua_stroke_round(app.buf, MP_W, MP_H, x - 1, y - 1, w + 2, h + 2, 4,
		                0x00B8C8DEu);
	} else {
		ua_stroke_round(app.buf, MP_W, MP_H, x, y, w, h, 4,
		                is_center ? 0x008898B8u : 0x00464E5Cu);
	}

	if (is_center)
		ga_str_clip(&app, x + 12, y + h - 12, tr->title, (w - 18) / 6,
		            0x00F5F5F7u);
}

/* ── Week 2 Expanded Coverflow View (3.jpg) ── */
static void render_coverflow(void)
{
	int body_top = GA_TITLE_H;
	int body_h = MP_H - GA_TITLE_H - MP_BAR_H;
	int dx = cur_side_w() + 1;
	int dw = MP_W - dx;

	render_quickbar();

	/* Deep stage backdrop */
	ua_vgrad_rect(app.buf, MP_W, MP_H, dx, body_top, dw, body_h,
	              0x00131722u, 0x000A0C12u);

	/* Center Top Spotlight Cone illuminating center album (3.jpg) */
	int cx = dx + dw / 2 + (vinyl_pull_px / 3);
	int cy = body_top + 114;
	if (!show_lyrics) {
		/* Lamp fixture dot at top center */
		ua_fill_round(app.buf, MP_W, MP_H, cx - 14, body_top + 2, 28, 4, 2, 0x00E4EEFFu);
		for (int sy = body_top + 6; sy < body_top + body_h - 18; sy++) {
			int dy = sy - (body_top + 6);
			int half_w = 18 + (dy * 82) / (body_h > 1 ? body_h : 1);
			int alpha = 52 - (dy * 44) / (body_h > 1 ? body_h : 1);
			if (alpha < 6) alpha = 6;
			int x0 = cx - half_w;
			int x1 = cx + half_w;
			if (x0 < dx) x0 = dx;
			if (x1 > MP_W) x1 = MP_W;
			for (int xx = x0; xx < x1; xx++) {
				int dist = xx - cx;
				if (dist < 0) dist = -dist;
				int falloff = (half_w > 0) ? (alpha * (half_w - dist)) / half_w : 0;
				if (falloff > 2)
					mp_blendpx(xx, sy, 0x00DCEAFFu, falloff);
			}
		}
	}

	/* Top right compact pills: [Case] [Lyric] [Deck] */
	ga_button_state(&app, MP_W - 188, body_top + 3, 52, 17,
	                "Case", gloss_case ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	ga_button_state(&app, MP_W - 132, body_top + 3, 56, 17,
	                "Lyric", show_lyrics ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	ga_button_state(&app, MP_W - 72, body_top + 3, 64, 17,
	                "Deck", GA_BTN_NORMAL, 0);

	if (show_lyrics) {
		ua_fill_round(app.buf, MP_W, MP_H, dx + 12, body_top + 26,
		              dw - 24, body_h - 34, UA_R_CARD, 0x001E2330u);
		ua_stroke_round(app.buf, MP_W, MP_H, dx + 12, body_top + 26,
		                dw - 24, body_h - 34, UA_R_CARD, 0x00384258u);
		ga_str_bold(&app, dx + 22, body_top + 36, playlist[cur_track].title,
		            0x005AC8FAu);
		ga_str(&app, dx + 22, body_top + 48, playlist[cur_track].artist,
		       0x00909AB0u);

		const char *const *lines = lyrics_money;
		if (playlist[cur_track].synth_id == 1) lines = lyrics_time;
		else if (playlist[cur_track].synth_id == 2) lines = lyrics_breathe;
		int active_line = pcm_len > 0 ? (pos * 6) / pcm_len : 0;
		if (active_line >= 6) active_line = 5;

		if (playlist[cur_track].synth_id < 0) {
			ga_str(&app, dx + 22, body_top + 80,
			       "No embedded lyrics for VFS file.", 0x00A0AABEu);
		} else {
			for (int i = 0; i < 6; i++) {
				int ly = body_top + 68 + i * 19;
				if (i == active_line) {
					ua_fill_round(app.buf, MP_W, MP_H, dx + 18, ly - 3,
					              dw - 36, 15, 4, 0x00263858u);
					ga_str_bold(&app, dx + 24, ly, lines[i], 0x00FFFFFFu);
				} else {
					ga_str(&app, dx + 24, ly, lines[i], 0x008E98ACu);
				}
			}
		}
		return;
	}

	/* Flanking album covers + Center prism album with pull-out vinyl */
	if (track_count > 1) {
		int l1 = (cur_track - 1 + track_count) % track_count;
		int r1 = (cur_track + 1) % track_count;
		draw_cover_card(cx - 126, cy - 38, 56, 76, l1, 0);
		draw_cover_card(cx + 68, cy - 38, 56, 76, r1, 0);
	}
	draw_cover_card(cx - 52, cy - 52, 104, 104, cur_track, 1);

	/* Subtle stage floor reflection */
	ua_hline(app.buf, MP_W, MP_H, dx + 16, cy + 58, dw - 32, 0x00262E3Eu);
	const char *tt = playlist[cur_track].title;
	ga_str_bold(&app, cx - ga_strlen(tt) * 3, body_top + body_h - 24,
	            tt, 0x00FFFFFFu);
	ga_str(&app, dx + 8, body_top + body_h - 13,
	       "Click cover/vinyl: pull & play", 0x006A768Cu);
}

/* ── Bottom Transport Bar (3.jpg: Money + 4:10/5:26 + |< < || > >| + Volume) ── */
static void render_transport(void)
{
	int by = MP_H - MP_BAR_H;
	ua_aqua_toolbar(app.buf, MP_W, MP_H, 0, by, MP_W, MP_BAR_H);
	ua_hline(app.buf, MP_W, MP_H, 0, by, MP_W, UA_SEP);

	/* Row 1: Track - Artist + elapsed / total time */
	{
		char hdr[44];
		int o = 0;
		for (int i = 0; playlist[cur_track].title[i] && o < 18; i++)
			hdr[o++] = playlist[cur_track].title[i];
		hdr[o++] = ' '; hdr[o++] = '-'; hdr[o++] = ' ';
		for (int i = 0; playlist[cur_track].artist[i] && o < 38; i++)
			hdr[o++] = playlist[cur_track].artist[i];
		hdr[o] = '\0';
		ga_str_bold(&app, 12, by + 5, hdr, UA_LABEL);

		int sr_i = (int)(cur_sample_rate ? cur_sample_rate : 22050u);
		int sec = pos / sr_i, tot = pcm_len / sr_i;
		char tb[16];
		int k = 0;
		tb[k++] = (char)('0' + (sec / 60) % 10); tb[k++] = ':';
		tb[k++] = (char)('0' + (sec % 60) / 10); tb[k++] = (char)('0' + (sec % 60) % 10);
		tb[k++] = ' '; tb[k++] = '/'; tb[k++] = ' ';
		tb[k++] = (char)('0' + (tot / 60) % 10); tb[k++] = ':';
		tb[k++] = (char)('0' + (tot % 60) / 10); tb[k++] = (char)('0' + (tot % 60) % 10);
		tb[k] = '\0';
		ga_str(&app, MP_W - 12 - k * 6, by + 5, tb, UA_LABEL2);
	}

	/* Row 2: Full-width progress scrubber */
	int prog_pct = (pcm_len > 0) ? (pos * 100 / pcm_len) : 0;
	ua_aqua_slider(app.buf, MP_W, MP_H, 12, by + 15, MP_W - 24, 15,
	               prog_pct, UA_AQUA_HI, UA_AQUA_BOT, (int)ua_theme_id());

	/* Row 3: Quickbar/Deck toggle | |<  <  ||  >  >| | Volume slider */
	int ty = by + 34;
	ga_button_state(&app, 12, ty, 66, 20,
	                view_mode == MP_VIEW_COVERFLOW ? "Deck" : "Cover",
	                GA_BTN_NORMAL, 0);

	ga_button_state(&app, 102, ty, 32, 20, 0, GA_BTN_NORMAL, 0);
	sf_draw(app.buf, MP_W, MP_H, 111, ty + 2, SF_BACKWARD, UA_LABEL);
	ga_button_state(&app, 138, ty, 24, 20, "<", GA_BTN_NORMAL, 0);
	ga_button_state(&app, 166, ty, 62, 20, 0, playing ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	sf_draw(app.buf, MP_W, MP_H, 172, ty + 2, playing ? SF_PAUSE : SF_PLAY,
	        playing ? UA_LABEL_ON_BLUE : UA_LABEL);
	ga_str(&app, 188, ty + 6, playing ? "Pause" : "Play",
	       playing ? UA_LABEL_ON_BLUE : UA_LABEL);
	ga_button_state(&app, 232, ty, 24, 20, ">", GA_BTN_NORMAL, 0);
	ga_button_state(&app, 260, ty, 32, 20, 0, GA_BTN_NORMAL, 0);
	sf_draw(app.buf, MP_W, MP_H, 269, ty + 2, SF_FORWARD, UA_LABEL);

	sf_draw(app.buf, MP_W, MP_H, 304, ty + 2, SF_SPEAKER, UA_LABEL2);
	ua_aqua_slider(app.buf, MP_W, MP_H, 324, ty + 1, 70, 18,
	               (volume * 100) / 8, UA_AQUA_HI, UA_AQUA_BOT, (int)ua_theme_id());
	char vb[4] = { (char)('0' + volume), '/', '8', '\0' };
	ga_str(&app, 402, ty + 6, vb, UA_LABEL2);
}

static void render(void)
{
	ga_rect(&app, 0, 0, MP_W, MP_H, UA_WINDOW_BG);
	mp_chrome();
	if (!track_count) {
		ga_str_bold(&app, MP_W/2-48, MP_H/2-18, "No tracks queued", UA_LABEL);
		ga_str(&app, MP_W/2-111, MP_H/2+6, "Open a WAV or PCM file from Files.", UA_LABEL2);
		return;
	}
	if (view_mode == MP_VIEW_TURNTABLE) render_turntable();
	else render_coverflow();
	render_transport();
	if (playback_error) {
		ga_rect(&app, 0, 24, MP_W, 22, UA_WINDOW_BG);
		ga_str(&app, 12, 31, playback_error == 2 ? "Audio output unavailable" :
		       "Unable to read track. Select another file.", UA_RED);
	}
}

static void toggle_play(void)
{
	if (pcm_len) {
		playback_error = 0;
		playing = !playing;
		if (playing) vinyl_pulled = 1;
		mp_publish_media();
	}
}
static void stop_play(void)   { playing = 0; pos = 0; vinyl_pulled = 0; mp_publish_media(); }
static void prev_track(void)  { if (track_count > 0) { select_track((cur_track + track_count - 1) % track_count, playing); mp_publish_media(); } }
static void next_track(void)  { if (track_count > 0) { select_track((cur_track + 1) % track_count, playing); mp_publish_media(); } }

static void click(int lx, int ly)
{
	int body_top = GA_TITLE_H;
	int by = MP_H - MP_BAR_H;
	int sw = cur_side_w();

	if (ly >= by) {
		int sb_x = 12, sb_y = by + 15, sb_w = MP_W - 24;
		if (ga_in(lx, ly, sb_x, sb_y, sb_w, 16) && pcm_len) {
			pos = (lx - sb_x) * pcm_len / sb_w;
			pos -= pos % MP_CHUNK;
			if (pos < 0) pos = 0;
			if (pos > pcm_len) pos = pcm_len;
			return;
		}
		int ty = by + 34;
		if (ga_in(lx, ly, 12, ty, 66, 20)) {
			view_mode = (view_mode == MP_VIEW_COVERFLOW)
			            ? MP_VIEW_TURNTABLE : MP_VIEW_COVERFLOW;
			show_lyrics = 0;
			return;
		}
		if (ga_in(lx, ly, 102, ty, 32, 20)) { prev_track(); return; }
		if (ga_in(lx, ly, 138, ty, 24, 20)) {
			pos -= 3 * 22050; if (pos < 0) pos = 0;
			return;
		}
		if (ga_in(lx, ly, 166, ty, 62, 20)) { toggle_play(); return; }
		if (ga_in(lx, ly, 232, ty, 24, 20)) {
			pos += 3 * 22050; if (pos > pcm_len) pos = pcm_len;
			return;
		}
		if (ga_in(lx, ly, 260, ty, 32, 20)) { next_track(); return; }
		if (ga_in(lx, ly, 320, ty + 1, 78, 18)) {
			int v = ((lx - 324) * 8 + 35) / 70;
			if (v < 0) v = 0;
			if (v > 8) v = 8;
			volume = v;
			(void)m4k_audio_set_vol((uint32_t)((volume * 100) / 8),
			                        (uint32_t)((volume * 100) / 8));
			mp_publish_media();
			return;
		}
		return;
	}

	/* Left quickbar collapse/expand & track selection */
	if (lx < sw && ly >= body_top) {
		if (view_mode == MP_VIEW_COVERFLOW && ly < body_top + 22) {
			if (sw <= 24 || lx >= sw - 22) {
				quickbar_open = !quickbar_open;
				return;
			}
		}
		if (ly >= body_top + 24) {
			int row = (ly - (body_top + 24)) / (sw <= 24 ? 24 : 26);
			if (row >= 0 && row < track_count) {
				select_track(row, 1);
				return;
			}
		}
		return;
	}

	if (view_mode == MP_VIEW_TURNTABLE) {
		if (ga_in(lx, ly, MP_W - 82, body_top + 3, 74, 17)) {
			view_mode = MP_VIEW_COVERFLOW; show_lyrics = 0; return;
		}
		if (lx >= sw + 24 && lx <= MP_W - 36 && ly >= body_top + 34) {
			toggle_play(); return;
		}
	} else {
		if (ga_in(lx, ly, MP_W - 188, body_top + 3, 52, 17)) {
			gloss_case = !gloss_case; return;
		}
		if (ga_in(lx, ly, MP_W - 132, body_top + 3, 56, 17)) {
			show_lyrics = !show_lyrics; return;
		}
		if (ga_in(lx, ly, MP_W - 72, body_top + 3, 64, 17)) {
			view_mode = MP_VIEW_TURNTABLE; return;
		}
		if (!show_lyrics && ly >= body_top + 26) {
			int dx = sw + 1, dw = MP_W - dx;
			int cx = dx + dw / 2 + (vinyl_pull_px / 3);
			/* Left protruding vinyl disc hitbox: toggles vinyl pull + play */
			if (lx >= cx - 102 && lx < cx - 50) {
				vinyl_pulled = !vinyl_pulled;
				toggle_play();
				return;
			}
			if (lx < cx - 102) { prev_track(); return; }
			if (lx > cx + 56) { next_track(); return; }
			/* Clicking center album pulls out vinyl and toggles play */
			vinyl_pulled = !vinyl_pulled;
			toggle_play();
		}
	}
}

void _start(void)
{
	ser_puts("[MPL] starting\n");
	app.buf = ga_surface_pixels(MP_W, MP_H);
	if (ga_init(&app) != 0) {
		ser_puts("[MPL] copland not ready\n");
		m4k_exit(1);
	}
	ga_bind_source(app);
	musr_sc_mkdir("/export/cfg");
	musr_sc_mkdir("/export/cfg/mpl4yer");

	init_playlist();
	select_track(0, 0);
	poll_now();
	(void)m4k_audio_set_vol((uint32_t)((volume * 100) / 8),
	                        (uint32_t)((volume * 100) / 8));
	mp_publish_media();

	render();
	ga_flip(&app);
	ser_puts("[MPL] surface ready\n");

	uint32_t next_audio = 0;
	uint32_t prev_btns = 0;
	int32_t last_mx = 0, last_my = 0;

	for (;;) {
		if (ga_dead(&app)) break;
		int ch, dirty = 0;
		if (ga_theme_changed(&app)) dirty = 1;

		/* Consume bidirectional transport commands from Sprach Now Playing */
		{
			struct m4k_bus_media_cmd mcmd;
			while (m4k_media_poll_cmd(&mcmd) > 0) {
				if (mcmd.cmd == M4K_MEDIA_CMD_PLAY && pcm_len) { playing = 1; vinyl_pulled = 1; }
				else if (mcmd.cmd == M4K_MEDIA_CMD_PAUSE) playing = 0;
				else if (mcmd.cmd == M4K_MEDIA_CMD_TOGGLE) toggle_play();
				else if (mcmd.cmd == M4K_MEDIA_CMD_NEXT) next_track();
				else if (mcmd.cmd == M4K_MEDIA_CMD_PREV) prev_track();
				else if (mcmd.cmd == M4K_MEDIA_CMD_STOP) stop_play();
				else if (mcmd.cmd == M4K_MEDIA_CMD_SET_VOL) {
					int nv = (int)((mcmd.arg * 8u + 50u) / 100u);
					if (nv < 0) nv = 0;
					if (nv > 8) nv = 8;
					volume = nv;
					(void)m4k_audio_set_vol(mcmd.arg, mcmd.arg);
				}
				mp_publish_media();
				dirty = 1;
			}
		}

		{
			int32_t mx = last_mx, my = last_my;
			uint32_t btns = 0;
			int dz = 0;
			if (ga_mouse_ex(&app, &mx, &my, &btns, &dz)) {
				last_mx = mx;
				last_my = my;
				if ((btns & 1) && !(prev_btns & 1)) {
					click((int)mx, (int)my);
					dirty = 1;
				} else if ((btns & 1) && my >= MP_H - MP_BAR_H) {
					click((int)mx, (int)my);
					dirty = 1;
				}
				prev_btns = btns;
				if (dz != 0) {
					if (my >= MP_H - MP_BAR_H) {
						int nv = volume + (dz < 0 ? 1 : -1);
						if (nv < 0) nv = 0;
						if (nv > 8) nv = 8;
						if (nv != volume) {
							volume = nv;
							(void)m4k_audio_set_vol((uint32_t)((volume * 100) / 8),
							                        (uint32_t)((volume * 100) / 8));
							mp_publish_media();
							dirty = 1;
						}
					} else if (view_mode == MP_VIEW_COVERFLOW && !show_lyrics) {
						if (dz > 0) next_track();
						else prev_track();
						dirty = 1;
					} else if (pcm_len > 0) {
						pos += (dz > 0 ? 3 : -3) * 22050;
						if (pos < 0) pos = 0;
						if (pos > pcm_len) pos = pcm_len;
						dirty = 1;
					}
				}
			}
		}

		int pend = 0, cx = 0;
		while ((ch = ga_getkey(&app)) >= 0) {
			if (pend == 1) { cx = ch; pend = 2; continue; }
			if (pend == 2) { click(cx, ch); dirty = 1; pend = 0; continue; }
			if (ch == 0xF1 || ch == 0xF2) { pend = 1; continue; }
			if (ch == 'q' || ch == 27) { stop_play(); m4k_exit(0); }
			if (ch == ' ') { toggle_play(); dirty = 1; }
			if (ch == 's') { stop_play(); dirty = 1; }
			if (ch == 'g' || ch == 'G') { gloss_case = !gloss_case; dirty = 1; }
			if (ch == 'e' || ch == 'E') { vinyl_pulled = !vinyl_pulled; dirty = 1; }
			if (ch == 'b' || ch == 'B') { quickbar_open = !quickbar_open; dirty = 1; }
			if (ch == 'v' || ch == 'V' || ch == 0x09) {
				view_mode = (view_mode == MP_VIEW_COVERFLOW)
				            ? MP_VIEW_TURNTABLE : MP_VIEW_COVERFLOW;
				dirty = 1;
			}
			if ((ch == 'y' || ch == 'Y') && view_mode == MP_VIEW_COVERFLOW) {
				show_lyrics = !show_lyrics; dirty = 1;
			}
			if (ch == 'p' || ch == 'P' || ch == '[') { prev_track(); dirty = 1; }
			if (ch == 'n' || ch == 'N' || ch == ']') { next_track(); dirty = 1; }
			if (ch == 'l') { poll_now(); dirty = 1; }
			if (ch == '+' || ch == '=' || ch == 'u') { if (volume < 8) volume++; dirty = 1; }
			if (ch == '-' || ch == 'd') { if (volume > 0) volume--; dirty = 1; }
			if (ch == ',' || ch == 0x1C) {
				if (view_mode == MP_VIEW_COVERFLOW && !show_lyrics) prev_track();
				else { pos -= 3 * 22050; if (pos < 0) pos = 0; }
				dirty = 1;
			}
			if (ch == '.' || ch == 0x1D) {
				if (view_mode == MP_VIEW_COVERFLOW && !show_lyrics) next_track();
				else { pos += 3 * 22050; if (pos > pcm_len) pos = pcm_len; }
				dirty = 1;
			}
		}

		/* Smoothly animate pull-out vinyl disc */
		{
			int target = vinyl_pulled ? 30 : 0;
			if (vinyl_pull_px < target) {
				vinyl_pull_px += 5;
				if (vinyl_pull_px > target) vinyl_pull_px = target;
				dirty = 1;
			} else if (vinyl_pull_px > target) {
				vinyl_pull_px -= 5;
				if (vinyl_pull_px < target) vinyl_pull_px = target;
				dirty = 1;
			}
		}

		uint32_t now = musr_sc_uptime();
		if (playing) {
			vinyl_deg = (vinyl_deg + 7) % 360;
			dirty = 1;
			if (now >= next_audio) {
				int n = play_chunk();
				compute_bars();
				if (n == 0 && track_count) {
					select_track((cur_track + 1) % track_count, 1);
					mp_publish_media();
				}
				next_audio = now + (n > 0 && cur_sample_rate ? (uint32_t)n * 1000u / cur_sample_rate : 0u);
			}
		} else {
			int decayed = 0;
			for (int b = 0; b < 8; b++) {
				if (bars[b] > 12) { bars[b] -= 12; decayed = 1; }
				else if (bars[b] > 0) { bars[b] = 0; decayed = 1; }
			}
			if (decayed) dirty = 1;
		}

		if (dirty) {
			render();
			ga_flip(&app);
		}
		m4k_sleep(playing ? 40 : 80);
	}
	stop_play();
	m4k_exit(0);
}
