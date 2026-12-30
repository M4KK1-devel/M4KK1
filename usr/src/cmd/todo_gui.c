/*
 * ==== TODOG — interactive checklist GUI ====
 * M4KK1 4P1 - usr/src/cmd/todo_gui.c
 * Description: Tier II Todo checklist application (2026-12 manuscript).
 *              Reads and writes /etc/todo.db using the same "[ ] " / "[x] "
 *              line format as the CLI `todo` command.
 *              Click checkboxes to toggle completion, type in input bar to
 *              add items, and click Clear Done to prune completed items.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"

int out_fd = 1;
char cwd[256] = "/";

#define TD_W          392
#define TD_H          340
#define TD_MB_ADDR    0x04051000u
#define TD_MB_MAGIC   0x544F4431u   /* "TOD1" */

#define TD_DB_PATH    "/etc/todo.db"
#define TD_MAX_ITEMS  32
#define TD_TEXT_MAX   56
#define TD_ROW_H      22
#define TD_VIS_ROWS   9

struct td_item {
	int done;
	char text[TD_TEXT_MAX];
};

static struct ga_app app = {
	.w = TD_W, .h = TD_H,
	.mb_addr = TD_MB_ADDR, .mb_magic = TD_MB_MAGIC,
	.title = "Todo",
};

static struct td_item items[TD_MAX_ITEMS];
static int item_count;
static int scroll_off;
static int sel_idx;

static char input_buf[TD_TEXT_MAX];
static int input_len;
static int input_focus = 1;
static char status_msg[52] = "Synced with /etc/todo.db";

/* ── helpers ── */

static void td_copy(char *dst, const char *src, int cap)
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

static void td_append(char *dst, const char *src, int cap)
{
	int i = ga_strlen(dst);
	int j = 0;
	while (src && src[j] && i < cap - 1)
		dst[i++] = src[j++];
	dst[i] = '\0';
}

/* ── persistence (/etc/todo.db) ── */

static void td_save_db(void)
{
	int fd = musr_sc_open(TD_DB_PATH, O_CREAT | O_WRONLY | O_TRUNC);
	if (fd < 0) {
		td_copy(status_msg, "Error: cannot write /etc/todo.db",
			(int)sizeof(status_msg));
		return;
	}
	for (int i = 0; i < item_count; i++) {
		const char *pfx = items[i].done ? "[x] " : "[ ] ";
		musr_sc_write(fd, pfx, 4);
		musr_sc_write(fd, items[i].text, ga_strlen(items[i].text));
		musr_sc_write(fd, "\n", 1);
	}
	musr_sc_close(fd);
	ser_puts("[TODOG] saved /etc/todo.db\n");
}

static void td_seed_defaults(void)
{
	item_count = 3;
	items[0].done = 0;
	td_copy(items[0].text, "Explore M4KK1 desktop shortcuts (Sys+R)", TD_TEXT_MAX);
	items[1].done = 0;
	td_copy(items[1].text, "Configure Saves Time-Machine backup", TD_TEXT_MAX);
	items[2].done = 1;
	td_copy(items[2].text, "Boot M4KK1 persistent YAFS disk", TD_TEXT_MAX);
	td_save_db();
}

static void td_load_db(void)
{
	static char buf[2048];
	item_count = 0;
	int fd = musr_sc_open(TD_DB_PATH, O_RDONLY);
	if (fd < 0) {
		td_seed_defaults();
		return;
	}
	int n = musr_sc_read(fd, buf, (int)sizeof(buf) - 1);
	musr_sc_close(fd);
	if (n <= 0) {
		td_seed_defaults();
		return;
	}
	buf[n] = '\0';
	int pos = 0;
	while (pos < n && item_count < TD_MAX_ITEMS) {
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

		struct td_item *it = &items[item_count++];
		it->done = 0;
		const char *p = line;
		if (li >= 4 && line[0] == '[' && line[2] == ']' && line[3] == ' ') {
			it->done = (line[1] == 'x' || line[1] == 'X') ? 1 : 0;
			p = line + 4;
		}
		td_copy(it->text, p, TD_TEXT_MAX);
	}
	if (sel_idx >= item_count)
		sel_idx = item_count > 0 ? item_count - 1 : 0;
	if (scroll_off > item_count - TD_VIS_ROWS)
		scroll_off = item_count > TD_VIS_ROWS ? item_count - TD_VIS_ROWS : 0;
}

static void td_add_item(void)
{
	if (input_len <= 0)
		return;
	if (item_count >= TD_MAX_ITEMS) {
		td_copy(status_msg, "List full (max 32 items)", (int)sizeof(status_msg));
		return;
	}
	input_buf[input_len] = '\0';
	items[item_count].done = 0;
	td_copy(items[item_count].text, input_buf, TD_TEXT_MAX);
	sel_idx = item_count;
	item_count++;
	input_len = 0;
	input_buf[0] = '\0';
	if (item_count > TD_VIS_ROWS)
		scroll_off = item_count - TD_VIS_ROWS;
	td_save_db();
	td_copy(status_msg, "Added item to /etc/todo.db", (int)sizeof(status_msg));
}

static void td_clear_completed(void)
{
	int out = 0;
	int removed = 0;
	for (int i = 0; i < item_count; i++) {
		if (items[i].done) {
			removed++;
		} else {
			if (out != i)
				items[out] = items[i];
			out++;
		}
	}
	item_count = out;
	if (sel_idx >= item_count)
		sel_idx = item_count > 0 ? item_count - 1 : 0;
	if (scroll_off > 0 && scroll_off + TD_VIS_ROWS > item_count) {
		scroll_off = item_count > TD_VIS_ROWS ? item_count - TD_VIS_ROWS : 0;
	}
	td_save_db();

	char msg[52], num[12];
	msg[0] = '\0';
	td_append(msg, "Cleared ", (int)sizeof(msg));
	ga_itoa(removed, num);
	td_append(msg, num, (int)sizeof(msg));
	td_append(msg, " completed item(s)", (int)sizeof(msg));
	td_copy(status_msg, msg, (int)sizeof(status_msg));
}

/* ── render ── */

static void render(void)
{
	int st = ga_stride(&app);
	ga_rect(&app, 0, 0, app.w, app.h, UA_WINDOW_BG);
	ga_chrome(&app, "Todo");

	/* Input bar row */
	int iy = GA_TITLE_H + 8;
	int ix = 10, iw = app.w - 80, ih = 24;
	ua_fill_round(app.buf, st, app.h, ix, iy, iw, ih, UA_R_CONTROL, UA_WELL);
	ua_stroke_round(app.buf, st, app.h, ix, iy, iw, ih, UA_R_CONTROL,
			input_focus ? UA_BLUE : UA_SEP_STRONG);
	if (input_len > 0) {
		input_buf[input_len] = '\0';
		ga_str_clip(&app, ix + 8, iy + 8, input_buf, (iw - 20) / 6, UA_LABEL);
		if (input_focus) {
			int cur_x = ix + 8 + input_len * 6;
			if (cur_x < ix + iw - 8)
				ga_rect(&app, cur_x, iy + 6, 2, 11, UA_BLUE);
		}
	} else {
		ga_str(&app, ix + 8, iy + 8,
		       input_focus ? "Type new task + Enter..." : "Click here to add task...",
		       UA_LABEL3);
	}
	ga_button_state(&app, ix + iw + 6, iy, 54, ih, "+ Add",
			input_len > 0 ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);

	/* Progress strip */
	int done_cnt = 0;
	for (int i = 0; i < item_count; i++)
		if (items[i].done) done_cnt++;

	int py = iy + 30;
	char sum[36], n1[8], n2[8];
	sum[0] = '\0';
	ga_itoa(done_cnt, n1);
	ga_itoa(item_count, n2);
	td_append(sum, n1, (int)sizeof(sum));
	td_append(sum, " / ", (int)sizeof(sum));
	td_append(sum, n2, (int)sizeof(sum));
	td_append(sum, " completed", (int)sizeof(sum));
	ga_str(&app, 10, py + 2, sum, UA_LABEL2);
	int pm = item_count > 0 ? (done_cnt * 1000) / item_count : 0;
	ga_progress(&app, 126, py + 2, app.w - 136, 8, pm);

	/* Checklist well */
	int ly = py + 16;
	int lh = TD_VIS_ROWS * TD_ROW_H + 8;
	ua_fill_round(app.buf, st, app.h, 10, ly, app.w - 20, lh, UA_R_CARD, UA_SIDEBAR);
	ua_stroke_round(app.buf, st, app.h, 10, ly, app.w - 20, lh, UA_R_CARD, UA_SEP);

	if (item_count == 0) {
		ga_str(&app, 26, ly + 20, "No todo items. Add one above!", UA_LABEL3);
	} else {
		for (int r = 0; r < TD_VIS_ROWS; r++) {
			int idx = scroll_off + r;
			if (idx >= item_count)
				break;
			int ry = ly + 4 + r * TD_ROW_H;
			if (idx == sel_idx) {
				ua_fill_round(app.buf, st, app.h, 14, ry, app.w - 28,
					      TD_ROW_H - 2, 4, UA_BLUE_TINT);
			}
			/* Checkbox */
			int bx = 20, by = ry + 3, bs = 13;
			ua_fill_round(app.buf, st, app.h, bx, by, bs, bs, 3,
				      items[idx].done ? UA_BLUE : UA_WINDOW_BG);
			ua_stroke_round(app.buf, st, app.h, bx, by, bs, bs, 3,
					items[idx].done ? UA_BLUE : UA_SEP_STRONG);
			if (items[idx].done) {
				/* Crisp checkmark */
				ga_rect(&app, bx + 3, by + 6, 2, 2, UA_LABEL_ON_BLUE);
				ga_rect(&app, bx + 5, by + 8, 2, 2, UA_LABEL_ON_BLUE);
				ga_rect(&app, bx + 7, by + 6, 2, 2, UA_LABEL_ON_BLUE);
				ga_rect(&app, bx + 9, by + 4, 2, 2, UA_LABEL_ON_BLUE);
			}

			int tx = 40;
			int ty = ry + 6;
			int max_ch = (app.w - tx - 22) / 6;
			ga_str_clip(&app, tx, ty, items[idx].text, max_ch,
				    items[idx].done ? UA_LABEL3 : UA_LABEL);
			if (items[idx].done) {
				int slen = ga_strlen(items[idx].text);
				if (slen > max_ch) slen = max_ch;
				ua_hline(app.buf, st, app.h, tx, ty + 3, slen * 6, UA_LABEL3);
			}
		}
	}

	/* Bottom action row */
	int ay = ly + lh + 6;
	ga_button_state(&app, 10, ay, 114, 20, "Clear Completed",
			done_cnt > 0 ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);
	ga_button_state(&app, 130, ay, 66, 20, "Reload", GA_BTN_NORMAL, 0);
	ga_button_state(&app, app.w - 94, ay, 38, 20, "Up",
			scroll_off > 0 ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);
	ga_button_state(&app, app.w - 50, ay, 40, 20, "Dn",
			scroll_off + TD_VIS_ROWS < item_count ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);

	/* Status footer */
	int fy = app.h - 20;
	ga_rect(&app, 0, fy, app.w, 20, UA_STATUS_BAR);
	ua_hline(app.buf, st, app.h, 0, fy, app.w, UA_SEP);
	ga_str_clip(&app, 10, fy + 6, status_msg, (app.w - 20) / 6, UA_LABEL2);
}

/* ── click handling ── */

static void handle_click(int lx, int ly)
{
	int iy = GA_TITLE_H + 8;
	int ix = 10, iw = app.w - 80, ih = 24;

	if (ga_in(lx, ly, ix, iy, iw, ih)) {
		input_focus = 1;
		return;
	}
	if (ga_in(lx, ly, ix + iw + 6, iy, 54, ih)) {
		td_add_item();
		return;
	}

	int list_y = iy + 46;
	int lh = TD_VIS_ROWS * TD_ROW_H + 8;
	if (ga_in(lx, ly, 10, list_y, app.w - 20, lh)) {
		int r = (ly - (list_y + 4)) / TD_ROW_H;
		int idx = scroll_off + r;
		if (r >= 0 && r < TD_VIS_ROWS && idx >= 0 && idx < item_count) {
			sel_idx = idx;
			items[idx].done = !items[idx].done;
			td_save_db();
			td_copy(status_msg,
				items[idx].done ? "Marked done" : "Marked pending",
				(int)sizeof(status_msg));
		}
		return;
	}

	int ay = list_y + lh + 6;
	if (ga_in(lx, ly, 10, ay, 114, 20)) {
		td_clear_completed();
		return;
	}
	if (ga_in(lx, ly, 130, ay, 66, 20)) {
		td_load_db();
		td_copy(status_msg, "Reloaded /etc/todo.db", (int)sizeof(status_msg));
		return;
	}
	if (ga_in(lx, ly, app.w - 94, ay, 38, 20)) {
		if (scroll_off > 0) scroll_off--;
		return;
	}
	if (ga_in(lx, ly, app.w - 50, ay, 40, 20)) {
		if (scroll_off + TD_VIS_ROWS < item_count) scroll_off++;
		return;
	}
}

void _start(void)
{
	ser_puts("[TODOG] starting\n");
	app.stride = TD_W;
	app.buf = ga_surface_pixels(TD_W, TD_H);
	td_load_db();
	render();
	if (ga_init(&app) != 0) {
		ser_puts("[TODOG] copland not ready\n");
		m4k_exit(1);
	}
	render();
	ga_flip(&app);
	m4k_yield();
	ser_puts("[TODOG] surface ready\n");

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
			if (ch == 27) {
				ser_puts("[TODOG] exit\n");
				m4k_exit(0);
			}
			if (ch == '\t') {
				input_focus = !input_focus;
				dirty = 1;
				continue;
			}
			if (input_focus) {
				if (ch == '\n' || ch == '\r') {
					td_add_item();
					dirty = 1;
				} else if (ch == 8 || ch == 127) {
					if (input_len > 0) {
						input_len--;
						input_buf[input_len] = '\0';
						dirty = 1;
					}
				} else if (ch >= 32 && ch < 127 && input_len < TD_TEXT_MAX - 1) {
					input_buf[input_len++] = (char)ch;
					input_buf[input_len] = '\0';
					dirty = 1;
				}
			} else {
				if (ch == 'q') {
					ser_puts("[TODOG] exit\n");
					m4k_exit(0);
				} else if (ch == 'j' || ch == 0x81) {
					if (sel_idx + 1 < item_count) {
						sel_idx++;
						if (sel_idx >= scroll_off + TD_VIS_ROWS)
							scroll_off++;
						dirty = 1;
					}
				} else if (ch == 'k' || ch == 0x80) {
					if (sel_idx > 0) {
						sel_idx--;
						if (sel_idx < scroll_off)
							scroll_off--;
						dirty = 1;
					}
				} else if (ch == ' ' || ch == '\n' || ch == '\r') {
					if (sel_idx >= 0 && sel_idx < item_count) {
						items[sel_idx].done = !items[sel_idx].done;
						td_save_db();
						dirty = 1;
					}
				} else if (ch == 'c') {
					td_clear_completed();
					dirty = 1;
				} else if (ch == 'i' || ch == 'a') {
					input_focus = 1;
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
