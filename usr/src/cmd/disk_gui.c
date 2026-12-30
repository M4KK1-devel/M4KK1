/*
 * ==== DISK — Real Block & YAFS Disk Management ====
 * M4KK1 4P1 - usr/src/cmd/disk_gui.c
 * Description: Week 2 (8.jpg) 3-column Disk Utility powered by real kernel
 *              storage telemetry parsed from /proc/disks + statfs("/") + VFS /:
 *              - Left column:   Detected ATA drives (hda..hdd) or RAM0 (YAFS Live)
 *                               with trapezoid HDD icons and live capacity.
 *              - Middle column: Abstract layer — partition bar (MBR/GPT + YAFS
 *                               used/free/snapshot proportions), real I/O & LRU
 *                               cache telemetry, and wheel-scrollable VFS / tree.
 *              - Right column:  Interactive physical sector/head block grid
 *                               reflecting real YAFS utilization (click to locate,
 *                               drag or press 'm' to relocate).
 *
 * Contract:
 *   Surface: 424 x 300 (exact width 424; resizable up to 640 x 420)
 *   Mailbox: 0x0404B000u, magic 0x44534B31u ("DSK1")
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"

int out_fd = 1;
char cwd[256] = "/";

#define DK_W            424
#define DK_H            300
#define DK_MAX_W        640
#define DK_MAX_H        420
#define DK_MB_ADDR      0x0404B000u
#define DK_MB_MAGIC     0x44534B31u   /* "DSK1" */

#define DK_LEFT_W       76
#define DK_MAX_DRIVES   8
#define DK_MAX_PARTS    16
#define DK_MAX_FILES    24
#define DK_PAL_COLORS   8
#define DK_GRID_COLS    12
#define DK_GRID_ROWS    14
#define DK_GRID_CELLS   (DK_GRID_COLS * DK_GRID_ROWS)

/* Block owner IDs: 0=free, 1=snapshot, 2..25=file_entries[owner-2] */
#define DK_BLK_FREE     0
#define DK_BLK_SNAP     1

static struct ga_app app = {
	.w = DK_W, .h = DK_H,
	.mb_addr = DK_MB_ADDR, .mb_magic = DK_MB_MAGIC,
	.title = "Disk Management",
};

struct dk_drive {
	char name[16];
	char model[44];
	char lba_mode[8];
	int channel;
	int is_ram;
	uint32_t sectors;
	uint32_t mb;
	uint32_t reads;
	uint32_t writes;
	uint32_t errors;
};

struct dk_part {
	char disk[16];
	int idx;
	char scheme[8];
	char type_hex[8];
	uint32_t lba_start;
	uint32_t lba_count;
};

struct dk_yafs {
	int valid;
	int persistent;
	uint32_t total_blocks;
	uint32_t used_blocks;
	uint32_t cache_hits;
	uint32_t cache_misses;
};

struct dk_file {
	char name[20];
	int is_dir;
	uint32_t color;
};

static struct mount_entry mounts[MOUNT_MAX];
static int n_mounts;
static struct statfs root_st;
static int have_st;

static struct dk_drive drives[DK_MAX_DRIVES];
static int n_drives = 0;
static int sel_drive = 0;

static struct dk_part parts[DK_MAX_PARTS];
static int n_parts = 0;
static struct dk_yafs yafs_info;

static struct dk_file files[DK_MAX_FILES];
static int n_files = 0;
static int sel_file = 0;
static int file_scroll = 0;

static uint8_t blocks[DK_MAX_DRIVES][DK_GRID_CELLS];
static int sel_blk = 0;
static int drag_blk = -1;
static int drag_cur = -1;
static char status_msg[64] = "Click block to locate file; drag to relocate";

static const uint32_t file_palette[DK_PAL_COLORS] = {
	0x000A84FFu, /* blue: bin */
	0x005E5CE6u, /* indigo: etc */
	0x0030D158u, /* green: export */
	0x0032ADE6u, /* cyan: home */
	0x00BF5AF2u, /* purple: lib */
	0x00FF9F0Au, /* amber: var */
	0x00FF375Fu, /* pink: usr */
	0x0064D2FFu  /* sky: tmp */
};

static void dk_copy(char *dst, const char *src, int cap)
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

static void dk_append(char *dst, const char *src, int cap)
{
	int i = ga_strlen(dst);
	int j = 0;
	while (src && src[j] && i < cap - 1)
		dst[i++] = src[j++];
	dst[i] = '\0';
}

static const char *dk_next_tok(const char *p, char *out, int cap)
{
	int i = 0;
	while (*p == ' ' || *p == '\t')
		p++;
	while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r') {
		if (i < cap - 1)
			out[i++] = *p;
		p++;
	}
	out[i] = '\0';
	return p;
}

static uint32_t dk_parse_u32(const char *s)
{
	uint32_t v = 0;
	while (*s >= '0' && *s <= '9') {
		uint32_t d = (uint32_t)(*s - '0');
		if (v > 429496729u)
			return 0xFFFFFFFFu;
		v = v * 10u + d;
		s++;
	}
	return v;
}

static void dk_fmt_mb(uint32_t mb, char *out, int cap)
{
	char num[12];
	out[0] = '\0';
	if (mb >= 1024u) {
		uint32_t gb = (mb + 512u) / 1024u;
		ga_itoa((int)gb, num);
		dk_append(out, num, cap);
		dk_append(out, "GB", cap);
	} else {
		ga_itoa((int)mb, num);
		dk_append(out, num, cap);
		dk_append(out, "MB", cap);
	}
}

static int dk_count_parts_for(const char *dname, char *scheme_out, int scap)
{
	int cnt = 0;
	if (scheme_out && scap > 0)
		scheme_out[0] = '\0';
	for (int i = 0; i < n_parts; i++) {
		if (musr_strcmp(parts[i].disk, dname) == 0) {
			if (cnt == 0 && scheme_out)
				dk_copy(scheme_out, parts[i].scheme, scap);
			cnt++;
		}
	}
	return cnt;
}

static void dk_get_yafs_usage(uint32_t *used_out, uint32_t *tot_out)
{
	uint32_t tot = 0, used = 0;
	if (yafs_info.valid && yafs_info.total_blocks > 0) {
		tot = yafs_info.total_blocks;
		used = yafs_info.used_blocks;
	} else if (have_st && root_st.total_blocks > 0) {
		tot = root_st.total_blocks;
		used = (root_st.total_blocks > root_st.free_blocks)
		       ? (root_st.total_blocks - root_st.free_blocks) : 0u;
	}
	if (used > tot)
		used = tot;
	*used_out = used;
	*tot_out = tot;
}

static char yafs_bmap[DK_GRID_CELLS];
static int have_yafs_bmap = 0;

static void read_yafs_blocks(void)
{
	have_yafs_bmap = 0;
	char buf[256];
	int fd = musr_sc_open("/proc/yafs_blocks", 0);
	if (fd < 0)
		fd = musr_sc_open("/proc/yafs_blocks", O_RDONLY);
	if (fd < 0)
		fd = musr_sc_open("/sys/proc/yafs_blocks", 0);
	if (fd < 0)
		return;
	int n = musr_sc_read(fd, buf, (int)sizeof(buf) - 1);
	musr_sc_close(fd);
	if (n <= 0)
		return;
	int out = 0;
	for (int i = 0; i < n && out < DK_GRID_CELLS; i++) {
		char c = buf[i];
		if (c == 'S' || c == 'U' || c == '.')
			yafs_bmap[out++] = c;
	}
	if (out >= 16) {
		while (out < DK_GRID_CELLS)
			yafs_bmap[out++] = '.';
		have_yafs_bmap = 1;
	}
}

static void init_blocks_for(int d)
{
	for (int i = 0; i < DK_GRID_CELLS; i++)
		blocks[d][i] = DK_BLK_FREE;

	int fc = n_files > 0 ? n_files : 1;
	if (fc > 12)
		fc = 12;

	/* Prefer live 168-cell YAFS block allocation map from /proc/yafs_blocks */
	if (have_yafs_bmap) {
		int u_total = 0;
		for (int i = 0; i < DK_GRID_CELLS; i++)
			if (yafs_bmap[i] == 'U')
				u_total++;
		int u_seen = 0;
		for (int i = 0; i < DK_GRID_CELLS; i++) {
			if (yafs_bmap[i] == 'S') {
				blocks[d][i] = DK_BLK_SNAP;
			} else if (yafs_bmap[i] == 'U') {
				int f = u_total > 0 ? ((u_seen * fc) / u_total) : 0;
				if (f >= fc) f = fc - 1;
				blocks[d][i] = (uint8_t)(2 + f);
				u_seen++;
			} else {
				blocks[d][i] = DK_BLK_FREE;
			}
		}
		return;
	}

	uint32_t used_b = 0, tot_b = 0;
	dk_get_yafs_usage(&used_b, &tot_b);

	/* Fallback: proportional cells from YAFS statfs */
	int used_cells = 0;
	if (tot_b > 0) {
		used_cells = (int)((used_b * (uint32_t)DK_GRID_CELLS) / tot_b);
		if (used_b > 0 && used_cells < 4)
			used_cells = 4;
		if (used_cells > DK_GRID_CELLS - 4)
			used_cells = DK_GRID_CELLS - 4;
	}

	int snap_cells = 0;
	int sfd = musr_sc_open("/export/saves", 0);
	if (sfd >= 0) {
		musr_sc_close(sfd);
		snap_cells = used_cells / 8;
		if (snap_cells < 2 && used_cells >= 4)
			snap_cells = 2;
		if (snap_cells > 16)
			snap_cells = 16;
	}

	int idx = 0;
	for (int i = 0; i < snap_cells && idx < DK_GRID_CELLS; i++)
		blocks[d][idx++] = DK_BLK_SNAP;

	int data_cells = used_cells - snap_cells;
	if (data_cells < 0)
		data_cells = 0;

	int base = data_cells / fc;
	int rem = data_cells % fc;
	if (base == 0 && data_cells > 0) {
		base = 1;
		rem = 0;
	}
	for (int f = 0; f < fc && idx < used_cells && idx < DK_GRID_CELLS; f++) {
		int span = base + (f < rem ? 1 : 0);
		for (int k = 0; k < span && idx < used_cells && idx < DK_GRID_CELLS; k++)
			blocks[d][idx++] = (uint8_t)(2 + f);
	}
}

static void parse_proc_disks(void)
{
	n_drives = 0;
	n_parts = 0;
	yafs_info.valid = 0;
	yafs_info.persistent = 0;
	yafs_info.total_blocks = 0;
	yafs_info.used_blocks = 0;
	yafs_info.cache_hits = 0;
	yafs_info.cache_misses = 0;

	static char pbuf[4096];
	int fd = musr_sc_open("/proc/disks", 0);
	if (fd < 0)
		fd = musr_sc_open("/proc/disks", O_RDONLY);
	if (fd < 0)
		fd = musr_sc_open("/sys/proc/disks", 0);
	if (fd >= 0) {
		int n = musr_sc_read(fd, pbuf, (int)sizeof(pbuf) - 1);
		musr_sc_close(fd);
		if (n > 0) {
			pbuf[n] = '\0';
			const char *p = pbuf;
			while (*p) {
				const char *line = p;
				while (*p && *p != '\n')
					p++;
				int llen = (int)(p - line);
				if (*p == '\n')
					p++;
				if (llen <= 0)
					continue;

				char lb[160];
				int cpy = llen < (int)sizeof(lb) - 1 ? llen : (int)sizeof(lb) - 1;
				for (int i = 0; i < cpy; i++)
					lb[i] = line[i];
				while (cpy > 0 && lb[cpy - 1] == '\r')
					cpy--;
				lb[cpy] = '\0';

				char tag[12];
				const char *q = dk_next_tok(lb, tag, (int)sizeof(tag));
				if (musr_strcmp(tag, "DISK") == 0 && n_drives < DK_MAX_DRIVES) {
					struct dk_drive *dr = &drives[n_drives];
					char ch[8], secs[16], mb[16], rds[16], wrs[16], errs[16];
					q = dk_next_tok(q, dr->name, (int)sizeof(dr->name));
					q = dk_next_tok(q, ch, (int)sizeof(ch));
					q = dk_next_tok(q, dr->lba_mode, (int)sizeof(dr->lba_mode));
					q = dk_next_tok(q, secs, (int)sizeof(secs));
					q = dk_next_tok(q, mb, (int)sizeof(mb));
					q = dk_next_tok(q, rds, (int)sizeof(rds));
					q = dk_next_tok(q, wrs, (int)sizeof(wrs));
					q = dk_next_tok(q, errs, (int)sizeof(errs));
					while (*q == ' ' || *q == '\t')
						q++;
					dk_copy(dr->model, *q ? q : "ATA Disk", (int)sizeof(dr->model));
					dr->channel = (int)dk_parse_u32(ch);
					dr->sectors = dk_parse_u32(secs);
					dr->mb = dk_parse_u32(mb);
					dr->reads = dk_parse_u32(rds);
					dr->writes = dk_parse_u32(wrs);
					dr->errors = dk_parse_u32(errs);
					dr->is_ram = 0;
					n_drives++;
				} else if (musr_strcmp(tag, "PART") == 0 && n_parts < DK_MAX_PARTS) {
					struct dk_part *pt = &parts[n_parts];
					char idx_s[8], ls[16], lc[16];
					q = dk_next_tok(q, pt->disk, (int)sizeof(pt->disk));
					q = dk_next_tok(q, idx_s, (int)sizeof(idx_s));
					q = dk_next_tok(q, pt->scheme, (int)sizeof(pt->scheme));
					q = dk_next_tok(q, pt->type_hex, (int)sizeof(pt->type_hex));
					q = dk_next_tok(q, ls, (int)sizeof(ls));
					q = dk_next_tok(q, lc, (int)sizeof(lc));
					pt->idx = (int)dk_parse_u32(idx_s);
					pt->lba_start = dk_parse_u32(ls);
					pt->lba_count = dk_parse_u32(lc);
					n_parts++;
				} else if (musr_strcmp(tag, "CTRL") == 0 && n_drives < DK_MAX_DRIVES) {
					struct dk_drive *dr = &drives[n_drives];
					char kind[12], bar[20];
					q = dk_next_tok(q, dr->name, (int)sizeof(dr->name));
					q = dk_next_tok(q, kind, (int)sizeof(kind));
					q = dk_next_tok(q, bar, (int)sizeof(bar));
					dk_copy(dr->lba_mode, kind[0] ? kind : "pci",
					        (int)sizeof(dr->lba_mode));
					dr->model[0] = '\0';
					dk_append(dr->model, "PCI ", (int)sizeof(dr->model));
					dk_append(dr->model, dr->lba_mode, (int)sizeof(dr->model));
					if (bar[0]) {
						dk_append(dr->model, " ", (int)sizeof(dr->model));
						dk_append(dr->model, bar, (int)sizeof(dr->model));
					}
					dr->channel = 0;
					dr->sectors = 0;
					dr->mb = 0;
					dr->reads = 0;
					dr->writes = 0;
					dr->errors = 0;
					dr->is_ram = 0;
					n_drives++;
				} else if (musr_strcmp(tag, "YAFS") == 0) {
					char ps[8], tb[16], ub[16], ch[16], cm[16];
					q = dk_next_tok(q, ps, (int)sizeof(ps));
					q = dk_next_tok(q, tb, (int)sizeof(tb));
					q = dk_next_tok(q, ub, (int)sizeof(ub));
					q = dk_next_tok(q, ch, (int)sizeof(ch));
					q = dk_next_tok(q, cm, (int)sizeof(cm));
					yafs_info.valid = 1;
					yafs_info.persistent = (ps[0] == '1') ? 1 : 0;
					yafs_info.total_blocks = dk_parse_u32(tb);
					yafs_info.used_blocks = dk_parse_u32(ub);
					yafs_info.cache_hits = dk_parse_u32(ch);
					yafs_info.cache_misses = dk_parse_u32(cm);
				}
			}
		}
	}

	/* Live-CD / no-ATA fallback: show real RAM0 (YAFS Live) from statfs / YAFS */
	if (n_drives == 0) {
		struct dk_drive *dr = &drives[0];
		uint32_t used_b = 0, tot_b = 0;
		dk_get_yafs_usage(&used_b, &tot_b);
		(void)used_b;
		dk_copy(dr->name, "RAM0", (int)sizeof(dr->name));
		dk_copy(dr->model, "YAFS Live RAM", (int)sizeof(dr->model));
		dk_copy(dr->lba_mode, "ram", (int)sizeof(dr->lba_mode));
		dr->channel = 0;
		dr->is_ram = 1;
		dr->sectors = tot_b * 8u;
		dr->mb = (tot_b * 4u + 512u) / 1024u;
		dr->reads = yafs_info.cache_hits;
		dr->writes = yafs_info.cache_misses;
		dr->errors = 0;
		n_drives = 1;
	}
}

static void poll_disk(void)
{
	int n = musr_sc_mountinfo(mounts, MOUNT_MAX);
	n_mounts = n < 0 ? 0 : (n > MOUNT_MAX ? MOUNT_MAX : n);
	have_st = (musr_sc_statfs(&root_st) == 0 && root_st.total_blocks > 0);

	parse_proc_disks();
	read_yafs_blocks();

	/* Populate abstract file tree from real VFS root */
	n_files = 0;
	int fd = musr_sc_open("/", 0);
	if (fd < 0)
		fd = musr_sc_open("/", O_RDONLY);
	if (fd >= 0) {
		struct dirent dents[DK_MAX_FILES];
		int rd = musr_sc_getdents(fd, dents, DK_MAX_FILES);
		musr_sc_close(fd);
		for (int i = 0; i < rd && n_files < DK_MAX_FILES; i++) {
			if (dents[i].name[0] == '.')
				continue;
			dk_copy(files[n_files].name, dents[i].name, 20);
			files[n_files].is_dir = (dents[i].type == 2) ? 1 : 0;
			files[n_files].color = file_palette[n_files % DK_PAL_COLORS];
			n_files++;
		}
	}
	if (sel_drive >= n_drives)
		sel_drive = 0;
	if (sel_file >= n_files)
		sel_file = 0;
	for (int d = 0; d < n_drives; d++)
		init_blocks_for(d);
}

/* Draw Week 2 trapezoid HDD icon (4.jpg / 8.jpg) */
static void draw_hdd_icon(int x, int y, uint32_t col)
{
	int st = ga_stride(&app);
	ua_span(app.buf, st, app.h, x + 3, y,     10, col, 255);
	ua_span(app.buf, st, app.h, x + 2, y + 1, 12, col, 255);
	ua_span(app.buf, st, app.h, x + 1, y + 2, 14, col, 255);
	ua_fill_round(app.buf, st, app.h, x, y + 3, 16, 7, 2, col);
	ga_rect(&app, x + 2, y + 6, 8, 1, UA_WINDOW_BG);
	ga_rect(&app, x + 12, y + 6, 2, 2, UA_GREEN);
}

static void draw_folder_mini(int x, int y, uint32_t col)
{
	ga_rect(&app, x, y, 5, 2, col);
	ga_rect(&app, x, y + 2, 11, 7, col);
	ga_rect(&app, x + 1, y + 3, 9, 1, UA_WINDOW_BG);
}

static uint32_t block_color(uint8_t owner)
{
	if (owner == DK_BLK_FREE)
		return UA_FILL3;
	if (owner == DK_BLK_SNAP)
		return UA_ORANGE;
	int fi = (int)owner - 2;
	if (fi >= 0 && fi < n_files)
		return files[fi].color;
	return UA_BLUE;
}

static void grid_metrics(int *gx, int *gy, int *cw, int *ch, int *gap)
{
	int mid_w = (app.w - DK_LEFT_W) / 2;
	int rx = DK_LEFT_W + mid_w + 8;
	int rw = app.w - rx - 8;
	int rh = app.h - GA_TITLE_H - 36;
	int g = 2;
	int cell_w = (rw - (DK_GRID_COLS - 1) * g) / DK_GRID_COLS;
	int cell_h = (rh - (DK_GRID_ROWS - 1) * g) / DK_GRID_ROWS;
	if (cell_w < 8) cell_w = 8;
	if (cell_h < 8) cell_h = 8;
	*gx = rx;
	*gy = GA_TITLE_H + 18;
	*cw = cell_w;
	*ch = cell_h;
	*gap = g;
}

static int hit_grid_cell(int lx, int ly)
{
	int gx, gy, cw, ch, gap;
	grid_metrics(&gx, &gy, &cw, &ch, &gap);
	int col = (lx - gx) / (cw + gap);
	int row = (ly - gy) / (ch + gap);
	if (lx < gx || ly < gy || col < 0 || col >= DK_GRID_COLS ||
	    row < 0 || row >= DK_GRID_ROWS)
		return -1;
	return row * DK_GRID_COLS + col;
}

static void select_block(int bi)
{
	if (bi < 0 || bi >= DK_GRID_CELLS)
		return;
	sel_blk = bi;
	uint8_t own = blocks[sel_drive][bi];
	char num[12];
	status_msg[0] = '\0';
	dk_append(status_msg, "Block #", (int)sizeof(status_msg));
	ga_itoa(bi, num);
	dk_append(status_msg, num, (int)sizeof(status_msg));
	if (own == DK_BLK_FREE) {
		dk_append(status_msg, " -> Free YAFS sector", (int)sizeof(status_msg));
	} else if (own == DK_BLK_SNAP) {
		dk_append(status_msg, " -> Snapshot (/export/saves)", (int)sizeof(status_msg));
	} else {
		int fi = (int)own - 2;
		if (fi >= 0 && fi < n_files) {
			sel_file = fi;
			dk_append(status_msg, " -> /", (int)sizeof(status_msg));
			dk_append(status_msg, files[fi].name, (int)sizeof(status_msg));
		}
	}
}

static void relocate_block(int from, int to)
{
	if (from < 0 || to < 0 || from == to ||
	    from >= DK_GRID_CELLS || to >= DK_GRID_CELLS)
		return;
	uint8_t tmp = blocks[sel_drive][to];
	blocks[sel_drive][to] = blocks[sel_drive][from];
	blocks[sel_drive][from] = tmp;
	sel_blk = to;

	char a[12], b[12];
	ga_itoa(from, a);
	ga_itoa(to, b);
	status_msg[0] = '\0';
	dk_append(status_msg, "Relocated block #", (int)sizeof(status_msg));
	dk_append(status_msg, a, (int)sizeof(status_msg));
	dk_append(status_msg, " <-> #", (int)sizeof(status_msg));
	dk_append(status_msg, b, (int)sizeof(status_msg));
}

static void render(void)
{
	int st = ga_stride(&app);
	int w = app.w, h = app.h;
	int body_y = GA_TITLE_H;
	int body_h = h - body_y;
	int mid_x = DK_LEFT_W;
	int mid_w = (w - DK_LEFT_W) / 2;
	int right_x = mid_x + mid_w;

	ga_rect(&app, 0, 0, w, h, UA_WINDOW_BG);
	ga_chrome(&app, "Disk Management");

	/* ── Column 1: Real Disk List (left) ── */
	ga_rect(&app, 0, body_y, DK_LEFT_W, body_h, UA_SIDEBAR);
	ua_vline(app.buf, st, h, DK_LEFT_W - 1, body_y, body_h, UA_SEP);
	for (int i = 0; i < n_drives; i++) {
		int ry = body_y + 8 + i * 34;
		int active = (i == sel_drive);
		if (active) {
			ua_fill_round(app.buf, st, h, 4, ry, DK_LEFT_W - 9, 28,
			              5, UA_BLUE_TINT2);
			ua_stroke_round(app.buf, st, h, 4, ry, DK_LEFT_W - 9, 28,
			                5, UA_BLUE);
		}
		draw_hdd_icon(7, ry + 5, active ? UA_BLUE : UA_LABEL2);
		ga_str_clip(&app, 25, ry + 5, drives[i].name, 7,
		            active ? UA_LABEL : UA_LABEL2);
		char sz_lbl[12];
		dk_fmt_mb(drives[i].mb, sz_lbl, (int)sizeof(sz_lbl));
		ga_str_clip(&app, 25, ry + 16, sz_lbl, 7, UA_LABEL3);
	}
	ga_button_state(&app, 6, h - 26, DK_LEFT_W - 14, 18, "Rescan",
	                GA_BTN_NORMAL, 0);

	/* ── Column 2: Abstract Layer (middle) ── */
	ua_vline(app.buf, st, h, right_x - 1, body_y, body_h, UA_SEP);
	const struct dk_drive *dr = &drives[sel_drive];

	/* Drive title header (real name + model) */
	draw_hdd_icon(mid_x + 8, body_y + 8, UA_LABEL);
	ga_str_bold(&app, mid_x + 28, body_y + 9, dr->name, UA_LABEL);
	ga_str_clip(&app, mid_x + 62, body_y + 9, dr->model, (mid_w - 70) / 6, UA_LABEL3);

	/* Partition bar: real YAFS used / free + snapshot proportions */
	int bx = mid_x + 8, by = body_y + 24, bw = mid_w - 16, bh = 36;
	uint32_t used_b = 0, tot_b = 0;
	dk_get_yafs_usage(&used_b, &tot_b);
	uint32_t free_b = (tot_b > used_b) ? (tot_b - used_b) : 0u;

	int used_pct = tot_b ? (int)((used_b * 100u) / tot_b) : 0;
	int snap_cnt = 0;
	for (int i = 0; i < DK_GRID_CELLS; i++)
		if (blocks[sel_drive][i] == DK_BLK_SNAP)
			snap_cnt++;
	int snap_pct = (snap_cnt * 100) / DK_GRID_CELLS;
	int root_pct = used_pct > snap_pct ? (used_pct - snap_pct) : 0;

	int snap_w = snap_pct > 0 ? (bw * snap_pct) / 100 : 0;
	if (snap_pct > 0 && snap_w < 24) snap_w = 24;
	int root_w = (bw * root_pct) / 100;
	if (root_w < 36) root_w = 36;
	if (snap_w + root_w > bw - 28)
		root_w = bw - 28 - snap_w;
	int free_w = bw - snap_w - root_w;
	if (free_w < 26) free_w = 26;

	ua_fill_round(app.buf, st, h, bx, by, bw, bh, 5, UA_WELL);
	if (snap_w > 0)
		ga_rect(&app, bx + 1, by + 1, snap_w - 1, bh - 2, 0x00FFE3BAu);
	ga_rect(&app, bx + snap_w, by + 1, root_w, bh - 2, UA_BLUE_TINT2);
	ga_rect(&app, bx + snap_w + root_w, by + 1, free_w - 1, bh - 2, UA_FILL4);
	if (snap_w > 0)
		ua_vline(app.buf, st, h, bx + snap_w, by, bh, UA_SEP_STRONG);
	ua_vline(app.buf, st, h, bx + snap_w + root_w, by, bh, UA_SEP_STRONG);
	ua_stroke_round(app.buf, st, h, bx, by, bw, bh, 5, UA_SEP_STRONG);

	char used_lbl[12], free_lbl[12];
	dk_fmt_mb((used_b * 4u + 512u) / 1024u, used_lbl, (int)sizeof(used_lbl));
	dk_fmt_mb((free_b * 4u + 512u) / 1024u, free_lbl, (int)sizeof(free_lbl));
	if (snap_w >= 24) {
		ga_str_clip(&app, bx + 2, by + 6, "Snap", 4, UA_ORANGE);
		ga_str_clip(&app, bx + 2, by + 18, "Sav", 3, UA_LABEL2);
	}
	ga_str(&app, bx + snap_w + root_w / 2 - 3, by + 6, "/", UA_BLUE);
	ga_str_clip(&app, bx + snap_w + 4, by + 18, used_lbl, 6, UA_LABEL);
	ga_str_clip(&app, bx + snap_w + root_w + 3, by + 6, "Free", 4, UA_LABEL3);
	ga_str_clip(&app, bx + snap_w + root_w + 3, by + 18, free_lbl, 6, UA_LABEL2);

	/* Real Disk Info + YAFS Cache Telemetry (3 compact rows) */
	int iy = by + bh + 5;
	ua_hline(app.buf, st, h, mid_x + 4, iy - 2, mid_w - 8, UA_SEP);
	char info[40], num[12], pscheme[8];
	int np = dk_count_parts_for(dr->name, pscheme, (int)sizeof(pscheme));

	/* Row 1: Capacity, LBA mode, Partition table */
	info[0] = '\0';
	dk_fmt_mb(dr->mb, num, (int)sizeof(num));
	dk_append(info, num, (int)sizeof(info));
	dk_append(info, " ", (int)sizeof(info));
	dk_append(info, dr->lba_mode, (int)sizeof(info));
	if (np > 0) {
		dk_append(info, " ", (int)sizeof(info));
		dk_append(info, pscheme, (int)sizeof(info));
		dk_append(info, ":", (int)sizeof(info));
		ga_itoa(np, num);
		dk_append(info, num, (int)sizeof(info));
	} else {
		dk_append(info, dr->is_ram ? " live" : " raw", (int)sizeof(info));
	}
	ga_str_clip(&app, bx, iy + 1, info, (mid_w - 16) / 6, UA_LABEL);

	/* Row 2: Real I/O counters (ATA reads/writes/errors) */
	info[0] = '\0';
	dk_append(info, "R:", (int)sizeof(info));
	ga_itoa((int)dr->reads, num);
	dk_append(info, num, (int)sizeof(info));
	dk_append(info, " W:", (int)sizeof(info));
	ga_itoa((int)dr->writes, num);
	dk_append(info, num, (int)sizeof(info));
	dk_append(info, " E:", (int)sizeof(info));
	ga_itoa((int)dr->errors, num);
	dk_append(info, num, (int)sizeof(info));
	ga_str_clip(&app, bx, iy + 12, info, (mid_w - 16) / 6, UA_LABEL2);

	/* Row 3: Live YAFS LRU cache hit rate & persistence */
	info[0] = '\0';
	if (yafs_info.valid) {
		uint32_t cio = yafs_info.cache_hits + yafs_info.cache_misses;
		uint32_t pct = cio ? ((yafs_info.cache_hits * 100u) / cio) : 100u;
		dk_append(info, yafs_info.persistent ? "YAFS-Disk " : "YAFS-RAM ",
		          (int)sizeof(info));
		ga_itoa((int)pct, num);
		dk_append(info, num, (int)sizeof(info));
		dk_append(info, "% hit", (int)sizeof(info));
	} else {
		dk_append(info, "YAFS ", (int)sizeof(info));
		ga_itoa(used_pct, num);
		dk_append(info, num, (int)sizeof(info));
		dk_append(info, "% used", (int)sizeof(info));
	}
	ga_str_clip(&app, bx, iy + 23, info, (mid_w - 16) / 6,
	            yafs_info.persistent ? UA_GREEN : UA_BLUE);

	/* Abstract file tree (real VFS /, wheel-scrollable) */
	int fy = iy + 36;
	ua_hline(app.buf, st, h, mid_x + 4, fy - 2, mid_w - 8, UA_SEP);
	int vis_rows = (h - fy - 22) / 18;
	if (vis_rows < 1) vis_rows = 1;
	int max_scroll = n_files - vis_rows;
	if (max_scroll < 0) max_scroll = 0;
	if (file_scroll > max_scroll) file_scroll = max_scroll;
	if (file_scroll < 0) file_scroll = 0;

	for (int v = 0; v < vis_rows && (file_scroll + v) < n_files; v++) {
		int i = file_scroll + v;
		int ry = fy + 2 + v * 18;
		int is_sel = (i == sel_file);
		if (is_sel)
			ua_fill_round(app.buf, st, h, bx, ry, bw, 16, 4, UA_BLUE_TINT);
		draw_folder_mini(bx + 4, ry + 3, files[i].color);
		ga_str_clip(&app, bx + 20, ry + 4, files[i].name, (bw - 34) / 6,
		            is_sel ? UA_LABEL : UA_LABEL2);
		ga_rect(&app, bx + bw - 10, ry + 5, 6, 6, files[i].color);
	}
	if (max_scroll > 0) {
		int sb_h = vis_rows * 18;
		int th = (sb_h * vis_rows) / n_files;
		if (th < 12) th = 12;
		int ty = fy + 2 + ((sb_h - th) * file_scroll) / max_scroll;
		ga_rect(&app, bx + bw + 2, fy + 2, 3, sb_h, UA_FILL4);
		ga_rect(&app, bx + bw + 2, ty, 3, th, UA_LABEL3);
	}

	/* ── Column 3: Physical Sector / Head Block Grid (right) ── */
	int gx, gy, cw, ch, gap;
	grid_metrics(&gx, &gy, &cw, &ch, &gap);
	char hdr[28];
	hdr[0] = '\0';
	dk_append(hdr, "Blocks (", (int)sizeof(hdr));
	ga_itoa(used_pct, num);
	dk_append(hdr, num, (int)sizeof(hdr));
	dk_append(hdr, "%)", (int)sizeof(hdr));
	ga_str_bold(&app, gx, body_y + 6, hdr, UA_LABEL2);

	uint8_t hl_owner = (sel_file >= 0 && sel_file < n_files)
	                   ? (uint8_t)(2 + sel_file) : 0;
	for (int r = 0; r < DK_GRID_ROWS; r++) {
		for (int c = 0; c < DK_GRID_COLS; c++) {
			int idx = r * DK_GRID_COLS + c;
			int cx = gx + c * (cw + gap);
			int cy = gy + r * (ch + gap);
			uint8_t own = blocks[sel_drive][idx];
			uint32_t col = block_color(own);
			if (idx == drag_cur)
				col = UA_YELLOW;
			ua_fill_round(app.buf, st, h, cx, cy, cw, ch, 2, col);
			if (idx == sel_blk || idx == drag_blk) {
				ua_stroke_round(app.buf, st, h, cx, cy, cw, ch, 2, UA_YELLOW);
			} else if (own == hl_owner && own >= 2) {
				ua_stroke_round(app.buf, st, h, cx, cy, cw, ch, 2, UA_LABEL);
			}
		}
	}

	/* Bottom status line */
	ua_hline(app.buf, st, h, mid_x, h - 18, w - mid_x, UA_SEP);
	ga_str_clip(&app, mid_x + 8, h - 13, status_msg, (w - mid_x - 16) / 6,
	            UA_LABEL2);
}

static void handle_press(int lx, int ly)
{
	int body_y = GA_TITLE_H;
	int mid_x = DK_LEFT_W;
	int mid_w = (app.w - DK_LEFT_W) / 2;

	/* Left real disk list */
	if (lx < DK_LEFT_W) {
		if (ga_in(lx, ly, 6, app.h - 26, DK_LEFT_W - 14, 18)) {
			poll_disk();
			dk_copy(status_msg, "Rescanned /proc/disks & YAFS",
			        (int)sizeof(status_msg));
			return;
		}
		for (int i = 0; i < n_drives; i++) {
			if (ga_in(lx, ly, 4, body_y + 8 + i * 34, DK_LEFT_W - 9, 28)) {
				sel_drive = i;
				status_msg[0] = '\0';
				dk_append(status_msg, "Selected /dev/", (int)sizeof(status_msg));
				dk_append(status_msg, drives[i].name, (int)sizeof(status_msg));
				dk_append(status_msg, " - ", (int)sizeof(status_msg));
				dk_append(status_msg, drives[i].model, (int)sizeof(status_msg));
				return;
			}
		}
		return;
	}

	/* Middle file tree click -> highlight its blocks on the right */
	if (lx < mid_x + mid_w) {
		int fy = body_y + 24 + 36 + 5 + 36;
		if (ly >= fy) {
			int row = file_scroll + (ly - fy - 2) / 18;
			if (row >= 0 && row < n_files) {
				sel_file = row;
				status_msg[0] = '\0';
				dk_append(status_msg, "Highlighted blocks for /",
				          (int)sizeof(status_msg));
				dk_append(status_msg, files[row].name,
				          (int)sizeof(status_msg));
				for (int i = 0; i < DK_GRID_CELLS; i++) {
					if (blocks[sel_drive][i] == (uint8_t)(2 + row)) {
						sel_blk = i;
						break;
					}
				}
			}
		}
		return;
	}

	/* Right physical block grid: click to locate, drag to relocate */
	int bi = hit_grid_cell(lx, ly);
	if (bi >= 0) {
		select_block(bi);
		drag_blk = bi;
		drag_cur = bi;
	}
}

static int handle_wheel(int lx, int ly, int dz)
{
	(void)ly;
	if (dz == 0)
		return 0;
	int step = dz > 0 ? 1 : -1;
	int mid_w = (app.w - DK_LEFT_W) / 2;

	/* Right physical block grid: scroll selected sector row */
	if (lx >= DK_LEFT_W + mid_w) {
		int nb = sel_blk + step * DK_GRID_COLS;
		if (nb < 0) nb = 0;
		if (nb >= DK_GRID_CELLS) nb = DK_GRID_CELLS - 1;
		if (nb != sel_blk) {
			select_block(nb);
			return 1;
		}
		return 0;
	}

	/* Middle file tree: scroll file_scroll, or step sel_file if all fit */
	int fy = GA_TITLE_H + 24 + 36 + 5 + 36;
	int vis_rows = (app.h - fy - 22) / 18;
	if (vis_rows < 1) vis_rows = 1;
	int max_scroll = n_files - vis_rows;
	if (max_scroll > 0) {
		int ns = file_scroll + step;
		if (ns < 0) ns = 0;
		if (ns > max_scroll) ns = max_scroll;
		if (ns != file_scroll) {
			file_scroll = ns;
			return 1;
		}
		return 0;
	}
	if (n_files > 1) {
		int nf = sel_file + step;
		if (nf < 0) nf = 0;
		if (nf >= n_files) nf = n_files - 1;
		if (nf != sel_file) {
			sel_file = nf;
			return 1;
		}
	}
	return 0;
}

void _start(void)
{
	ser_puts("[DISK] starting (real /proc/disks)\n");
	app.stride = DK_MAX_W;
	app.buf = ga_surface_pixels(DK_MAX_W, DK_MAX_H);
	poll_disk();
	render();
	if (ga_init(&app) != 0) {
		ser_puts("[DISK] copland not ready\n");
		m4k_exit(1);
	}
	ga_enable_resize(&app, DK_W, DK_H, DK_MAX_W, DK_MAX_H);
	ga_flip(&app);
	ser_puts("[DISK] surface ready\n");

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
				handle_press((int)mx, (int)my);
				dirty = 1;
			} else if ((mbtn & 1u) && drag_blk >= 0) {
				int cur = hit_grid_cell((int)mx, (int)my);
				if (cur != drag_cur) {
					drag_cur = cur;
					dirty = 1;
				}
			} else if (!(mbtn & 1u) && (prev_btn & 1u) && drag_blk >= 0) {
				if (drag_cur >= 0 && drag_cur != drag_blk)
					relocate_block(drag_blk, drag_cur);
				drag_blk = -1;
				drag_cur = -1;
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
			if (pend == 2) { handle_press(cx, ch); dirty = 1; pend = 0; continue; }
			if (ch == 0xF1 || ch == 0xF2) { pend = 1; continue; }
			if (ch == 'q' || ch == 27) {
				ser_puts("[DISK] exit\n");
				m4k_exit(0);
			}
			if (ch == 'r') { poll_disk(); dirty = 1; }
			if (ch >= '1' && ch <= '4') {
				int idx = ch - '1';
				if (idx < n_drives) { sel_drive = idx; dirty = 1; }
			}
			if (ch == 'm' && sel_blk >= 0) {
				for (int i = DK_GRID_CELLS - 1; i >= 0; i--) {
					if (blocks[sel_drive][i] == DK_BLK_FREE) {
						relocate_block(sel_blk, i);
						dirty = 1;
						break;
					}
				}
			}
		}
		if (dirty) {
			render();
			ga_flip(&app);
		}
		m4k_sleep(35);
	}
	m4k_exit(0);
}
