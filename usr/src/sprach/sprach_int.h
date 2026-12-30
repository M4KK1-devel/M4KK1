/*
 * M4KK1 4P1 - usr/src/sprach/sprach_int.h
 * Description: Internal module contract shared across Sprach WM translation units
 *              (sp_gfx, sp_chrome, sp_popups, sp_overlays, sp_desktop, sp_wm,
 *               sp_clients, sp_click, sprach).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_SPRACH_INT_H_
#define _M4KK1_SPRACH_INT_H_

#include "../lib/libgui.h"
#include "../lib/libcopland.h"
#include "../lib/icons.h"
#include "../lib/icons_data.h"
#include "../lib/musr_inline.h"
#include "../lib/ui_apple.h"
#include "../lib/sf_symbols.h"
#include "../lib/ui_motion.h"
#include "../../../sys/src/copland/copland_proto.h"
#include "../../../sys/src/include/m4k_version.h"
#include "sprach.h"
#include "sprach_theme.h"

/* Globals required by the m4sh.h ABI (defined in sprach.c) */
extern int out_fd;
extern char cwd[256];


/* ── Shared constants & geometry macros ── */
#define SP_PILL_LIMIT 10
#define RMENU_ITEM_W   150
#define LP_ROWS      4
#define LP_COLS      7
#define MOB_VIEW_W   390
#define MOB_VIEW_H   548
#define MOB_VIEW_X   ((SCREEN_W - MOB_VIEW_W) / 2)
#define MOB_VIEW_Y   10
#define TRAY_W     24           /* Week 2 clean right tray: Quick Control icon */
#define FM_SURF_W           560
#define DOCK_MAX_ENTRIES (2 + SPRACH_CLIENT_MAX)
#define MBMENU_W         184
#define MBMENU_ITEM_H     22
#define MBMENU_PAD         4
#define MBMENU_MAX_ITEMS   6
#define POP_KEEP_NONE     0
#define POP_KEEP_APPMENU  1
#define POP_KEEP_MBMENU   2
#define POP_KEEP_CLOCK    3
#define POP_KEEP_PANEL    4
#define CLOCK_POP_W     256
#define ABOUT_POP_H     470         /* Week 2 unified Quick Control + Notification panel */
#define TOAST_W      268
#define TOAST_H      54
#define NOTIFY_SHOWN 4
#define NOTIFY_ROW_H 42
#define APP_MENU_W     160
#define APP_MENU_H     244          /* 9 items * 26 + padding */
#define APP_MENU_ITEM_H 26
#define APP_MENU_ITEMS 9
#define APP_MENU_X     2            /* dropdown x: under the |V| emblem */
#define APP_PANEL_W  240
#define APP_PANEL_H  216
#define APP_PANEL_ABOUT 0
#define APP_PANEL_PREFS 1
#define APP_PANEL_SESSIONS 3
#define LP_W  SCREEN_W
#define LP_H  (SCREEN_H - MENUBAR_H)
#define LP_MAX_CELLS (LP_COLS * LP_ROWS)
#define LP_QUERY_MAX 15
#define RMENU_ITEM_H   22
#define RMENU_PAD      2
#define WMENU_W     RMENU_ITEM_W
#define WMENU_H     (4 * RMENU_ITEM_H + RMENU_PAD * 2)
#define FM_MAILBOX_BASE     0x04040000
#define FM_MAILBOX_MAGIC    0x464D4B31u   /* "FMK1" */
#define FM_MAILBOX_SIZE     64

/* ── Shared internal types ── */
struct dock_entry {
    int kind;
    int cat;      /* DOCK_PIN: catalog index   */
    int client;   /* DOCK_WIN: clients[] index */
};
struct sprach_fm_mailbox {
    uint32_t magic;
    uint32_t write_idx;
    uint32_t read_idx;
    unsigned char buf[FM_MAILBOX_SIZE];
};

/* ── Shared internal state ── */
extern struct cp_conn *sp_conn;
extern struct cp_objmap sp_map;
extern struct cp_msgbuf sp_mb;
extern uint32_t sp_id_comp;
extern uint32_t sp_id_shm;
extern uint32_t sp_id_pool;
extern uint32_t sp_id_mb_surf;
extern uint32_t sp_id_tb_surf;
extern uint32_t sp_id_mb_buf;
extern uint32_t sp_id_tb_buf;
extern uint8_t sp_proto_ready;
extern int desk_slot;
extern uint32_t focus_seen_mask;
extern int focus_fg_slot;
extern uint32_t *sprach_bufs[SPRACH_WINDOW_COUNT];
extern uint32_t *maximize_bufs[SPRACH_WINDOW_COUNT];
extern uint32_t *sp_chrome_slot;
extern uint32_t *taskbar_buf;
extern uint32_t *menubar_buf;
extern int sp_m4v_loaded;
extern uint32_t sp_dyn_phase;
extern char sp_dyn_m4v_path[64];
extern const struct sprach_appdef sp_catalog[];
extern const int sp_catalog_n;
extern int16_t ga_slot_app[COPLAND_MAX_SURFACES];
extern int ga_bind_ready;
enum { DOCK_LP = 0, DOCK_PIN = 1, DOCK_WIN = 2 };
extern uint32_t *mbmenu_buf;
extern const char *mb_titles[SPRACH_MBMENU_COUNT];
extern uint32_t *clock_popup_buf;
extern uint32_t *toast_buf;
extern uint32_t *app_menu_buf;
extern uint32_t *app_panel_buf;
extern uint32_t *lp_buf;
extern char lp_query[LP_QUERY_MAX + 1];
extern int lp_query_len;
extern int lp_vis_count;
extern int lp_sel;
extern uint32_t *desk_buf;
extern uint32_t *wmenu_buf;

/* ── Cross-module function prototypes ── */
void sp_send(uint32_t obj, uint32_t op);
void sp_req(uint32_t obj, uint32_t op);
int sp_evt_pop(uint32_t *obj, uint32_t *op, uint32_t *a0);
int sp_wait_evt(uint32_t obj, uint32_t op, int spins);
void sp_fill(uint32_t *buf, int n, uint32_t c);
void sp_rect(uint32_t *buf, int bw, int bh, int x, int y, int rw, int rh, uint32_t c);
void sp_frame(uint32_t *buf, int bw, int bh, int x, int y, int rw, int rh, uint32_t c);
void sp_buf_fill(struct sprach_window *w, uint32_t c);
void sp_buf_rect(struct sprach_window *w, int x, int y, int rw, int rh, uint32_t c);
int sp_text_width(const char *s, int bold);
#define SP_CLOCK_ZONE 120
void sp_draw_str(uint32_t *buf, int bw, int bh, int x, int y, const char *s, uint32_t fg);
void sp_draw_str_bold(uint32_t *buf, int bw, int bh, int x, int y, const char *s, uint32_t fg);
void sp_m4v_load(const char *path);
void sp_wall_dyn_paint(uint32_t *buf, int w, int h, uint32_t theme, uint32_t phase);
uint32_t sp_wall_at(int y);
uint32_t sp_material(int y, uint32_t base, int op);
void sp_material_span(uint32_t *buf, int bw, int bh, int x, int y, int w, uint32_t base, int op);
void sp_brand_mark(uint32_t *buf, int bw, int bh, int x, int y, uint32_t c);
void sp_draw_brand_logo(uint32_t *buf, int bw, int bh, int cx, int y, int h, uint32_t bar_col, uint32_t v_col);
void sp_icon_control_center(uint32_t *buf, int bw, int bh, int x, int y, uint32_t col);
void sp_icon_battery(uint32_t *buf, int bw, int bh, int x, int y, int pct, int state);
void sp_icon_bell(uint32_t *buf, int bw, int bh, int x, int y, uint32_t col, int has_badge);
void sp_icon_network(uint32_t *buf, int bw, int bh, int x, int y, uint32_t col, int up);
void sp_icon_glass_tile(uint32_t *buf, int bw, int bh, int x, int y, int sz, int r, int sel, int dark);
void sprach_set_mobile_mode(struct sprach_ctx *ctx, int enabled);
void sprach_ga_bind_reset(void);
void sprach_ga_bind_slot(int slot, int w);
int sprach_app_for_width(int w);
void sprach_app_catalog_check(void);
void sprach_ga_mouse_post(int lx, int ly, uint32_t buttons);
void sprach_ga_wheel_post(int lx, int ly, int dz, uint32_t target_buf);
int sprach_wait_slot(struct sprach_ctx *ctx, int before);
void sprach_paint_window(struct sprach_ctx *ctx, struct sprach_window *w);
void sprach_commit_layout(struct sprach_ctx *ctx);
int sprach_proto_connect(void);
int sprach_proto_chrome(uint32_t *surf_out, uint32_t *buf_out, uint32_t buf_addr, int32_t sx, int32_t sy, int32_t w, int32_t h);
void sprach_proto_repaint(uint32_t surf, int32_t w, int32_t h);
int sprach_create_taskbar(struct sprach_ctx *ctx);
int sprach_dock_entries(struct sprach_ctx *ctx, struct dock_entry *out, int max);
void sp_blit_bitmap(uint32_t *buf, int bw, int bh, int x, int y, const uint32_t *ic);
void sp_app_glass(uint32_t *buf, int w, int h, int x, int y, const char *name);
int sp_name_is(const char *a, const char *b);
uint32_t *sp_icon_for_name(const char *asset);
void sp_icon_kind(uint32_t *buf, int bw, int bh, int x, int y, int kind, const char *asset);
void sprach_draw_taskbar(struct sprach_ctx *ctx);
int sprach_dock_hit(struct sprach_ctx *ctx, int mx, int my);
int sprach_menubar_hover_dirty(struct sprach_ctx *ctx);
int sprach_taskbar_dirty(struct sprach_ctx *ctx);
int mb_win_is_client(struct sprach_ctx *ctx);
int mb_win_action(int mi, int client_mode);
int sprach_mb_count(struct sprach_ctx *ctx, int idx);
int sprach_mb_item_enabled(struct sprach_ctx *ctx, int idx, int mi);
int sprach_mb_title_count(struct sprach_ctx *ctx);
const char *sprach_mb_title(struct sprach_ctx *ctx, int idx);
int sprach_mb_title_x(struct sprach_ctx *ctx, int idx);
int sprach_mb_title_w(struct sprach_ctx *ctx, int idx);
void sprach_draw_mbmenu(struct sprach_ctx *ctx);
int sprach_create_menubar(struct sprach_ctx *ctx);
void sprach_draw_menubar(struct sprach_ctx *ctx);
void clock_fmt_date(int epoch, char out[11]);
int sprach_create_clock_popup(struct sprach_ctx *ctx);
void sprach_toast_hide(struct sprach_ctx *ctx);
void sprach_notify(struct sprach_ctx *ctx, const char *title, const char *body);
void sprach_toast_poll(struct sprach_ctx *ctx);
void sprach_cfg_save(struct sprach_ctx *ctx);
void sprach_wallpaper_save(void);
void sprach_pref_wallpaper_read(void);
void sprach_cfg_load(struct sprach_ctx *ctx);
void sprach_appearance_sync(struct sprach_ctx *ctx);
void sprach_lock_load_users(struct sprach_ctx *ctx);
void sprach_lock_cycle_user(struct sprach_ctx *ctx, int delta);
int sprach_lock_try_unlock(struct sprach_ctx *ctx);
int pop_dec(char *out, int pos, int max, uint32_t v);
void sp_disc(uint32_t *buf, int bw, int bh, int cx, int cy, int r, uint32_t fill, uint32_t rim);
void sprach_draw_clock_popup(struct sprach_ctx *ctx);
void sprach_clock_popup_close(struct sprach_ctx *ctx);
void sprach_clock_popup_open(struct sprach_ctx *ctx, int tray_mode, int anchor_x);
int sprach_create_app_menu(struct sprach_ctx *ctx);
void sprach_draw_app_panel(struct sprach_ctx *ctx);
void sprach_app_panel_toggle(struct sprach_ctx *ctx, int open, int mode);
int sprach_prefs_click(struct sprach_ctx *ctx, int lx, int ly);
int sprach_sessions_click(struct sprach_ctx *ctx, int lx, int ly);
void sprach_draw_app_menu(struct sprach_ctx *ctx);
void sprach_app_menu_activate(struct sprach_ctx *ctx, int mi);
void sp_write_tab_file(const char *path, int tab_idx);
void lp_scan(int mobile);
int sp_launch_named(struct sprach_ctx *ctx, const char *name);
void sp_sl_poll(struct sprach_ctx *ctx, uint32_t now);
void sp_sl_debug(struct sprach_ctx *ctx);
void sp_sl_lock(void);
void sp_sl_mode(struct sprach_ctx *ctx, int phone);
void sp_sl_refresh(void);
void sp_sl_home(uint32_t *frame);
int sp_sl_dock(struct sprach_ctx *ctx);
void sp_sl_blank(void);
int sp_sl_external(void);
void lp_rebuild_visible(void);
int sprach_create_launchpad(struct sprach_ctx *ctx);
void sprach_draw_launchpad(struct sprach_ctx *ctx);
void lp_activate_index(struct sprach_ctx *ctx, int vc);
void sprach_overlay_open(struct sprach_ctx *ctx, int mode);
void sprach_overlay_close(struct sprach_ctx *ctx);
void sprach_overlay_focus_slot(struct sprach_ctx *ctx, int slot);
void sprach_launchpad_activate(struct sprach_ctx *ctx);
void sprach_desktop_paint(struct sprach_ctx *ctx);
int sprach_desktop_create(struct sprach_ctx *ctx);
int sprach_anim_active(struct sprach_ctx *ctx, int win);
void sprach_anim_tick(struct sprach_ctx *ctx);
void sprach_win_close(struct sprach_ctx *ctx, int i);
void sprach_win_minimize(struct sprach_ctx *ctx, int i);
void sprach_win_toggle_max(struct sprach_ctx *ctx, int i);
void sprach_term_close(struct sprach_ctx *ctx);
void sprach_term_minimize(struct sprach_ctx *ctx);
void sprach_term_toggle_max(struct sprach_ctx *ctx);
int sprach_create_wmenu(struct sprach_ctx *ctx);
int sp_aqua_alloc_cache(void);
int sp_front_window(struct sprach_ctx *ctx);
int sp_start_session(struct sprach_ctx *ctx);
int sp_poll_keys(struct sprach_ctx *ctx);
int sp_render_frame(struct sprach_ctx *ctx, uint32_t now, int busy);
#ifdef SPRACH_FPS_DIAG
enum sp_stage { SP_MOUSE, SP_PAINT, SP_TASKBAR, SP_MENUBAR, SP_KEYS, SP_STAGES };
void sp_diag_end(struct sprach_ctx *ctx);
void sp_diag_record(enum sp_stage stage, uint32_t started);
#define SP_TIMED(stage, action) do { \
	uint32_t started = musr_sc_uptime(); \
	action; \
	sp_diag_record(stage, started); \
} while (0)
#else
#define SP_TIMED(stage, action) do { action; } while (0)
#endif
void sp_damage_union(struct copland_shm *shm, int slot, int x, int y, int w, int h);
void sprach_alt_close(struct sprach_ctx *ctx);
void sprach_alt_tick(struct sprach_ctx *ctx);
int sprach_alt_entries(struct sprach_ctx *ctx, int *slots, int max);
void sprach_alt_tab(struct sprach_ctx *ctx, int backward);
void sprach_wmenu_toggle(struct sprach_ctx *ctx, int open);
void sprach_draw_wmenu(struct sprach_ctx *ctx);
int sprach_rmenu_key_nav(struct sprach_ctx *ctx, char ch);
void sprach_take_screenshot(struct sprach_ctx *ctx);
void sprach_view_source_at(struct sprach_ctx *ctx, int mx, int my);
void sprach_handle_rclick(struct sprach_ctx *ctx);
int sprach_rmenu_activate(struct sprach_ctx *ctx);
int sprach_desktop_click(struct sprach_ctx *ctx);
void sprach_app_menu_toggle(struct sprach_ctx *ctx, int open);
void sprach_launchpad_toggle(struct sprach_ctx *ctx, int open);
int sprach_launchpad_key(struct sprach_ctx *ctx, char ch);
void sprach_dock_activate(struct sprach_ctx *ctx, int idx);
void sprach_launch_app(struct sprach_ctx *ctx, int cat_idx);
void sprach_switch_desktop(struct sprach_ctx *ctx, int desk);
void sprach_raise_surface(struct sprach_ctx *ctx, int slot);
void sprach_raise_window(struct sprach_ctx *ctx, int idx);
void sprach_focus_foreign(struct sprach_ctx *ctx, int slot);
void sprach_focus_fallback(struct sprach_ctx *ctx);
void sprach_handle_mouse(struct sprach_ctx *ctx);
void sprach_spawn_terminal(struct sprach_ctx *ctx);
void sprach_headless_duress_terminal(struct sprach_ctx *ctx);
void sprach_poll_terminal(struct sprach_ctx *ctx);
int sprach_slot_is_ours(struct sprach_ctx *ctx, int i);
struct sprach_client *sprach_client_by_slot(struct sprach_ctx *ctx, int slot);
void sprach_clients_sync(struct sprach_ctx *ctx);
void sprach_client_minimize(struct sprach_ctx *ctx, struct sprach_client *c);
void sprach_client_restore(struct sprach_ctx *ctx, struct sprach_client *c);
int sprach_client_close(struct sprach_ctx *ctx, struct sprach_client *c);
void sprach_poll_new_clients(struct sprach_ctx *ctx);
void sprach_terminal_key(struct sprach_ctx *ctx, unsigned char ch);
int sprach_fm_key(struct sprach_ctx *ctx, unsigned char ch);
void sprach_show_desktop(struct sprach_ctx *ctx);
void sprach_dismiss_popups(struct sprach_ctx *ctx, int keep);
void sp_prism_paint(uint32_t *buf, int w, int h, int y_off);
void sp_aqua_fill_frosted_overlay(uint32_t *buf, int w, int h, int y_off, int mode_key, uint32_t tint, int alpha);
void sp_aqua_paint_menubar_bg(uint32_t *buf, int w, int h);
void sp_aqua_draw_menu_bg(uint32_t *buf, int w, int h);
void sp_aqua_draw_menu_sel(uint32_t *buf, int w, int h, int x, int y, int rw, int rh);
void sp_aqua_draw_control_center(struct sprach_ctx *ctx, uint32_t *buf, int pw, int ph);
void sp_aqua_draw_notifications(struct sprach_ctx *ctx, uint32_t *buf, int pw, int ph);
void sp_aqua_draw_lockscreen(struct sprach_ctx *ctx, uint32_t *buf, int w, int h);
void sprach_mbmenu_close(struct sprach_ctx *ctx);
void sprach_mbmenu_open_at(struct sprach_ctx *ctx, int idx);
void sprach_mbmenu_activate(struct sprach_ctx *ctx, int mi);
void sprach_launch_fm(struct sprach_ctx *ctx);
int sprach_ga_key(struct sprach_ctx *ctx, unsigned char ch, uint32_t mods);
int sprach_ctrl_hit(int lx, int ly, int bx);
void sprach_handle_terminal_click(struct sprach_ctx *ctx, int sx, int sy, int sw, int sh, int lx, int ly);
void sprach_handle_click(struct sprach_ctx *ctx);

#endif /* _M4KK1_SPRACH_INT_H_ */
