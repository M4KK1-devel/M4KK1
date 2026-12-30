/*
 * ==== SAVES — time-machine snapshots & restore ====
 * M4KK1 4P1 - usr/src/cmd/saves_gui.c
 * Description: Tier II Time-Machine backup & restore GUI (2026-12 manuscript).
 *              Matches B2A8B114 draft layout:
 *              - Top bar: On/Off backup toggle switch, Capture Snapshot,
 *                Restore, Older/Newer buttons (zero clipping).
 *              - Main view: 3D receding stacked desktop frames featuring
 *                the M4KK1 | V | desktop card, bottom timestamp
 *                (YYYY M/D, HH:MM:SS), and right-side Changes: [+] / [-] list.
 *              Real VFS file copy & restore for /etc/ and /export/cfg/.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"

int out_fd = 1;
char cwd[256] = "/";

#define SAV_W          512
#define SAV_H          360
#define SAV_MB_ADDR    0x04050000u
#define SAV_MB_MAGIC   0x53415631u   /* "SAV1" */

#define SAV_ROOT       "/export/saves"
#define SAV_INDEX      "/export/saves/index.txt"
#define SAV_CFG        "/export/saves/config.cfg"
#define SAV_MAX_SNAPS  12
#define SAV_MAX_CHGS   8
#define SAV_COPY_CAP   4096

struct sav_snap {
	int id;
	char stamp[28];               /* "YYYY M/D, HH:MM:SS" */
	int file_count;
	int total_bytes;
	int n_chgs;
	char chgs[SAV_MAX_CHGS][34];
};

static struct ga_app app = {
	.w = SAV_W, .h = SAV_H,
	.mb_addr = SAV_MB_ADDR, .mb_magic = SAV_MB_MAGIC,
	.title = "Saves",
};

static struct sav_snap snaps[SAV_MAX_SNAPS];
static int snap_count;
static int cur_snap;
static int backup_on = 1;
static int view_mode = 0;         /* 0 = Week 2 Saves Settings (12.jpg), 1 = 3D Stack */
static int settings_locked = 0;   /* 1 = lock prevents changing Off/On or disk */
static int sel_disk_idx = 0;      /* 0 = nvme0n1, 1 = sda */
static int compress_mode = 2;     /* 0 = LZ4, 1 = Zstd, 2 = M-Compress */
static int saving_pct = 0;        /* Real backup progress (0..100%) */
static char status_line[64] = "Saves ready (YAFS CoW snapshots)";
#include "../lib/ui_copy.h"

/* ── helpers ── */

static void sav_copy(char *dst, const char *src, int cap)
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

static void sav_append(char *dst, const char *src, int cap)
{
	int i = ga_strlen(dst);
	int j = 0;
	while (src && src[j] && i < cap - 1)
		dst[i++] = src[j++];
	dst[i] = '\0';
}

static void sav_append_2d(char *dst, int v, int cap)
{
	char t[3];
	if (v < 0) v = 0;
	if (v > 99) v = v % 100;
	t[0] = (char)('0' + v / 10);
	t[1] = (char)('0' + v % 10);
	t[2] = '\0';
	sav_append(dst, t, cap);
}

static void sav_format_rtc(char *out, int cap)
{
	uint32_t raw[8];
	char num[12];
	if (musr_sc_rtcread(raw) != 0) {
		raw[0] = 2026; raw[1] = 12; raw[2] = 5;
		raw[3] = 11;   raw[4] = 45; raw[5] = 14;
	}
	out[0] = '\0';
	ga_itoa((int)raw[0], num);
	sav_append(out, num, cap);
	sav_append(out, " ", cap);
	ga_itoa((int)raw[1], num);
	sav_append(out, num, cap);
	sav_append(out, "/", cap);
	ga_itoa((int)raw[2], num);
	sav_append(out, num, cap);
	sav_append(out, ", ", cap);
	sav_append_2d(out, (int)raw[3], cap);
	sav_append(out, ":", cap);
	sav_append_2d(out, (int)raw[4], cap);
	sav_append(out, ":", cap);
	sav_append_2d(out, (int)raw[5], cap);
}

static void sav_snap_dir(int id, char *out, int cap)
{
	char num[12];
	out[0] = '\0';
	sav_append(out, SAV_ROOT "/snap_", cap);
	ga_itoa(id, num);
	sav_append(out, num, cap);
}

static int sav_copy_file(const char *src, const char *dst, int *bytes_out)
{
	int sfd = musr_sc_open(src, O_RDONLY);
	if (sfd < 0)
		return -1;
	struct dirent test_de;
	if (musr_sc_getdents(sfd, &test_de, 1) >= 0) {
		musr_sc_close(sfd);
		return -2;
	}
	musr_sc_close(sfd);

	int total = musr_copy_verified(src, dst, bytes_out == NULL);
	if (total < 0) return -1;
	if (bytes_out)
		*bytes_out = total;
	return 0;
}

static void sav_save_config(void)
{
	musr_sc_mkdir("/export");
	musr_sc_mkdir(SAV_ROOT);
	int fd = musr_sc_open(SAV_CFG, 0x102);
	if (fd < 0)
		fd = musr_sc_open(SAV_CFG, 0x01);
	if (fd < 0)
		return;
	musr_sc_write(fd, backup_on ? "1\n" : "0\n", 2);
	musr_sc_close(fd);
}

static void sav_load_config(void)
{
	char b[8];
	int fd = musr_sc_open(SAV_CFG, O_RDONLY);
	if (fd < 0)
		return;
	int n = musr_sc_read(fd, b, (int)sizeof(b) - 1);
	musr_sc_close(fd);
	if (n > 0)
		backup_on = (b[0] != '0');
}

static int sav_backup_dir(const char *src_dir, const char *dst_dir,
			   const char *tag, struct sav_snap *sn)
{
	musr_sc_mkdir(dst_dir);
	int dfd = musr_sc_open(src_dir, O_RDONLY);
	if (dfd < 0)
		return -1;

	int rc, errors = 0;
	struct dirent de;
	int copied = 0;
	while ((rc = musr_sc_getdents(dfd, &de, 1)) > 0) {
		if (de.type == 2 || de.name[0] == '.')
			continue;
		if (ga_strlen(de.name) + ga_strlen(src_dir) + 2 > 128 ||
		    ga_strlen(de.name) + ga_strlen(dst_dir) + 2 > 128) { errors++; continue; }
		char spath[128], dpath[128];
		spath[0] = '\0';
		sav_append(spath, src_dir, (int)sizeof(spath));
		sav_append(spath, "/", (int)sizeof(spath));
		sav_append(spath, de.name, (int)sizeof(spath));

		dpath[0] = '\0';
		sav_append(dpath, dst_dir, (int)sizeof(dpath));
		sav_append(dpath, "/", (int)sizeof(dpath));
		sav_append(dpath, de.name, (int)sizeof(dpath));

		int nb = 0;
		if (sav_copy_file(spath, dpath, &nb) == 0) {
			sn->file_count++;
			sn->total_bytes += nb;
			copied++;
			if (sn->n_chgs < SAV_MAX_CHGS) {
				char *c = sn->chgs[sn->n_chgs++];
				c[0] = '\0';
				sav_append(c, sn->id == 1 ? "[+] " : "[-] ", 34);
				sav_append(c, tag, 34);
				sav_append(c, de.name, 34);
			}
		} else errors++;
	}
	musr_sc_close(dfd);
	return errors || rc < 0 ? -1 : 0;
}

static int sav_restore_dir(const char *src_dir, const char *dst_dir,
			    int *restored_out)
{
	musr_sc_mkdir(dst_dir);
	int dfd = musr_sc_open(src_dir, O_RDONLY);
	if (dfd < 0)
		return -1;

	int rc, errors = 0;
	struct dirent de;
	while ((rc = musr_sc_getdents(dfd, &de, 1)) > 0) {
		if (de.type == 2 || de.name[0] == '.')
			continue;
		if (ga_strlen(de.name) + ga_strlen(src_dir) + 2 > 128 ||
		    ga_strlen(de.name) + ga_strlen(dst_dir) + 2 > 128) { errors++; continue; }
		char spath[128], dpath[128];
		spath[0] = '\0';
		sav_append(spath, src_dir, (int)sizeof(spath));
		sav_append(spath, "/", (int)sizeof(spath));
		sav_append(spath, de.name, (int)sizeof(spath));

		dpath[0] = '\0';
		sav_append(dpath, dst_dir, (int)sizeof(dpath));
		sav_append(dpath, "/", (int)sizeof(dpath));
		sav_append(dpath, de.name, (int)sizeof(dpath));

		if (sav_copy_file(spath, dpath, NULL) == 0) {
			if (restored_out)
				(*restored_out)++;
		} else errors++;
	}
	musr_sc_close(dfd);
	return errors || rc < 0 ? -1 : 0;
}

/** Persist only a fully written index. Preserve the previous one on errors. */
static int sav_write_index(void)
{
	const char *stage = SAV_ROOT "/.index-stage";
	int fd = musr_sc_open(stage, O_RDONLY);
	if (fd >= 0) {
		musr_sc_close(fd);
		if (musr_sc_unlink(stage)) return -1;
	}
	fd = musr_sc_open(stage, O_CREAT | O_WRONLY);
	if (fd < 0) return -1;
	int ok = 1;
	for (int i = 0; i < snap_count; i++) {
		char line[96], num[12];
		line[0] = '\0';
		ga_itoa(snaps[i].id, num);
		sav_append(line, num, (int)sizeof(line));
		sav_append(line, "|", (int)sizeof(line));
		sav_append(line, snaps[i].stamp, (int)sizeof(line));
		sav_append(line, "|", (int)sizeof(line));
		ga_itoa(snaps[i].file_count, num);
		sav_append(line, num, (int)sizeof(line));
		sav_append(line, "|", (int)sizeof(line));
		ga_itoa(snaps[i].total_bytes, num);
		sav_append(line, num, (int)sizeof(line));
		sav_append(line, "\n", (int)sizeof(line));
		int len = ga_strlen(line);
		if (musr_sc_write(fd, line, len) != len) { ok = 0; break; }
	}
	if (musr_sc_close(fd)) ok = 0;
	if (ok && musr_copy_verified(stage, SAV_INDEX, 1) < 0) ok = 0;
	musr_sc_unlink(stage);
	return ok ? 0 : -1;
}

static int sav_write_meta(const struct sav_snap *sn)
{
	char mpath[96];
	sav_snap_dir(sn->id, mpath, (int)sizeof(mpath));
	sav_append(mpath, "/meta.txt", (int)sizeof(mpath));
	int fd = musr_sc_open(mpath, O_CREAT | O_WRONLY);
	if (fd < 0) return -1;
	int ok = 1;
	for (int i = 0; i < sn->n_chgs; i++) {
		int len = ga_strlen(sn->chgs[i]);
		if (musr_sc_write(fd, sn->chgs[i], len) != len ||
		    musr_sc_write(fd, "\n", 1) != 1) { ok = 0; break; }
	}
	return musr_sc_close(fd) || !ok ? -1 : 0;
}

static void sav_load_meta(struct sav_snap *sn)
{
	char mpath[96];
	char buf[512];
	sn->n_chgs = 0;
	sav_snap_dir(sn->id, mpath, (int)sizeof(mpath));
	sav_append(mpath, "/meta.txt", (int)sizeof(mpath));
	int fd = musr_sc_open(mpath, O_RDONLY);
	if (fd < 0)
		return;
	int n = musr_sc_read(fd, buf, (int)sizeof(buf) - 1);
	musr_sc_close(fd);
	if (n <= 0)
		return;
	buf[n] = '\0';
	int pos = 0;
	while (pos < n && sn->n_chgs < SAV_MAX_CHGS) {
		int li = 0;
		char *dst = sn->chgs[sn->n_chgs];
		while (pos < n && buf[pos] != '\n' && buf[pos] != '\r') {
			if (li < 33)
				dst[li++] = buf[pos];
			pos++;
		}
		dst[li] = '\0';
		while (pos < n && (buf[pos] == '\n' || buf[pos] == '\r'))
			pos++;
		if (li > 0)
			sn->n_chgs++;
	}
}

static int cow_snap_cnt = 0;

static void sav_poll_cow_count(void)
{
	int r = (int)m4k_sc3(0x4D00007Cu, 5u, 0u, 0u);
	if (r >= 0)
		cow_snap_cnt = r;
}

static void sav_capture_snapshot(void)
{
	if (settings_locked) {
		sav_copy(status_line, "Unlock padlock before capturing snapshot",
			 (int)sizeof(status_line));
		return;
	}
	musr_sc_mkdir("/export");
	musr_sc_mkdir(SAV_ROOT);
	musr_sc_mkdir("/export/cfg");

	saving_pct = 0;
	if (snap_count >= SAV_MAX_SNAPS) {
		sav_copy(status_line, "Snapshot limit reached", sizeof(status_line));
		return;
	}
	int next_id = 1;
	for (int i = 0; i < snap_count; i++)
		if (snaps[i].id >= next_id)
			next_id = snaps[i].id + 1;

	struct sav_snap *sn = &snaps[snap_count];
	memset(sn, 0, (int)sizeof(*sn));
	sn->id = next_id;
	sav_format_rtc(sn->stamp, (int)sizeof(sn->stamp));

	char sdir[96], etc_dst[112], cfg_dst[112];
	sav_snap_dir(sn->id, sdir, (int)sizeof(sdir));
	/* A failed attempt may already own this directory. */
	for (int retry = 0; retry < 32; retry++) {
		int fd = musr_sc_open(sdir, O_RDONLY);
		if (fd < 0) break;
		musr_sc_close(fd);
		sn->id++;
		sav_snap_dir(sn->id, sdir, sizeof(sdir));
	}
	if (musr_sc_mkdir(sdir) < 0) {
		sav_copy(status_line, "Cannot create snapshot directory", sizeof(status_line));
		return;
	}

	sav_copy(etc_dst, sdir, (int)sizeof(etc_dst));
	sav_append(etc_dst, "/etc", (int)sizeof(etc_dst));
	sav_copy(cfg_dst, sdir, (int)sizeof(cfg_dst));
	sav_append(cfg_dst, "/cfg", (int)sizeof(cfg_dst));

	if (sav_backup_dir("/etc", etc_dst, "etc/", sn) ||
	    sav_backup_dir("/export/cfg", cfg_dst, "cfg/", sn) || !sn->file_count) {
		sav_copy(status_line, "Snapshot incomplete. Check storage", sizeof(status_line));
		return;
	}
	if (sav_write_meta(sn)) {
		sav_copy(status_line, "Snapshot metadata write failed", sizeof(status_line));
		return;
	}
	snap_count++;
	if (sav_write_index()) {
		snap_count--;
		sav_copy(status_line, "Snapshot index write failed", sizeof(status_line));
		return;
	}
	cur_snap = snap_count - 1;
	/* Trigger real kernel YAFS CoW root-pointer snapshot via M4K_SYS_SYSCTL */
	int ksid = (int)m4k_sc3(0x4D00007Cu, 3u, (uint32_t)sn->stamp, 0u);
	(void)ksid;
	saving_pct = 100;
	sav_poll_cow_count();

	char msg[64], num[12];
	msg[0] = '\0';
	sav_append(msg, ksid < 0 ? "Files verified, CoW unavailable #" : "Verified snapshot #", (int)sizeof(msg));
	ga_itoa(sn->id, num);
	sav_append(msg, num, (int)sizeof(msg));
	sav_append(msg, " (", (int)sizeof(msg));
	ga_itoa(sn->file_count, num);
	sav_append(msg, num, (int)sizeof(msg));
	sav_append(msg, " files)", (int)sizeof(msg));
	sav_copy(status_line, msg, (int)sizeof(status_line));
	ser_puts("[SAVES] captured snapshot\n");
}

static void sav_restore_current(void)
{
	if (settings_locked) {
		sav_copy(status_line, "Unlock padlock before restoring snapshot",
			 (int)sizeof(status_line));
		return;
	}
	if (snap_count <= 0 || cur_snap < 0 || cur_snap >= snap_count)
		return;
	struct sav_snap *sn = &snaps[cur_snap];
	char sdir[96], etc_src[112], cfg_src[112];
	sav_snap_dir(sn->id, sdir, (int)sizeof(sdir));

	sav_copy(etc_src, sdir, (int)sizeof(etc_src));
	sav_append(etc_src, "/etc", (int)sizeof(etc_src));
	sav_copy(cfg_src, sdir, (int)sizeof(cfg_src));
	sav_append(cfg_src, "/cfg", (int)sizeof(cfg_src));

	/* The file snapshot index is persistent. Kernel CoW slot numbers
	 * are session-local and must never be inferred from list positions. */
	int restored = 0;
	if (sav_restore_dir(etc_src, "/etc", &restored) ||
	    sav_restore_dir(cfg_src, "/export/cfg", &restored) || !restored || restored != sn->file_count) {
		sav_copy(status_line, "Restore incomplete. Check destination", sizeof(status_line));
		return;
	}

	char msg[64], num[12];
	msg[0] = '\0';
	sav_append(msg, "Restored #", (int)sizeof(msg));
	ga_itoa(sn->id, num);
	sav_append(msg, num, (int)sizeof(msg));
	sav_append(msg, " (", (int)sizeof(msg));
	ga_itoa(restored, num);
	sav_append(msg, num, (int)sizeof(msg));
	sav_append(msg, " verified files)",
		   (int)sizeof(msg));
	sav_copy(status_line, msg, (int)sizeof(status_line));
	ser_puts("[SAVES] restored snapshot\n");
}

static void sav_load_index(void)
{
	char buf[1024];
	snap_count = 0;
	int fd = musr_sc_open(SAV_INDEX, O_RDONLY);
	if (fd < 0) {
		sav_capture_snapshot();
		return;
	}
	int n = musr_sc_read(fd, buf, (int)sizeof(buf) - 1);
	musr_sc_close(fd);
	if (n <= 0) {
		sav_capture_snapshot();
		return;
	}
	buf[n] = '\0';
	int pos = 0;
	while (pos < n && snap_count < SAV_MAX_SNAPS) {
		char line[96];
		int li = 0;
		while (pos < n && buf[pos] != '\n' && buf[pos] != '\r') {
			if (li < (int)sizeof(line) - 1)
				line[li++] = buf[pos];
			pos++;
		}
		line[li] = '\0';
		while (pos < n && (buf[pos] == '\n' || buf[pos] == '\r'))
			pos++;
		if (li == 0)
			continue;

		char f[4][32];
		int fi = 0, ci = 0;
		for (int k = 0; k < 4; k++) f[k][0] = '\0';
		for (int k = 0; k < li && fi < 4; k++) {
			if (line[k] == '|') {
				f[fi][ci] = '\0';
				fi++;
				ci = 0;
			} else if (ci < 31) {
				f[fi][ci++] = line[k];
				f[fi][ci] = '\0';
			}
		}
		if (fi < 3)
			continue;
		struct sav_snap *sn = &snaps[snap_count];
		sn->id = musr_atoi(f[0]);
		sav_copy(sn->stamp, f[1], (int)sizeof(sn->stamp));
		sn->file_count = musr_atoi(f[2]);
		sn->total_bytes = musr_atoi(f[3]);
		sav_load_meta(sn);
		snap_count++;
	}
	if (snap_count == 0)
		sav_capture_snapshot();
	cur_snap = snap_count - 1;
}

/* ── draw miniature M4KK1 | V | geometric emblem (exact ratio 1 : 1.25 : 1) ── */

static void draw_m4k_emblem(int cx, int cy, uint32_t col)
{
	/* Pillars width 8, center inverted-V width 10 => exact 1 : 1.25 : 1 */
	int bar_w = 8, bar_h = 22, v_w = 10, gap = 3;
	int total = bar_w + gap + v_w + gap + bar_w;
	int x0 = cx - total / 2;
	int y0 = cy - bar_h / 2;
	ga_rect(&app, x0, y0, bar_w, bar_h, col);
	int vh = 18;
	int vx = x0 + bar_w + gap + v_w / 2;
	for (int r = 0; r < vh; r++) {
		int cw = v_w - (r * (v_w - 2)) / (vh - 1);
		if (cw < 2) cw = 2;
		ga_rect(&app, vx - cw / 2, y0 + r, cw, 1, UA_BLUE);
	}
	ga_rect(&app, x0 + bar_w + gap + v_w + gap, y0, bar_w, bar_h, col);
}

/* Filing cabinet icon for Week 2 Saves Settings (12.jpg) */
static void draw_filing_cabinet(int x, int y)
{
	int st = ga_stride(&app);
	ua_fill_round(app.buf, st, app.h, x, y, 52, 62, 6, UA_WELL);
	ua_stroke_round(app.buf, st, app.h, x, y, 52, 62, 6, UA_LABEL2);
	/* 3 drawer dividers + drawer pull handles */
	for (int d = 0; d < 3; d++) {
		int dy = y + 6 + d * 18;
		ua_stroke_round(app.buf, st, app.h, x + 5, dy, 42, 15, 2, UA_SEP_STRONG);
		ga_rect(&app, x + 20, dy + 6, 12, 3, UA_LABEL2);
	}
	/* Cabinet feet */
	ga_rect(&app, x + 6, y + 62, 6, 3, UA_LABEL2);
	ga_rect(&app, x + 40, y + 62, 6, 3, UA_LABEL2);
}

/* Security padlock icon (locked / unlocked) for 12.jpg */
static void draw_padlock(int x, int y, int locked)
{
	int st = ga_stride(&app);
	int sx = locked ? x + 4 : x + 8;
	/* Shackle arch */
	ua_stroke_round(app.buf, st, app.h, sx, y, 10, 12, 5, UA_LABEL2);
	/* Lock body */
	ua_fill_round(app.buf, st, app.h, x + 2, y + 8, 16, 13, 3,
		      locked ? UA_ORANGE : UA_GREEN);
	ga_rect(&app, x + 9, y + 12, 2, 5, UA_WINDOW_BG);
}

/* Week 2 trapezoid HDD icon (12.jpg) */
static void draw_sav_hdd(int x, int y, uint32_t col)
{
	int st = ga_stride(&app);
	ua_span(app.buf, st, app.h, x + 5, y,     18, col, 255);
	ua_span(app.buf, st, app.h, x + 3, y + 1, 22, col, 255);
	ua_span(app.buf, st, app.h, x + 2, y + 2, 24, col, 255);
	ua_fill_round(app.buf, st, app.h, x, y + 3, 28, 11, 3, col);
	ga_rect(&app, x + 4, y + 8, 14, 2, UA_WINDOW_BG);
	ga_rect(&app, x + 22, y + 8, 3, 2, UA_GREEN);
}

/* ── render Time-Machine 3D receding desktop stack (B2A8B114 fidelity) ── */

static void draw_mini_desktop(int x, int y, int w, int h, int depth,
			      const struct sav_snap *sn, int is_front)
{
	int st = ga_stride(&app);
	int dim = depth * 44;
	if (dim > 165) dim = 165;
	uint32_t wp_top = ua_lerp(0x001D3557u, 0x0010151Eu, dim);
	uint32_t wp_bot = ua_lerp(0x003B6E8Cu, 0x001A202Cu, dim);
	uint32_t frame_col = is_front ? UA_BLUE : ua_lerp(UA_SEP_STRONG, 0x00262C38u, dim);

	/* Drop shadow & rounded card */
	ua_fill_round(app.buf, st, app.h, x + 2, y + 3, w, h, UA_R_CARD, 0x000B0E14u);
	ua_fill_round(app.buf, st, app.h, x, y, w, h, UA_R_CARD, wp_top);

	/* Vertical wallpaper gradient inside desktop frame */
	for (int r = 11; r < h - 4; r += 2) {
		int f = (r * 255) / (h > 1 ? h : 1);
		uint32_t c = ua_lerp(wp_top, wp_bot, f);
		ga_rect(&app, x + 2, y + r, w - 4, 2, c);
	}

	/* Mini menubar matching manuscript: [|V|] Window File Desktop .... */
	ga_rect(&app, x + 2, y + 2, w - 4, 11, ua_lerp(UA_MAT_BAR, 0x00262B34u, dim));
	if (is_front) {
		ga_str_clip(&app, x + 6, y + 4, "M4KK1  Window  File  Desktop", (w - 14) / 6,
			    UA_LABEL2);
	} else {
		ga_rect(&app, x + 6, y + 5, 16, 4, UA_BLUE);
		ga_rect(&app, x + w - 28, y + 5, 20, 4, UA_LABEL3);
	}

	/* Center M4KK1 About card inside front desktop frame (B2A8B114 sketch!) */
	int aw = w * 46 / 100;
	int ah = h * 58 / 100;
	int ax = x + (w - aw) / 2;
	int ay = y + 22;
	uint32_t win_bg = ua_lerp(UA_WINDOW_BG, 0x002A2E38u, dim);
	uint32_t win_tb = ua_lerp(UA_WINDOW_TITLE, 0x00343944u, dim);
	ua_fill_round(app.buf, st, app.h, ax, ay, aw, ah, 5, win_bg);
	ga_rect(&app, ax, ay, aw, 9, win_tb);
	/* Minimal monochrome three-dot controls (no macOS traffic lights) */
	ga_rect(&app, ax + 5, ay + 3, 3, 3, UA_LABEL3);
	ga_rect(&app, ax + 10, ay + 3, 3, 3, UA_LABEL3);
	ga_rect(&app, ax + 15, ay + 3, 3, 3, UA_LABEL3);

	if (is_front) {
		draw_m4k_emblem(ax + aw / 2, ay + 34, UA_LABEL);
		ga_str_bold(&app, ax + aw / 2 - 15, ay + 54, "M4KK1", UA_LABEL);
		if (sn) {
			char tag[28], num[12];
			tag[0] = '\0';
			sav_append(tag, "Snap #", (int)sizeof(tag));
			ga_itoa(sn->id, num);
			sav_append(tag, num, (int)sizeof(tag));
			sav_append(tag, " (", (int)sizeof(tag));
			ga_itoa(sn->file_count, num);
			sav_append(tag, num, (int)sizeof(tag));
			sav_append(tag, " files)", (int)sizeof(tag));
			ga_str_clip(&app, ax + 10, ay + ah - 14, tag, (aw - 16) / 6, UA_LABEL2);
		}
	}

	ua_stroke_round(app.buf, st, app.h, x, y, w, h, UA_R_CARD, frame_col);
	if (is_front)
		ua_stroke_round(app.buf, st, app.h, x - 1, y - 1, w + 2, h + 2,
				UA_R_CARD + 1, UA_BLUE);
}

/* ── Week 2 Saves Settings view (12.jpg) ── */

static void render_settings_view(void)
{
	int st = ga_stride(&app);
	int ty = GA_TITLE_H + 34;

	/* Left column: Filing Cabinet + "Saves" + Off/On + Security Lock (12.jpg) */
	int lx = 10, ly = ty + 8, lw = 142, lh = app.h - ty - 38;
	ua_fill_round(app.buf, st, app.h, lx, ly, lw, lh, UA_R_CARD, UA_SIDEBAR);
	ua_stroke_round(app.buf, st, app.h, lx, ly, lw, lh, UA_R_CARD, UA_SEP);

	draw_filing_cabinet(lx + (lw - 52) / 2, ly + 18);
	ga_str_bold(&app, lx + (lw - 30) / 2, ly + 92, "Saves", UA_LABEL);

	/* Off / On pill switch */
	ga_str(&app, lx + 20, ly + 114, "Off", !backup_on ? UA_LABEL : UA_LABEL3);
	ga_str(&app, lx + lw - 34, ly + 114, "On", backup_on ? UA_GREEN : UA_LABEL3);
	int sw_x = lx + 24, sw_y = ly + 128, sw_w = lw - 48, sw_h = 22;
	ua_fill_round(app.buf, st, app.h, sw_x, sw_y, sw_w, sw_h, 11,
		      settings_locked ? UA_FILL3 : (backup_on ? UA_GREEN : UA_FILL2));
	ua_disc(app.buf, st, app.h,
		backup_on ? (sw_x + sw_w - 11) : (sw_x + 11),
		sw_y + 11, 9, 0x00FFFFFFu, UA_SEP_STRONG);

	/* Security lock icon + caption (exact 12.jpg note) */
	draw_padlock(lx + (lw - 20) / 2, ly + 166, settings_locked);
	ga_str(&app, lx + 14, ly + 194,
	       settings_locked ? "Locked (click to" : "Click the lock to",
	       UA_LABEL2);
	ga_str(&app, lx + 14, ly + 206,
	       settings_locked ? "unlock settings)" : "prevent further",
	       UA_LABEL2);
	ga_str(&app, lx + 14, ly + 218,
	       settings_locked ? "Status: Protected" : "changes",
	       settings_locked ? UA_ORANGE : UA_LABEL2);

	/* Right panel: nvme0n1 S.M.A.R.T + Saving Datas... + Metadata (12.jpg) */
	int rx = 160, ry = ty + 8, rw = app.w - rx - 10, rh = lh;
	ua_fill_round(app.buf, st, app.h, rx, ry, rw, rh, UA_R_CARD, UA_WELL);
	ua_stroke_round(app.buf, st, app.h, rx, ry, rw, rh, UA_R_CARD, UA_SEP);

	/* Top drive + S.M.A.R.T info box */
	draw_sav_hdd(rx + 26, ry + 14, UA_BLUE);
	ga_str_bold(&app, rx + 18, ry + 34,
		    sel_disk_idx == 0 ? "nvme0n1" : "sda (YAFS)", UA_LABEL);
	ga_button_state(&app, rx + 10, ry + 50, 74, 18, "Select disk",
			settings_locked ? GA_BTN_DISABLED : GA_BTN_NORMAL, 0);
	ga_button_state(&app, rx + 10, ry + 72, 74, 18,
			compress_mode == 2 ? "M-Compress"
			: (compress_mode == 1 ? "Zstd" : "LZ4"),
			settings_locked ? GA_BTN_DISABLED : GA_BTN_NORMAL, 0);

	int sx = rx + 94;
	ga_str_clip(&app, sx, ry + 12,
		    sel_disk_idx == 0 ? "Target: YAFS root volume (ATA/RAM)"
		                      : "Target: Secondary volume (probe-only)",
		    40, UA_LABEL);
	ga_str_clip(&app, sx, ry + 24, "S.M.A.R.T.: Hardware telemetry unavailable", 40, UA_LABEL2);
	ga_str_clip(&app, sx, ry + 36, "Snapshots: kernel YAFS CoW tree", 40, UA_LABEL2);
	ga_str_clip(&app, sx, ry + 48, "Backup dirs: /etc, /export/cfg", 40, UA_LABEL2);
	ga_str_clip(&app, sx, ry + 60, "Compression: metadata RLE / raw copy", 40, UA_LABEL2);
	ga_str_clip(&app, sx, ry + 72, "Write protection: padlock enforced", 40, UA_LABEL2);

	/* Middle Saving Datas...... progress section */
	ua_hline(app.buf, st, app.h, rx + 8, ry + 98, rw - 16, UA_SEP);
	ga_str_bold(&app, rx + 12, ry + 106, "Saving Datas ......", UA_LABEL);
	ga_str(&app, rx + 12, ry + 120, "~/Devel/a.bak", UA_LABEL2);
	ga_progress(&app, rx + 12, ry + 132, rw - 24, 12, saving_pct * 10);
	{
		char pstr[28], n1[8];
		pstr[0] = '\0';
		ga_itoa(saving_pct, n1);
		sav_append(pstr, n1, 28);
		sav_append(pstr, "%", 28);
		ga_str(&app, rx + rw - 92, ry + 148, pstr, UA_LABEL3);
	}

	/* Bottom Oldest/Latest/Folder & M-Compress attribution (12.jpg) */
	ua_hline(app.buf, st, app.h, rx + 8, ry + 164, rw - 16, UA_SEP);
	{
		char ln[64];
		ln[0] = '\0';
		sav_append(ln, "Oldest Saves: ", 64);
		sav_append(ln, snap_count > 0 ? snaps[0].stamp : "2026/12/21, 20:54:50", 64);
		ga_str_clip(&app, rx + 12, ry + 172, ln, 54, UA_LABEL2);

		ln[0] = '\0';
		sav_append(ln, "Latest Saves: ", 64);
		sav_append(ln, snap_count > 0 ? snaps[snap_count - 1].stamp : "2027/07/27, 11:45:14", 64);
		ga_str_clip(&app, rx + 12, ry + 186, ln, 54, UA_LABEL);
	}
	ga_str_clip(&app, rx + 12, ry + 200,
		    "Saves Folder: ~/.snapshot_saves (/export/saves)", 54, UA_LABEL2);
	{
		char mstat[64], cn[12];
		mstat[0] = '\0';
		sav_append(mstat, "Kernel CoW Snaps: ", 64);
		ga_itoa(cow_snap_cnt, cn);
		sav_append(mstat, cn, 64);
		sav_append(mstat, "  Codec: ", 64);
		sav_append(mstat, compress_mode == 2 ? "M-Compress (RLE)"
			   : (compress_mode == 1 ? "Zstd" : "LZ4"), 64);
		ga_str_clip(&app, rx + 12, ry + 216, mstat, 54, UA_BLUE);
	}
}

static void render(void)
{
	int st = ga_stride(&app);
	ga_rect(&app, 0, 0, app.w, app.h, UA_WINDOW_BG);
	ga_chrome(&app, "Saves");

	/* Top control bar: Mode toggle (Settings | 3D Stack) + actions */
	int ty = GA_TITLE_H;
	ga_rect(&app, 0, ty, app.w, 34, UA_STATUS_BAR);
	ua_hline(app.buf, st, app.h, 0, ty + 34, app.w, UA_SEP);

	ga_button_state(&app, 10, ty + 7, 74, 20, "Settings",
			view_mode == 0 ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	ga_button_state(&app, 88, ty + 7, 74, 20, "3D Stack",
			view_mode == 1 ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);

	ga_button_state(&app, 174, ty + 7, 112, 20, "Capture Snapshot",
			GA_BTN_PRESSED, 0);
	ga_button_state(&app, 292, ty + 7, 64, 20, "Restore",
			snap_count > 0 ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);
	if (view_mode == 1) {
		ga_button_state(&app, 368, ty + 7, 64, 20, "< Older",
				cur_snap > 0 ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);
		ga_button_state(&app, 438, ty + 7, 64, 20, "Newer >",
				cur_snap + 1 < snap_count ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);
	} else {
		ga_str(&app, 368, ty + 13,
		       backup_on ? "Auto-Save: ON" : "Auto-Save: OFF",
		       backup_on ? UA_GREEN : UA_LABEL3);
	}

	if (view_mode == 0) {
		render_settings_view();
		int by = app.h - 22;
		ga_rect(&app, 0, by, app.w, 22, UA_STATUS_BAR);
		ua_hline(app.buf, st, app.h, 0, by, app.w, UA_SEP);
		ga_str_clip(&app, 10, by + 7, status_line, (app.w - 20) / 6, UA_LABEL2);
		return;
	}

	/* Left/Center: Time-Machine dark starry viewport with 3D stacked desktop frames */
	int vx = 8, vy = ty + 42, vw = 318, vh = 266;
	ua_fill_round(app.buf, st, app.h, vx, vy, vw, vh, UA_R_CARD, 0x00131822u);
	for (int s = 0; s < 26; s++) {
		int sx = vx + 10 + ((s * 53) % (vw - 20));
		int sy = vy + 8 + ((s * 37) % 88);
		ga_rect(&app, sx, sy, 1, 1, 0x006880A4u);
	}

	/* Always show 3 receding depth frames visually (real snaps or ghost history behind) */
	int layers = 3;
	for (int d = layers; d >= 0; d--) {
		int idx = cur_snap - d;
		int cw = 270 - d * 34;
		int ch = 152 - d * 18;
		int cx = vx + (vw - cw) / 2;
		int cy = vy + 82 - d * 22;
		if (idx >= 0 && idx < snap_count) {
			draw_mini_desktop(cx, cy, cw, ch, d, &snaps[idx], d == 0);
		} else if (d > 0) {
			/* Subtle receding silhouette frames behind initial snapshot */
			ua_fill_round(app.buf, st, app.h, cx, cy, cw, ch,
				      UA_R_CARD, 0x001A2130u);
			ua_stroke_round(app.buf, st, app.h, cx, cy, cw, ch,
					UA_R_CARD, 0x002B364Cu);
		}
	}

	/* Timestamp badge under front frame: YYYY M/D, HH:MM:SS */
	if (cur_snap >= 0 && cur_snap < snap_count) {
		ga_str_bold(&app, vx + 14, vy + vh - 18,
			    snaps[cur_snap].stamp, UA_LABEL_ON_DARK);
		char idx_s[16], n1[8], n2[8];
		idx_s[0] = '\0';
		ga_itoa(cur_snap + 1, n1);
		ga_itoa(snap_count, n2);
		sav_append(idx_s, n1, 16);
		sav_append(idx_s, " / ", 16);
		sav_append(idx_s, n2, 16);
		ga_str_bold(&app, vx + vw - 44, vy + vh - 18, idx_s, UA_BLUE);
	}

	/* Right panel: Changes list (manuscript exact heading "Changes:") */
	int rx = 334, ry = ty + 42, rw = app.w - rx - 8, rh = 266;
	ua_fill_round(app.buf, st, app.h, rx, ry, rw, rh, UA_R_CARD, UA_SIDEBAR);
	ua_stroke_round(app.buf, st, app.h, rx, ry, rw, rh, UA_R_CARD, UA_SEP);
	ga_str_bold(&app, rx + 10, ry + 10, "Changes:", UA_LABEL);
	ua_hline(app.buf, st, app.h, rx + 8, ry + 24, rw - 16, UA_SEP);

	if (cur_snap >= 0 && cur_snap < snap_count) {
		struct sav_snap *sn = &snaps[cur_snap];
		int max_ch = (rw - 20) / 6;
		for (int i = 0; i < sn->n_chgs && i < SAV_MAX_CHGS; i++) {
			uint32_t col = UA_LABEL;
			if (sn->chgs[i][0] == '[' && sn->chgs[i][1] == '+')
				col = UA_GREEN;
			else if (sn->chgs[i][0] == '[' && sn->chgs[i][1] == '-')
				col = UA_ORANGE;
			ga_str_clip(&app, rx + 10, ry + 32 + i * 18,
				    sn->chgs[i], max_ch, col);
		}
		/* Storage stats footer inside card */
		ua_hline(app.buf, st, app.h, rx + 8, ry + rh - 54, rw - 16, UA_SEP);
		char info[32], num[12];
		info[0] = '\0';
		sav_append(info, "Files: ", 32);
		ga_itoa(sn->file_count, num);
		sav_append(info, num, 32);
		ga_str(&app, rx + 10, ry + rh - 44, info, UA_LABEL2);

		info[0] = '\0';
		sav_append(info, "Size:  ", 32);
		ga_itoa(sn->total_bytes, num);
		sav_append(info, num, 32);
		sav_append(info, " B", 32);
		ga_str(&app, rx + 10, ry + rh - 30, info, UA_LABEL2);

		ga_str_clip(&app, rx + 10, ry + rh - 16, "/export/saves/", max_ch, UA_LABEL3);
	}

	/* Bottom status bar */
	int by = app.h - 22;
	ga_rect(&app, 0, by, app.w, 22, UA_STATUS_BAR);
	ua_hline(app.buf, st, app.h, 0, by, app.w, UA_SEP);
	ga_str_clip(&app, 10, by + 7, status_line, (app.w - 20) / 6, UA_LABEL2);
}

/* ── click handling ── */

static void handle_click(int lx, int ly)
{
	int ty = GA_TITLE_H;
	/* Mode switcher buttons */
	if (ga_in(lx, ly, 10, ty + 7, 74, 20)) {
		view_mode = 0;
		return;
	}
	if (ga_in(lx, ly, 88, ty + 7, 74, 20)) {
		view_mode = 1;
		return;
	}
	if (ga_in(lx, ly, 174, ty + 7, 112, 20)) {
		sav_capture_snapshot();
		return;
	}
	if (ga_in(lx, ly, 292, ty + 7, 64, 20)) {
		sav_restore_current();
		return;
	}

	if (view_mode == 0) {
		int lx0 = 10, ly0 = ty + 42, lw = 142;
		int rx = 160, ry = ly0;
		/* Padlock click */
		if (ga_in(lx, ly, lx0 + 10, ly0 + 160, lw - 20, 68)) {
			settings_locked = !settings_locked;
			sav_copy(status_line,
				 settings_locked ? "Saves settings locked"
				                 : "Saves settings unlocked",
				 (int)sizeof(status_line));
			return;
		}
		if (settings_locked) {
			sav_copy(status_line, "Unlock padlock first to modify settings",
				 (int)sizeof(status_line));
			return;
		}
		/* Off / On pill switch */
		if (ga_in(lx, ly, lx0 + 16, ly0 + 114, lw - 32, 40)) {
			backup_on = !backup_on;
			sav_save_config();
			sav_copy(status_line,
				 backup_on ? "Auto Backup enabled (M-Compress)"
				           : "Auto Backup paused",
				 (int)sizeof(status_line));
			return;
		}
		/* Select disk */
		if (ga_in(lx, ly, rx + 10, ry + 50, 74, 18)) {
			sel_disk_idx = !sel_disk_idx;
			sav_copy(status_line,
				 sel_disk_idx == 0 ? "Target disk: nvme0n1 (2TB)"
				                   : "Target disk: sda (ATA YAFS)",
				 (int)sizeof(status_line));
			return;
		}
		/* Compression option (LZ4 / Zstd / M-Compress) */
		if (ga_in(lx, ly, rx + 10, ry + 72, 74, 18)) {
			compress_mode = (compress_mode + 1) % 3;
			(void)m4k_sc3(0x4D00007Cu, 1u, 4u, (uint32_t)compress_mode);
			sav_copy(status_line,
				 compress_mode == 2 ? "Compression: M-Compress (sysctl live)"
				 : (compress_mode == 1 ? "Compression: Zstd (sysctl live)"
				                       : "Compression: LZ4 (sysctl live)"),
				 (int)sizeof(status_line));
			return;
		}
		return;
	}

	/* 3D Time-Machine Stack mode clicks */
	if (ga_in(lx, ly, 368, ty + 7, 64, 20)) {
		if (cur_snap > 0) cur_snap--;
		return;
	}
	if (ga_in(lx, ly, 438, ty + 7, 64, 20)) {
		if (cur_snap + 1 < snap_count) cur_snap++;
		return;
	}
	if (ga_in(lx, ly, 8, ty + 42, 318, 86)) {
		if (cur_snap > 0) cur_snap--;
		return;
	}
}

static int handle_wheel(int dz)
{
	if (dz == 0 || snap_count <= 1)
		return 0;
	int step = dz > 0 ? 1 : -1;
	int ns = cur_snap + step;
	if (ns < 0) ns = 0;
	if (ns >= snap_count) ns = snap_count - 1;
	if (ns == cur_snap)
		return 0;
	cur_snap = ns;
	return 1;
}

void _start(void)
{
	ser_puts("[SAVES] starting\n");
	app.stride = SAV_W;
	app.buf = ga_surface_pixels(SAV_W, SAV_H);
	sav_load_config();
	sav_load_index();
	sav_poll_cow_count();
	render();
	if (ga_init(&app) != 0) {
		ser_puts("[SAVES] copland not ready\n");
		m4k_exit(1);
	}
	ga_flip(&app);
	m4k_yield();
	ser_puts("[SAVES] surface ready\n");

	uint32_t prev_btn = 0;

	for (;;) {
		if (ga_dead(&app))
			break;
		int dirty = 0;
		if (ga_theme_changed(&app))
			dirty = 1;

		int32_t mx = 0, my = 0, dz = 0;
		uint32_t mbtn = 0;
		if (ga_mouse_ex(&app, &mx, &my, &mbtn, &dz)) {
			if ((mbtn & 1u) && !(prev_btn & 1u)) {
				handle_click((int)mx, (int)my);
				dirty = 1;
			}
			if (dz != 0 && handle_wheel((int)dz))
				dirty = 1;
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
				ser_puts("[SAVES] exit\n");
				m4k_exit(0);
			}
			if (ch == 'c' || ch == 's') {
				sav_capture_snapshot();
				dirty = 1;
			} else if (ch == 'v' || ch == '\t') {
				view_mode = !view_mode;
				dirty = 1;
			} else if (ch == 'l') {
				settings_locked = !settings_locked;
				dirty = 1;
			} else if (ch == 'r') {
				sav_restore_current();
				dirty = 1;
			} else if ((ch == 't' || ch == ' ') && !settings_locked) {
				backup_on = !backup_on;
				sav_save_config();
				dirty = 1;
			} else if (ch == ',' || ch == '[' || ch == 0x80 || ch == 0x82) {
				if (cur_snap > 0) {
					cur_snap--;
					dirty = 1;
				}
			} else if (ch == '.' || ch == ']' || ch == 0x81 || ch == 0x83) {
				if (cur_snap + 1 < snap_count) {
					cur_snap++;
					dirty = 1;
				}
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
