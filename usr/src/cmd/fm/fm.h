/*
 * M4KK1 4P1 - usr/src/cmd/fm/fm.h
 * Description: Shared contract for the modular File Manager (Files)
 *              (main.c, fs.c, draw.c, input.c).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_FM_H_
#define _M4KK1_FM_H_

#include "m4sh.h"
#include "../lib/libcopland.h"
#include "../lib/musr_inline.h"
#include "../lib/icons.h"
#include "../lib/ui_apple.h"
#include "../lib/sf_symbols.h"

/* ── Window geometry (keep FM_W == FM_SURF_W == 560) ── */
#define FM_W          560
#define FM_H          400
#define FM_TITLE_H    UA_TITLE_H
#define FM_TAB_H      22
#define FM_ADDR_H     26
#define FM_STATUS_H   18
#define FM_SIDE_W     112
#define FM_TOP_Y      (FM_TITLE_H + FM_TAB_H + FM_ADDR_H)

/* Icon grid layout (4 columns x 3 visible rows inside 447x314 main pane) */
#define FM_GRID_COLS  4
#define FM_GRID_ROWS  3
#define FM_GRID_PADX  12
#define FM_GRID_PADY  12
#define FM_CELL_W     102
#define FM_CELL_H     92
#define FM_PITCH_X    108
#define FM_PITCH_Y    98

#define FM_COL_TITLE   UA_WINDOW_TITLE
#define FM_COL_BODY    UA_WINDOW_BG
#define FM_COL_TAB     UA_SIDEBAR
#define FM_COL_TABSEL  UA_WINDOW_BG
#define FM_COL_TEXT    UA_LABEL
#define FM_COL_SEL     UA_BLUE_TINT

#define FM_MAX_TABS    16
#define FM_HIST_MAX    8
#define FM_MAX_ENTRIES 48
#define FM_MAX_TAGS    32

#define FM_CTX_W       176
#define FM_CTX_ICON_H  32
#define FM_CTX_ITEM_H  21

#define FM_MB_CLICK     0xF1
#define FM_MB_DBLCLICK  0xF2
#define FM_MB_RCLICK    0xF3
#define FM_MB_BACK      0x1C
#define FM_MB_FWD       0x1D

#define FM_MOUSE_ADDR    0x04030000u
#define FM_MAILBOX_BASE  0x04040000
#define FM_MAILBOX_MAGIC 0x464D4B31u   /* "FMK1" */

struct fm_tab {
	int in_use;
	char path[200];
	int hidden_files;
	int sel;
	int scroll_row;
};

struct fm_entry {
	char name[DIRENT_NAME_MAX];
	int is_dir;
	uint32_t size;
	int tag;          /* 0=none, 1=Red, 2=Yellow, 3=Green, 4=Blue, 5=Orange */
	char artist[20];  /* Audio metadata (ID3/WAV/default) for Music view */
};

struct fm_tag_rec {
	char path[160];
	int color;
};

struct fm_mouse_ev {
	volatile uint32_t seq;
	volatile int32_t  x, y;
	volatile uint32_t buttons;
	volatile int32_t  dz;
	volatile uint32_t wheel_seq;
	volatile int32_t  wheel_acc;
	volatile uint32_t target_buf;
};

struct fm_mailbox {
	uint32_t magic;
	uint32_t write_idx;
	uint32_t read_idx;
	unsigned char buf[64];
};

/* Shared globals (defined in main.c) */
extern uint32_t *fm_buf;
extern struct fm_tab fm_tabs[FM_MAX_TABS];
extern int fm_cur_tab;
extern char fm_hist[FM_MAX_TABS][FM_HIST_MAX + 1][200];
extern int fm_hist_len[FM_MAX_TABS];
extern int fm_hist_cur[FM_MAX_TABS];
extern struct fm_entry fm_entries[FM_MAX_ENTRIES];
extern int fm_count;
extern int fm_truncated;
extern char fm_home_dir[128];
extern int fm_tag_filter;
extern struct fm_tag_rec fm_tags[FM_MAX_TAGS];
extern int fm_tag_count;
extern int fm_op_mode;
extern char fm_op_buf[64];
extern char fm_toast[64];
extern uint32_t fm_toast_until;
extern int fm_clip_mode;
extern char fm_clip_path[200];
extern char fm_clip_name[64];
extern int fm_preview;
extern char fm_preview_title[64];
extern char fm_preview_lines[22][68];
extern int fm_preview_count;
extern int fm_props_open;
extern int fm_props_idx;
extern int fm_ctx_open;
extern int fm_ctx_x;
extern int fm_ctx_y;
extern int fm_ctx_pkg;
extern int fm_addr_edit;
extern char fm_addr_buf[200];
extern int fm_search_edit;
extern char fm_search_buf[32];
extern int fm_music_cover;
extern int fm_music_virtual;
extern int fm_bp_open;
extern int fm_bp_x;
extern int fm_bp_y;
extern int fm_bp_idx;
extern int fm_drag_idx;
extern int fm_drag_sx;
extern int fm_drag_sy;
extern int fm_drag_cx;
extern int fm_drag_cy;
extern int fm_drag_moved;
extern uint32_t fm_disk_kib;
extern uint32_t fm_disk_pct;
extern volatile struct fm_mailbox *fm_mb;

/* String, formatting, history, and tab helpers (main.c) */
int  fm_strlen(const char *s);
int  fm_streq(const char *a, const char *b);
int  fm_ends_with(const char *s, const char *suf);
int  fm_is_pkg_or_archive(const char *name);
int  fm_is_audio(const char *name);
int  fm_is_music_dir(const char *path);
void fm_set_toast(const char *msg);
void fm_u32_to_str(uint32_t v, char *out);
void fm_hist_reset(int tab, const char *path);
void fm_hist_push(struct fm_tab *t, const char *path);
int  fm_hist_back(struct fm_tab *t);
int  fm_hist_forward(struct fm_tab *t);
const char *fm_tab_label(const struct fm_tab *t);
int  fm_tab_width(const struct fm_tab *t);
int  fm_tab_at(int lx);
void fm_new_tab(void);
void fm_close_tab(void);
void fm_next_tab(void);

/* Filesystem, tags, clipboard, preview, and file operations (fs.c) */
void fm_tags_load(void);
void fm_tags_save(void);
int  fm_tag_lookup(const char *path);
void fm_tag_set(const char *path, int color);
void fm_refresh_disk_stats(void);
void fm_default_home(char *out, int cap);
void fm_full_path(struct fm_tab *t, const char *name, char *out, int cap);
void fm_load_dir(struct fm_tab *t);
void fm_ensure_sel_visible(struct fm_tab *t);
void fm_navigate(struct fm_tab *t, const char *dest);
void fm_path_join(struct fm_tab *t, const char *sub);
void fm_stage_bypass(const char *path);
void fm_bypass_terminal(struct fm_tab *t, const char *name);
void fm_bypass_archive(struct fm_tab *t, const char *name);
void fm_bypass_add_todo(struct fm_tab *t, const char *name);
void fm_open_music_track(int idx);
void fm_move_or_copy_to_dir(struct fm_tab *t, int idx, const char *dest_dir, int copy_mode);
void fm_run_script(struct fm_tab *t, const char *name);
void fm_clip_action(int is_cut);
void fm_paste_action(void);
void fm_preview_load(struct fm_tab *t, const char *name);
void fm_edit_in_altr(struct fm_tab *t, const char *name);
void fm_install_pkg(struct fm_tab *t, const char *name);
void fm_extract_archive(struct fm_tab *t, const char *name);
void fm_open_selected(void);
void fm_delete_selected(void);
void fm_rename_selected(void);
void fm_new_folder(void);
void fm_op_commit(struct fm_tab *t);

/* Rendering (draw.c) */
void fm_bp_node_rect(int i, int *rx, int *ry, int *rw, int *rh);
void fm_render(void);

/* Input and context menu (input.c) */
int  fm_ctx_item_count(void);
void fm_bp_open_at(int cx, int cy);
int  fm_wheel(int dz, int lx, int ly);
int  fm_drag_update(int lx, int ly, int held);
void fm_click(int lx, int ly, int dbl, int rbtn);
void fm_key(unsigned char ch);

#endif /* _M4KK1_FM_H_ */
