/*
 * ==== PKGMGR GUI — 4-tier application store & package manager ====
 * M4KK1 4P1 - usr/src/cmd/pkgmgr_gui.c
 * Description: Tier II graphical Package Manager (2026-12 manuscript).
 *              4-Tier filter tabs (Tier I, Tier II, Tier III, Tier IV),
 *              scrollable catalog covering Core/Base, Extras, Office, Altr,
 *              Turing 4 channels, Languages/CCF, and M2Ovie.
 *              Install/Open/Remove buttons read/write /etc/pkgmgr.db and
 *              launch /bin/stacks or installed binaries via m4k_spawn_proc.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"

int out_fd = 1;
char cwd[256] = "/";

#define PK_W          520
#define PK_H          380
#define PK_MB_ADDR    0x04052000u
#define PK_MB_MAGIC   0x504B4731u   /* "PKG1" */

#define PK_DB_PATH    "/etc/pkgmgr.db"
#define PK_VIS_ROWS   10
#define PK_ROW_H      23

struct pk_pkg {
	const char *name;
	int tier;               /* 0=I, 1=II, 2=III, 3=IV */
	const char *cat;
	const char *ver;
	const char *fmt;
	const char *bin_path;   /* NULL if CLI/runtime-only */
	const char *desc;
	int builtin;
};

static const struct pk_pkg catalog[] = {
	/* Tier I — System Core & Base Suite */
	{ "files",          0, "Core",   "0.1.0", ".prog", "/bin/fm",         "Graphical Files manager", 1 },
	{ "preference",     0, "Core",   "0.1.0", ".prog", "/bin/pref",       "System Preferences & Storage", 1 },
	{ "terminal",       0, "Core",   "0.1.0", ".prog", "/bin/terminal",   "M4KK1 Terminal emulator", 1 },
	{ "disk",           0, "Base",   "0.1.0", ".prog", "/bin/disk",       "Disk Utility & YAFS partitions", 1 },
	{ "resources",      0, "Base",   "0.1.0", ".prog", "/bin/sysmon",     "System Resources monitor", 1 },
	{ "player",         0, "Base",   "0.1.0", ".prog", "/bin/mpl4yer",    "Turntable Audio Player", 1 },
	{ "calendar",       0, "Base",   "0.1.0", ".prog", "/bin/cal",        "Calendar & schedule", 1 },
	{ "clock",          0, "Base",   "0.1.0", ".prog", "/bin/clock",      "Clock & world time", 1 },
	{ "calculator",     0, "Base",   "0.1.0", ".prog", "/bin/calcg",      "Scientific & Programmer Calc", 1 },
	{ "stacks",         0, "Core",   "0.1.0", ".prog", "/bin/stacks",     "OS & App Installer (Stacks)", 1 },
	{ "mail",           0, "Core",   "0.1.0", ".prog", "/bin/mail",       "Local & SMTP Mail client", 1 },

	/* Tier II — Extended Suite */
	{ "pkgmgr",         1, "System", "0.1.0", ".prog", "/bin/pkgmgr_gui", "4-Tier Package Manager", 1 },
	{ "autonomous",     1, "Auto",   "0.1.0", ".prog", "/bin/autonomous", "Blueprint Automation Studio", 1 },
	{ "saves",          1, "Extras", "0.1.0", ".prog", "/bin/saves",      "Time-Machine Snapshots", 1 },
	{ "todo",           1, "System", "0.1.0", ".prog", "/bin/todog",      "Todo Checklist & Aggregator", 1 },
	{ "papers",         1, "Extras", "0.1.0", ".prog", "/bin/extras",     "Document & Man-page Reader", 1 },
	{ "albums",         1, "Extras", "0.1.0", ".prog", "/bin/extras",     "Photo & Screenshot Albums", 1 },
	{ "recorder",       1, "Extras", "0.1.0", ".prog", "/bin/extras",     "PCM Audio Recorder (SB16)", 1 },
	{ "fonts",          1, "Extras", "0.1.0", ".prog", "/bin/extras",     "System Glyph & Font Viewer", 1 },
	{ "cylinder",       1, "System", "0.1.0", ".prog", "/bin/extras",     "Container & .lf Inspector", 1 },

	/* Tier III — Official External Ecosystem */
	{ "write",          2, "Office", "0.1.0", ".prog",   "/bin/office",   "Word Processor (Write)", 0 },
	{ "demos",          2, "Office", "0.1.0", ".prog",   "/bin/office",   "Presentations (Demos)", 0 },
	{ "charts",         2, "Office", "0.1.0", ".prog",   "/bin/office",   "Spreadsheets (Charts)", 0 },
	{ "notes",          2, "Office", "0.1.0", ".prog",   "/bin/office",   "Quick Notes", 0 },
	{ "altr",           2, "Devel",  "0.1.0", ".prog",   "/bin/altr",     "Altr Code Editor", 1 },
	{ "turing",         2, "Web",    "1.0.0", ".prog",   "/bin/turing",   "Turing Browser (Stable)", 0 },
	{ "turing-ahead",   2, "Web",    "1.1.0", ".prog",   "/bin/turing",   "Turing Browser (Ahead)", 0 },
	{ "turing-nightly", 2, "Web",    "1.2.0", ".prog",   "/bin/turing",   "Turing Browser (Nightly)", 0 },
	{ "turing-lts",     2, "Web",    "1.0-L", ".prog",   "/bin/turing",   "Turing Browser (LTS)", 0 },
	{ "ccf",            2, "Lang",   "0.1.0", ".tar.xz", NULL,            "Compiler Collection Forked", 1 },
	{ "python",         2, "Lang",   "3.12",  ".tar.xz", NULL,            "Python Interpreter", 0 },
	{ "nodejs",         2, "Lang",   "20.0",  ".tar.xz", NULL,            "Node.js JavaScript Runtime", 0 },
	{ "openjdk",        2, "Lang",   "21.0",  ".tar.xz", NULL,            "OpenJDK Compiler & Runtime", 0 },
	{ "openjre",        2, "Lang",   "21.0",  ".tar.xz", NULL,            "OpenJRE Runtime", 0 },
	{ "go",             2, "Lang",   "1.22",  ".tar.xz", NULL,            "Go Language Toolchain", 0 },
	{ "rust",           2, "Lang",   "1.80",  ".tar.xz", NULL,            "Rust Compiler & Cargo", 0 },
	{ "zig",            2, "Lang",   "0.13",  ".tar.xz", NULL,            "Zig Systems Compiler", 0 },
	{ "swift",          2, "Lang",   "6.0",   ".tar.xz", NULL,            "Swift Toolchain", 0 },
};

#define PK_COUNT ((int)(sizeof(catalog) / sizeof(catalog[0])))

static struct ga_app app = {
	.w = PK_W, .h = PK_H,
	.mb_addr = PK_MB_ADDR, .mb_magic = PK_MB_MAGIC,
	.title = "PkgMgr - 4-Tier Store",
};

static int cur_tier;                 /* 0..3 */
static int sel_row;                  /* index within filtered tier list */
static int scroll_off;
static int installed_flags[PK_COUNT];
static int tier_idx[PK_COUNT];       /* catalog indices for current tier */
static int tier_count;
static char status_msg[64] = "Select a package to Install, Open, or Remove";

static const char *tier_tabs[4] = {
	"Tier I: Core", "Tier II: Extras", "Tier III: Eco", "Tier IV: Create"
};

/* ── helpers ── */

static void pk_copy(char *dst, const char *src, int cap)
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

static void pk_append(char *dst, const char *src, int cap)
{
	int i = ga_strlen(dst);
	int j = 0;
	while (src && src[j] && i < cap - 1)
		dst[i++] = src[j++];
	dst[i] = '\0';
}

static int pk_file_exists(const char *path)
{
	if (!path)
		return 0;
	int fd = musr_sc_open(path, O_RDONLY);
	if (fd < 0)
		return 0;
	musr_sc_close(fd);
	return 1;
}

static void pk_rebuild_tier(void)
{
	tier_count = 0;
	for (int i = 0; i < PK_COUNT; i++) {
		if (catalog[i].tier == cur_tier)
			tier_idx[tier_count++] = i;
	}
	if (sel_row >= tier_count)
		sel_row = tier_count > 0 ? tier_count - 1 : 0;
	if (scroll_off > tier_count - PK_VIS_ROWS)
		scroll_off = tier_count > PK_VIS_ROWS ? tier_count - PK_VIS_ROWS : 0;
}

static void pk_refresh_installed(void)
{
	static char db[2048];
	int db_len = 0;
	int fd = musr_sc_open(PK_DB_PATH, O_RDONLY);
	if (fd >= 0) {
		db_len = musr_sc_read(fd, db, (int)sizeof(db) - 1);
		musr_sc_close(fd);
		if (db_len < 0) db_len = 0;
	}
	db[db_len] = '\0';

	for (int i = 0; i < PK_COUNT; i++) {
		installed_flags[i] = catalog[i].builtin ? 1 : 0;
		if (catalog[i].bin_path && pk_file_exists(catalog[i].bin_path))
			installed_flags[i] = 1;
	}

	/* Parse /etc/pkgmgr.db lines: "<name> <src>\n" */
	int pos = 0;
	while (pos < db_len) {
		char name[32];
		int ni = 0;
		while (pos < db_len && db[pos] != ' ' && db[pos] != '\t' &&
		       db[pos] != '\n' && db[pos] != '\r') {
			if (ni < 31) name[ni++] = db[pos];
			pos++;
		}
		name[ni] = '\0';
		while (pos < db_len && db[pos] != '\n') pos++;
		if (pos < db_len) pos++;
		if (ni == 0) continue;
		for (int i = 0; i < PK_COUNT; i++) {
			if (musr_strcmp(catalog[i].name, name) == 0)
				installed_flags[i] = 1;
		}
	}
}

static void pk_write_db(void)
{
	int fd = musr_sc_open(PK_DB_PATH, O_CREAT | O_WRONLY | O_TRUNC);
	if (fd < 0) {
		pk_copy(status_msg, "Error: cannot write /etc/pkgmgr.db",
			(int)sizeof(status_msg));
		return;
	}
	for (int i = 0; i < PK_COUNT; i++) {
		if (!installed_flags[i])
			continue;
		char line[80];
		line[0] = '\0';
		pk_append(line, catalog[i].name, (int)sizeof(line));
		pk_append(line, " ", (int)sizeof(line));
		pk_append(line, catalog[i].bin_path ? catalog[i].bin_path : "installed",
			  (int)sizeof(line));
		pk_append(line, "\n", (int)sizeof(line));
		musr_sc_write(fd, line, ga_strlen(line));
	}
	musr_sc_close(fd);
	ser_puts("[PKGMGR_GUI] updated /etc/pkgmgr.db\n");
}

static void pk_action_install(void)
{
	if (tier_count <= 0 || sel_row < 0 || sel_row >= tier_count)
		return;
	int idx = tier_idx[sel_row];
	installed_flags[idx] = 1;
	pk_write_db();
	char msg[64];
	msg[0] = '\0';
	pk_append(msg, "Installed ", (int)sizeof(msg));
	pk_append(msg, catalog[idx].name, (int)sizeof(msg));
	pk_append(msg, " -> /etc/pkgmgr.db", (int)sizeof(msg));
	pk_copy(status_msg, msg, (int)sizeof(status_msg));
}

static void pk_action_remove(void)
{
	if (tier_count <= 0 || sel_row < 0 || sel_row >= tier_count)
		return;
	int idx = tier_idx[sel_row];
	if (catalog[idx].builtin) {
		pk_copy(status_msg, "Core built-in package cannot be removed",
			(int)sizeof(status_msg));
		return;
	}
	installed_flags[idx] = 0;
	pk_write_db();
	char msg[64];
	msg[0] = '\0';
	pk_append(msg, "Removed ", (int)sizeof(msg));
	pk_append(msg, catalog[idx].name, (int)sizeof(msg));
	pk_append(msg, " from /etc/pkgmgr.db", (int)sizeof(msg));
	pk_copy(status_msg, msg, (int)sizeof(status_msg));
}

static void pk_write_tab_handoff(const char *path, char digit)
{
	musr_sc_mkdir("/tmp");
	int fd = musr_sc_open(path, O_CREAT | O_WRONLY | O_TRUNC);
	if (fd >= 0) {
		musr_sc_write(fd, &digit, 1);
		musr_sc_close(fd);
	}
}

static void pk_action_open(void)
{
	if (tier_count <= 0 || sel_row < 0 || sel_row >= tier_count)
		return;
	int idx = tier_idx[sel_row];
	const char *path = catalog[idx].bin_path;
	if (!path) {
		pk_copy(status_msg, "CLI toolchain: run in Terminal",
			(int)sizeof(status_msg));
		return;
	}
	if (!pk_file_exists(path)) {
		pk_copy(status_msg, "Binary not present; opening /bin/stacks",
			(int)sizeof(status_msg));
		if (pk_file_exists("/bin/stacks"))
			m4k_spawn_proc("/bin/stacks");
		return;
	}
	/* Pass direct tab handoff when opening Extras or Office sub-apps */
	if (musr_strcmp(catalog[idx].name, "papers") == 0)
		pk_write_tab_handoff("/tmp/.m4_extras_tab", '0');
	else if (musr_strcmp(catalog[idx].name, "albums") == 0)
		pk_write_tab_handoff("/tmp/.m4_extras_tab", '1');
	else if (musr_strcmp(catalog[idx].name, "recorder") == 0)
		pk_write_tab_handoff("/tmp/.m4_extras_tab", '2');
	else if (musr_strcmp(catalog[idx].name, "fonts") == 0)
		pk_write_tab_handoff("/tmp/.m4_extras_tab", '3');
	else if (musr_strcmp(catalog[idx].name, "cylinder") == 0)
		pk_write_tab_handoff("/tmp/.m4_extras_tab", '4');
	else if (musr_strcmp(catalog[idx].name, "write") == 0)
		pk_write_tab_handoff("/tmp/.m4_office_tab", '0');
	else if (musr_strcmp(catalog[idx].name, "demos") == 0)
		pk_write_tab_handoff("/tmp/.m4_office_tab", '1');
	else if (musr_strcmp(catalog[idx].name, "charts") == 0)
		pk_write_tab_handoff("/tmp/.m4_office_tab", '2');
	else if (musr_strcmp(catalog[idx].name, "notes") == 0)
		pk_write_tab_handoff("/tmp/.m4_office_tab", '3');

	int pid = m4k_spawn_proc(path);
	char msg[64];
	msg[0] = '\0';
	if (pid >= 0) {
		pk_append(msg, "Launched ", (int)sizeof(msg));
		pk_append(msg, path, (int)sizeof(msg));
	} else {
		pk_append(msg, "Failed to spawn ", (int)sizeof(msg));
		pk_append(msg, path, (int)sizeof(msg));
	}
	pk_copy(status_msg, msg, (int)sizeof(status_msg));
}

/* ── render ── */

static void render(void)
{
	int st = ga_stride(&app);
	ga_rect(&app, 0, 0, app.w, app.h, UA_WINDOW_BG);
	ga_chrome(&app, "PkgMgr - 4-Tier Store");

	/* 4-Tier tab bar */
	int ty = GA_TITLE_H + 6;
	int tw = (app.w - 28) / 4;
	for (int i = 0; i < 4; i++) {
		int tx = 8 + i * (tw + 4);
		ga_button_state(&app, tx, ty, tw, 22, tier_tabs[i],
				i == cur_tier ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	}

	/* Table header */
	int hy = ty + 28;
	ga_rect(&app, 8, hy, app.w - 16, 18, UA_SIDEBAR);
	ua_hline(app.buf, st, app.h, 8, hy + 18, app.w - 16, UA_SEP);
	ga_str_bold(&app, 16, hy + 5, "PACKAGE", UA_LABEL2);
	ga_str_bold(&app, 128, hy + 5, "CAT", UA_LABEL2);
	ga_str_bold(&app, 178, hy + 5, "FMT", UA_LABEL2);
	ga_str_bold(&app, 232, hy + 5, "STATUS", UA_LABEL2);
	ga_str_bold(&app, 304, hy + 5, "DESCRIPTION", UA_LABEL2);

	/* Package rows */
	int ly = hy + 20;
	int lh = PK_VIS_ROWS * PK_ROW_H;
	ua_fill_round(app.buf, st, app.h, 8, ly, app.w - 16, lh, UA_R_CARD, UA_WELL);
	ua_stroke_round(app.buf, st, app.h, 8, ly, app.w - 16, lh, UA_R_CARD, UA_SEP);

	for (int r = 0; r < PK_VIS_ROWS; r++) {
		int ri = scroll_off + r;
		if (ri >= tier_count)
			break;
		int idx = tier_idx[ri];
		const struct pk_pkg *p = &catalog[idx];
		int ry = ly + r * PK_ROW_H;
		int selected = (ri == sel_row);

		if (selected) {
			ua_fill_round(app.buf, st, app.h, 10, ry + 1, app.w - 20,
				      PK_ROW_H - 2, 4, UA_BLUE);
		} else if (r & 1) {
			ga_rect(&app, 10, ry + 1, app.w - 20, PK_ROW_H - 2, UA_WINDOW_BG);
		}

		uint32_t fg = selected ? UA_LABEL_ON_BLUE : UA_LABEL;
		uint32_t fg2 = selected ? UA_LABEL_ON_BLUE : UA_LABEL2;
		uint32_t st_col = selected ? UA_LABEL_ON_BLUE
			: (installed_flags[idx] ? UA_GREEN : UA_ORANGE);

		ga_str_clip(&app, 16, ry + 7, p->name, 17, fg);
		ga_str_clip(&app, 128, ry + 7, p->cat, 7, fg2);
		ga_str_clip(&app, 178, ry + 7, p->fmt, 8, fg2);
		ga_str(&app, 232, ry + 7,
		       installed_flags[idx] ? "Installed" : "Available", st_col);
		ga_str_clip(&app, 304, ry + 7, p->desc, 33, fg2);
	}

	/* Action bar */
	int ay = ly + lh + 8;
	int cur_inst = (tier_count > 0 && sel_row < tier_count)
		? installed_flags[tier_idx[sel_row]] : 0;
	int cur_built = (tier_count > 0 && sel_row < tier_count)
		? catalog[tier_idx[sel_row]].builtin : 1;

	ga_button_state(&app, 8, ay, 74, 22, "Install",
			cur_inst ? GA_BTN_DISABLED : GA_BTN_PRESSED, 0);
	ga_button_state(&app, 88, ay, 70, 22, "Open",
			cur_inst ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);
	ga_button_state(&app, 164, ay, 72, 22, "Remove",
			(cur_inst && !cur_built) ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);
	ga_button_state(&app, 242, ay, 98, 22, "Open Stacks", GA_BTN_NORMAL, 0);

	ga_button_state(&app, app.w - 106, ay, 46, 22, "< Up",
			scroll_off > 0 ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);
	ga_button_state(&app, app.w - 54, ay, 46, 22, "Dn >",
			scroll_off + PK_VIS_ROWS < tier_count ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);

	/* Status footer */
	int fy = app.h - 22;
	ga_rect(&app, 0, fy, app.w, 22, UA_STATUS_BAR);
	ua_hline(app.buf, st, app.h, 0, fy, app.w, UA_SEP);
	ga_str_clip(&app, 10, fy + 7, status_msg, (app.w - 20) / 6, UA_LABEL2);
}

/* ── click handling ── */

static void handle_click(int lx, int ly)
{
	int ty = GA_TITLE_H + 6;
	int tw = (app.w - 28) / 4;
	for (int i = 0; i < 4; i++) {
		int tx = 8 + i * (tw + 4);
		if (ga_in(lx, ly, tx, ty, tw, 22)) {
			cur_tier = i;
			sel_row = 0;
			scroll_off = 0;
			pk_rebuild_tier();
			return;
		}
	}

	int ly0 = ty + 48;
	int lh = PK_VIS_ROWS * PK_ROW_H;
	if (ga_in(lx, ly, 8, ly0, app.w - 16, lh)) {
		int r = (ly - ly0) / PK_ROW_H;
		int ri = scroll_off + r;
		if (r >= 0 && r < PK_VIS_ROWS && ri < tier_count)
			sel_row = ri;
		return;
	}

	int ay = ly0 + lh + 8;
	if (ga_in(lx, ly, 8, ay, 74, 22)) {
		pk_action_install();
		return;
	}
	if (ga_in(lx, ly, 88, ay, 70, 22)) {
		pk_action_open();
		return;
	}
	if (ga_in(lx, ly, 164, ay, 72, 22)) {
		pk_action_remove();
		return;
	}
	if (ga_in(lx, ly, 242, ay, 98, 22)) {
		if (pk_file_exists("/bin/stacks")) {
			m4k_spawn_proc("/bin/stacks");
			pk_copy(status_msg, "Launched /bin/stacks", (int)sizeof(status_msg));
		} else {
			pk_copy(status_msg, "/bin/stacks not found", (int)sizeof(status_msg));
		}
		return;
	}
	if (ga_in(lx, ly, app.w - 106, ay, 46, 22)) {
		if (scroll_off > 0) scroll_off--;
		return;
	}
	if (ga_in(lx, ly, app.w - 54, ay, 46, 22)) {
		if (scroll_off + PK_VIS_ROWS < tier_count) scroll_off++;
		return;
	}
}

void _start(void)
{
	ser_puts("[PKGMGR_GUI] starting\n");
	app.stride = PK_W;
	app.buf = ga_surface_pixels(PK_W, PK_H);
	pk_refresh_installed();
	pk_rebuild_tier();
	render();
	if (ga_init(&app) != 0) {
		ser_puts("[PKGMGR_GUI] copland not ready\n");
		m4k_exit(1);
	}
	render();
	ga_flip(&app);
	m4k_yield();
	ser_puts("[PKGMGR_GUI] surface ready\n");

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
				ser_puts("[PKGMGR_GUI] exit\n");
				m4k_exit(0);
			}
			if (ch >= '1' && ch <= '4') {
				cur_tier = ch - '1';
				sel_row = 0;
				scroll_off = 0;
				pk_rebuild_tier();
				dirty = 1;
			} else if (ch == 'j' || ch == 0x81) {
				if (sel_row + 1 < tier_count) {
					sel_row++;
					if (sel_row >= scroll_off + PK_VIS_ROWS)
						scroll_off++;
					dirty = 1;
				}
			} else if (ch == 'k' || ch == 0x80) {
				if (sel_row > 0) {
					sel_row--;
					if (sel_row < scroll_off)
						scroll_off--;
					dirty = 1;
				}
			} else if (ch == 'i') {
				pk_action_install();
				dirty = 1;
			} else if (ch == 'o' || ch == '\n' || ch == '\r') {
				pk_action_open();
				dirty = 1;
			} else if (ch == 'r' || ch == 'd') {
				pk_action_remove();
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
