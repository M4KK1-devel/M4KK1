/*
 * M4KK1 4P1 - usr/src/cmd/fm/draw.c
 * Description: File Manager Week 2 UI rendering: minimal monochrome ○ ○ ○
 *              titlebar controls, ~/Devel | ~/Music multi-tabs, live Search,
 *              5-place + 5-tag + volume sidebar, 7 Week 2 file/drive icons,
 *              Music Coverflow + track list (4.jpg), and New Bypass floating
 *              local action ring (7.jpg).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "fm.h"

#include "../../lib/ui_symbols.h"
#define M4K_UI_CLIENT
#include "../../lib/ui_text.h"

static void fm_rect(uint32_t *buf, int bw, int x, int y, int w, int h,
                    uint32_t c)
{
	int x0 = x > 0 ? x : 0;
	int y0 = y > 0 ? y : 0;
	int x1 = x + w;
	int y1 = y + h;
	if (x1 > FM_W) x1 = FM_W;
	if (y1 > FM_H) y1 = FM_H;
	if (x0 >= x1 || y0 >= y1) return;
	for (int r = y0; r < y1; r++)
		musr_fill32(buf + (size_t)r * bw + x0, (size_t)(x1 - x0), c);
}

static void fm_px(int x, int y, uint32_t c)
{
	if (x >= 0 && x < FM_W && y >= 0 && y < FM_H)
		fm_buf[(size_t)y * FM_W + x] = c;
}

static void fm_line(int x0, int y0, int x1, int y1, uint32_t c)
{
	int dx = x1 - x0, dy = y1 - y0;
	int sx = dx >= 0 ? 1 : -1, sy = dy >= 0 ? 1 : -1;
	if (dx < 0) dx = -dx;
	if (dy < 0) dy = -dy;
	int err = dx - dy;
	for (;;) {
		fm_px(x0, y0, c);
		if (x0 == x1 && y0 == y1) break;
		int e2 = err * 2;
		if (e2 > -dy) { err -= dy; x0 += sx; }
		if (e2 < dx)  { err += dx; y0 += sy; }
	}
}

static void fm_ring(int cx, int cy, int r, uint32_t c)
{
	int x = r, y = 0, err = 1 - r;
	while (x >= y) {
		fm_px(cx + x, cy + y, c); fm_px(cx + y, cy + x, c);
		fm_px(cx - y, cy + x, c); fm_px(cx - x, cy + y, c);
		fm_px(cx - x, cy - y, c); fm_px(cx - y, cy - x, c);
		fm_px(cx + y, cy - x, c); fm_px(cx + x, cy - y, c);
		y++;
		if (err < 0) err += 2 * y + 1;
		else { x--; err += 2 * (y - x) + 1; }
	}
}

static void fm_char(uint32_t *buf, int bw, int x, int y, char ch, uint32_t fg) {
	char text[2] = {ch, 0};
	musr_ui_text(buf, bw, bw, FM_H, x, y, text, 1, fg, 0);
}

static void fm_str(uint32_t *buf, int bw, int x, int y, const char *s, uint32_t fg) {
	musr_ui_text(buf, bw, bw, FM_H, x, y, s, -1, fg, 0);
}

static void fm_str_bold(uint32_t *buf, int bw, int x, int y, const char *s, uint32_t fg) {
	musr_ui_text(buf, bw, bw, FM_H, x, y, s, -1, fg, 1);
}

static void fm_str_clip(uint32_t *buf, int bw, int x, int y, const char *s,
                        int maxc, uint32_t fg) {
	musr_ui_text(buf, bw, bw, FM_H, x, y, s, maxc, fg, 0);
}

static uint32_t fm_tag_color_rgb(int tag)
{
	if (tag == 1) return UA_RED;
	if (tag == 2) return UA_YELLOW;
	if (tag == 3) return UA_GREEN;
	if (tag == 4) return UA_BLUE;
	if (tag == 5) return UA_ORANGE;
	return UA_LABEL3;
}

/* ── Week 2 Procedural File & Drive Icons (4.jpg: all 7 types) ── */
/** Share the same measured tab extent with pointer hit-testing. */
int fm_tab_width(const struct fm_tab *t) {
	int active = 0;
	for (int i = 0; i < FM_MAX_TABS; ++i)
		if (fm_tabs[i].in_use) active++;
	int cap = active ? (FM_W - 46) / active : 132;
	int width = 24 + musr_ui_measure(fm_tab_label(t));
	if (width < 82) width = 82;
	if (cap > 132) cap = 132;
	return width < cap ? width : cap;
}

static void fm_draw_audio_disc_mini(int cx, int cy, int r)
{
	ua_disc(fm_buf, FM_W, FM_H, cx, cy, r, 0x001B1E26u, 0x00606878u);
	if (r >= 7) fm_ring(cx, cy, r - 3, 0x00343A48u);
	ua_disc(fm_buf, FM_W, FM_H, cx, cy, r / 3, 0x005AC8FAu, 0x00182230u);
	/* Crisp musical note overlay on right edge */
	fm_line(cx + r - 3, cy - r + 2, cx + r - 3, cy + 3, 0x00FFFFFFu);
	fm_line(cx + r - 3, cy - r + 2, cx + r + 2, cy - r + 4, 0x00FFFFFFu);
	ua_disc(fm_buf, FM_W, FM_H, cx + r - 5, cy + 3, 2, 0x00FFFFFFu, 0x001B1E26u);
}

static void fm_draw_doc_base(int x, int y, int w, int h, uint32_t accent)
{
	int dark = (int)ua_theme_id();
	uint32_t bg = dark ? 0x002B303Au : 0x00FAFAFCu;
	uint32_t bd = dark ? 0x00687282u : 0x007C8492u;
	ua_fill_round(fm_buf, FM_W, FM_H, x, y, w, h, 4, bg);
	ua_stroke_round(fm_buf, FM_W, FM_H, x, y, w, h, 4, bd);
	/* Dog-ear fold corner */
	fm_line(x + w - 8, y, x + w - 1, y + 7, bd);
	fm_line(x + w - 8, y, x + w - 8, y + 7, bd);
	fm_line(x + w - 8, y + 7, x + w - 1, y + 7, bd);
	fm_rect(fm_buf, FM_W, x + 3, y + h - 5, w - 6, 2, accent);
}

static void fm_draw_grid_icon(int idx, int x, int y)
{
	struct fm_entry *e = &fm_entries[idx];
	const char *nm = e->name;
	int dark = (int)ua_theme_id();
	int ix = x + 7, iy = y + 5;

	if (e->is_dir) {
		musr_ui_icon(fm_buf, FM_W, FM_H, ix - 3, iy - 2, ui_folder);
		return;
	}

	if (fm_is_pkg_or_archive(nm)) {
		/* 3. Week 2 Zippered Archive icon */
		fm_draw_doc_base(ix + 3, iy + 1, 28, 32, UA_ORANGE);
		int zx = ix + 16;
		fm_rect(fm_buf, FM_W, zx, iy + 3, 2, 24, dark ? 0x007E8898u : 0x005C6470u);
		for (int z = 0; z < 6; z++) {
			int zy = iy + 5 + z * 4;
			fm_rect(fm_buf, FM_W, (z % 2 == 0) ? zx - 3 : zx + 2,
			        zy, 3, 2, dark ? 0x00B8C2D2u : 0x003E4450u);
		}
		ua_fill_round(fm_buf, FM_W, FM_H, zx - 3, iy + 22, 8, 6, 2, UA_ORANGE);
		return;
	}

	if (fm_ends_with(nm, ".md")) {
		/* 4. Week 2 Markdown M-down icon */
		fm_draw_doc_base(ix + 3, iy + 1, 28, 32, UA_BLUE);
		fm_str_bold(fm_buf, FM_W, ix + 8, iy + 13, "M", dark ? 0x00EAEFF6u : 0x00242A34u);
		/* Down arrow beside M */
		int ax = ix + 22;
		fm_line(ax, iy + 12, ax, iy + 21, UA_BLUE);
		fm_line(ax - 3, iy + 18, ax, iy + 21, UA_BLUE);
		fm_line(ax + 3, iy + 18, ax, iy + 21, UA_BLUE);
		return;
	}

	if (fm_ends_with(nm, ".iso")) {
		/* 5. Week 2 Half-disc ISO icon */
		ua_disc(fm_buf, FM_W, FM_H, ix + 25, iy + 17, 11,
		        dark ? 0x007A8698u : 0x00C6CEDCu, 0x00545E6Eu);
		ua_disc(fm_buf, FM_W, FM_H, ix + 25, iy + 17, 4,
		        UA_WINDOW_BG, 0x00545E6Eu);
		fm_draw_doc_base(ix + 2, iy + 2, 22, 30, 0x007C889Cu);
		fm_str_bold(fm_buf, FM_W, ix + 4, iy + 14, "iso",
		            dark ? 0x00E4EBF4u : 0x0028303Cu);
		return;
	}

	if (fm_is_audio(nm)) {
		/* 6. Week 2 Disc + Note audio icon */
		fm_draw_audio_disc_mini(ix + 16, iy + 17, 13);
		return;
	}

	if (fm_ends_with(nm, ".img") || fm_ends_with(nm, ".disk")) {
		/* 7. Week 2 Trapezoid HDD icon */
		musr_ui_icon(fm_buf, FM_W, FM_H, ix-3, iy-2, ui_drive);
		return;
	}

	if (fm_ends_with(nm, ".txt") || fm_ends_with(nm, ".log")
	    || fm_ends_with(nm, ".conf") || fm_ends_with(nm, ".db")) {
		/* 2. Week 2 TXT lined doc icon */
		fm_draw_doc_base(ix + 3, iy + 1, 28, 32, 0x006C7686u);
		fm_str_bold(fm_buf, FM_W, ix + 8, iy + 10, "txt",
		            dark ? 0x00E4EBF4u : 0x00262E3Au);
		fm_rect(fm_buf, FM_W, ix + 7, iy + 20, 18, 1, UA_LABEL3);
		fm_rect(fm_buf, FM_W, ix + 7, iy + 23, 14, 1, UA_LABEL3);
		return;
	}

	/* Code / executable / generic */
	if (fm_ends_with(nm, ".c") || fm_ends_with(nm, ".h")
	    || fm_ends_with(nm, ".4sh") || fm_ends_with(nm, ".py")) {
		fm_draw_doc_base(ix + 3, iy + 1, 28, 32, UA_GREEN);
		fm_str_bold(fm_buf, FM_W, ix + 8, iy + 13, "</>", UA_GREEN);
		return;
	}
	ua_blit_argb32(fm_buf, FM_W, FM_H, x + 8, y + 6, icon_file);
}

/* ── Week 2 New Bypass Floating Local Action Ring (7.jpg) ── */
void fm_bp_node_rect(int i, int *rx, int *ry, int *rw, int *rh)
{
	int cx = fm_bp_x, cy = fm_bp_y;
	if (i == 0) {
		/* Top-left: Terminal */
		*rx = cx - 72; *ry = cy - 42; *rw = 64; *rh = 26;
	} else if (i == 1) {
		/* Top-right: Archive */
		*rx = cx + 10; *ry = cy - 42; *rw = 64; *rh = 26;
	} else {
		/* Bottom-center: Add to Todo */
		*rx = cx - 42; *ry = cy + 20; *rw = 84; *rh = 26;
	}
}

static void fm_draw_bypass_ring(void)
{
	if (!fm_bp_open) return;
	int dark = (int)ua_theme_id();
	int cx = fm_bp_x, cy = fm_bp_y;

	/* Translucent local halo right around the target file */
	fm_ring(cx, cy, 34, UA_BLUE);
	fm_ring(cx, cy, 33, dark ? 0x003C5880u : 0x0088B8F0u);
	ua_disc(fm_buf, FM_W, FM_H, cx, cy, 5, UA_BLUE, 0x00FFFFFFu);

	static const char *const lbls[3] = { "Term", "Zip", "Add Todo" };
	for (int i = 0; i < 3; i++) {
		int rx, ry, rw, rh;
		fm_bp_node_rect(i, &rx, &ry, &rw, &rh);
		fm_line(cx, cy, rx + rw / 2, ry + rh / 2,
		        dark ? 0x00486898u : 0x0092BCECu);
		ua_fill_round_a(fm_buf, FM_W, FM_H, rx + 2, ry + 3, rw, rh, 8,
		                0x00000000u, 85);
		ua_fill_round(fm_buf, FM_W, FM_H, rx, ry, rw, rh, 8,
		              dark ? 0x00242A36u : 0x00FFFFFFu);
		ua_stroke_round(fm_buf, FM_W, FM_H, rx, ry, rw, rh, 8, UA_BLUE);

		/* Compact icon badge inside each Bypass satellite pill */
		if (i == 0) {
			/* >_ Terminal icon */
			ua_fill_round(fm_buf, FM_W, FM_H, rx + 5, ry + 5, 16, 16, 3,
			              0x00181C24u);
			fm_str(fm_buf, FM_W, rx + 7, ry + 10, ">_", 0x004AE880u);
			fm_str_bold(fm_buf, FM_W, rx + 25, ry + 9, lbls[i], UA_LABEL);
		} else if (i == 1) {
			/* Zipper Archive icon */
			ua_fill_round(fm_buf, FM_W, FM_H, rx + 5, ry + 5, 16, 16, 3,
			              UA_ORANGE);
			fm_rect(fm_buf, FM_W, rx + 12, ry + 7, 2, 12, 0x00FFFFFFu);
			fm_rect(fm_buf, FM_W, rx + 10, ry + 9, 2, 2, 0x00FFFFFFu);
			fm_rect(fm_buf, FM_W, rx + 14, ry + 12, 2, 2, 0x00FFFFFFu);
			fm_str_bold(fm_buf, FM_W, rx + 26, ry + 9, lbls[i], UA_LABEL);
		} else {
			/* Checkmark card: Add to Todo */
			ua_fill_round(fm_buf, FM_W, FM_H, rx + 5, ry + 5, 16, 16, 3,
			              UA_GREEN);
			fm_line(rx + 8, ry + 13, rx + 11, ry + 16, 0x00FFFFFFu);
			fm_line(rx + 11, ry + 16, rx + 17, ry + 9, 0x00FFFFFFu);
			fm_str_bold(fm_buf, FM_W, rx + 25, ry + 9, lbls[i], UA_LABEL);
		}
	}
}

/* ── Manuscript Context Menu (5 icon buttons + actions) ── */
static void fm_draw_ctx_menu(void)
{
	if (!fm_ctx_open) return;
	int mx = fm_ctx_x, my = fm_ctx_y;
	int n_items = fm_ctx_item_count();
	int mh = FM_CTX_ICON_H + 10 + n_items * FM_CTX_ITEM_H + 6;

	ua_fill_round_a(fm_buf, FM_W, FM_H, mx + 2, my + 3, FM_CTX_W, mh,
	                UA_R_MENU, 0x00000000u, 75);
	ua_fill_round(fm_buf, FM_W, FM_H, mx, my, FM_CTX_W, mh,
	              UA_R_MENU, UA_MAT_MENU);
	ua_stroke_round(fm_buf, FM_W, FM_H, mx, my, FM_CTX_W, mh,
	                UA_R_MENU, UA_SEP_STRONG);

	/* Top row: 5 compact SF Symbol icon buttons (Cut | Bypass | Copy | Rename | Delete) */
	static const char *const ic_lbl[5] = { "Cut", "Byp", "Cpy", "Ren", "Del" };
	static const int ic_sf[5] = { SF_XMARK, SF_SHARE, SF_DOCUMENT, SF_PENCIL, SF_TRASH };
	int bw = 31, gap = 3, bx0 = mx + 5, by = my + 5;
	for (int i = 0; i < 5; i++) {
		int x = bx0 + i * (bw + gap);
		uint32_t bg = (i == 4) ? (shm_ui_theme() ? 0x004A2220u : 0x00FFE8E6u)
		                       : UA_FILL3;
		ua_fill_round(fm_buf, FM_W, FM_H, x, by, bw, 25, 5, bg);
		uint32_t ic_c = (i == 4) ? UA_RED : (i == 1 ? UA_BLUE : UA_LABEL);
		sf_draw(fm_buf, FM_W, FM_H, x + 9, by + 1, ic_sf[i], ic_c);
		fm_str(fm_buf, FM_W, x + 7, by + 15, ic_lbl[i],
		       (i == 4) ? UA_RED : UA_LABEL2);
	}

	ua_hline(fm_buf, FM_W, FM_H, mx + 6, my + FM_CTX_ICON_H + 3,
	         FM_CTX_W - 12, UA_SEP);

	static const char *const pkg_items[4] = {
		"Install", "Extract", "Open as...", "Bypass Ring"
	};
	static const char *const reg_items[4] = {
		"Open", "Edit (Altr)", "Properties", "Paste"
	};
	const char *const *items = fm_ctx_pkg ? pkg_items : reg_items;
	int iy0 = my + FM_CTX_ICON_H + 8;
	for (int i = 0; i < n_items; i++) {
		int iy = iy0 + i * FM_CTX_ITEM_H;
		if (i == 0 && fm_ctx_pkg) {
			ua_fill_round(fm_buf, FM_W, FM_H, mx + 6, iy,
			              FM_CTX_W - 12, FM_CTX_ITEM_H - 2, 4, UA_BLUE);
			fm_str_bold(fm_buf, FM_W, mx + 12, iy + 6, items[i],
			            UA_LABEL_ON_BLUE);
		} else {
			fm_str(fm_buf, FM_W, mx + 12, iy + 6, items[i], UA_LABEL);
			if (fm_ctx_pkg && i >= 2)
				fm_char(fm_buf, FM_W, mx + FM_CTX_W - 16, iy + 6, '>', UA_LABEL3);
		}
	}
}

/* ── Properties Card Modal (supports all 5 Week 2 tags) ── */
static void fm_draw_props(void)
{
	struct fm_tab *t = &fm_tabs[fm_cur_tab];
	if (!fm_props_open || fm_props_idx < 0 || fm_props_idx >= fm_count) return;
	struct fm_entry *e = &fm_entries[fm_props_idx];
	int pw = 276, ph = 158;
	int px = FM_SIDE_W + (FM_W - FM_SIDE_W - pw) / 2;
	int py = FM_TOP_Y + 56;

	ua_fill_round_a(fm_buf, FM_W, FM_H, px + 3, py + 4, pw, ph,
	                UA_R_POPUP, 0x00000000u, 80);
	ua_fill_round(fm_buf, FM_W, FM_H, px, py, pw, ph,
	              UA_R_POPUP, UA_MAT_POPUP);
	ua_stroke_round(fm_buf, FM_W, FM_H, px, py, pw, ph,
	                UA_R_POPUP, UA_SEP_STRONG);

	fm_str_bold(fm_buf, FM_W, px + 12, py + 10, "Properties", UA_LABEL);
	fm_str(fm_buf, FM_W, px + pw - 24, py + 10, "[x]", UA_LABEL2);
	ua_hline(fm_buf, FM_W, FM_H, px + 10, py + 24, pw - 20, UA_SEP);

	fm_str(fm_buf, FM_W, px + 12, py + 32, "Name:", UA_LABEL2);
	fm_str_clip(fm_buf, FM_W, px + 54, py + 32, e->name, 33, UA_LABEL);

	char fp[200];
	fm_full_path(t, e->name, fp, sizeof(fp));
	fm_str(fm_buf, FM_W, px + 12, py + 48, "Path:", UA_LABEL2);
	fm_str_clip(fm_buf, FM_W, px + 54, py + 48, fp, 33, UA_LABEL);

	const char *typ = e->is_dir ? "Directory"
	                : (fm_is_pkg_or_archive(e->name) ? "Archive / Package"
	                : (fm_is_audio(e->name) ? "Audio Track" : "Regular File"));
	fm_str(fm_buf, FM_W, px + 12, py + 64, "Type:", UA_LABEL2);
	fm_str(fm_buf, FM_W, px + 54, py + 64, typ, UA_LABEL);

	char szb[20];
	fm_u32_to_str(e->size, szb);
	fm_str(fm_buf, FM_W, px + 12, py + 80, "Size:", UA_LABEL2);
	fm_str(fm_buf, FM_W, px + 54, py + 80, szb, UA_LABEL);
	fm_str(fm_buf, FM_W, px + 54 + musr_ui_measure(szb) + 6, py + 80,
	       "bytes", UA_LABEL3);

	fm_str(fm_buf, FM_W, px + 12, py + 104, "Tag:", UA_LABEL2);
	static const char *const tl[6] = { "Off", "R", "Y", "G", "B", "O" };
	for (int k = 0; k < 6; k++) {
		int bx = px + 50 + k * 36;
		uint32_t bg = (e->tag == k)
		              ? (k == 0 ? UA_BLUE : fm_tag_color_rgb(k))
		              : UA_FILL3;
		ua_fill_round(fm_buf, FM_W, FM_H, bx, py + 99, 32, 18, 4, bg);
		fm_str(fm_buf, FM_W, bx + (k == 0 ? 7 : 13), py + 104, tl[k],
		       (e->tag == k) ? UA_LABEL_ON_BLUE : UA_LABEL);
	}

	fm_str(fm_buf, FM_W, px + 12, py + 134,
	       "Double right-click any file for New Bypass", UA_LABEL3);
}

/* ── Week 2 Music Directory Coverflow + Track List (4.jpg bottom) ── */
static void fm_draw_music_pane(struct fm_tab *t, int lx0, int lw, int body_h)
{
	int dark = (int)ua_theme_id();

	/* Top fanned Coverflow album strip */
	int cf_x = lx0 + 8;
	int cf_y = FM_TOP_Y + 6;
	int cf_w = lw - 16;
	int cf_h = 90;
	ua_fill_round(fm_buf, FM_W, FM_H, cf_x, cf_y, cf_w, cf_h, 6,
	              dark ? 0x0014171Eu : 0x001C202Au);
	ua_stroke_round(fm_buf, FM_W, FM_H, cf_x, cf_y, cf_w, cf_h, 6,
	                dark ? 0x002E3442u : 0x00343B4Au);

	int cx = cf_x + cf_w / 2;
	int cy = cf_y + cf_h / 2;
	static const uint32_t alb_col[5] = {
		0x00141824u, 0x002A1E3Cu, 0x00163038u, 0x0034241Cu, 0x001E283Cu
	};

	/* Flanking side album covers */
	for (int s = 2; s >= 1; s--) {
		int cw = (s == 1) ? 44 : 32;
		int ch = (s == 1) ? 58 : 44;
		int dx = (s == 1) ? 72 : 112;
		int lc = (fm_music_cover - s + 5) % 5;
		int rc = (fm_music_cover + s) % 5;
		ua_fill_round(fm_buf, FM_W, FM_H, cx - dx - cw / 2, cy - ch / 2,
		              cw, ch, 3, alb_col[lc]);
		ua_stroke_round(fm_buf, FM_W, FM_H, cx - dx - cw / 2, cy - ch / 2,
		                cw, ch, 3, 0x00464E60u);
		ua_fill_round(fm_buf, FM_W, FM_H, cx + dx - cw / 2, cy - ch / 2,
		              cw, ch, 3, alb_col[rc]);
		ua_stroke_round(fm_buf, FM_W, FM_H, cx + dx - cw / 2, cy - ch / 2,
		                cw, ch, 3, 0x00464E60u);
	}

	/* Center featured prism cover (Dark Side of the Moon) */
	int mw = 68, mh = 68;
	ua_fill_round(fm_buf, FM_W, FM_H, cx - mw / 2, cy - mh / 2,
	              mw, mh, 4, alb_col[fm_music_cover % 5]);
	ua_stroke_round(fm_buf, FM_W, FM_H, cx - mw / 2, cy - mh / 2,
	                mw, mh, 4, 0x008898B8u);
	/* Prism beam + triangle + rainbow spectrum */
	fm_line(cx - 32, cy + 4, cx - 8, cy, 0x00FFFFFFu);
	fm_line(cx, cy - 16, cx - 15, cy + 12, 0x00E8F0FFu);
	fm_line(cx, cy - 16, cx + 15, cy + 12, 0x00E8F0FFu);
	fm_line(cx - 15, cy + 12, cx + 15, cy + 12, 0x00E8F0FFu);
	static const uint32_t spec[5] = {
		0x00FF3B30u, 0x00FF9500u, 0x00FFCC00u, 0x0034C759u, 0x000A84FFu
	};
	for (int k = 0; k < 5; k++)
		fm_line(cx + 8, cy - 2 + k, cx + 31, cy - 6 + k * 4, spec[k]);

	/* Subtle left/right arrows inside Coverflow strip */
	fm_char(fm_buf, FM_W, cf_x + 8, cy - 3, '<', 0x009AA4B8u);
	fm_char(fm_buf, FM_W, cf_x + cf_w - 14, cy - 3, '>', 0x009AA4B8u);

	/* Track list table below Coverflow */
	int ty0 = cf_y + cf_h + 6;
	int th = (FM_TOP_Y + body_h) - ty0;
	int row_h = 26;
	int max_rows = th / row_h;
	if (max_rows < 1) max_rows = 1;

	/* Column header hairline */
	fm_str(fm_buf, FM_W, lx0 + 34, ty0, "Title", UA_LABEL3);
	fm_str(fm_buf, FM_W, lx0 + 232, ty0, "Fmt", UA_LABEL3);
	fm_str(fm_buf, FM_W, lx0 + 278, ty0, "Artist", UA_LABEL3);
	fm_str(fm_buf, FM_W, lx0 + 372, ty0, "Size", UA_LABEL3);
	ua_hline(fm_buf, FM_W, FM_H, lx0 + 8, ty0 + 10, lw - 16, UA_SEP);

	int list_y = ty0 + 13;
	max_rows = ((FM_TOP_Y + body_h) - list_y) / row_h;
	for (int r = 0; r < max_rows && t->scroll_row + r < fm_count; r++) {
		int idx = t->scroll_row + r;
		int ry = list_y + r * row_h;
		int sel = (idx == t->sel);
		if (sel) {
			ua_fill_round_grad(fm_buf, FM_W, FM_H, lx0 + 6, ry, lw - 12,
			                   row_h - 2, 5, UA_AQUA_TOP, UA_AQUA_BOT,
			                   0x00265EA2u, 80);
		} else if (r % 2 == 1) {
			fm_rect(fm_buf, FM_W, lx0 + 6, ry, lw - 12, row_h - 2,
			        dark ? 0x00242730u : 0x00F4F6FAu);
		}

		/* Disc + note thumbnail */
		fm_draw_audio_disc_mini(lx0 + 18, ry + 12, 8);

		/* Track title (strip .mp3/.wav suffix visually for clean Music look) */
		char disp[32];
		musr_strncpy(disp, fm_entries[idx].name, sizeof(disp) - 1);
		disp[sizeof(disp) - 1] = '\0';
		int dl = fm_strlen(disp);
		if (dl > 4 && disp[dl - 4] == '.') disp[dl - 4] = '\0';
		fm_str_clip(fm_buf, FM_W, lx0 + 34, ry + 8, disp, 31,
		            sel ? UA_LABEL_ON_BLUE : FM_COL_TEXT);

		/* Format badge */
		const char *fmt = fm_ends_with(fm_entries[idx].name, ".wav") ? ".WAV"
		                : (fm_ends_with(fm_entries[idx].name, ".pcm") ? ".PCM"
		                                                              : ".MP3");
		fm_str(fm_buf, FM_W, lx0 + 232, ry + 8, fmt,
		       sel ? 0x00CFE8FFu : UA_LABEL2);

		/* Artist / Real VFS WAV/ID3 metadata */
		const char *art = fm_entries[idx].artist[0] ? fm_entries[idx].artist
		                : (fm_music_virtual ? "Pink Floyd" : "VFS Audio");
		fm_str_clip(fm_buf, FM_W, lx0 + 278, ry + 8, art, 14,
		            sel ? 0x00CFE8FFu : UA_LABEL2);

		/* Size in MB (tenths, pure 32-bit math) */
		uint32_t mb10 = (fm_entries[idx].size + 50000u) / 100000u;
		char sb[16];
		char num[10];
		fm_u32_to_str(mb10 / 10u, num);
		int k = 0;
		for (int q = 0; num[q]; q++) sb[k++] = num[q];
		sb[k++] = '.';
		sb[k++] = (char)('0' + (mb10 % 10u));
		sb[k++] = ' '; sb[k++] = 'M'; sb[k++] = 'B'; sb[k] = '\0';
		fm_str(fm_buf, FM_W, lx0 + 372, ry + 8, sb,
		       sel ? UA_LABEL_ON_BLUE : UA_LABEL3);
	}
}

/* ── Main Render ── */
void fm_render(void)
{
	struct fm_tab *t = &fm_tabs[fm_cur_tab];
	int dark = (int)ua_theme_id();

	/* Titlebar with minimal monochrome ○ ○ ○ controls (zero macOS colored traffic lights) */
	ua_aqua_titlebar(fm_buf, FM_W, FM_H, 0, 0, FM_W, FM_TITLE_H);
	for (int i = 0; i < 3; i++)
		ua_traffic_light(fm_buf, FM_W, FM_H, UA_TRAFFIC_X0+i*UA_TRAFFIC_GAP,
				 FM_TITLE_H/2, UA_TRAFFIC_R, i);
	fm_str_bold(fm_buf, FM_W, (FM_W-musr_ui_size("Files",1))/2,
		    FM_TITLE_H/2-4, "Files", UA_LABEL);

	/* Multi-tab strip (4.jpg: ~/Devel | ~/Music + v) */
	fm_rect(fm_buf, FM_W, 0, FM_TITLE_H, FM_W, FM_TAB_H, FM_COL_TAB);
	int tx = 0;
	for (int i = 0; i < FM_MAX_TABS; i++) {
		if (!fm_tabs[i].in_use) continue;
		const char *lbl = fm_tab_label(&fm_tabs[i]);
		int tw = fm_tab_width(&fm_tabs[i]);
		fm_rect(fm_buf, FM_W, tx, FM_TITLE_H + 1, tw - 1, FM_TAB_H - 1,
		        (i == fm_cur_tab) ? FM_COL_TABSEL : FM_COL_TAB);
		if (i == fm_cur_tab)
			fm_rect(fm_buf, FM_W, tx, FM_TITLE_H, tw - 1, 2, UA_BLUE);
		musr_ui_label(fm_buf,FM_W,FM_W,FM_H,tx+9,FM_TITLE_H+7,lbl,tw-16,
			      i == fm_cur_tab ? FM_COL_TEXT : UA_LABEL2, i == fm_cur_tab);
		tx += tw;
		if (tx >= FM_W - 46) break;
	}
	ua_fill_round(fm_buf, FM_W, FM_H, FM_W - 42, FM_TITLE_H + 3,
	              18, 16, 4, UA_FILL3);
	fm_char(fm_buf, FM_W, FM_W - 36, FM_TITLE_H + 7, '+', UA_LABEL);
	ua_fill_round(fm_buf, FM_W, FM_H, FM_W - 22, FM_TITLE_H + 3,
	              18, 16, 4, UA_FILL3);
	fm_char(fm_buf, FM_W, FM_W - 16, FM_TITLE_H + 7, 'v', UA_LABEL2);

	/* Top navigation, breadcrumb & Search bar (4.jpg) */
	int ay = FM_TITLE_H + FM_TAB_H;
	ua_aqua_toolbar(fm_buf, FM_W, FM_H, 0, ay, FM_W, FM_ADDR_H);

	int tab = fm_cur_tab;
	int can_back = fm_hist_cur[tab] > 0;
	int can_fwd = fm_hist_cur[tab] < fm_hist_len[tab] - 1;
	int by = ay + 4;

	ua_fill_round_grad(fm_buf, FM_W, FM_H, 6, by, 18, 18, 4,
	                   dark ? 0x003C4048u : 0x00FDFDFEu,
	                   dark ? 0x002C2F36u : 0x00E2E2E6u, UA_SEP_STRONG, 120);
	sf_draw(fm_buf, FM_W, FM_H, 8, by + 2, SF_CHEVRON_LEFT, can_back ? UA_LABEL : UA_LABEL4);
	ua_fill_round_grad(fm_buf, FM_W, FM_H, 26, by, 18, 18, 4,
	                   dark ? 0x003C4048u : 0x00FDFDFEu,
	                   dark ? 0x002C2F36u : 0x00E2E2E6u, UA_SEP_STRONG, 120);
	sf_draw(fm_buf, FM_W, FM_H, 28, by + 2, SF_CHEVRON_RIGHT, can_fwd ? UA_LABEL : UA_LABEL4);
	ua_fill_round_grad(fm_buf, FM_W, FM_H, 46, by, 18, 18, 4,
	                   dark ? 0x003C4048u : 0x00FDFDFEu,
	                   dark ? 0x002C2F36u : 0x00E2E2E6u, UA_SEP_STRONG, 120);
	fm_char(fm_buf, FM_W, 52, by + 5, '^', UA_LABEL);

	int path_x = 70;
	int path_w = 308;
	ua_fill_round(fm_buf, FM_W, FM_H, path_x, by, path_w, 18, 5,
	              fm_addr_edit ? UA_WINDOW_BG : UA_WELL);
	if (fm_addr_edit) {
		ua_stroke_round(fm_buf, FM_W, FM_H, path_x, by, path_w, 18, 5, UA_BLUE);
		fm_str_clip(fm_buf, FM_W, path_x + 6, by + 5, fm_addr_buf,
		            (path_w - 12) / 6, UA_LABEL);
	} else {
		fm_char(fm_buf, FM_W, path_x + 6, by + 5, '/', UA_LABEL2);
		int x = path_x + 14;
		const char *p = t->path;
		while (*p && x < path_x + path_w - 18) {
			while (*p == '/') p++;
			const char *seg = p;
			while (*p && *p != '/') p++;
			int slen = (int)(p - seg);
			if (slen > 0) {
				char part[256];
				if (slen >= (int)sizeof(part)) break;
				for (int q = 0; q < slen; q++) part[q] = seg[q];
				part[slen] = 0;
				int room = path_x + path_w - x - 6;
				musr_ui_label(fm_buf,FM_W,FM_W,FM_H,x,by+5,part,room,UA_BLUE,0);
				x += musr_ui_measure(part);
				if (x > path_x + path_w - 16) break;
				const char *nxt = p;
				while (*nxt == '/') nxt++;
				if (*nxt)
					fm_char(fm_buf, FM_W, x + 1, by + 5, '>', UA_LABEL3);
				x += 8;
			}
		}
	}

	/* Live Search box (4.jpg) */
	int sx = 384, sw = 104;
	ua_fill_round(fm_buf, FM_W, FM_H, sx, by, sw, 18, 8,
	              fm_search_edit ? UA_WINDOW_BG : UA_WELL);
	ua_stroke_round(fm_buf, FM_W, FM_H, sx, by, sw, 18, 8,
	                fm_search_edit ? UA_BLUE : UA_SEP);
	fm_ring(sx + 9, by + 8, 3, UA_LABEL3);
	fm_line(sx + 11, by + 10, sx + 14, by + 13, UA_LABEL3);
	if (fm_search_buf[0]) {
		fm_str_clip(fm_buf, FM_W, sx + 18, by + 5, fm_search_buf, 13, UA_LABEL);
	} else {
		fm_str(fm_buf, FM_W, sx + 18, by + 5, "Search", UA_LABEL3);
	}

	ua_fill_round(fm_buf, FM_W, FM_H, FM_W - 66, by, 32, 18, 4, UA_FILL3);
	fm_str(fm_buf, FM_W, FM_W - 62, by + 5, "+Dir", UA_LABEL);
	ua_fill_round(fm_buf, FM_W, FM_H, FM_W - 30, by, 24, 18, 4,
	              fm_ctx_open ? UA_BLUE : UA_FILL3);
	fm_str(fm_buf, FM_W, FM_W - 26, by + 5, "...",
	       fm_ctx_open ? UA_LABEL_ON_BLUE : UA_LABEL);

	/* Left Sidebar (4.jpg: 5 Places + 5 Color Tags + volume) */
	int body_h = FM_H - FM_TOP_Y - FM_STATUS_H;
	ua_vgrad_rect(fm_buf, FM_W, FM_H, 0, FM_TOP_Y, FM_SIDE_W, body_h,
	              dark ? 0x20293a : 0xf2f6ff,
	              dark ? 0x171f30 : 0xe9f0fa);
	ua_vline(fm_buf, FM_W, FM_H, FM_SIDE_W, FM_TOP_Y, body_h,
	         UA_SEP);

	static const char *const nav_lbls[5] = {
		"Home", "Downloads", "Devel", "Documents", "Music"
	};
	static const int nav_sf[5] = {
		SF_HOUSE, SF_FOLDER, SF_FOLDER, SF_DOCUMENT, SF_MUSIC
	};
	const char *nav_paths[5] = {
		fm_home_dir, "/export/downloads", "/export", "/export/docs", "/export/music"
	};
	for (int i = 0; i < 5; i++) {
		int ny = FM_TOP_Y + 6 + i * 20;
		int active = (fm_tag_filter == 0) && fm_streq(t->path, nav_paths[i]);
		if (active)
			ua_fill_round(fm_buf, FM_W, FM_H, 5, ny, FM_SIDE_W-10, 18, 6,
				      dark ? 0x234362 : 0xd2e6ff);
		uint32_t color = active ? (dark ? 0x94dcff : 0x1255a8) : UA_LABEL;
		sf_draw(fm_buf, FM_W, FM_H, 8, ny+2, nav_sf[i], active ? color : UA_BLUE);
		musr_ui_label(fm_buf,FM_W,FM_W,FM_H,25,ny+5,nav_lbls[i],FM_SIDE_W-30,color,active);
	}

	int tgy = FM_TOP_Y + 114;
	ua_hline(fm_buf, FM_W, FM_H, 8, tgy - 4, FM_SIDE_W - 16, UA_SEP);
	static const char *const tag_lbls[5] = {
		"Red", "Yellow", "Green", "Blue", "Orange"
	};
	for (int i = 0; i < 5; i++) {
		int ry = tgy + i * 19;
		int tid = i + 1;
		if (fm_tag_filter == tid)
			ua_fill_round(fm_buf, FM_W, FM_H, 5, ry, FM_SIDE_W - 10, 17,
			              4, UA_BLUE_TINT2);
		uint32_t col = fm_tag_color_rgb(tid);
		ua_disc(fm_buf, FM_W, FM_H, 15, ry + 8, 4, col, col);
		fm_str(fm_buf, FM_W, 25, ry + 5, tag_lbls[i], UA_LABEL);
	}

	/* Bottom Sidebar: volume card with trapezoid HDD icon (4.jpg) */
	int dy = FM_TOP_Y + 218;
	ua_hline(fm_buf, FM_W, FM_H, 8, dy - 4, FM_SIDE_W - 16, UA_SEP);
	int root_active = (fm_tag_filter == 0) && fm_streq(t->path, "/");
	ua_fill_round(fm_buf, FM_W, FM_H, 6, dy + 2, FM_SIDE_W - 12, 84, 6,
	              root_active ? UA_BLUE_TINT : (dark ? 0x0020242Cu : 0x00F4F7FAu));
	ua_stroke_round(fm_buf, FM_W, FM_H, 6, dy + 2, FM_SIDE_W - 12, 84, 6,
	                root_active ? UA_BLUE : UA_SEP);
	musr_ui_icon(fm_buf, FM_W, FM_H, (FM_SIDE_W-40)/2, dy+3, ui_drive);
	{
		char dlbl[20];
		char gb[12];
		uint32_t value = fm_disk_kib;
		const char *unit = " KiB";
		if (value >= 1024) { value /= 1024; unit = " MiB"; }
		if (value >= 1024) { value /= 1024; unit = " GiB"; }
		int k = 0;
		if (value) {
			fm_u32_to_str(value, gb);
			for (int q = 0; gb[q]; q++) dlbl[k++] = gb[q];
		} else unit = "Unavailable";
		while (*unit) dlbl[k++] = *unit++;
		dlbl[k] = '\0';
		fm_str_bold(fm_buf, FM_W, 56 - musr_ui_size(dlbl, 1) / 2, dy + 46, dlbl, UA_LABEL);
	}
	/* Capacity gauge */
	ua_fill_round(fm_buf, FM_W, FM_H, 16, dy + 62, 78, 6, 3,
	              dark ? 0x0014171Eu : 0x00D8DEE8u);
	int fill_w = (int)((78u * fm_disk_pct) / 100u);
	if (fm_disk_pct && fill_w < 1) fill_w = 1;
	if (fill_w > 78) fill_w = 78;
	if (fill_w) ua_fill_round(fm_buf, FM_W, FM_H, 16, dy + 62, fill_w, 6, fill_w < 6 ? 0 : 3, UA_BLUE);
	fm_str(fm_buf, FM_W, 24, dy + 72, "Root volume", UA_LABEL3);

	/* Main Pane */
	int lx0 = FM_SIDE_W + 1;
	int lw = FM_W - lx0;
	fm_rect(fm_buf, FM_W, lx0, FM_TOP_Y, lw, body_h, FM_COL_BODY);

	if (fm_preview) {
		fm_str_bold(fm_buf, FM_W, lx0 + 10, FM_TOP_Y + 8,
		            fm_preview_title, UA_BLUE);
		int y0 = FM_TOP_Y + 24;
		for (int i = 0; i < fm_preview_count; i++)
			fm_str(fm_buf, FM_W, lx0 + 10, y0 + i * 12,
			       fm_preview_lines[i], FM_COL_TEXT);
		fm_str(fm_buf, FM_W, lx0 + 10, FM_H - FM_STATUS_H - 14,
		       "Esc or click to return", UA_LABEL3);
	} else if (fm_is_music_dir(t->path)) {
		fm_draw_music_pane(t, lx0, lw, body_h);
	} else {
		int start_idx = t->scroll_row * FM_GRID_COLS;
		int max_vis = FM_GRID_COLS * FM_GRID_ROWS;
		for (int k = 0; k < max_vis && start_idx + k < fm_count; k++) {
			int idx = start_idx + k;
			int col = k % FM_GRID_COLS;
			int row = k / FM_GRID_COLS;
			int cx = lx0 + FM_GRID_PADX + col * FM_PITCH_X;
			int cy = FM_TOP_Y + FM_GRID_PADY + row * FM_PITCH_Y;
			int sel = (idx == t->sel);

			if (sel)
				ua_fill_round(fm_buf, FM_W, FM_H, cx, cy, FM_CELL_W, FM_CELL_H,
					      10, dark ? 0x213e5c : 0xe0efff);

			fm_draw_grid_icon(idx, cx + (FM_CELL_W - 48) / 2, cy + 6);

			if (fm_entries[idx].tag >= 1 && fm_entries[idx].tag <= 5) {
				uint32_t tc = fm_tag_color_rgb(fm_entries[idx].tag);
				ua_disc(fm_buf, FM_W, FM_H, cx + FM_CELL_W - 10, cy + 10,
				        4, tc, tc);
			}

			const char *lbl = fm_entries[idx].name;
			int lw_px = musr_ui_size(lbl, sel);
			if (lw_px > FM_CELL_W-8) lw_px = FM_CELL_W-8;
			int tx_lbl = cx+(FM_CELL_W-lw_px)/2;
			musr_ui_label(fm_buf,FM_W,FM_W,FM_H,tx_lbl,cy+55,lbl,
				      FM_CELL_W-8,sel ? (dark ? 0x93d9ff : 0x124f9a) : FM_COL_TEXT,sel);

			char sub[16];
			if (fm_entries[idx].is_dir) {
				musr_strncpy(sub, "Folder", 7);
			} else if (fm_is_pkg_or_archive(fm_entries[idx].name)) {
				musr_strncpy(sub, "Archive", 8);
			} else {
				fm_u32_to_str(fm_entries[idx].size, sub);
				int sl = fm_strlen(sub);
				sub[sl] = ' '; sub[sl + 1] = 'B'; sub[sl + 2] = '\0';
			}
			int sw_px = musr_ui_measure(sub);
			fm_str(fm_buf, FM_W, cx + (FM_CELL_W - sw_px) / 2,
			       cy + 72, sub, UA_LABEL2);
		}

		int total_rows = (fm_count + FM_GRID_COLS - 1) / FM_GRID_COLS;
		if (total_rows > FM_GRID_ROWS) {
			ua_fill_round(fm_buf, FM_W, FM_H, FM_W - 20, FM_TOP_Y + 6,
			              16, 16, 4, t->scroll_row > 0 ? UA_FILL3 : UA_FILL4);
			fm_char(fm_buf, FM_W, FM_W - 15, FM_TOP_Y + 10, '^', UA_LABEL2);
			ua_fill_round(fm_buf, FM_W, FM_H, FM_W - 20, FM_H - FM_STATUS_H - 22,
			              16, 16, 4,
			              t->scroll_row + FM_GRID_ROWS < total_rows ? UA_FILL3 : UA_FILL4);
			fm_char(fm_buf, FM_W, FM_W - 15, FM_H - FM_STATUS_H - 18, 'v', UA_LABEL2);
		}

		if (fm_count == 0) {
			int cy = FM_TOP_Y + body_h / 2 - 16;
			const char *t1 = fm_search_buf[0] ? "No matching files"
			               : (fm_tag_filter ? "No tagged files here"
			                                : "This folder is empty");
			const char *t2 = fm_search_buf[0] ? "Press Esc to clear search"
			               : (fm_tag_filter ? "Click tag again to clear filter"
			                                : "Click +Dir to create a folder");
			fm_str_bold(fm_buf, FM_W, lx0 + (lw - musr_ui_size(t1,1)) / 2,
			            cy, t1, UA_LABEL2);
			fm_str(fm_buf, FM_W, lx0 + (lw - musr_ui_measure(t2)) / 2,
			       cy + 16, t2, UA_LABEL3);
		}
	}

	fm_draw_ctx_menu();
	fm_draw_bypass_ring();
	fm_draw_props();

	/* Floating drag-and-drop ghost pill */
	if (fm_drag_moved && fm_drag_idx >= 0 && fm_drag_idx < fm_count) {
		int gx = fm_drag_cx + 8;
		int gy = fm_drag_cy - 10;
		if (gx > FM_W - 116) gx = FM_W - 116;
		if (gy < FM_TITLE_H + 2) gy = FM_TITLE_H + 2;
		if (gy > FM_H - FM_STATUS_H - 22) gy = FM_H - FM_STATUS_H - 22;
		ua_fill_round_a(fm_buf, FM_W, FM_H, gx + 2, gy + 2, 108, 20, 6, 0x00000000u, 80);
		ua_fill_round(fm_buf, FM_W, FM_H, gx, gy, 108, 20, 6, UA_BLUE);
		fm_str_clip(fm_buf, FM_W, gx + 6, gy + 6, fm_entries[fm_drag_idx].name, 16,
		            UA_LABEL_ON_BLUE);
	}

	/* Status bar */
	int sy = FM_H - FM_STATUS_H;
	ua_vgrad_rect(fm_buf, FM_W, FM_H, 0, sy, FM_W, FM_STATUS_H,
	              dark ? 0x002C2F36u : 0x00F5F5F5u,
	              dark ? 0x0022252Au : 0x00E8E8EAu);
	ua_hline(fm_buf, FM_W, FM_H, 0, sy, FM_W, dark ? 0x00181A1Eu : 0x00B4B4B8u);
	ua_span(fm_buf, FM_W, FM_H, 0, sy + 1, FM_W, 0x00FFFFFFu, dark ? 18 : 200);
	if (fm_op_mode) {
		fm_rect(fm_buf, FM_W, 0, sy + 1, FM_W, FM_STATUS_H - 1, UA_BLUE_TINT);
		const char *pr = (fm_op_mode == 1) ? "Rename: " : "New folder: ";
		fm_str_bold(fm_buf, FM_W, 8, sy + 5, pr, UA_BLUE);
		fm_str(fm_buf, FM_W, 8 + musr_ui_size(pr,1), sy + 5, fm_op_buf, UA_LABEL);
	} else {
		char st[56];
		char nbuf[12];
		fm_u32_to_str((uint32_t)fm_count, nbuf);
		int k = 0;
		for (int i = 0; nbuf[i]; i++) st[k++] = nbuf[i];
		if (fm_truncated) st[k++] = '+';
		const char *s1 = " items";
		while (*s1) st[k++] = *s1++;
		st[k] = '\0';
		fm_str(fm_buf, FM_W, 8, sy + 5, st, UA_LABEL2);

		if (fm_toast[0] && musr_sc_uptime() < fm_toast_until) {
			fm_str_bold(fm_buf, FM_W, FM_W - musr_ui_size(fm_toast,1) - 10,
			            sy + 5, fm_toast, UA_BLUE);
		} else {
			fm_str(fm_buf, FM_W, FM_W - 228, sy + 5,
			       "R-click: menu | 2x R-click: Bypass", UA_LABEL3);
		}
	}
}
