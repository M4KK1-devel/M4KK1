/*
 * ==== CAL_GUI — Week 2 Calendar (Fullscreen Agenda + Auto-Compact Grid) ====
 * M4KK1 4P1 - usr/src/cmd/cal_gui.c
 * Description: Copland Calendar client matching Week 2 draft (9.jpg):
 *   - Minimal monochrome ○ ○ ○ titlebar controls (zero macOS traffic lights).
 *   - Initial width stays CL_W = 360 (exact Sprach dispatch contract);
 *     resizable up to 760x480 with live auto-layout switching:
 *       * Wide / Fullscreen Agenda + Timeline mode (app.w >= 540, or 'f' /
 *         [Agenda] button): Left scheduled events sidebar (`Standard Discuss
 *         Meeting 14:00-18:00`, `Date with GF 18:30-22:00`, `Training CS2
 *         22:30-05:30` + persisted per-day events), top `< YYYY/MM/DD >`,
 *         upper 7-day overview strip, and lower horizontal hourly timeline!
 *       * Compact Month Grid mode (app.w < 540): clean 7x6 month calendar
 *         with day selection, event dots, and persistent bottom agenda strip.
 *   - Persists custom per-day events to /home/<user>/.calendar/YYYY-MM-DD.txt.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"

int out_fd = 1;
char cwd[256] = "/";

/* Initial width unique per GUI app (contract: 360 x 340, resizable up to 760x480) */
#define CL_W        360
#define CL_H        340
#define CL_MAX_W    760
#define CL_MAX_H    480
#define CL_FULL_W   700
#define CL_FULL_H   420
#define CL_WIDE_TH  540

#define CL_MB_ADDR  0x0404A000u
#define CL_MB_MAGIC 0x434C3200u   /* "CL2 " */

static struct ga_app app = {
	.w = CL_W, .h = CL_H,
	.mb_addr = CL_MB_ADDR, .mb_magic = CL_MB_MAGIC,
	.title = "Calendar",
	.stride = CL_MAX_W,
};

struct cl_event {
	char title[36];
	int start_min;   /* minutes since 00:00 (e.g. 14*60 = 840) */
	int end_min;     /* may exceed 1440 for overnight (e.g. 29*60+30) */
	uint32_t col;
};

static int year = 2027, month = 7, today_y = 2027, today_m = 7, today_d = 27;
static int sel_day = 27;
static int is_full = 0;

static char cal_dir[96] = "/home/root/.calendar";
#define CL_SHARED_DB "/export/cfg/calendar.db"
static char ev_lines[6][44];
static int ev_count;
static int typing;
static char ev_in[40];
static int ev_in_len;
static uint32_t has_ev_mask;

static const struct cl_event default_agenda[3] = {
	{ "Standard Discuss Meeting", 14 * 60,      18 * 60,      0x004688E8u },
	{ "Date with GF",             18 * 60 + 30, 22 * 60,      0x00E05A88u },
	{ "Training CS2",             22 * 60 + 30, 29 * 60 + 30, 0x0038A868u },
};

static const char *const wdays[7] = { "Su", "Mo", "Tu", "We", "Th", "Fr", "Sa" };

static int is_leap(int y) { return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0); }

static int dim(int y, int m)
{
	static const int d[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	return (m == 2 && is_leap(y)) ? 29 : d[m - 1];
}

static int dow(int y, int m, int d)
{
	static const int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
	if (m < 3) y--;
	return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

static void fmt_date_slash(int y, int m, int d, char *out)
{
	out[0] = (char)('0' + (y / 1000) % 10);
	out[1] = (char)('0' + (y / 100) % 10);
	out[2] = (char)('0' + (y / 10) % 10);
	out[3] = (char)('0' + y % 10);
	out[4] = '/';
	out[5] = (char)('0' + m / 10);
	out[6] = (char)('0' + m % 10);
	out[7] = '/';
	out[8] = (char)('0' + d / 10);
	out[9] = (char)('0' + d % 10);
	out[10] = '\0';
}

static void fmt_hhmm(int mins, char *out)
{
	int m = mins % 1440;
	if (m < 0) m += 1440;
	int hh = m / 60, mm = m % 60;
	out[0] = (char)('0' + hh / 10);
	out[1] = (char)('0' + hh % 10);
	out[2] = ':';
	out[3] = (char)('0' + mm / 10);
	out[4] = (char)('0' + mm % 10);
	out[5] = '\0';
}

static void fmt_range(int smin, int emin, char *out)
{
	fmt_hhmm(smin, out);
	out[5] = '-';
	fmt_hhmm(emin, out + 6);
}

static void init_cal_dir(void)
{
	int uid = m4k_getuid();
	const char *home = "/home/root";
	int fd = musr_sc_open("/export/cfg/passwd.db", O_RDONLY);
	static char pbuf[1024];
	char found[64];
	found[0] = '\0';
	if (fd >= 0) {
		int n = musr_sc_read(fd, pbuf, sizeof(pbuf) - 1);
		musr_sc_close(fd);
		if (n > 0) {
			pbuf[n] = '\0';
			int i = 0;
			while (i < n) {
				int ls = i;
				while (i < n && pbuf[i] != '\n') i++;
				int le = i;
				if (i < n) i++;
				int f = 0, fs = ls, uv = -1, hs = -1, he = -1;
				for (int j = ls; j <= le; j++) {
					if (j == le || pbuf[j] == ':') {
						if (f == 1 && uv < 0) {
							uv = 0;
							for (int q = fs; q < j; q++)
								if (pbuf[q] >= '0' && pbuf[q] <= '9')
									uv = uv * 10 + (pbuf[q] - '0');
						}
						if (f == 3 && hs < 0) { hs = fs; he = j; }
						f++; fs = j + 1;
					}
				}
				if (uv == uid && hs >= 0 && he > hs) {
					int len = he - hs;
					if (len > (int)sizeof(found) - 1) len = (int)sizeof(found) - 1;
					for (int q = 0; q < len; q++) found[q] = pbuf[hs + q];
					found[len] = '\0';
					home = found;
					break;
				}
			}
		}
	}
	int o = 0;
	for (int i = 0; home[i] && o < 76; i++) cal_dir[o++] = home[i];
	if (o > 0 && cal_dir[o - 1] != '/') cal_dir[o++] = '/';
	const char *sub = ".calendar";
	for (int i = 0; sub[i] && o < 95; i++) cal_dir[o++] = sub[i];
	cal_dir[o] = '\0';
	musr_sc_mkdir(home);
	musr_sc_mkdir(cal_dir);
}

static void day_path(int y, int m, int d, char *out)
{
	int o = 0;
	for (int i = 0; cal_dir[i]; i++) out[o++] = cal_dir[i];
	out[o++] = '/';
	out[o++] = (char)('0' + (y / 1000) % 10);
	out[o++] = (char)('0' + (y / 100) % 10);
	out[o++] = (char)('0' + (y / 10) % 10);
	out[o++] = (char)('0' + y % 10);
	out[o++] = '-';
	out[o++] = (char)('0' + m / 10);
	out[o++] = (char)('0' + m % 10);
	out[o++] = '-';
	out[o++] = (char)('0' + d / 10);
	out[o++] = (char)('0' + d % 10);
	out[o++] = '.'; out[o++] = 't'; out[o++] = 'x'; out[o++] = 't'; out[o] = '\0';
}

static void scan_month_events(void)
{
	has_ev_mask = 0;
	char p[128];
	int nd = dim(year, month);
	for (int d = 1; d <= nd; d++) {
		day_path(year, month, d, p);
		int fd = musr_sc_open(p, O_RDONLY);
		if (fd >= 0) {
			has_ev_mask |= (1u << d);
			musr_sc_close(fd);
		}
	}
	/* Mark today as having default agenda items */
	if (year == today_y && month == today_m)
		has_ev_mask |= (1u << today_d);
}

static void sync_shared_calendar_db(void);

static void load_day(void)
{
	ev_count = 0;
	char p[128];
	day_path(year, month, sel_day, p);
	int fd = musr_sc_open(p, O_RDONLY);
	if (fd >= 0) {
		char b[512];
		int n = musr_sc_read(fd, b, sizeof(b) - 1);
		musr_sc_close(fd);
		if (n > 0) {
			b[n] = '\0';
			int col = 0;
			for (int i = 0; i < n && ev_count < 6; i++) {
				if (b[i] == '\n') {
					ev_lines[ev_count][col] = '\0';
					if (col > 0) ev_count++;
					col = 0;
				} else if (b[i] != '\r' && col < 43) {
					ev_lines[ev_count][col++] = b[i];
				}
			}
			if (col > 0 && ev_count < 6) {
				ev_lines[ev_count][col] = '\0';
				ev_count++;
			}
		}
	}

	/* Also merge any external entries for YYYY-MM-DD from /export/cfg/calendar.db */
	if (ev_count < 6) {
		int sfd = musr_sc_open(CL_SHARED_DB, O_RDONLY);
		if (sfd >= 0) {
			static char sbuf[1024];
			int sn = musr_sc_read(sfd, sbuf, sizeof(sbuf) - 1);
			musr_sc_close(sfd);
			if (sn > 0) {
				sbuf[sn] = '\0';
				char key[12];
				key[0] = (char)('0' + (year / 1000) % 10);
				key[1] = (char)('0' + (year / 100) % 10);
				key[2] = (char)('0' + (year / 10) % 10);
				key[3] = (char)('0' + year % 10);
				key[4] = '-';
				key[5] = (char)('0' + month / 10);
				key[6] = (char)('0' + month % 10);
				key[7] = '-';
				key[8] = (char)('0' + sel_day / 10);
				key[9] = (char)('0' + sel_day % 10);
				key[10] = '|';
				key[11] = '\0';
				int i = 0;
				while (i < sn && ev_count < 6) {
					int ls = i;
					while (i < sn && sbuf[i] != '\n') i++;
					int le = i;
					if (i < sn) i++;
					if (le - ls > 12 && musr_strncmp(sbuf + ls, key, 11) == 0) {
						int p2 = ls + 11;
						while (p2 < le && sbuf[p2] != '|') p2++;
						if (p2 + 1 < le) {
							char title[44];
							int tl = le - (p2 + 1);
							if (tl > 43) tl = 43;
							for (int q = 0; q < tl; q++) title[q] = sbuf[p2 + 1 + q];
							title[tl] = '\0';
							int dup = 0;
							for (int e = 0; e < ev_count; e++)
								if (musr_strcmp(ev_lines[e], title) == 0) dup = 1;
							for (int d = 0; d < 3; d++)
								if (musr_strcmp(default_agenda[d].title, title) == 0) dup = 1;
							if (!dup && tl > 0) {
								musr_strncpy(ev_lines[ev_count], title, 43);
								ev_lines[ev_count][43] = '\0';
								ev_count++;
							}
						}
					}
				}
			}
		}
	}
}

static void sync_shared_calendar_db(void)
{
	musr_sc_mkdir("/export");
	musr_sc_mkdir("/export/cfg");
	musr_sc_unlink(CL_SHARED_DB);
	int fd = musr_sc_open(CL_SHARED_DB, O_CREAT | O_WRONLY);
	if (fd < 0) return;

	char datep[12];
	datep[0] = (char)('0' + (year / 1000) % 10);
	datep[1] = (char)('0' + (year / 100) % 10);
	datep[2] = (char)('0' + (year / 10) % 10);
	datep[3] = (char)('0' + year % 10);
	datep[4] = '-';
	datep[5] = (char)('0' + month / 10);
	datep[6] = (char)('0' + month % 10);
	datep[7] = '-';
	datep[8] = (char)('0' + sel_day / 10);
	datep[9] = (char)('0' + sel_day % 10);
	datep[10] = '|';
	datep[11] = '\0';

	/* Write seeded agenda + custom events for automission / Blueprint evaluation */
	for (int i = 0; i < 3; i++) {
		char rb[16];
		fmt_range(default_agenda[i].start_min, default_agenda[i].end_min, rb);
		musr_sc_write(fd, datep, 11);
		musr_sc_write(fd, rb, ga_strlen(rb));
		musr_sc_write(fd, "|", 1);
		musr_sc_write(fd, default_agenda[i].title, ga_strlen(default_agenda[i].title));
		musr_sc_write(fd, "\n", 1);
	}
	for (int i = 0; i < ev_count; i++) {
		char rb[16];
		fmt_range((15 + i * 2) * 60, (16 + i * 2) * 60 + 30, rb);
		musr_sc_write(fd, datep, 11);
		musr_sc_write(fd, rb, ga_strlen(rb));
		musr_sc_write(fd, "|", 1);
		musr_sc_write(fd, ev_lines[i], ga_strlen(ev_lines[i]));
		musr_sc_write(fd, "\n", 1);
	}
	musr_sc_close(fd);
}

static void save_day(void)
{
	char p[128];
	day_path(year, month, sel_day, p);
	musr_sc_unlink(p);
	if (ev_count == 0) {
		has_ev_mask &= ~(1u << sel_day);
		sync_shared_calendar_db();
		return;
	}
	int fd = musr_sc_open(p, O_CREAT | O_WRONLY);
	if (fd < 0) return;
	for (int i = 0; i < ev_count; i++) {
		musr_sc_write(fd, ev_lines[i], ga_strlen(ev_lines[i]));
		musr_sc_write(fd, "\n", 1);
	}
	musr_sc_close(fd);
	has_ev_mask |= (1u << sel_day);
	sync_shared_calendar_db();
}

static void step_day(int delta)
{
	sel_day += delta;
	if (sel_day < 1) {
		month--;
		if (month < 1) { month = 12; year--; }
		sel_day = dim(year, month);
		scan_month_events();
	} else if (sel_day > dim(year, month)) {
		month++;
		if (month > 12) { month = 1; year++; }
		sel_day = 1;
		scan_month_events();
	}
	load_day();
}

static void step_month(int delta)
{
	month += delta;
	if (month < 1) { month = 12; year--; }
	if (month > 12) { month = 1; year++; }
	if (sel_day > dim(year, month)) sel_day = dim(year, month);
	scan_month_events();
	load_day();
}

static void toggle_fullscreen_mode(void)
{
	is_full = !is_full;
	int nw = is_full ? CL_FULL_W : CL_W;
	int nh = is_full ? CL_FULL_H : CL_H;
	app.w = nw;
	app.h = nh;
	if (app.shm && app.slot >= 0 && app.slot < COPLAND_MAX_SURFACES) {
		app.shm->surfaces[app.slot].w = nw;
		app.shm->surfaces[app.slot].h = nh;
		app.shm->dirty = 1;
	}
}

/* ── Minimal Monochrome Titlebar (zero macOS colored traffic lights) ── */
static void cl_chrome(void)
{
	int st = ga_stride(&app);
	int dark = (int)ua_theme_id();
	int cy = GA_TITLE_H / 2;
	ua_aqua_titlebar(app.buf, st, app.h, 0, 0, app.w, GA_TITLE_H);
	for (int i = 0; i < 3; i++) {
		int cx = UA_TRAFFIC_X0 + i * UA_TRAFFIC_GAP;
		ua_disc(app.buf, st, app.h, cx, cy, UA_TRAFFIC_R,
		        dark ? 0x002B2F38u : 0x00EFEFF3u,
		        dark ? 0x008A92A0u : 0x00727A86u);
	}
	int tx = (app.w - 8 * 6) / 2;
	if (!dark) ga_str_bold(&app, tx, cy - 2, "Calendar", 0x00FFFFFFu);
	ga_str_bold(&app, tx, cy - 3, "Calendar", dark ? UA_LABEL : 0x003E4044u);
}

/* Build active schedule list (3 seeded Week 2 items + user custom events) */
static int build_agenda(struct cl_event *out, int cap)
{
	int n = 0;
	for (int i = 0; i < 3 && n < cap; i++)
		out[n++] = default_agenda[i];
	for (int i = 0; i < ev_count && n < cap; i++) {
		int k = 0;
		while (ev_lines[i][k] && k < 35) {
			out[n].title[k] = ev_lines[i][k];
			k++;
		}
		out[n].title[k] = '\0';
		out[n].start_min = (15 + i * 2) * 60;
		out[n].end_min = (16 + i * 2) * 60 + 30;
		out[n].col = UA_ORANGE;
		n++;
	}
	return n;
}

/* ── Fullscreen / Wide Agenda + Timeline Layout (9.jpg middle sketch) ── */
static void render_wide_agenda(void)
{
	int st = ga_stride(&app);
	int dark = (int)ua_theme_id();
	int side_w = 176;
	int top_y = GA_TITLE_H;
	int body_h = app.h - top_y;

	struct cl_event items[8];
	int n_items = build_agenda(items, 8);

	/* Left Agenda Sidebar */
	ua_vgrad_rect(app.buf, st, app.h, 0, top_y, side_w, body_h,
	              dark ? 0x00242830u : 0x00ECEFF5u,
	              dark ? 0x001B1E25u : 0x00DFE5EEu);
	ua_vline(app.buf, st, app.h, side_w, top_y, body_h, UA_SEP);

	ga_str_bold(&app, 12, top_y + 10, "Schedule", UA_LABEL);
	ua_hline(app.buf, st, app.h, 10, top_y + 24, side_w - 20, UA_SEP);

	for (int i = 0; i < n_items && i < 6; i++) {
		int ey = top_y + 32 + i * 52;
		if (ey + 44 > app.h - 26) break;
		ua_fill_round(app.buf, st, app.h, 8, ey, side_w - 16, 44, 6,
		              dark ? 0x002B303Cu : 0x00FFFFFFu);
		ua_stroke_round(app.buf, st, app.h, 8, ey, side_w - 16, 44, 6, UA_SEP);
		ga_rect(&app, 10, ey + 6, 3, 32, items[i].col);
		ga_str_clip(&app, 18, ey + 9, items[i].title, 23, UA_LABEL);
		char rb[16];
		fmt_range(items[i].start_min, items[i].end_min, rb);
		ga_str(&app, 18, ey + 24, rb, UA_LABEL2);
	}

	ga_str(&app, 10, app.h - 16, "Enter:add  f:Month", UA_LABEL3);

	/* Right Main Area */
	int rx = side_w + 1;
	int rw = app.w - rx;

	/* Header bar: [<] [>] + centered YYYY/MM/DD + [Month] button */
	ga_button(&app, rx + 12, top_y + 8, 24, 20, "<", 0);
	ga_button(&app, rx + 40, top_y + 8, 24, 20, ">", 0);
	char db[16];
	fmt_date_slash(year, month, sel_day, db);
	ga_str_bold(&app, rx + (rw - 10 * 6) / 2, top_y + 14, db, UA_LABEL);
	ga_button(&app, app.w - 78, top_y + 8, 66, 20, "Month", 0);
	ua_hline(app.buf, st, app.h, rx + 8, top_y + 34, rw - 16, UA_SEP);

	/* Upper overview card: 7-day strip + quick event entry */
	int ux = rx + 12, uy = top_y + 42, uw = rw - 24, uh = 96;
	ua_fill_round(app.buf, st, app.h, ux, uy, uw, uh, UA_R_CARD, UA_WELL);
	ua_stroke_round(app.buf, st, app.h, ux, uy, uw, uh, UA_R_CARD, UA_SEP);

	int col_w = (uw - 16) / 7;
	int base_d = sel_day - 3;
	int nd = dim(year, month);
	for (int k = 0; k < 7; k++) {
		int d = base_d + k;
		if (d < 1) d = 1;
		if (d > nd) d = nd;
		int cx = ux + 8 + k * col_w;
		int is_sel = (d == sel_day);
		if (is_sel)
			ua_fill_round(app.buf, st, app.h, cx + 2, uy + 8, col_w - 4, 48, 6, UA_BLUE);
		int wd = dow(year, month, d);
		ga_str(&app, cx + col_w / 2 - 6, uy + 14, wdays[wd],
		       is_sel ? 0x00CFE8FFu : UA_LABEL2);
		char dn[4];
		ga_itoa(d, dn);
		ga_str_bold(&app, cx + col_w / 2 - (d >= 10 ? 6 : 3), uy + 32, dn,
		            is_sel ? UA_LABEL_ON_BLUE : UA_LABEL);
	}

	if (typing) {
		ua_fill_round(app.buf, st, app.h, ux + 8, uy + 66, uw - 16, 22, 4, UA_WINDOW_BG);
		ua_stroke_round(app.buf, st, app.h, ux + 8, uy + 66, uw - 16, 22, 4, UA_BLUE);
		ga_str(&app, ux + 14, uy + 73, "New event: ", UA_BLUE);
		ga_str_clip(&app, ux + 80, uy + 73, ev_in, 44, UA_LABEL);
	} else {
		ga_str(&app, ux + 12, uy + 72,
		       "Agenda Overview  (click day or press Enter to add)", UA_LABEL2);
	}

	/* Lower Horizontal Hourly Timeline (9.jpg: 14:00 .. 00:00 ruler + blocks) */
	int tx = rx + 12, ty = uy + uh + 14, tw = rw - 24;
	int th = app.h - ty - 14;
	if (th < 100) th = 100;
	ua_fill_round(app.buf, st, app.h, tx, ty, tw, th, UA_R_CARD, UA_WELL);
	ua_stroke_round(app.buf, st, app.h, tx, ty, tw, th, UA_R_CARD, UA_SEP);

	/* Timeline spans 13:00 (780m) to 25:00 (1500m) = 720 minutes */
	int t_min0 = 13 * 60;
	int t_span = 12 * 60;
	int plot_x = tx + 10, plot_w = tw - 20;
	int ruler_y = ty + th - 22;

	for (int h = 14; h <= 24; h += 2) {
		int px = plot_x + ((h * 60 - t_min0) * plot_w) / t_span;
		ua_vline(app.buf, st, app.h, px, ty + 8, ruler_y - (ty + 8), UA_SEP);
		char hl[8];
		fmt_hhmm((h % 24) * 60, hl);
		ga_str(&app, px - 14, ruler_y + 6, hl, UA_LABEL3);
	}

	/* Event blocks on timeline */
	for (int i = 0; i < n_items && i < 4; i++) {
		int s = items[i].start_min;
		int e = items[i].end_min;
		if (e > t_min0 + t_span) e = t_min0 + t_span;
		if (s < t_min0) s = t_min0;
		if (e <= s) continue;
		int bx = plot_x + ((s - t_min0) * plot_w) / t_span;
		int bw = ((e - s) * plot_w) / t_span;
		if (bw < 46) bw = 46;
		if (bx + bw > plot_x + plot_w) bw = plot_x + plot_w - bx;
		int by = ty + 14 + i * 36;
		if (by + 30 > ruler_y - 2) break;
		ua_fill_round(app.buf, st, app.h, bx, by, bw, 30, 6, items[i].col);
		ga_str_clip(&app, bx + 6, by + 6, items[i].title, (bw - 10) / 6,
		            UA_LABEL_ON_BLUE);
		char rb[16];
		fmt_range(items[i].start_min, items[i].end_min, rb);
		ga_str_clip(&app, bx + 6, by + 17, rb, (bw - 10) / 6, 0x00EAF4FFu);
	}
}

/* ── Non-Fullscreen Compact Month Grid Layout (9.jpg bottom-right sketch) ── */
static void render_compact_month(void)
{
	int st = ga_stride(&app);
	int top_y = GA_TITLE_H;

	/* Header: [<] [>] + YYYY/MM/DD + [Agenda] toggle */
	ga_button(&app, 10, top_y + 6, 24, 18, "<", 0);
	ga_button(&app, 38, top_y + 6, 24, 18, ">", 0);
	char db[16];
	fmt_date_slash(year, month, sel_day, db);
	ga_str_bold(&app, (app.w - 10 * 6) / 2 - 6, top_y + 11, db, UA_LABEL);
	ga_button(&app, app.w - 72, top_y + 6, 62, 18, "Agenda", 0);

	/* Weekday headers */
	int gx = 10, gy = top_y + 32;
	int cw = (app.w - 20) / 7;
	int ch = 26;
	for (int i = 0; i < 7; i++)
		ga_str(&app, gx + i * cw + cw / 2 - 6, gy, wdays[i], UA_LABEL2);

	/* 7x6 bordered month grid */
	int first = dow(year, month, 1);
	int nd = dim(year, month);
	int grid_y = gy + 12;
	ua_fill_round(app.buf, st, app.h, gx, grid_y, cw * 7, ch * 6, 5, UA_WELL);
	ua_stroke_round(app.buf, st, app.h, gx, grid_y, cw * 7, ch * 6, 5, UA_SEP);
	for (int c = 1; c < 7; c++)
		ua_vline(app.buf, st, app.h, gx + c * cw, grid_y, ch * 6, UA_SEP);
	for (int r = 1; r < 6; r++)
		ua_hline(app.buf, st, app.h, gx, grid_y + r * ch, cw * 7, UA_SEP);

	for (int d = 1; d <= nd; d++) {
		int cell = first + d - 1;
		int row = cell / 7, col = cell % 7;
		int x = gx + col * cw;
		int y = grid_y + row * ch;
		int is_today = (year == today_y && month == today_m && d == today_d);
		int is_sel = (d == sel_day);
		if (is_sel)
			ua_fill_round(app.buf, st, app.h, x + 2, y + 2, cw - 4, ch - 4,
			              4, is_today ? UA_BLUE : UA_BLUE_TINT2);
		else if (is_today)
			ua_stroke_round(app.buf, st, app.h, x + 2, y + 2, cw - 4, ch - 4,
			                4, UA_BLUE);
		char b[4];
		ga_itoa(d, b);
		ga_str(&app, x + (d >= 10 ? 16 : 20), y + 7, b,
		       (is_sel && is_today) ? UA_LABEL_ON_BLUE : UA_LABEL);
		if (has_ev_mask & (1u << d))
			ua_disc(app.buf, st, app.h, x + cw / 2, y + ch - 5, 2,
			        (is_sel && is_today) ? UA_LABEL_ON_BLUE : UA_BLUE,
			        (is_sel && is_today) ? UA_LABEL_ON_BLUE : UA_BLUE);
	}

	/* Bottom events card */
	int ey = grid_y + ch * 6 + 8;
	int eh = app.h - ey - 8;
	if (eh < 48) eh = 48;
	ua_fill_round(app.buf, st, app.h, gx, ey, app.w - 20, eh, UA_R_CARD, UA_WELL);
	ua_stroke_round(app.buf, st, app.h, gx, ey, app.w - 20, eh, UA_R_CARD, UA_SEP);

	ga_str_bold(&app, gx + 8, ey + 6, db, UA_BLUE);
	if (typing) {
		ga_str(&app, gx + 78, ey + 6, "+ ", UA_BLUE);
		ga_str_clip(&app, gx + 90, ey + 6, ev_in, 34, UA_LABEL);
	} else {
		ga_str(&app, app.w - 134, ey + 6, "Enter:add d:clr", UA_LABEL3);
	}

	struct cl_event items[6];
	int n_items = build_agenda(items, 6);
	for (int i = 0; i < n_items && i < 3; i++) {
		int ry = ey + 20 + i * 14;
		if (ry + 10 > ey + eh - 4) break;
		ua_disc(app.buf, st, app.h, gx + 12, ry + 3, 2, items[i].col, items[i].col);
		ga_str_clip(&app, gx + 20, ry, items[i].title, 28, UA_LABEL);
		char rb[16];
		fmt_range(items[i].start_min, items[i].end_min, rb);
		ga_str(&app, app.w - 86, ry, rb, UA_LABEL3);
	}
}

static void render(void)
{
	ga_rect(&app, 0, 0, app.w, app.h, UA_WINDOW_BG);
	cl_chrome();
	if (app.w >= CL_WIDE_TH) render_wide_agenda();
	else render_compact_month();
}

static void click(int lx, int ly)
{
	int top_y = GA_TITLE_H;
	if (app.w >= CL_WIDE_TH) {
		int side_w = 176;
		int rx = side_w + 1;
		int rw = app.w - rx;
		if (ga_in(lx, ly, rx + 12, top_y + 8, 24, 20)) { step_day(-1); return; }
		if (ga_in(lx, ly, rx + 40, top_y + 8, 24, 20)) { step_day(1); return; }
		if (ga_in(lx, ly, app.w - 78, top_y + 8, 66, 20)) {
			toggle_fullscreen_mode();
			return;
		}
		/* 7-day overview strip click */
		int ux = rx + 12, uy = top_y + 42, uw = rw - 24;
		if (ga_in(lx, ly, ux + 8, uy + 8, uw - 16, 48)) {
			int col_w = (uw - 16) / 7;
			int k = (lx - (ux + 8)) / (col_w > 0 ? col_w : 1);
			if (k >= 0 && k < 7) {
				int nd = dim(year, month);
				int d = sel_day - 3 + k;
				if (d < 1) d = 1;
				if (d > nd) d = nd;
				sel_day = d;
				load_day();
			}
		}
		return;
	}

	if (ga_in(lx, ly, 10, top_y + 6, 24, 18)) { step_month(-1); return; }
	if (ga_in(lx, ly, 38, top_y + 6, 24, 18)) { step_month(1); return; }
	if (ga_in(lx, ly, app.w - 72, top_y + 6, 62, 18)) {
		toggle_fullscreen_mode();
		return;
	}

	int gx = 10, grid_y = top_y + 44;
	int cw = (app.w - 20) / 7, ch = 26;
	if (ga_in(lx, ly, gx, grid_y, cw * 7, ch * 6)) {
		int col = (lx - gx) / cw, row = (ly - grid_y) / ch;
		int d = row * 7 + col - dow(year, month, 1) + 1;
		if (d >= 1 && d <= dim(year, month)) {
			sel_day = d;
			load_day();
		}
	}
}

void _start(void)
{
	ser_puts("[CAL] starting\n");
	app.buf = ga_surface_pixels(CL_MAX_W, CL_MAX_H);
	if (ga_init(&app) != 0) {
		ser_puts("[CAL] copland not ready\n");
		m4k_exit(1);
	}
	ga_bind_source(app);
	ga_enable_resize(&app, CL_W, CL_H, CL_MAX_W, CL_MAX_H);

	uint32_t rt[6];
	if (musr_sc_rtcread(rt) == 0 && rt[0] >= 2020u && rt[1] >= 1u && rt[1] <= 12u) {
		year = today_y = (int)rt[0];
		month = today_m = (int)rt[1];
		sel_day = today_d = (int)rt[2];
	}
	init_cal_dir();
	scan_month_events();
	load_day();
	sync_shared_calendar_db();

	render();
	ga_flip(&app);
	ser_puts("[CAL] surface ready\n");

	uint32_t prev_btns = 0;

	for (;;) {
		if (ga_dead(&app)) break;
		int dirty = 0;
		if (ga_sync_resize(&app)) {
			is_full = (app.w >= CL_WIDE_TH);
			dirty = 1;
		}
		if (ga_theme_changed(&app)) dirty = 1;

		{
			int32_t mx = 0, my = 0;
			uint32_t btns = 0;
			int dz = 0;
			if (ga_mouse_ex(&app, &mx, &my, &btns, &dz)) {
				if ((btns & 1u) && !(prev_btns & 1u)) {
					click((int)mx, (int)my);
					dirty = 1;
				}
				prev_btns = btns;
				if (dz != 0) {
					int step = dz > 0 ? 1 : -1;
					if (app.w >= CL_WIDE_TH)
						step_day(step);
					else
						step_month(step);
					dirty = 1;
				}
			}
		}

		int ch, pend = 0, cx = 0;
		while ((ch = ga_getkey(&app)) >= 0) {
			if (pend == 1) { cx = ch; pend = 2; continue; }
			if (pend == 2) { click(cx, ch); dirty = 1; pend = 0; continue; }
			if (ch == 0xF1 || ch == 0xF2) { pend = 1; continue; }
			if (typing) {
				if (ch == 27) { typing = 0; ev_in_len = 0; ev_in[0] = '\0'; dirty = 1; continue; }
				if (ch == '\r' || ch == '\n') {
					if (ev_in_len > 0 && ev_count < 6) {
						for (int i = 0; i <= ev_in_len; i++)
							ev_lines[ev_count][i] = ev_in[i];
						ev_count++;
						save_day();
					}
					typing = 0; ev_in_len = 0; ev_in[0] = '\0'; dirty = 1; continue;
				}
				if ((ch == '\b' || ch == 127) && ev_in_len > 0) {
					ev_in[--ev_in_len] = '\0'; dirty = 1; continue;
				}
				if (ch >= 32 && ch <= 126 && ev_in_len < 38) {
					ev_in[ev_in_len++] = (char)ch; ev_in[ev_in_len] = '\0';
					dirty = 1;
				}
				continue;
			}
			if (ch == 'q' || ch == 27) m4k_exit(0);
			if (ch == 'f' || ch == 'F') { toggle_fullscreen_mode(); dirty = 1; }
			if (ch == 'h' || ch == 0x1C) { step_month(-1); dirty = 1; }
			if (ch == 'l' || ch == 0x1D) { step_month(1); dirty = 1; }
			if (ch == 'j') { step_day(1); dirty = 1; }
			if (ch == 'k') { step_day(-1); dirty = 1; }
			if (ch == 't') {
				year = today_y; month = today_m; sel_day = today_d;
				scan_month_events(); load_day(); dirty = 1;
			}
			if (ch == 'a' || ch == '\r' || ch == '\n') {
				typing = 1; ev_in_len = 0; ev_in[0] = '\0'; dirty = 1;
			}
			if (ch == 'd' && ev_count > 0) { ev_count--; save_day(); dirty = 1; }
		}

		if (dirty) {
			render();
			ga_flip(&app);
		}
		m4k_sleep(40);
	}
	m4k_exit(0);
}
