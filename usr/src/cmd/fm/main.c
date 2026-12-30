/*
 * ==== FILE MANAGER (Files) — Draft-Faithful Icon-Grid Edition ====
 * M4KK1 4P1 - usr/src/cmd/fm/main.c
 * Description: File Manager entry point, shared state, string/history/tab
 *              helpers, and Copland event loop.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "fm.h"

int out_fd = 1;
char cwd[256] = "/";

uint32_t *fm_buf;
struct fm_tab fm_tabs[FM_MAX_TABS];
int fm_cur_tab = 0;

char fm_hist[FM_MAX_TABS][FM_HIST_MAX + 1][200];
int fm_hist_len[FM_MAX_TABS];
int fm_hist_cur[FM_MAX_TABS];

struct fm_entry fm_entries[FM_MAX_ENTRIES];
int fm_count = 0;
int fm_truncated = 0;

char fm_home_dir[128] = "/";
int fm_tag_filter = 0;

struct fm_tag_rec fm_tags[FM_MAX_TAGS];
int fm_tag_count = 0;

int fm_op_mode;
char fm_op_buf[64];

char fm_toast[64];
uint32_t fm_toast_until;

int fm_clip_mode;
char fm_clip_path[200];
char fm_clip_name[64];

int fm_preview = 0;
char fm_preview_title[64];
char fm_preview_lines[22][68];
int fm_preview_count = 0;

int fm_props_open = 0;
int fm_props_idx = -1;

int fm_ctx_open = 0;
int fm_ctx_x = 160;
int fm_ctx_y = 100;
int fm_ctx_pkg = 0;

int fm_addr_edit = 0;
char fm_addr_buf[200];

int fm_search_edit = 0;
char fm_search_buf[32];

int fm_music_cover = 0;
int fm_music_virtual = 0;

int fm_bp_open = 0;
int fm_bp_x = 240;
int fm_bp_y = 180;
int fm_bp_idx = -1;

int fm_drag_idx = -1;
int fm_drag_sx = 0;
int fm_drag_sy = 0;
int fm_drag_cx = 0;
int fm_drag_cy = 0;
int fm_drag_moved = 0;

uint32_t fm_disk_kib = 0;
uint32_t fm_disk_pct = 0;

volatile struct fm_mailbox *fm_mb =
	(volatile struct fm_mailbox *)FM_MAILBOX_BASE;

int fm_strlen(const char *s)
{
	int n = 0;
	while (s && s[n]) n++;
	return n;
}

int fm_streq(const char *a, const char *b)
{
	while (*a && *a == *b) { a++; b++; }
	return *a == *b;
}

int fm_ends_with(const char *s, const char *suf)
{
	int ls = fm_strlen(s), lf = fm_strlen(suf);
	if (ls < lf) return 0;
	for (int i = 0; i < lf; i++) {
		char a = s[ls - lf + i], b = suf[i];
		if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
		if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
		if (a != b) return 0;
	}
	return 1;
}

int fm_is_pkg_or_archive(const char *name)
{
	return fm_ends_with(name, ".tar.gz")
	    || fm_ends_with(name, ".tar.xz")
	    || fm_ends_with(name, ".prog")
	    || fm_ends_with(name, ".zip")
	    || fm_ends_with(name, ".gz")
	    || fm_ends_with(name, ".tar");
}

int fm_is_audio(const char *name)
{
	return fm_ends_with(name, ".mp3")
	    || fm_ends_with(name, ".mp4")
	    || fm_ends_with(name, ".wav")
	    || fm_ends_with(name, ".pcm")
	    || fm_ends_with(name, ".flac")
	    || fm_ends_with(name, ".ogg");
}

int fm_is_music_dir(const char *path)
{
	return fm_streq(path, "/export/music")
	    || fm_ends_with(path, "/music")
	    || fm_ends_with(path, "/Music");
}

void fm_set_toast(const char *msg)
{
	musr_strncpy(fm_toast, msg, sizeof(fm_toast) - 1);
	fm_toast[sizeof(fm_toast) - 1] = '\0';
	fm_toast_until = musr_sc_uptime() + 3000u;
}

void fm_u32_to_str(uint32_t v, char *out)
{
	char tmp[12];
	int n = 0;
	do { tmp[n++] = (char)('0' + v % 10u); v /= 10u; } while (v > 0 && n < 11);
	int o = 0;
	while (n > 0) out[o++] = tmp[--n];
	out[o] = '\0';
}

/* ── Navigation history ── */
void fm_hist_reset(int tab, const char *path)
{
	musr_strncpy(fm_hist[tab][0], path, sizeof(fm_hist[tab][0]) - 1);
	fm_hist_len[tab] = 1;
	fm_hist_cur[tab] = 0;
}

void fm_hist_push(struct fm_tab *t, const char *path)
{
	int tab = (int)(t - fm_tabs);
	if (tab < 0 || tab >= FM_MAX_TABS) return;
	int len = fm_hist_len[tab], cur = fm_hist_cur[tab];
	if (len > 0 && cur < len && fm_streq(fm_hist[tab][cur], path)) return;
	if (cur < len - 1) len = cur + 1;
	if (len > FM_HIST_MAX) {
		for (int i = 1; i <= FM_HIST_MAX; i++)
			musr_strncpy(fm_hist[tab][i - 1], fm_hist[tab][i],
			             sizeof(fm_hist[tab][0]) - 1);
		len = FM_HIST_MAX;
	}
	musr_strncpy(fm_hist[tab][len], path, sizeof(fm_hist[tab][0]) - 1);
	fm_hist_len[tab] = len + 1;
	fm_hist_cur[tab] = len;
}

int fm_hist_back(struct fm_tab *t)
{
	int tab = (int)(t - fm_tabs);
	if (tab < 0 || tab >= FM_MAX_TABS || fm_hist_cur[tab] <= 0) return 0;
	fm_hist_cur[tab]--;
	musr_strncpy(t->path, fm_hist[tab][fm_hist_cur[tab]], sizeof(t->path) - 1);
	return 1;
}

int fm_hist_forward(struct fm_tab *t)
{
	int tab = (int)(t - fm_tabs);
	if (tab < 0 || tab >= FM_MAX_TABS || fm_hist_cur[tab] >= fm_hist_len[tab] - 1)
		return 0;
	fm_hist_cur[tab]++;
	musr_strncpy(t->path, fm_hist[tab][fm_hist_cur[tab]], sizeof(t->path) - 1);
	return 1;
}

/* ── Tab helpers (Week 2 ~/Devel | ~/Music labels per 4.jpg) ── */
const char *fm_tab_label(const struct fm_tab *t)
{
	if (fm_streq(t->path, "/export")) return "~/Devel";
	if (fm_streq(t->path, "/export/music")) return "~/Music";
	if (fm_streq(t->path, "/export/downloads")) return "~/Downloads";
	if (fm_streq(t->path, "/export/docs")) return "~/Documents";
	if (fm_streq(t->path, fm_home_dir) && !fm_streq(fm_home_dir, "/"))
		return "~";
	const char *lbl = t->path;
	for (const char *p = lbl; *p; p++)
		if (*p == '/') lbl = p + 1;
	if (*lbl) return lbl;
	if (t->path[0] == '/' && t->path[1] == 0) return "/";
	return "/";
}

int fm_tab_at(int lx)
{
	int tx = 0;
	for (int i = 0; i < FM_MAX_TABS; i++) {
		if (!fm_tabs[i].in_use) continue;
		int tw = fm_tab_width(&fm_tabs[i]);
		if (lx >= tx && lx < tx + tw) return i;
		tx += tw;
		if (tx >= FM_W - 46) break;
	}
	return -1;
}

void fm_new_tab(void)
{
	for (int i = 0; i < FM_MAX_TABS; i++) {
		if (!fm_tabs[i].in_use) {
			fm_tabs[i].in_use = 1;
			fm_tabs[i].hidden_files = 0;
			musr_strncpy(fm_tabs[i].path, fm_tabs[fm_cur_tab].path,
			             sizeof(fm_tabs[i].path) - 1);
			fm_hist_reset(i, fm_tabs[i].path);
			fm_cur_tab = i;
			fm_load_dir(&fm_tabs[i]);
			return;
		}
	}
}

void fm_close_tab(void)
{
	fm_tabs[fm_cur_tab].in_use = 0;
	for (int i = 0; i < FM_MAX_TABS; i++) {
		if (fm_tabs[i].in_use) {
			fm_cur_tab = i;
			fm_load_dir(&fm_tabs[i]);
			return;
		}
	}
	fm_tabs[fm_cur_tab].in_use = 1;
	musr_strncpy(fm_tabs[fm_cur_tab].path, "/", 2);
	fm_hist_reset(fm_cur_tab, "/");
	fm_load_dir(&fm_tabs[fm_cur_tab]);
}

void fm_next_tab(void)
{
	for (int k = 1; k <= FM_MAX_TABS; k++) {
		int i = (fm_cur_tab + k) % FM_MAX_TABS;
		if (fm_tabs[i].in_use) {
			fm_cur_tab = i;
			fm_load_dir(&fm_tabs[i]);
			return;
		}
	}
}

/* ── Main ── */
void _start(void)
{
	fm_buf = m4k_surface_pixels(FM_W, FM_H);
	icons_init();
	ser_puts("[FM] file manager starting\n");

	struct copland_shm *shm = copland_shm_get();
	if (!shm || shm->magic != COPLAND_SHM_MAGIC) {
		ser_puts("[FM] copland not ready\n");
		m4k_exit(1);
	}

	fm_mb->magic = FM_MAILBOX_MAGIC;
	fm_mb->write_idx = 0;
	fm_mb->read_idx = 0;

	fm_tags_load();
	fm_refresh_disk_stats();
	musr_sc_mkdir("/export");
	musr_sc_mkdir("/export/downloads");
	musr_sc_mkdir("/export/docs");
	musr_sc_mkdir("/export/music");
	fm_default_home(fm_home_dir, sizeof(fm_home_dir));

	/* Week 2 default 2-tab layout (4.jpg): ~/Devel | ~/Music */
	musr_strncpy(fm_tabs[0].path, "/export", sizeof(fm_tabs[0].path) - 1);
	fm_tabs[0].in_use = 1;
	fm_tabs[0].hidden_files = 0;
	fm_hist_reset(0, fm_tabs[0].path);

	musr_strncpy(fm_tabs[1].path, "/export/music", sizeof(fm_tabs[1].path) - 1);
	fm_tabs[1].in_use = 1;
	fm_tabs[1].hidden_files = 0;
	fm_hist_reset(1, fm_tabs[1].path);

	fm_cur_tab = 0;
	fm_load_dir(&fm_tabs[0]);
	if (fm_count == 0) {
		musr_strncpy(fm_tabs[0].path, "/", sizeof(fm_tabs[0].path) - 1);
		fm_hist_reset(0, "/");
		fm_load_dir(&fm_tabs[0]);
	}

	fm_render();

	if (copland_cmd_push(shm, COPLAND_CMD_CREATE_SURFACE,
	                     90, 56, FM_W, FM_H, (int32_t)FM_COL_TITLE,
	                     COPLAND_SURF_VISIBLE) != 0) {
		ser_puts("[FM] cmd ring full\n");
		m4k_exit(1);
	}

	int guard = 0;
	int my_slot = -1;
	while (guard++ < 200000) {
		m4k_yield();
		for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
			if (shm->surfaces[i].in_use && !shm->surfaces[i].buffer_ptr &&
			    shm->surfaces[i].w == FM_W) {
				my_slot = i;
				break;
			}
		if (my_slot >= 0) break;
	}
	if (my_slot < 0) {
		ser_puts("[FM] surface allocation timeout\n");
		m4k_exit(1);
	}
	shm->surfaces[my_slot].buffer_ptr = (uint32_t)(uintptr_t)fm_buf;
	shm->surfaces[my_slot].radius = UA_R_WINDOW;
	shm->surfaces[my_slot].shadow = 6;
	shm->dirty = 1;
	ser_puts("[FM] surface ready\n");

	int need_render = 1;
	uint32_t last_theme = shm_ui_theme();
	uint32_t seen_mseq = 0;
	uint32_t prev_mbtns = 0;
	uint32_t seen_wseq = 0;
	int32_t  seen_wacc = 0;
	uint32_t seen_wbuf = 0;
	int      wheel_inited = 0;
	uint32_t last_click_ms = 0;
	int last_click_x = -99, last_click_y = -99;
	uint32_t last_rclick_ms = 0;
	int last_rclick_x = -99, last_rclick_y = -99;
	uint32_t last_ga_click_ms = 0;

	for (;;) {
		if (!copland_client_alive(shm, &my_slot, (uint32_t)(uintptr_t)fm_buf))
			m4k_exit(0);

		if (shm_ui_theme() != last_theme) {
			last_theme = shm_ui_theme();
			need_render = 1;
		}

		{
			volatile struct fm_mouse_ev *me =
				(volatile struct fm_mouse_ev *)FM_MOUSE_ADDR;
			uint32_t my_buf = (uint32_t)(uintptr_t)fm_buf;
			uint32_t tbuf = me->target_buf;
			uint32_t wseq = me->wheel_seq;
			int32_t  wacc = me->wheel_acc;

			if (me->seq != seen_mseq) {
				seen_mseq = me->seq;
				int32_t mx = me->x;
				int32_t my = me->y;
				uint32_t btns = me->buttons;
				if ((btns & 2u) && !(prev_mbtns & 2u)) {
					uint32_t now = musr_sc_uptime();
					int rdbl = (now - last_rclick_ms <= 520u)
					        && (mx > last_rclick_x - 16 && mx < last_rclick_x + 16)
					        && (my > last_rclick_y - 16 && my < last_rclick_y + 16);
					last_rclick_ms = rdbl ? 0u : now;
					last_rclick_x = (int)mx;
					last_rclick_y = (int)my;
					fm_click((int)mx, (int)my, rdbl, 1);
					last_ga_click_ms = now;
					need_render = 1;
				} else if ((btns & 1u) && !(prev_mbtns & 1u)) {
					uint32_t now = musr_sc_uptime();
					int dbl = (now - last_click_ms <= 450u)
					       && (mx > last_click_x - 8 && mx < last_click_x + 8)
					       && (my > last_click_y - 8 && my < last_click_y + 8);
					last_click_ms = now;
					last_click_x = (int)mx;
					last_click_y = (int)my;
					last_ga_click_ms = now;
					fm_click((int)mx, (int)my, dbl, 0);
					need_render = 1;
				} else if ((btns & 1u) && (prev_mbtns & 1u)) {
					if (fm_drag_update((int)mx, (int)my, 1))
						need_render = 1;
				} else if (!(btns & 1u) && (prev_mbtns & 1u)) {
					if (fm_drag_update((int)mx, (int)my, 0))
						need_render = 1;
				}
				prev_mbtns = btns;
			}

			/* Mouse wheel scoped to our focused surface (matches guiapp.h ABI) */
			if (!wheel_inited) {
				seen_wseq = wseq;
				seen_wacc = wacc;
				seen_wbuf = tbuf;
				wheel_inited = 1;
			} else if (tbuf != 0u && tbuf != my_buf) {
				seen_wbuf = 0u;
			} else if (wseq != seen_wseq) {
				int32_t dz = (seen_wbuf == tbuf && tbuf != 0u)
				             ? (wacc - seen_wacc) : wacc;
				seen_wseq = wseq;
				seen_wacc = wacc;
				seen_wbuf = tbuf;
				if (dz != 0 && fm_wheel((int)dz, (int)me->x, (int)me->y))
					need_render = 1;
			}
		}

		while (fm_mb->read_idx != fm_mb->write_idx) {
			unsigned char ch = fm_mb->buf[fm_mb->read_idx];
			fm_mb->read_idx = (fm_mb->read_idx + 1) % 64;
			if (ch == FM_MB_CLICK || ch == FM_MB_DBLCLICK
			    || ch == FM_MB_RCLICK) {
				if (fm_mb->read_idx != fm_mb->write_idx) {
					int lx = fm_mb->buf[fm_mb->read_idx];
					fm_mb->read_idx = (fm_mb->read_idx + 1) % 64;
					if (fm_mb->read_idx != fm_mb->write_idx) {
						int ly = fm_mb->buf[fm_mb->read_idx];
						fm_mb->read_idx = (fm_mb->read_idx + 1) % 64;
						uint32_t now = musr_sc_uptime();
						if (now - last_ga_click_ms > 60u) {
							int is_r = (ch == FM_MB_RCLICK);
							int is_d = (ch == FM_MB_DBLCLICK);
							if (is_r) {
								int rdbl = (now - last_rclick_ms <= 520u)
								        && (lx > last_rclick_x - 16 && lx < last_rclick_x + 16)
								        && (ly > last_rclick_y - 16 && ly < last_rclick_y + 16);
								last_rclick_ms = rdbl ? 0u : now;
								last_rclick_x = lx;
								last_rclick_y = ly;
								is_d = rdbl;
							}
							fm_click(lx, ly, is_d, is_r);
							need_render = 1;
						}
					}
				}
				continue;
			}
			fm_key(ch);
			need_render = 1;
		}

		if (need_render) {
			fm_render();
			shm->surfaces[my_slot].buffer_ptr = (uint32_t)(uintptr_t)fm_buf;
			/* Keep any pending movement repair, including the old
			 * position and shadow. Ordinary content changes are local. */
			struct copland_surface *surface = &shm->surfaces[my_slot];
			if (surface->dmg_w > 0) {
				shm->dirty = 1;
			} else {
				surface->dmg_x = surface->x;
				surface->dmg_y = surface->y;
				surface->dmg_h = surface->h;
				surface->dmg_w = surface->w;
			}
			need_render = 0;
		}
		m4k_sleep(16);
	}
}
