/*
 * M4KK1 4P1 - sprach.h
 * Description: Sprach window manager - shared core declarations
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * Copland launches Sprach as a separate process. Shared arena buffers
 * hold pixels. The WM publishes damage and heartbeat via libcopland.
 * The shipping build links stacking mode. Tiling and scrolling are
 * alternative layout implementations.
 */

#ifndef SPRACH_H
#define SPRACH_H

#include <stdint.h>
#include "../lib/libcopland.h"
#include "../lib/ui_motion.h"

/* ── Screen geometry ── */

#define SPRACH_WINDOW_COUNT 3
#define SPRACH_MBMENU_COUNT 4   /* Global App Menubar: AppName + up to 3 app menus */
#define SPRACH_WIN_W        256
#define SPRACH_WIN_H        192
#define SPRACH_TITLE_H      20   /* = UA_TITLE_H: one chrome */
#ifndef M4K_FB_WIDTH
#define M4K_FB_WIDTH 800
#define M4K_FB_HEIGHT 600
#endif
#define SCREEN_W M4K_FB_WIDTH
#define SCREEN_H M4K_FB_HEIGHT
#define MENUBAR_H           30

/* ── Menubar context slot ──
 * macOS puts the front app's name between the system menu and the app
 * menus, and the menus never move because that slot is a fixed width.
 * Same here: the slot shows the hovered dock app (or the front window,
 * or "Desktop"), and the Window/Desktop/Help titles are laid out after
 * it, so a name appearing can never overwrite a menu title. */
#define MB_CTX_X            68
#define MB_CTX_W            92
#define MB_CTX_CHARS        (MB_CTX_W / 6)
#define TASKBAR_H           48
#define TASKBAR_BTN_W       96
#define DOCK_ICON_SIZE      32      /* 32x32 dock icons (no text buttons) */
#define DOCK_ICON_PITCH     (DOCK_ICON_SIZE + 12)   /* icon + gap */
#define DOCK_PAD            8       /* left edge of the first icon */

/* Terminal (client process) window geometry — must match terminal.c */
#define TERM_WIN_W          680
#define TERM_WIN_H          456
#define TERM_TITLE_H        SPRACH_TITLE_H

/* Low-frequency animation refresh: composite at most every N ticks.
 * Mouse cursor movement never touches this (kernel hardware cursor). */
#define SPRACH_ANIM_TICKS   30

/* Mouse: raw PS/2 deltas are scaled by this factor (screen: +y down) */
#define SPRACH_MOUSE_SPEED  1

/* Work area: the region between the top menubar and bottom taskbar */
#define WORK_AREA_Y         MENUBAR_H
#define WORK_AREA_H         (SCREEN_H - MENUBAR_H - TASKBAR_H)

/* ── Chrome colors (BGRA) ── */

#define SPRACH_COL_BODY        0x00D0D0D0
#define SPRACH_COL_TITLE_1     0x00803030
#define SPRACH_COL_TITLE_2     0x00308030
#define SPRACH_COL_TITLE_3     0x00303080
#define SPRACH_COL_CLOSE       0x00C03030
#define SPRACH_COL_TEXTBAR     0x008080C0
#define SPRACH_COL_ACCENT      0x00FFD060
#define SPRACH_COL_DOT         0x00206020
#define SPRACH_COL_BORDER      0x00505050

/* ── Taskbar (bottom Dock, Mac OS style) colors ── */

#define SPRACH_COL_TASKBAR_BG  0x00333333
#define SPRACH_COL_TASKBAR_BTN 0x00505050
#define SPRACH_COL_TASKBAR_TOP 0x00C0C0C0
#define SPRACH_COL_TASKBAR_TXT 0x00E8E8E8
#define SPRACH_COL_TASKBAR_ACT 0x00F5F5F5   /* active button: near-white bg */
#define SPRACH_COL_TASKBAR_ACTTXT 0x00101010
#define SPRACH_COL_DOCK_HOVER  0x00A0A0B0   /* hover highlight plate under dock icon */

/* Menubar (Mac OS style) */
#define SPRACH_COL_MENUBAR_BG  0x00CCCCCC
#define SPRACH_COL_MENUBAR_FG  0x00000000
#define SPRACH_COL_MENUBAR_TXT 0x00303030
#define SPRACH_COL_MENUBAR_DIM 0x00909090

/* ── Mac OS 9 Platinum window controls ── */

#define SPRACH_COL_BTN_CLOSE    0x00E05050
#define SPRACH_COL_BTN_MIN      0x00E0C040
#define SPRACH_COL_BTN_MAX      0x0040C040
#define SPRACH_COL_BTN_CLOSE_D  0x00802020
#define SPRACH_COL_BTN_MIN_D    0x00806020
#define SPRACH_COL_BTN_MAX_D    0x00206020
#define SPRACH_COL_BTN_SHADOW   0x00800000
#define CTRL_SIZE               10
#define CTRL_Y                  5      /* centred in the 20px bar */
#define CTRL_CLOSE_X             9      /* left edges; centres 14/30/46 */
#define CTRL_MIN_X              25
#define CTRL_MAX_X              41
/* Clickable size vs painted size are deliberately different: the 10px
 * dots look right at this scale but are too small to hit reliably with
 * a real mouse (and impossible with the software pointer).  The hit
 * box is grown symmetrically to 14px; the pitch is 14, so neighbouring
 * buttons meet exactly and never overlap. */
#define CTRL_HIT                14
#define CTRL_HIT_PAD            ((CTRL_HIT - CTRL_SIZE) / 2)

/* ── A window owned by Sprach ── */

struct sprach_window {
    int slot;            /* Copland surface slot */
    int x, y;            /* screen position (mode-driven) */
    int w, h;            /* fixed size */
    int normal_x, normal_y, normal_w, normal_h;  /* pre-maximize geometry */
    uint32_t title;      /* title-bar color */
    uint32_t body;       /* body color */
    uint32_t *buf;       /* pixel buffer (w * h) */
    const char *title_str; /* short title shown in the taskbar button */
    int hidden;          /* 1 = minimized */
    int maximized;       /* 1 = full work area */
    int btn_clicked;     /* 1=close, 2=min, 3=max, 0=none */
    uint32_t click_tick; /* frame when click happened (for feedback) */
    int desktop;         /* virtual desktop this window lives on */
};

/* ── Terminal (client process) window state ──
 * The /bin/terminal process owns its pixel buffer and paints both its
 * title bar and its 80×25 character grid; Sprach only tracks the
 * surface, routes clicks/chords, raises it in z-order and forwards
 * keyboard input through the term_mailbox ring. */

/* Concurrent motion glides.  One entry per animating surface: the demo
 * windows plus the terminal is the worst case at boot.  A pool rather
 * than a single slot, because a second minimize/restore used to cancel
 * the first mid-flight and teleport it. */
#define SPRACH_ANIM_MAX 4

struct sprach_anim {
    int      win;       /* window index, -2 = terminal, -1 = free */
    int      kind;      /* 1 = hide (glide out), 2 = show (glide in) */
    uint32_t start;     /* tick the glide begins (stagger support) */
    int      from_x, from_y;
    int      to_x, to_y;
    /* Flexible motion: caller-selectable easing curve (UA_EASE_*) and
     * an opacity fade that accompanies a show glide.  opacity 0 is the
     * legacy "fully opaque" sentinel, so a fade ends by restoring 0. */
    int      ease;
    int      fade;      /* 1 = interpolate surface opacity */
};

/* ── Client window registry ──
 *
 * The WM used to model only its own `wins[]` array, and those three
 * demo windows were deleted (a daily driver must start empty).  Every
 * real window is a foreign Copland surface owned by another process,
 * so the desktop shell could not enumerate, switch to, minimise or
 * restore any of them: Alt+Tab cycled an empty list and the dock only
 * ever showed the terminal.
 *
 * The registry below is reconciled against the compositor every frame.
 * It gives every foreign surface the four things a window needs --
 * identity (which app), a virtual desktop, a minimised flag and
 * pre-maximise geometry -- without requiring client cooperation.
 * Identity comes from the surface width via `sp_catalog[]` until the
 * v2 protocol handshake lands; the rest of the WM no longer depends
 * on the width table at all.
 */
#define SPRACH_CLIENT_MAX 32

/* Notification history depth — scrollable via mouse wheel (Sys+N). */
#define SPRACH_NOTIFY_MAX 16

/* Unified full-screen overlay modes (mutually exclusive on lp_slot) */
#define OVERLAY_NONE       0
#define OVERLAY_LAUNCHPAD  1   /* Sys+R: 7x4 Launchpad + quick bar      */
#define OVERLAY_COVERFLOW  2   /* Sys+Tab: perspective Coverflow switch */
#define OVERLAY_MISSION    3   /* Sys+Space (1st): current desktop tile */
#define OVERLAY_VDESKS     4   /* Sys+Space (2nd): 2x2 virtual desktops */
#define OVERLAY_LOCK       5   /* Sys+L: lock screen + Autonomous card  */
#define OVERLAY_BYPASS     6   /* Sys+Z: Bypass instant transfer panel  */

struct sprach_client {
    int slot;           /* compositor slot, -1 = free entry */
    uint32_t buf;       /* client pixel buffer — stable identity.
                         * Slots are NOT: raise-to-front migrates a
                         * surface to a new slot, so c->slot can point
                         * at somebody else's window a frame later. */
    int desktop;        /* virtual desktop index */
    int hidden;         /* minimised by the WM (surface dropped) */
    int maximized;      /* stretched over the work area */
    int nx, ny, nw, nh; /* geometry to restore on un-maximise */
    const char *title;  /* dock/tooltip/Alt+Tab label */
    int owner_pid;      /* surface arena identity, independent of package name */
    int app;            /* sp_catalog[] index, -1 = unknown app */
};

struct sprach_ctx {
    struct copland_shm *shm;
    struct sprach_window wins[SPRACH_WINDOW_COUNT];
    uint32_t tick;
    int active;          /* active window index (stacking: raised) */
    int dir;             /* scroll direction */
    int offs;            /* scroll viewport offset */
    int taskbar_slot;    /* Copland surface slot for the taskbar (-1 = uninit) */
    int menubar_slot;    /* Copland surface slot for the top menubar (-1 = uninit) */
    int mouse_x, mouse_y;  /* accumulated absolute mouse position */
    int btn_was_down;      /* click edge-trigger latch (1 = button held) */
    int resize_win;        /* window being resized by corner drag (-1=none) */
    int resize_dw, resize_dh;  /* grab offset from the bottom-right corner */
    int resize_dl, resize_dt;  /* grab offset from the top-left corner */
    /* Which edges the active resize drag moves:
     *   0 = bottom-right corner   1 = right edge only
     *   2 = bottom edge only      3 = left edge only
     *   4 = top edge only         5 = top-left corner
     *   6 = top-right corner      7 = bottom-left corner
     * The opposite edges stay pinned, so a left-edge drag moves the
     * origin and the width together. */
    int resize_axis;
    uint32_t last_title_tick;  /* double-click-to-maximize latch */
    int last_title_win;        /* window of last_title_tick (-1 = none) */

    /* Terminal client window */
    int term_slot;       /* Copland surface slot owned by /bin/terminal (-1 = none) */
    int term_pid;        /* terminal process pid (-1 = none) */
    uint32_t term_buf;   /* terminal pixel buffer — the terminal's stable
                          * identity.  A slot number is not one: raise
                          * relocates a surface.  Matching the announced
                          * 680x456 geometry (the old rule) instead
                          * adopted the first surface of that size, so
                          * once the terminal migrated slots the WM
                          * adopted its own terminal as a "client
                          * window" and every click on the real file
                          * manager was routed to the terminal. */
    int term_hidden;     /* 1 = minimized (surface not visible) */
    int term_maximized;  /* 1 = full work area */
    int term_normal_x, term_normal_y, term_normal_w, term_normal_h;
    uint32_t term_spawn_tick;  /* tick of the last fork; stale-pid timeout */
    int term_desktop;    /* virtual desktop the terminal lives on */

    /* Global shortcuts (kernel chord codes 0x03..0x05) */
    int show_desktop_mode; /* 1 = all windows minimized (Super+D toggle) */
    uint32_t sd_hid_mask;   /* windows/terminal this Super+D hid (bit i, then bit 3) */
    uint32_t sd_surf_mask;  /* foreign surfaces this Super+D hid (bit i) */
    int fm_pid;            /* pid of the Super+E-spawned /bin/fm (-1=none) */

    /* Dock hover state (taskbar-hover-preview): index of the dock
     * entry under the cursor (-1 = none), and the index the taskbar
     * was last painted with (init -2 to force the first paint). */
    int dock_hover;
    int dock_hover_painted;
    /* Smooth dock lift: eased 0..4 px, target follows dock_hover.  A
     * ua_motion instance makes the hover lift continuous instead of
     * a one-pixel jump, and the taskbar repaints only while it moves. */
    struct ua_motion dock_lift;
    int dock_lift_value;

    /* Taskbar redraw caching: only repaint when state actually changes */
    int last_tbar_active;    /* active window index (-1 = terminal focus) */
    uint32_t last_tbar_win;  /* per-window slot/hidden bitmask */

    /* Menubar clock cache: last rendered epoch-second (HH:MM:SS clock) */
    int menu_last_second;

    /* Menubar hover cache: dock_hover value the menubar was last
     * painted with.  The hovered app's name lives in the menubar
     * (macOS model), so a hover change repaints the BAR, not a
     * tooltip.  Init -2 so the first paint always happens. */
    int menu_hover_painted;

    /* Clock popup window (menubar time click): 1 = open.  Drawn on its
     * own surface (clock_slot) below the menubar. */
    int clock_open;
    int clock_slot;      /* Copland surface slot (-1 = uninit) */
    int clock_x, clock_y;   /* popup top-left (screen space) */
    int clock_last_sec;  /* second of the last popup repaint */
    int clock_about;     /* 1 = popup shows "About This PC" info */

    /* Tray control-panel mode when the popup was opened from a tray
     * glyph: 0 = normal clock/About, 1 = volume, 2 = network, 3 = bt */
    int tray_mode;

    /* ── Notification centre ──
     *
     * Toasts are transient: one surface, shown for a few seconds, then
     * hidden.  The history survives dismissal so a notice seen out of
     * the corner of the eye can still be read later — clicking a toast
     * opens the history view in the tray popup (tray_mode 4).
     *
     * Notices come from real sources only: boot readiness, an app that
     * failed to spawn, and a client that died without being asked to. */
    int toast_slot;          /* Copland surface slot (-1 = uninit) */
    int toast_open;          /* 1 = currently on screen */
    uint32_t toast_until_ms; /* musr_sc_uptime() deadline */
    int notify_n;            /* stored notices (0..SPRACH_NOTIFY_MAX) */
    char notify_title[SPRACH_NOTIFY_MAX][24];
    char notify_body[SPRACH_NOTIFY_MAX][44];

    /* Desktop index shown in the menubar center ("Desktop N") */
    int desktop_idx;

    /* Bluetooth radio state for the tray icon / control panel.
     * QEMU i386 has no HCI hardware; the panel toggles the software
     * radio state and reports adapter presence from the PCI scan. */
    int bt_on;

    /* Software volume level 0..100 (tray panel +/- buttons adjust;
     * persisted in /etc/desktop.cfg with the theme and bt state). */
    int vol_level;

    /* Apple-menu dropdown (click the "M4KK1" brand): 1 = open.
     * Drawn on its own surface (menu_slot) below the brand text. */
    int menu_open;
    int menu_slot;       /* Copland surface slot (-1 = uninit) */

    /* Menubar dropdown menus (Window / Desktop / Help).
     *
     * These three titles used to be painted with no hit-test at all, so
     * clicking them did nothing.  Each now owns a real dropdown on a
     * shared surface: mbmenu_open is the index of the open menu
     * (0 = closed, 1..SPRACH_MBMENU_COUNT), mbmenu_n its item count for
     * the current hit-test, mbmenu_hover the hovered item (-1 = none). */
    int mbmenu_open;
    int mbmenu_slot;     /* Copland surface slot (-1 = uninit) */
    int mbmenu_x;        /* dropdown left edge (screen space) */
    int mbmenu_n;        /* item count while open */
    int mbmenu_hover;    /* hovered item index while open */

    /* App-menu popup panel (About / Preferences): 1 = open.
     * Own surface (panel_slot) centered in the work area. */
    int panel_open;
    int panel_slot;      /* Copland surface slot (-1 = uninit) */
    int panel_mode;      /* APP_PANEL_ABOUT / APP_PANEL_PREFS */

    /* Launchpad / full-screen overlay surface (lp_slot). */
    int lp_open;
    int lp_slot;         /* Copland surface slot (-1 = uninit) */
    int overlay_mode;    /* OVERLAY_* (0 = none) */
    int lp_page;         /* Launchpad 7x4 page index */
    int cf_sel;          /* Sys+Tab Coverflow focused index */
    int preview_desktop_mode; /* Sys+Shift+D peek state */
    int brightness;      /* Control Center brightness (0..100, def 67) */
    int np_playing;      /* Now Playing play/pause state */
    int notify_scroll;   /* Notification Center scroll offset */
    int bat_pct;         /* Battery percent (0..100; 0 = desktop/AC) */
    int bat_state;       /* 0=none 1=normal 2=charging 3=powersave 4=low */

    /* Week 2 Lock Screen -> Frosted Card-Flip Login (5.jpg) & Quick Control */
#define SPRACH_LOCK_MAX_USERS 8
    int lock_stage;      /* 0 = Lock Screen, 1 = Card-Flip Login */
    int lock_user;       /* active index into lock_usernames[] */
    int lock_user_count; /* parsed accounts from /etc/passwd.db */
    char lock_usernames[SPRACH_LOCK_MAX_USERS][24];

    char lock_err_msg[40];
    char lock_pw[64];
    int lock_pw_len;
    int focus_mb_painted;/* cached focus hash for Global App Menubar */
    int update_progress; /* 0 = idle, 1..100 = silent background update */
    int dnd_on;          /* Quick Control DND / silent toggle */

    /* Appearance (/etc/m4kk1.conf) hot-link (15.jpg) */
    int ap_radius;            /* corner radius 0..16 (def 8) */
    int ap_gaps_in;           /* inner tiling gap 0..16 (def 4) */
    int ap_gaps_out;          /* outer margin 0..24 (def 8) */
    int ap_dyn_opacity;       /* 0 = opaque, 1 = translucent (def 1) */
    int ap_blur_passes;       /* blur passes 0..4 (def 2) */
    int ap_blur_size;         /* blur kernel 0..16 (def 4) */
    uint32_t ap_active_border;   /* active border RGB */
    uint32_t ap_inactive_border; /* inactive border RGB */
    uint32_t ap_conf_hash;       /* FNV-1a change detector */
    int ap_conf_loaded;          /* 1 once applied */

    /* Mobile Shell Mode (form_factor=mobile in /etc/m4kk1.conf or Sys+M) */
    int mobile_mode;             /* 0 = desktop (default), 1 = mobile shell */
    int mb_hover_zone;           /* cached menubar hover pill zone (-1 = none) */

    /* Per-window virtual desktop assignment (wins[].desktop uses this
     * range too).  Desktop 0 is the initial one. */
#define SPRACH_DESKTOPS 4


    /* Context menu (right-click, conditional): rmenu_mode 0 = closed,
     * 1 = desktop wallpaper menu (New Terminal / Change Wallpaper /
     * Launchpad), 2 = desktop-icon menu (Open / Properties),
     * 3 = wallpaper theme submenu, 4 = window title-bar menu
     * (Minimize / Maximize-Restore / Close — sprach windows AND the
     * terminal window, one unified behaviour).  Modes 1-3 are painted
     * as an overlay on the desktop surface buffer at rmenu_x/rmenu_y
     * (screen space, clamped on-screen), item height RMENU_ITEM_H;
     * mode 4 paints into the dedicated wmenu_slot surface so it
     * floats ABOVE client windows (the desktop overlay would be
     * covered by the very window the menu acts on). */
    int rmenu_mode;
    int rmenu_x, rmenu_y;
    int rmenu_items;    /* item count of the open menu */
    int rmenu_sel_icon; /* icon index for mode 2, -1 otherwise */
    /* mode 4 target: rmenu_win = wins[] index, rmenu_is_term = 1
     * targets the terminal window instead (mutually exclusive). */
    int rmenu_win;
    int rmenu_is_term;
    /* Live hovered item of the open mode-4 menu (-1 = none).
     * Tracked so the highlight repaint fires only on change and
     * the serial telemetry lets QEMU probes assert live hover. */
    int rmenu_hover;
    /* Keyboard-selected item of the open menu (any mode), -1 = no
     * selection.  Tab/0x06 cycles it forward/backward, Enter
     * activates it (same action path as a mouse click), Esc closes
     * the menu.  Arrows never arrive (scancodes without ASCII are
     * dropped by the keymap — same launchpad constraint). */
    int rmenu_sel;
    /* Dedicated floating menu surface for mode 4 (created hidden at
     * boot, raised above windows while open, like the app menu). */
    int wmenu_slot;
    /* Right-button edge tracking (btn2_was_down mirrors btn_was_down) */
    int btn2_was_down;

    /* Title-bar drag state: drag_win >= 0 while the left button is
     * held on that window's title bar; drag_dx/dy is the grab offset
     * (cursor - window origin) kept constant for the whole drag so
     * the window tracks the cursor 1:1.  -1 = no drag. */
    int drag_win;
    int drag_dx, drag_dy;

    /* Terminal (Copland-surface client) drag: same idea, but the
     * window is shm->surfaces[term_slot], not a ctx->wins entry. */
    int term_drag;
    int term_drag_dx, term_drag_dy;

    /* Client-surface drag: the terminal has its own pair of fields
     * above (it predates the registry), every other foreign window
     * drags through these.  client_drag_slot is a compositor slot and
     * moves with the surface when sprach_raise_surface() relocates it. */
    int client_drag_slot;
    int client_drag_dx, client_drag_dy;

    /* Client-surface bottom-right corner resize drag (M2). */
    int client_resize_slot;
    int client_resize_dw, client_resize_dh;

    /* Global Light/Dark theme change tracker & active session index (M2). */
    uint32_t last_ui_theme;
    int active_session_idx;

    /* Motion interpolation (window show/hide glide).  A small pool so
     * a second minimize/restore does not cancel the first and
     * teleport it; each entry glides one surface.  `win` is a window
     * index, or -2 for the terminal.  `kind` 1 = hide (glide INTO the
     * Dock taskbar), 2 = show (glide OUT of it).  `start` is the tick
     * the glide begins, which also lets a caller stagger an entry.
     * from/to are surface-space anchors. */
    struct sprach_anim anims[SPRACH_ANIM_MAX];
    /* Where a minimized TERMINAL lived -- its surface itself now sits
     * at the Dock, so this is the only record of the real position. */
    int term_home_x, term_home_y;
    int term_home_valid;

    /* ── Client window registry (see struct sprach_client) ──
     * Reconciled against the compositor once per frame by
     * sprach_clients_sync().  clients_n is a high-water counter used
     * only to size the state hash, not an index. */
    struct sprach_client clients[SPRACH_CLIENT_MAX];
    uint32_t clients_state;   /* hash of (slot,hidden,desktop) for repaint */

    /* Alt+Tab overlay: 1 while the switcher pill is on screen.
     * alt_sel is the highlighted entry of the current cycle, alt_n the
     * entry count captured when the chord fired (the list is frozen so
     * the highlight cannot jump under the user's eyes). */
    int alt_open;
    int alt_sel;
    int alt_n;
    int alt_slot[SPRACH_CLIENT_MAX + 1];   /* -1 = the terminal */
    uint32_t alt_tick;        /* tick of the last chord press */
};

/* ── Application catalog ──
 *
 * One table drives three things that used to be maintained separately
 * and drift apart:
 *   1. keyboard routing — the width identifies the app's surface and
 *      addr/magic locate its key mailbox;
 *   2. dock launchers — name/path/icon paint and spawn the entry;
 *   3. window titles — a foreign surface is labelled by its entry.
 *
 * `w` is the surface width the app requests at creation.  Widths must
 * be unique across the table (sprach keys discovery off them); the
 * build-time check in sprach_ga_check() asserts it at boot.
 * `docked` marks the entries that get a permanent dock icon. */
struct sprach_appdef {
    const char *name;
    const char *path;
    int         w;
    uint32_t    addr;    /* key mailbox address, 0 = none (no keys) */
    uint32_t    magic;   /* mailbox magic; 0 = do not check */
    int         icon;    /* SP_ICON_* */
    int         docked;  /* 1 = pinned launcher in the dock */
};

#define SP_ICON_TERM   1
#define SP_ICON_FOLDER 2
#define SP_ICON_DOC    3
#define SP_ICON_GEAR   4
#define SP_ICON_CHART  5
#define SP_ICON_CALC   6
#define SP_ICON_CLOCK  7
#define SP_ICON_LIST   8
#define SP_ICON_INFO   9

extern const struct sprach_appdef sp_catalog[];
extern const int sp_catalog_n;

/* Core services (sprach.c) */
int sprach_create_window(struct sprach_ctx *ctx, int idx, int x, int y,
                         uint32_t title, uint32_t body);
void sprach_paint_window(struct sprach_ctx *ctx, struct sprach_window *w);
void sprach_commit_layout(struct sprach_ctx *ctx);
int sprach_create_taskbar(struct sprach_ctx *ctx);
void sprach_draw_taskbar(struct sprach_ctx *ctx);
int sprach_create_menubar(struct sprach_ctx *ctx);
void sprach_draw_menubar(struct sprach_ctx *ctx);
int sprach_create_clock_popup(struct sprach_ctx *ctx);
void sprach_draw_clock_popup(struct sprach_ctx *ctx);
int sprach_create_app_menu(struct sprach_ctx *ctx);
void sprach_draw_app_menu(struct sprach_ctx *ctx);
void sprach_app_menu_toggle(struct sprach_ctx *ctx, int open);
int sprach_create_launchpad(struct sprach_ctx *ctx);
void sprach_draw_launchpad(struct sprach_ctx *ctx);
void sprach_launchpad_toggle(struct sprach_ctx *ctx, int open);
void sprach_dock_activate(struct sprach_ctx *ctx, int idx);
void sprach_switch_desktop(struct sprach_ctx *ctx, int desk);
void sprach_spawn_terminal(struct sprach_ctx *ctx);
void sprach_handle_mouse(struct sprach_ctx *ctx);
void sprach_raise_window(struct sprach_ctx *ctx, int idx);
void sprach_raise_surface(struct sprach_ctx *ctx, int slot);
int sprach_anim_active(struct sprach_ctx *ctx, int win);
void sprach_anim_fly_in(struct sprach_ctx *ctx, int idx, uint32_t delay);
int sprach_slot_is_ours(struct sprach_ctx *ctx, int i);
void sprach_poll_terminal(struct sprach_ctx *ctx);
void sprach_handle_terminal_click(struct sprach_ctx *ctx, int sx, int sy,
                                  int sw, int sh, int lx, int ly);
int sprach_taskbar_dirty(struct sprach_ctx *ctx);
int sprach_dock_hit(struct sprach_ctx *ctx, int mx, int my);
int sprach_menubar_hover_dirty(struct sprach_ctx *ctx);

/* Client window registry + Alt+Tab switcher + dock launchers */
void sprach_clients_sync(struct sprach_ctx *ctx);
struct sprach_client *sprach_client_by_slot(struct sprach_ctx *ctx, int slot);
void sprach_client_minimize(struct sprach_ctx *ctx, struct sprach_client *c);
void sprach_client_restore(struct sprach_ctx *ctx, struct sprach_client *c);
/* Returns 1 when the client was asked to close immediately, 0 when a
 * CONFIRM_CLOSE client is keeping its window and focus for a prompt. */
int sprach_client_close(struct sprach_ctx *ctx, struct sprach_client *c);
void sprach_alt_tab(struct sprach_ctx *ctx, int backward);
void sprach_alt_tick(struct sprach_ctx *ctx);   /* hides an expired pill */
void sprach_alt_close(struct sprach_ctx *ctx);
void sprach_launch_app(struct sprach_ctx *ctx, int cat_idx);

/* Mode interface (one mode file per binary) */
void sprach_mode_init(struct sprach_ctx *ctx);
void sprach_mode_tick(struct sprach_ctx *ctx);
void sprach_mode_key(struct sprach_ctx *ctx, unsigned char key);
const char *sprach_mode_name(void);

#endif /* SPRACH_H */
