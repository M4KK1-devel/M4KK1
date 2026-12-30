/*
 * M4KK1 4P1 - usr/src/cmd/fm/input.c
 * Description: File Manager Week 2 input handling: context menu, double
 *              right-click New Bypass local ring (7.jpg), Music Coverflow +
 *              tracklist clicks (4.jpg), 5 sidebar places + 5 tags + Disk,
 *              live Search box, and keyboard shortcuts.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "fm.h"

int fm_ctx_item_count(void)
{
	if (fm_ctx_pkg) return 4;
	return fm_clip_mode ? 4 : 3;
}

static void fm_ctx_open_at(int x, int y)
{
	struct fm_tab *t = &fm_tabs[fm_cur_tab];
	if (t->sel < 0 || t->sel >= fm_count) return;
	fm_ctx_pkg = fm_is_pkg_or_archive(fm_entries[t->sel].name);
	int n_items = fm_ctx_item_count();
	int mh = FM_CTX_ICON_H + 10 + n_items * FM_CTX_ITEM_H + 6;
	if (x < FM_SIDE_W + 4) x = FM_SIDE_W + 4;
	if (x + FM_CTX_W > FM_W - 4) x = FM_W - FM_CTX_W - 4;
	if (y < FM_TOP_Y + 4) y = FM_TOP_Y + 4;
	if (y + mh > FM_H - FM_STATUS_H - 4)
		y = FM_H - FM_STATUS_H - mh - 4;
	fm_ctx_x = x;
	fm_ctx_y = y;
	fm_ctx_open = 1;
	fm_bp_open = 0;
	fm_props_open = 0;
}

/* ── Open Week 2 New Bypass local ring centered around clicked item (7.jpg) ── */
void fm_bp_open_at(int cx, int cy)
{
	struct fm_tab *t = &fm_tabs[fm_cur_tab];
	if (t->sel < 0 || t->sel >= fm_count) return;
	if (cx < FM_SIDE_W + 78) cx = FM_SIDE_W + 78;
	if (cx > FM_W - 80) cx = FM_W - 80;
	if (cy < FM_TOP_Y + 48) cy = FM_TOP_Y + 48;
	if (cy > FM_H - FM_STATUS_H - 52) cy = FM_H - FM_STATUS_H - 52;
	fm_bp_x = cx;
	fm_bp_y = cy;
	fm_bp_idx = t->sel;
	fm_bp_open = 1;
	fm_ctx_open = 0;
	fm_props_open = 0;
}

static int fm_bp_click(int lx, int ly)
{
	struct fm_tab *t = &fm_tabs[fm_cur_tab];
	for (int i = 0; i < 3; i++) {
		int rx, ry, rw, rh;
		fm_bp_node_rect(i, &rx, &ry, &rw, &rh);
		if (lx >= rx && lx < rx + rw && ly >= ry && ly < ry + rh) {
			int idx = fm_bp_idx;
			fm_bp_open = 0;
			if (idx >= 0 && idx < fm_count) {
				t->sel = idx;
				const char *nm = fm_entries[idx].name;
				if (i == 0) fm_bypass_terminal(t, nm);
				else if (i == 1) fm_bypass_archive(t, nm);
				else fm_bypass_add_todo(t, nm);
			}
			return 1;
		}
	}
	fm_bp_open = 0;
	return 0;
}

static int fm_ctx_click(int lx, int ly)
{
	struct fm_tab *t = &fm_tabs[fm_cur_tab];
	int n_items = fm_ctx_item_count();
	int mh = FM_CTX_ICON_H + 10 + n_items * FM_CTX_ITEM_H + 6;
	if (lx < fm_ctx_x || lx >= fm_ctx_x + FM_CTX_W
	    || ly < fm_ctx_y || ly >= fm_ctx_y + mh) {
		fm_ctx_open = 0;
		return 0;
	}

	int bx0 = fm_ctx_x + 5, by = fm_ctx_y + 5;
	if (ly >= by && ly < by + 26) {
		for (int i = 0; i < 5; i++) {
			int x = bx0 + i * 34;
			if (lx >= x && lx < x + 31) {
				fm_ctx_open = 0;
				if (t->sel < 0 || t->sel >= fm_count) return 1;
				if (i == 0) fm_clip_action(1);
				else if (i == 1) fm_bp_open_at(fm_ctx_x + 40, fm_ctx_y + 20);
				else if (i == 2) fm_clip_action(0);
				else if (i == 3) fm_rename_selected();
				else if (i == 4) fm_delete_selected();
				return 1;
			}
		}
		return 1;
	}

	int iy0 = fm_ctx_y + FM_CTX_ICON_H + 8;
	if (ly >= iy0) {
		int idx = (ly - iy0) / FM_CTX_ITEM_H;
		fm_ctx_open = 0;
		if (idx < 0 || idx >= n_items || t->sel < 0 || t->sel >= fm_count)
			return 1;
		const char *nm = fm_entries[t->sel].name;
		if (fm_ctx_pkg) {
			if (idx == 0) fm_install_pkg(t, nm);
			else if (idx == 1) fm_extract_archive(t, nm);
			else if (idx == 2) fm_preview_load(t, nm);
			else if (idx == 3) fm_bp_open_at(fm_ctx_x + 40, fm_ctx_y + 40);
		} else {
			if (idx == 0) fm_open_selected();
			else if (idx == 1) fm_edit_in_altr(t, nm);
			else if (idx == 2) { fm_props_idx = t->sel; fm_props_open = 1; }
			else if (idx == 3) fm_paste_action();
		}
		return 1;
	}
	return 1;
}

/* ── Mouse Wheel scrolling (icon grid, Music Coverflow, and Music track list) ── */
int fm_wheel(int dz, int lx, int ly)
{
	struct fm_tab *t = &fm_tabs[fm_cur_tab];
	if (dz == 0 || fm_props_open || fm_preview) return 0;
	int step = dz > 0 ? 1 : -1;

	if (fm_is_music_dir(t->path)) {
		if (lx > FM_SIDE_W && ly >= FM_TOP_Y && ly < FM_TOP_Y + 98) {
			fm_music_cover = (fm_music_cover + (step > 0 ? 1 : 4)) % 5;
			return 1;
		}
		int max_scroll = fm_count > 6 ? fm_count - 6 : 0;
		int ns = t->scroll_row + step;
		if (ns < 0) ns = 0;
		if (ns > max_scroll) ns = max_scroll;
		if (ns != t->scroll_row) {
			t->scroll_row = ns;
			return 1;
		}
		return 0;
	}

	int total_rows = (fm_count + FM_GRID_COLS - 1) / FM_GRID_COLS;
	int max_scroll = total_rows > FM_GRID_ROWS ? total_rows - FM_GRID_ROWS : 0;
	int ns = t->scroll_row + step;
	if (ns < 0) ns = 0;
	if (ns > max_scroll) ns = max_scroll;
	if (ns != t->scroll_row) {
		t->scroll_row = ns;
		return 1;
	}
	return 0;
}

/* ── Drag-and-drop move/copy onto folder cell, sidebar place, or tab ── */
int fm_drag_update(int lx, int ly, int held)
{
	struct fm_tab *t = &fm_tabs[fm_cur_tab];
	if (fm_drag_idx < 0 || fm_drag_idx >= fm_count) {
		fm_drag_idx = -1;
		fm_drag_moved = 0;
		return 0;
	}
	if (held) {
		int dx = lx - fm_drag_sx;
		int dy = ly - fm_drag_sy;
		if (dx < 0) dx = -dx;
		if (dy < 0) dy = -dy;
		if (dx > 8 || dy > 8) fm_drag_moved = 1;
		if (fm_drag_moved) {
			fm_drag_cx = lx;
			fm_drag_cy = ly;
			return 1;
		}
		return 0;
	}

	int idx = fm_drag_idx;
	int moved = fm_drag_moved;
	fm_drag_idx = -1;
	fm_drag_moved = 0;
	if (!moved) return 0;

	/* Drop on tab strip -> move into that tab's directory */
	if (ly >= FM_TITLE_H && ly < FM_TITLE_H + FM_TAB_H) {
		int ti = fm_tab_at(lx);
		if (ti >= 0 && ti != fm_cur_tab)
			fm_move_or_copy_to_dir(t, idx, fm_tabs[ti].path, 0);
		return 1;
	}

	/* Drop on sidebar place -> move into that place */
	if (lx < FM_SIDE_W && ly >= FM_TOP_Y && ly < FM_H - FM_STATUS_H) {
		const char *nav_paths[5] = {
			fm_home_dir, "/export/downloads", "/export",
			"/export/docs", "/export/music"
		};
		for (int i = 0; i < 5; i++) {
			int ny = FM_TOP_Y + 6 + i * 20;
			if (ly >= ny && ly < ny + 18) {
				fm_move_or_copy_to_dir(t, idx, nav_paths[i], 0);
				return 1;
			}
		}
		return 1;
	}

	/* Drop on another folder cell in icon grid -> move inside that folder */
	if (!fm_is_music_dir(t->path)) {
		int lx0 = FM_SIDE_W + 1;
		int gx = lx - (lx0 + FM_GRID_PADX);
		int gy = ly - (FM_TOP_Y + FM_GRID_PADY);
		if (gx >= 0 && gy >= 0 && ly < FM_H - FM_STATUS_H) {
			int col = gx / FM_PITCH_X;
			int row = gy / FM_PITCH_Y;
			int rx = gx % FM_PITCH_X;
			int ry = gy % FM_PITCH_Y;
			if (col >= 0 && col < FM_GRID_COLS && row >= 0 && row < FM_GRID_ROWS
			    && rx < FM_CELL_W && ry < FM_CELL_H) {
				int dst_i = (t->scroll_row + row) * FM_GRID_COLS + col;
				if (dst_i >= 0 && dst_i < fm_count && dst_i != idx
				    && fm_entries[dst_i].is_dir) {
					char dp[200];
					fm_full_path(t, fm_entries[dst_i].name, dp, sizeof(dp));
					fm_move_or_copy_to_dir(t, idx, dp, 0);
				}
			}
		}
	}
	return 1;
}

void fm_click(int lx, int ly, int dbl, int rbtn)
{
	struct fm_tab *t = &fm_tabs[fm_cur_tab];

	if (fm_props_open) {
		int pw = 276, ph = 158;
		int px = FM_SIDE_W + (FM_W - FM_SIDE_W - pw) / 2;
		int py = FM_TOP_Y + 56;
		if (lx < px || lx >= px + pw || ly < py || ly >= py + ph
		    || (lx >= px + pw - 26 && ly < py + 24)) {
			fm_props_open = 0;
			return;
		}
		if (fm_props_idx >= 0 && fm_props_idx < fm_count
		    && ly >= py + 99 && ly < py + 117) {
			char fp[200];
			fm_full_path(t, fm_entries[fm_props_idx].name, fp, sizeof(fp));
			for (int k = 0; k < 6; k++) {
				int bx = px + 50 + k * 36;
				if (lx >= bx && lx < bx + 32) {
					fm_tag_set(fp, k);
					fm_entries[fm_props_idx].tag = k;
					break;
				}
			}
		}
		return;
	}

	if (fm_bp_open && !rbtn) {
		if (fm_bp_click(lx, ly)) return;
	}

	if (fm_ctx_open && !rbtn) {
		if (fm_ctx_click(lx, ly)) return;
	}

	if (fm_preview) {
		if (ly > FM_TITLE_H) fm_preview = 0;
		return;
	}

	fm_search_edit = 0;

	/* Tab strip */
	if (ly >= FM_TITLE_H && ly < FM_TITLE_H + FM_TAB_H) {
		if (lx >= FM_W - 42 && lx < FM_W - 24) { fm_new_tab(); return; }
		if (lx >= FM_W - 22) { fm_next_tab(); return; }
		int idx = fm_tab_at(lx);
		if (idx >= 0) { fm_cur_tab = idx; fm_load_dir(&fm_tabs[idx]); }
		return;
	}

	/* Toolbar / address bar / Search box */
	int ay = FM_TITLE_H + FM_TAB_H;
	if (!fm_addr_edit && ly >= ay && ly < ay + FM_ADDR_H) {
		if (lx >= 6 && lx < 24) { if (fm_hist_back(t)) fm_load_dir(t); return; }
		if (lx >= 26 && lx < 44) { if (fm_hist_forward(t)) fm_load_dir(t); return; }
		if (lx >= 46 && lx < 64) {
			fm_path_join(t, "..");
			fm_hist_push(t, t->path);
			fm_load_dir(t);
			return;
		}
		if (lx >= 384 && lx < 488) {
			fm_search_edit = 1;
			return;
		}
		if (lx >= FM_W - 66 && lx < FM_W - 34) { fm_new_folder(); return; }
		if (lx >= FM_W - 30 && lx < FM_W - 6) {
			if (fm_ctx_open) fm_ctx_open = 0;
			else fm_ctx_open_at(FM_W - FM_CTX_W - 8, FM_TOP_Y + 6);
			return;
		}
		int path_x = 70, path_w = 308;
		if (lx >= path_x && lx < path_x + path_w) {
			if (lx < path_x + 14) { fm_navigate(t, "/"); return; }
			int x = path_x + 14;
			const char *p = t->path;
			while (*p && x < path_x + path_w - 18) {
				while (*p == '/') p++;
				const char *seg = p;
				while (*p && *p != '/') p++;
				int slen = (int)(p - seg);
				if (slen <= 0) continue;
				if (lx >= x && lx < x + slen * 6) {
					int plen = (int)(p - t->path);
					char dest[200];
					if (plen >= (int)sizeof(dest)) plen = (int)sizeof(dest) - 1;
					musr_strncpy(dest, t->path, plen);
					dest[plen] = '\0';
					fm_navigate(t, dest);
					return;
				}
				x += slen * 6 + 8;
			}
		}
		return;
	}

	/* Left Sidebar (5 Places + 5 Color Tags + 225G Disk) */
	if (lx < FM_SIDE_W && ly >= FM_TOP_Y && ly < FM_H - FM_STATUS_H) {
		const char *nav_paths[5] = {
			fm_home_dir, "/export/downloads", "/export",
			"/export/docs", "/export/music"
		};
		for (int i = 0; i < 5; i++) {
			int ny = FM_TOP_Y + 6 + i * 20;
			if (ly >= ny && ly < ny + 18) {
				fm_tag_filter = 0;
				musr_sc_mkdir("/export");
				if (i == 1) musr_sc_mkdir("/export/downloads");
				else if (i == 3) musr_sc_mkdir("/export/docs");
				else if (i == 4) musr_sc_mkdir("/export/music");
				fm_navigate(t, nav_paths[i]);
				return;
			}
		}
		int tgy = FM_TOP_Y + 114;
		for (int i = 0; i < 5; i++) {
			int ry = tgy + i * 19;
			if (ly >= ry && ly < ry + 18) {
				int tid = i + 1;
				fm_tag_filter = (fm_tag_filter == tid) ? 0 : tid;
				fm_load_dir(t);
				return;
			}
		}
		int dy = FM_TOP_Y + 218;
		if (ly >= dy && ly < FM_H - FM_STATUS_H) {
			fm_tag_filter = 0;
			fm_refresh_disk_stats();
			fm_navigate(t, "/");
			return;
		}
		return;
	}

	/* Music directory Coverflow + Tracklist clicks (4.jpg) */
	int lx0 = FM_SIDE_W + 1;
	int lw = FM_W - lx0;
	if (fm_is_music_dir(t->path) && lx >= lx0 && ly >= FM_TOP_Y
	    && ly < FM_H - FM_STATUS_H) {
		int cf_y = FM_TOP_Y + 6, cf_h = 90;
		if (ly >= cf_y && ly < cf_y + cf_h) {
			int cx = lx0 + lw / 2;
			if (lx < cx - 36) fm_music_cover = (fm_music_cover + 4) % 5;
			else if (lx > cx + 36) fm_music_cover = (fm_music_cover + 1) % 5;
			else if (t->sel >= 0 && t->sel < fm_count) fm_open_music_track(t->sel);
			return;
		}
		int list_y = cf_y + cf_h + 19;
		if (ly >= list_y) {
			int r = (ly - list_y) / 26;
			int idx = t->scroll_row + r;
			if (idx >= 0 && idx < fm_count) {
				t->sel = idx;
				if (rbtn && dbl) fm_bp_open_at(lx, ly);
				else if (rbtn) fm_ctx_open_at(lx, ly);
				else if (dbl) fm_open_music_track(idx);
				return;
			}
		}
		fm_ctx_open = 0;
		fm_bp_open = 0;
		return;
	}

	/* Scroll arrows on right edge */
	int total_rows = (fm_count + FM_GRID_COLS - 1) / FM_GRID_COLS;
	if (total_rows > FM_GRID_ROWS && lx >= FM_W - 22) {
		if (ly >= FM_TOP_Y && ly < FM_TOP_Y + 26 && t->scroll_row > 0) {
			t->scroll_row--;
			return;
		}
		if (ly >= FM_H - FM_STATUS_H - 26 && ly < FM_H - FM_STATUS_H
		    && t->scroll_row + FM_GRID_ROWS < total_rows) {
			t->scroll_row++;
			return;
		}
	}

	/* Icon-grid cell hit test */
	int gx = lx - (lx0 + FM_GRID_PADX);
	int gy = ly - (FM_TOP_Y + FM_GRID_PADY);
	if (gx >= 0 && gy >= 0 && ly < FM_H - FM_STATUS_H) {
		int col = gx / FM_PITCH_X;
		int row = gy / FM_PITCH_Y;
		int rx = gx % FM_PITCH_X;
		int ry = gy % FM_PITCH_Y;
		if (col >= 0 && col < FM_GRID_COLS && row >= 0 && row < FM_GRID_ROWS
		    && rx < FM_CELL_W && ry < FM_CELL_H) {
			int idx = (t->scroll_row + row) * FM_GRID_COLS + col;
			if (idx >= 0 && idx < fm_count) {
				t->sel = idx;
				if (rbtn && dbl) {
					/* Double right-click -> New Bypass floating local ring (7.jpg) */
					int cell_cx = lx0 + FM_GRID_PADX + col * FM_PITCH_X + FM_CELL_W / 2;
					int cell_cy = FM_TOP_Y + FM_GRID_PADY + row * FM_PITCH_Y + 34;
					fm_bp_open_at(cell_cx, cell_cy);
				} else if (rbtn) {
					fm_ctx_open_at(lx, ly);
				} else if (dbl) {
					fm_drag_idx = -1;
					fm_open_selected();
				} else {
					/* Arm drag-and-drop on left-press */
					fm_drag_idx = idx;
					fm_drag_sx = lx;
					fm_drag_sy = ly;
					fm_drag_cx = lx;
					fm_drag_cy = ly;
					fm_drag_moved = 0;
				}
				return;
			}
		}
	}
	fm_ctx_open = 0;
	fm_bp_open = 0;
}

void fm_key(unsigned char ch)
{
	struct fm_tab *t = &fm_tabs[fm_cur_tab];

	if (fm_props_open) {
		if (ch == 0x1B || ch == '\r' || ch == '\n' || ch == 'q')
			fm_props_open = 0;
		return;
	}
	if (fm_bp_open) {
		if (ch == 0x1B || ch == 'b' || ch == 'B') { fm_bp_open = 0; return; }
		if (ch == '1' || ch == 't') {
			fm_bp_open = 0;
			if (fm_bp_idx >= 0 && fm_bp_idx < fm_count)
				fm_bypass_terminal(t, fm_entries[fm_bp_idx].name);
			return;
		}
		if (ch == '2' || ch == 'a') {
			fm_bp_open = 0;
			if (fm_bp_idx >= 0 && fm_bp_idx < fm_count)
				fm_bypass_archive(t, fm_entries[fm_bp_idx].name);
			return;
		}
		if (ch == '3' || ch == 'd') {
			fm_bp_open = 0;
			if (fm_bp_idx >= 0 && fm_bp_idx < fm_count)
				fm_bypass_add_todo(t, fm_entries[fm_bp_idx].name);
			return;
		}
		return;
	}
	if (fm_ctx_open && (ch == 0x1B || ch == 'm' || ch == 'M')) {
		fm_ctx_open = 0;
		return;
	}
	if (fm_preview) {
		if (ch == 0x1B || ch == '\r' || ch == '\n' || ch == 'q')
			fm_preview = 0;
		return;
	}
	if (fm_search_edit) {
		if (ch == 0x1B) {
			fm_search_buf[0] = '\0';
			fm_search_edit = 0;
			fm_load_dir(t);
		} else if (ch == '\r' || ch == '\n') {
			fm_search_edit = 0;
		} else if ((ch == '\b' || ch == 0x7F) && fm_strlen(fm_search_buf) > 0) {
			fm_search_buf[fm_strlen(fm_search_buf) - 1] = '\0';
			fm_load_dir(t);
		} else if (ch >= 0x20 && ch < 0x7F && fm_strlen(fm_search_buf) < 28) {
			int l = fm_strlen(fm_search_buf);
			fm_search_buf[l] = (char)ch;
			fm_search_buf[l + 1] = '\0';
			fm_load_dir(t);
		}
		return;
	}
	if (fm_addr_edit) {
		if (ch == '\r' || ch == '\n') { fm_navigate(t, fm_addr_buf); fm_addr_edit = 0; }
		else if (ch == 0x1B) fm_addr_edit = 0;
		else if ((ch == '\b' || ch == 0x7F) && fm_strlen(fm_addr_buf) > 0)
			fm_addr_buf[fm_strlen(fm_addr_buf) - 1] = '\0';
		else if (ch >= 0x20 && ch < 0x7F && fm_strlen(fm_addr_buf) < (int)sizeof(fm_addr_buf) - 1) {
			int l = fm_strlen(fm_addr_buf);
			fm_addr_buf[l] = (char)ch; fm_addr_buf[l + 1] = '\0';
		}
		return;
	}
	if (fm_op_mode) {
		if (ch == '\r' || ch == '\n') fm_op_commit(t);
		else if (ch == 0x1B) fm_op_mode = 0;
		else if ((ch == '\b' || ch == 0x7F) && fm_strlen(fm_op_buf) > 0)
			fm_op_buf[fm_strlen(fm_op_buf) - 1] = '\0';
		else if (ch >= 0x20 && ch < 0x7F && fm_strlen(fm_op_buf) < 62) {
			int l = fm_strlen(fm_op_buf);
			fm_op_buf[l] = (char)ch; fm_op_buf[l + 1] = '\0';
		}
		return;
	}

	if (ch == '/' || ch == 0x06) { fm_search_edit = 1; return; }
	if (ch == 0x14) { fm_new_tab(); return; }
	if (ch == 0x17) { fm_close_tab(); return; }
	if (ch == 0x0C) {
		fm_addr_edit = 1;
		musr_strncpy(fm_addr_buf, t->path, sizeof(fm_addr_buf) - 1);
		return;
	}
	if (ch == 0x08) { t->hidden_files = !t->hidden_files; fm_load_dir(t); return; }
	if (ch == 0x09) { fm_next_tab(); return; }
	if (ch == 0x03) { fm_clip_action(0); return; }
	if (ch == 0x18) { fm_clip_action(1); return; }
	if (ch == 0x16 || ch == 'p') { fm_paste_action(); return; }
	if (ch == FM_MB_BACK) { if (fm_hist_back(t)) fm_load_dir(t); return; }
	if (ch == FM_MB_FWD)  { if (fm_hist_forward(t)) fm_load_dir(t); return; }

	if (ch == 'm' || ch == 'M' || ch == ' ') {
		if (t->sel >= 0 && t->sel < fm_count) {
			int rel = t->sel - t->scroll_row * FM_GRID_COLS;
			int col = rel % FM_GRID_COLS;
			int row = rel / FM_GRID_COLS;
			int cx = FM_SIDE_W + 1 + FM_GRID_PADX + col * FM_PITCH_X + 40;
			int cy = FM_TOP_Y + FM_GRID_PADY + row * FM_PITCH_Y + 30;
			fm_ctx_open_at(cx, cy);
		}
		return;
	}
	if (ch == 'b' || ch == 'B') {
		if (t->sel >= 0 && t->sel < fm_count) {
			int rel = t->sel - t->scroll_row * FM_GRID_COLS;
			int col = rel % FM_GRID_COLS;
			int row = rel / FM_GRID_COLS;
			int cx = FM_SIDE_W + 1 + FM_GRID_PADX + col * FM_PITCH_X + FM_CELL_W / 2;
			int cy = FM_TOP_Y + FM_GRID_PADY + row * FM_PITCH_Y + 34;
			fm_bp_open_at(cx, cy);
		}
		return;
	}
	if (ch == 0x7A || ch == 'r') { fm_rename_selected(); return; }
	if (ch == 0x7F || ch == 'x' || ch == 'X') { fm_delete_selected(); return; }
	if (ch == 'n' || ch == 'N') { fm_new_folder(); return; }
	if (ch == '\r' || ch == '\n') { fm_open_selected(); return; }
	if (ch == 'h') { if (t->sel > 0) { t->sel--; fm_ensure_sel_visible(t); } return; }
	if (ch == 'l') { if (t->sel < fm_count - 1) { t->sel++; fm_ensure_sel_visible(t); } return; }
	if (ch == 0x02 || ch == 'k') {
		if (fm_is_music_dir(t->path)) {
			if (t->sel > 0) t->sel--;
			if (t->sel < t->scroll_row) t->scroll_row = t->sel;
		} else {
			if (t->sel >= FM_GRID_COLS) t->sel -= FM_GRID_COLS;
			else if (t->sel > 0) t->sel = 0;
			fm_ensure_sel_visible(t);
		}
		return;
	}
	if (ch == 'j') {
		if (fm_is_music_dir(t->path)) {
			if (t->sel < fm_count - 1) t->sel++;
			if (t->sel >= t->scroll_row + 7) t->scroll_row = t->sel - 6;
		} else {
			if (t->sel + FM_GRID_COLS < fm_count) t->sel += FM_GRID_COLS;
			else if (fm_count > 0) t->sel = fm_count - 1;
			fm_ensure_sel_visible(t);
		}
		return;
	}
}
