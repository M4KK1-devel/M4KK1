/*
 * M4KK1 4P1 - usr/src/sprach/sp_overlays.c
 * Description: Sprach window manager module (sp_overlays.c).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "sprach_int.h"
#include "../lib/sl_catalog.h"
#include "../lib/ui_symbols.h"
#include "../lib/ui_glass.h"

/* ==== LAUNCHPAD ======================================================
 * Desktop uses seven columns. Mobile uses four.
 * The app list is SCANNED at open time from /bin (= /usr/bin symlink)
 * and /usr/bin: every regular executable except the WM/server-internal
 * ELFs (spawning those again would kill or duplicate the session).
 * Clicking an icon forks+spawns the app; clicking the background or
 * pressing Esc closes the overlay. */

/* 2026-12 Manuscript 7x4 Launchpad grid (28 cells/page) + bottom quick
 * bar (Recent Pic | Paste Board | Files).  The same surface buffer also
 * renders Coverflow (Sys+Tab), Desktop Overview / 2x2 VDesks (Sys+Space),
 * Lock Screen (Sys+L), and Bypass (Sys+Z) — mutually exclusive overlays. */
#define LP_CELL_W    104
#define LP_CELL_H    96
#define LP_BAR_Y     (LP_H - TASKBAR_H - 42)
#define LP_GRID_X    ((LP_W - LP_COLS * LP_CELL_W) / 2)
#define LP_GRID_Y    68
uint32_t *lp_buf;

#define LP_MAX_APPS 64
struct lp_app {
    char name[16];          /* display name shown under the icon */
    char path[40];          /* /bin/<binary> used for spawn */
    uint32_t icon;          /* icon kind (LP_ICON_*) */
    uint32_t *icon_ptr;     /* direct 32x32 ARGB icon bitmap */
    const char *tab_file;   /* optional /tmp/.m4_*_tab file */
    int tab_idx;            /* 0..4 tab index, or -1 if none */
};
static struct lp_app lp_apps[LP_MAX_APPS];
static int lp_app_count = 0;

/* Search filter state: lp_query is the typed substring filter,
 * lp_visible[] maps on-screen cell i -> lp_apps index (rebuilt by
 * lp_rebuild_visible on every query edit).  lp_sel is the keyboard
 * selection index into the VISIBLE list (-1 = none). */
char lp_query[LP_QUERY_MAX + 1];
int lp_query_len = 0;
static int lp_visible[LP_MAX_APPS];
int lp_vis_count = 0;
int lp_sel = -1;

/* Search box geometry (launchpad-local coords, below the title). */
#define LP_SRCH_W  220
#define LP_SRCH_H  22
#define LP_SRCH_X  ((LP_W - LP_SRCH_W) / 2)
#define LP_SRCH_Y  36

/* WM/server-internal ELFs that must never be launched from Launchpad:
 * they already own the compositor/WM/session. */
static const char *lp_hidden_apps[] = {
    "copland", "sprach", "sprach_stack", "sprach_scroll", "sprach_tiling",
    "login", "mdm", "mdm_mini", "init", "reset-passwd", "fsck",
    /* Internal shells and verification binaries.  These live in /bin
     * for the test harness; leaving them in the launch surface put
     * "m4sht", "heaptest" and "cptest" on a user's desktop, which
     * reads as a debug image rather than a finished system. */
    "m4sh", "m4sht", "m4shg", "heaptest", "cptest",
    "flip_test", "gfx_test", "scrstress", "cptest2",
    "rain", "beep", "spawn", "sead", "quell", "at", "batch",
    "userlog", "uikit_demo", "pcc", "cc",
};

#define LP_ICON_TERMINAL 0
#define LP_ICON_WINDOW   1
#define LP_ICON_GEAR     2
#define LP_ICON_FILE     3
#define LP_ICON_FOLDER   4
#define LP_ICON_CAL      5
#define LP_ICON_CALC     6
#define LP_ICON_DISK     7
#define LP_ICON_MEDIA    8
#define LP_ICON_SYSMON   9

static uint32_t *lp_icon_for(struct lp_app *a)
{
    if (a->icon_ptr)
        return a->icon_ptr;
    uint32_t *pic = sp_icon_for_name(a->name);
    if (pic)
        return pic;
    /* Network tools get the globe. */
    if (a->name[0] == 'p' && a->name[1] == 'i' && a->name[2] == 'n'
        && a->name[3] == 'g')
        return icon_net;
    if (a->name[0] == 'w' && a->name[1] == 'g' && a->name[2] == 'e'
        && a->name[3] == 't')
        return icon_net;
    if (a->name[0] == 'i' && a->name[1] == 'f')
        return icon_net;
    switch (a->icon) {
    case LP_ICON_TERMINAL: return icon_terminal;
    case LP_ICON_GEAR:     return icon_gear;
    case LP_ICON_FILE:     return icon_file;
    case LP_ICON_FOLDER:   return icon_folder;
    case LP_ICON_CAL:      return icon_cal;
    case LP_ICON_CALC:     return icon_calc;
    case LP_ICON_DISK:     return icon_disk;
    case LP_ICON_MEDIA:    return icon_media;
    case LP_ICON_SYSMON:   return icon_sysmon;
    default:               return icon_window;
    }
}

static int lp_name_hidden(const char *n)
{
    for (unsigned i = 0;
         i < sizeof(lp_hidden_apps) / sizeof(lp_hidden_apps[0]); i++) {
        const char *h = lp_hidden_apps[i];
        int j = 0;
        while (n[j] && h[j] && n[j] == h[j])
            j++;
        if (!n[j] && !h[j])
            return 1;
    }
    return 0;
}

/** One atlas in the WM image, shared by desktop, phone and Launchpad. */
void sp_app_glass(uint32_t *buf, int w, int h, int x, int y, const char *name) {
	int n = (int)(sizeof(musr_glass_icons)/sizeof(musr_glass_icons[0]));
	if (sp_name_is(name, "Calc")) name = "Calculator";
	if (sp_name_is(name, "Term")) name = "Terminal";
	if (sp_name_is(name, "Settings")) name = "Preference";
	if (sp_name_is(name, "Office")) name = "Write";
	for (int i=0; i<n; i++) {
		if (sp_name_is(name, musr_glass_icons[i].name)) {
			musr_ui_icon(buf,w,h,x,y,musr_glass_icons[i].pixels);
			return;
		}
	}
	musr_ui_icon(buf,w,h,x,y,musr_glass_icons[n-1].pixels);
}

/* Pick an icon kind from the app basename. */
static uint32_t lp_icon_kind(const char *n)
{
    if (n[0] == 't' && n[1] == 'e' && n[2] == 'r' && n[3] == 'm' &&
        n[4] == '\0')
        return LP_ICON_TERMINAL;
    if (n[0] == 'm' && n[1] == '4' && n[2] == 's' && n[3] == 'h')
        return LP_ICON_TERMINAL;
    if (n[0] == 'f' && n[1] == 'm' && n[2] == '\0')
        return LP_ICON_FOLDER;
    /* "cal" must be matched exactly, otherwise it would also swallow
     * "calc" (which is 4 characters and has its own silhouette). */
    if (n[0] == 'c' && n[1] == 'a' && n[2] == 'l' && n[3] == '\0')
        return LP_ICON_CAL;
    if (n[0] == 'c' && n[1] == 'a' && n[2] == 'l' && n[3] == 'c' &&
        n[4] == '\0')
        return LP_ICON_CALC;
    if (n[0] == 'd' && n[1] == 'i' && n[2] == 's' && n[3] == 'k' &&
        n[4] == '\0')
        return LP_ICON_DISK;
    if (n[0] == 'm' && n[1] == 'p' && n[2] == 'l' && n[3] == '4')
        return LP_ICON_MEDIA;
    if (n[0] == 's' && n[1] == 'y' && n[2] == 's' && n[3] == 'm')
        return LP_ICON_SYSMON;
    if (n[0] == 'p' && n[1] == 'a' && n[2] == 's' && n[3] == 's' &&
        n[4] == 'w' && n[5] == 'd')
        return LP_ICON_GEAR;
    if (n[0] == 'p' && n[1] == 'r' && n[2] == 'e' && n[3] == 'f')
        return LP_ICON_GEAR;
    if (n[0] == 'u' && n[1] == 's' && n[2] == 'e' && n[3] == 'r')
        return LP_ICON_GEAR;
    if (n[0] == 'p' && n[1] == 'a' && n[2] == 's' && n[3] == 's')
        return LP_ICON_GEAR;
    return LP_ICON_FILE;
}

/* Scan /bin and /usr/bin (dedup — /bin is a symlink to /usr/bin).
 * '.'-prefixed entries are skipped per spec. */
static int lp_app_prio(const struct lp_app *a);
static int lp_app_before(const struct lp_app *a,
                         const struct lp_app *b);

void sp_write_tab_file(const char *path, int tab_idx)
{
    if (!path || tab_idx < 0 || tab_idx > 9)
        return;
    /* Ensure /tmp exists without creating duplicates on YAFS */
    int tfd = musr_sc_open("/tmp", O_RDONLY);
    if (tfd >= 0)
        musr_sc_close(tfd);
    else
        musr_sc_mkdir("/tmp");
    /* Never pass O_TRUNC on YAFS; use O_CREAT|O_WRONLY with fallback 0x01 */
    int fd = musr_sc_open(path, 0x102);
    if (fd < 0)
        fd = musr_sc_open(path, 0x01);
    if (fd >= 0) {
        char ch[2];
        ch[0] = (char)('0' + tab_idx);
        ch[1] = '\n';
        musr_sc_write(fd, ch, 2);
        musr_sc_close(fd);
    }
}

static void lp_add_entry(const char *name, const char *path,
                         uint32_t *icon_ptr, const char *tab_file, int tab_idx)
{
    if (lp_app_count >= LP_MAX_APPS)
        return;
    struct lp_app *a = &lp_apps[lp_app_count++];
    int j = 0;
    while (name[j] && j < 15) {
        a->name[j] = name[j];
        j++;
    }
    a->name[j] = '\0';
    j = 0;
    while (path[j] && j < 39) {
        a->path[j] = path[j];
        j++;
    }
    a->path[j] = '\0';
    a->icon = LP_ICON_FILE;
    a->icon_ptr = icon_ptr;
    a->tab_file = tab_file;
    a->tab_idx = tab_idx;
}

void lp_scan(int mobile)
{
    /* 2026-12 Manuscript curated 7x4 Launchpad catalog (proper capitalized
     * app names, direct suite tab handoff for Office & Extras). */
    lp_app_count = 0;
    lp_add_entry("Turing",     "/bin/turing",     icon_turing,     0, -1);
    lp_add_entry("Terminal",   "/bin/terminal",   icon_terminal,   0, -1);
    lp_add_entry("Write",      "/bin/office",     icon_write,      "/tmp/.m4_office_tab", 0);
    lp_add_entry("Demos",      "/bin/office",     icon_demos,      "/tmp/.m4_office_tab", 1);
    lp_add_entry("Charts",     "/bin/office",     icon_charts,     "/tmp/.m4_office_tab", 2);
    lp_add_entry("Notes",      "/bin/office",     icon_notes,      "/tmp/.m4_office_tab", 3);
    lp_add_entry("Player",     "/bin/mpl4yer",    icon_media,      0, -1);
    lp_add_entry("Files",      "/bin/fm",         icon_folder,     0, -1);
    lp_add_entry("Autonomous", "/bin/autonomous", icon_autonomous, 0, -1);
    lp_add_entry("Calendar",   "/bin/cal",        icon_cal,        0, -1);
    lp_add_entry("Papers",     "/bin/extras",     icon_papers,     "/tmp/.m4_extras_tab", 0);
    lp_add_entry("Calculator", "/bin/calcg",      icon_calc,       0, -1);
    lp_add_entry("Cylinder",   "/bin/extras",     icon_cylinder,   "/tmp/.m4_extras_tab", 4);
    lp_add_entry("Stacks",     "/bin/stacks",     icon_stacks,     0, -1);
    lp_add_entry("PkgMgr",     "/bin/pkgmgr_gui", icon_pkgmgr,     0, -1);
    lp_add_entry("Saves",      "/bin/saves",      icon_stacks,     0, -1);
    lp_add_entry("Mail",       "/bin/mail",       icon_mail,       0, -1);
    lp_add_entry("Todo",       "/bin/todog",      icon_todo,       0, -1);
    lp_add_entry("Preference", "/bin/pref",       icon_gear,       0, -1);
    lp_add_entry("Resources",  "/bin/sysmon",     icon_sysmon,     0, -1);
    lp_add_entry("Disk",       "/bin/disk",       icon_disk,       0, -1);
    lp_add_entry("Clock",      "/bin/clock",      icon_clock,      0, -1);
    lp_add_entry("Vioxide",    "/bin/altr",       icon_editor,     0, -1);
    lp_add_entry("Diff",       "/bin/diff_gui",   icon_editor,     0, -1);
    lp_add_entry("QEMU-Forked","/bin/qemu_gui",   icon_sysmon,     0, -1);
    lp_add_entry("Init",       "/bin/init_guide", icon_info,       0, -1);
    lp_add_entry("Wiretrap",   "/bin/wiretrap_gui",icon_sysmon,    0, -1);
    lp_add_entry("Bench",      "/bin/bench_gui",  icon_charts,     0, -1);
    lp_add_entry("M2ake",      "/bin/m2_suite_gui",icon_editor,    "/tmp/.m4_m2_tab", 0);
    lp_add_entry("M2ovie",     "/bin/m2_suite_gui",icon_media,     "/tmp/.m4_m2_tab", 1);
    lp_add_entry("M2edium",    "/bin/m2_suite_gui",icon_write,     "/tmp/.m4_m2_tab", 2);
    lp_add_entry("M2ontagem",  "/bin/m2_suite_gui",icon_audio,     "/tmp/.m4_m2_tab", 3);
    lp_add_entry("M2atte",     "/bin/m2_suite_gui",icon_file,      "/tmp/.m4_m2_tab", 4);
    lp_add_entry("M2esh",      "/bin/m2_suite_gui",icon_charts,    "/tmp/.m4_m2_tab", 5);
    lp_add_entry("M2otif",     "/bin/m2_suite_gui",icon_demos,     "/tmp/.m4_m2_tab", 6);
    lp_add_entry("Albums",     "/bin/extras",     icon_file,       "/tmp/.m4_extras_tab", 1);
    lp_add_entry("Recorder",   "/bin/extras",     icon_media,      "/tmp/.m4_extras_tab", 2);
    lp_add_entry("Fonts",      "/bin/extras",     icon_text,       "/tmp/.m4_extras_tab", 3);
	struct sl_app installed[SL_LIMIT];
	int count = sl_scan(installed, mobile);
	for (int i = 0; i < count; i++)
		lp_add_entry(installed[i].name, installed[i].path, icon_file, 0, -1);
    (void)lp_name_hidden;
    (void)lp_icon_kind;
    (void)lp_app_before;
}

/* Priority for desktop/launchpad ordering (lower = closer to front).
 * 0: fm (file manager — the icon users actually look for)
 * 1: terminal family
 * 2: everything else (alphabetical via stable insertion) */
static int lp_app_prio(const struct lp_app *a)
{
    const char *n = a->name;
    if (n[0] == 'f' && n[1] == 'm' && n[2] == '\0')
        return 0;
    if (n[0] == 't' && n[1] == 'e' && n[2] == 'r' && n[3] == 'm')
        return 1;
    if (n[0] == 'm' && n[1] == '4' && n[2] == 's' && n[3] == 'h')
        return 1;
    return 2;
}

/* Ordering for the desktop grid and Launchpad: priority band first,
 * then alphabetical.  The sort used to compare ONLY the band, so
 * everything in band 2 kept the raw getdents order — the grid
 * reshuffled between boots and the same cell launched a different
 * app each time. */
static int lp_app_before(const struct lp_app *a, const struct lp_app *b)
{
    int pa = lp_app_prio(a), pb = lp_app_prio(b);
    if (pa != pb)
        return pa < pb;
    const char *x = a->name, *y = b->name;
    while (*x && *y && *x == *y) {
        x++;
        y++;
    }
    return (unsigned char)*x < (unsigned char)*y;
}

/* Case-insensitive character compare for the launchpad filter.  The
 * query arrives through the kernel keymap, which already bakes Shift
 * into the character, so "TERM" has to find "terminal" too. */
static int lp_ci_eq(char x, char y)
{
    if (x >= 'A' && x <= 'Z')
        x = (char)(x - 'A' + 'a');
    if (y >= 'A' && y <= 'Z')
        y = (char)(y - 'A' + 'a');
    return x == y;
}

/* Substring match: does app name contain lp_query (case-insensitive)? */
static int lp_matches(const struct lp_app *a)
{
    if (lp_query_len == 0)
        return 1;
    for (int i = 0; a->name[i]; i++) {
        int j = 0;
        while (j < lp_query_len && a->name[i + j] &&
               lp_ci_eq(a->name[i + j], lp_query[j]))
            j++;
        if (j == lp_query_len)
            return 1;
    }
    return 0;
}

/* Rebuild lp_visible[] from lp_apps through lp_query.  Called after
 * lp_scan() and after every query edit. */
void lp_rebuild_visible(void)
{
    lp_vis_count = 0;
    for (int i = 0; i < lp_app_count && lp_vis_count < LP_MAX_APPS; i++)
        if (lp_matches(&lp_apps[i]))
            lp_visible[lp_vis_count++] = i;
    if (lp_sel >= lp_vis_count)
        lp_sel = lp_vis_count - 1;
    /* lp_sel is an absolute index across all filtered pages. */
}

/* (grid geometry and LP_MAX_CELLS live next to LP_W/LP_H so the
 * filter and selection code above can bound itself by them) */

int sprach_create_launchpad(struct sprach_ctx *ctx)
{
    if (ctx->lp_slot >= 0)
        return 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (!ctx->shm->surfaces[i].in_use) {
            struct copland_surface *s =
                &ctx->shm->surfaces[i];
            s->x = 0;
            s->y = MENUBAR_H;
            s->w = LP_W;
            s->h = LP_H;
            s->color = 0x00102040;
            s->flags = COPLAND_SURF_CHROME /* hidden at first */;
            s->dmg_w = 0;
            s->buffer_ptr = (uint32_t)(uintptr_t)lp_buf;
            s->radius = UA_R_POPUP + 4;
            s->opacity = 246u;
            s->blur = UA_BLUR_POPUP;
            s->shadow = 10;
            s->in_use = 1;      /* publish LAST (same reason as
                                 * sprach_create_app_menu) */
            ctx->lp_slot = i;
            return 0;
        }
    }
    return -1;
}

/* Forward declaration for Alt+Tab / Coverflow entry builder */

/* ── Unified Full-Screen Overlay Engine (2026-12 Manuscript) ──
 * One shared surface (lp_slot / lp_buf, 800x576) hosts all mutually
 * exclusive full-screen overlays:
 *   OVERLAY_LAUNCHPAD (Sys+R)     : 7x4 app grid + quick bar
 *   OVERLAY_COVERFLOW (Sys+Tab)   : perspective app card switcher
 *   OVERLAY_MISSION   (Sys+Space) : current desktop tiled window overview
 *   OVERLAY_VDESKS    (Sys+Space²): 2x2 virtual desktop grid (Desktop 1-4)
 *   OVERLAY_LOCK      (Sys+L)     : lock screen + Autonomous status card
 *   OVERLAY_BYPASS    (Sys+Z)     : Bypass instant-transfer overlay (<20GB) */

/* Shared live-surface thumbnail blit; returns 1 if blitted, 0 otherwise. */
static int sp_overlay_blit_slot(struct sprach_ctx *ctx, int slot,
                                int x, int y, int w, int h, uint32_t alpha)
{
    if (slot < 0 || slot >= COPLAND_MAX_SURFACES)
        return 0;
    const struct copland_surface *sf = &ctx->shm->surfaces[slot];
    if (!sf->in_use || !sf->buffer_ptr || sf->w <= 0 || sf->h <= 0)
        return 0;
    uint32_t sstr = sf->buffer_stride ? sf->buffer_stride : (uint32_t)sf->w;
    return m4k_gfx_blit_scaled(x, y, w, h, (const uint32_t *)(uintptr_t)sf->buffer_ptr,
                               (uint32_t)sf->w, (uint32_t)sf->h, sstr,
                               lp_buf, LP_W, LP_W, LP_H, alpha) == 0;
}

/* Shared Aqua glass card chrome: dark translucent body, glossy header bar,
 * monochrome dots, and title text (honors Appearance hot-link border/radius). */
static void sp_overlay_card_chrome(struct sprach_ctx *ctx,
                                   int x, int y, int w, int h, int rad,
                                   int active, int hdr_h, int dot_r,
                                   const char *title)
{
    int gap = dot_r * 2 + 4;
    int tx = x + 12 + 3 * gap;
    int maxc = (w - (tx - x) - 8) / 6;
    int arad = rad;
    uint32_t act_col = (ctx && ctx->ap_active_border) ? ctx->ap_active_border : UA_BLUE;
    uint32_t inact_col = (ctx && ctx->ap_inactive_border) ? ctx->ap_inactive_border : 0x0048566Au;
    if (ctx && ctx->ap_conf_loaded && rad >= 8)
        arad = ctx->ap_radius;
    ua_fill_round_grad(lp_buf, LP_W, LP_H, x, y, w, h, arad,
                       active ? 0x002A364Au : 0x001C2432u,
                       active ? 0x0018202Eu : 0x00121822u,
                       active ? act_col : inact_col, 50);
    ua_fill_round_grad(lp_buf, LP_W, LP_H, x + 2, y + 2, w - 4, hdr_h,
                       arad > 4 ? arad - 4 : 3,
                       active ? 0x003B4F6Eu : 0x00283244u,
                       active ? 0x0027354Bu : 0x001C2432u, 0xFFFFFFFFu, 70);
    for (int t = 0; t < 3; t++)
        sp_disc(lp_buf, LP_W, LP_H, x + 10 + t * gap,
                y + 2 + hdr_h / 2, dot_r,
                active ? 0x002A364Au : 0x001C2432u,
                active ? 0x00C8D4E2u : 0x007A889Au);
    if (title && maxc > 0) {
        char buf[32];
        int k = 0;
        if (maxc > 31) maxc = 31;
        while (title[k] && k < maxc) { buf[k] = title[k]; k++; }
        buf[k] = '\0';
        sp_draw_str(lp_buf, LP_W, LP_H, tx, y + 2 + (hdr_h - 7) / 2,
                    buf, active ? 0x00FFFFFFu : 0x00C8D2E0u);
    }
}

static void sprach_draw_coverflow(struct sprach_ctx *ctx)
{
    int slots[SPRACH_CLIENT_MAX + 1];
    int n = sprach_alt_entries(ctx, slots, SPRACH_CLIENT_MAX + 1);
    ua_vgrad_rect(lp_buf, LP_W, LP_H, 0, 0, LP_W, LP_H, 0x000D1420u, 0x00182434u);
    sf_draw(lp_buf, LP_W, LP_H, (LP_W - 22 * 6) / 2 - 20, 22, SF_STACK, 0x007EC8FAu);
    sp_draw_str_bold(lp_buf, LP_W, LP_H, (LP_W - 22 * 6) / 2, 26,
                     "Switch App (Coverflow)", 0x00F4F6FA);
    sp_draw_str(lp_buf, LP_W, LP_H, (LP_W - 44 * 6) / 2, 46,
                "Sys+Tab / arrows cycle  |  Enter focus  |  Esc", 0x00909AA8);

    if (n == 0) {
        sp_draw_str(lp_buf, LP_W, LP_H, (LP_W - 22 * 6) / 2, LP_H / 2,
                    "No open applications", 0x00C8D0DC);
        return;
    }
    if (ctx->cf_sel < 0 || ctx->cf_sel >= n)
        ctx->cf_sel = 0;

    /* Draw receding side cards back-to-front (-2, +2, -1, +1, 0 center) */
    static const int order[5] = { -2, 2, -1, 1, 0 };
    for (int oi = 0; oi < 5; oi++) {
        int rel = order[oi];
        int idx = ctx->cf_sel + rel;
        if (idx < 0 || idx >= n)
            continue;
        int dist = rel < 0 ? -rel : rel;
        int cw = (dist == 0) ? 260 : (dist == 1 ? 184 : 132);
        int ch = (dist == 0) ? 200 : (dist == 1 ? 148 : 108);
        int cx = (LP_W / 2) + rel * 165 - cw / 2;
        int cy = (LP_H / 2) - ch / 2 + dist * 8;
        const char *title = "Window";
        int kind = SP_ICON_DOC;
        const char *asset = 0;
        if (slots[idx] == -1) {
            title = "Terminal";
            kind = SP_ICON_TERM;
            asset = "terminal";
        } else {
            struct sprach_client *c = sprach_client_by_slot(ctx, slots[idx]);
            if (c) {
                if (c->title) title = c->title;
                if (c->app >= 0 && c->app < sp_catalog_n) {
                    kind = sp_catalog[c->app].icon;
                    asset = sp_catalog[c->app].path + 5;
                }
            }
        }
        if (dist == 0)
            ua_fill_round_a(lp_buf, LP_W, LP_H, cx + 4, cy + 5, cw, ch, 12, 0x00000000u, 90);
        sp_overlay_card_chrome(ctx, cx, cy, cw, ch, 12, dist == 0, 22, 3, title);
        int live_slot = (slots[idx] == -1) ? ctx->term_slot : slots[idx];
        if (!sp_overlay_blit_slot(ctx, live_slot, cx + 6, cy + 28, cw - 12,
                                  ch - 34, dist == 0 ? 255u : 210u))
            sp_icon_kind(lp_buf, LP_W, LP_H, cx + (cw - 32) / 2,
                         cy + (ch - 32) / 2 + 8, kind, asset);
        if (dist == 0) {
            int tl = 0;
            while (title[tl]) tl++;
            sp_draw_str_bold(lp_buf, LP_W, LP_H,
                             (LP_W - tl * 6) / 2, cy + ch + 18,
                             title, 0x00FFFFFF);
        }
    }

    /* Indicator dots below Coverflow */
    {
        int total_w = n * 12;
        int dx0 = (LP_W - total_w) / 2;
        for (int i = 0; i < n; i++)
            sp_disc(lp_buf, LP_W, LP_H, dx0 + i * 12 + 4, LP_H - 42, 3,
                    i == ctx->cf_sel ? UA_BLUE : 0x00606A78,
                    i == ctx->cf_sel ? UA_BLUE : 0x00606A78);
    }
}

static void sprach_draw_mission(struct sprach_ctx *ctx)
{
    ua_vgrad_rect(lp_buf, LP_W, LP_H, 0, 0, LP_W, LP_H, 0x000E1622u, 0x001A2636u);
    sf_draw(lp_buf, LP_W, LP_H, 28, 14, SF_DESKTOP, 0x007EC8FAu);
    sp_draw_str_bold(lp_buf, LP_W, LP_H, 48, 18,
                     "Desktop Overview (Current Workspace)", 0x00FFFFFF);
    sp_draw_str(lp_buf, LP_W, LP_H, 28, 36,
                "Press Sys+Space again for All Virtual Desktops  |  Click a window  |  Esc",
                0x0090A0B8);

    /* Collect windows on current desktop */
    int slots[SPRACH_CLIENT_MAX + 1];
    const char *names[SPRACH_CLIENT_MAX + 1];
    int n = 0;
    if (ctx->term_slot >= 0 && ctx->term_desktop == ctx->desktop_idx) {
        slots[n] = -1;
        names[n] = "Terminal";
        n++;
    }
    for (int i = 0; i < SPRACH_CLIENT_MAX && n < SPRACH_CLIENT_MAX; i++) {
        struct sprach_client *c = &ctx->clients[i];
        if (c->slot < 0 || c->desktop != ctx->desktop_idx)
            continue;
        slots[n] = c->slot;
        names[n] = c->title ? c->title : "Window";
        n++;
    }
    if (n == 0) {
        sp_draw_str(lp_buf, LP_W, LP_H, (LP_W - 28 * 6) / 2, LP_H / 2,
                    "No open windows on Desktop", 0x009AA6B8);
    } else {
        int cols = (n <= 2) ? n : 3;
        int rows = (n + cols - 1) / cols;
        int cw = (LP_W - 80 - (cols - 1) * 20) / cols;
        int ch = (LP_H - 120 - (rows - 1) * 20) / rows;
        if (cw > 320) cw = 320;
        if (ch > 210) ch = 210;
        for (int i = 0; i < n; i++) {
            int r = i / cols, col = i % cols;
            int x = 40 + col * (cw + 20);
            int y = 72 + r * (ch + 20);
            sp_overlay_card_chrome(ctx, x, y, cw, ch, 10, 1, 22, 3, names[i]);
            int live_slot = (slots[i] == -1) ? ctx->term_slot : slots[i];
            if (!sp_overlay_blit_slot(ctx, live_slot, x + 6, y + 28,
                                      cw - 12, ch - 34, 255u))
                sp_icon_kind(lp_buf, LP_W, LP_H, x + (cw - 32) / 2,
                             y + (ch - 32) / 2 + 8,
                             slots[i] == -1 ? SP_ICON_TERM : SP_ICON_DOC,
                             slots[i] == -1 ? "terminal" : 0);
        }
    }
}

static void sprach_draw_vdesks(struct sprach_ctx *ctx)
{
    ua_vgrad_rect(lp_buf, LP_W, LP_H, 0, 0, LP_W, LP_H, 0x000D1420u, 0x00172230u);
    sf_draw(lp_buf, LP_W, LP_H, 28, 12, SF_STACK, 0x007EC8FAu);
    sp_draw_str_bold(lp_buf, LP_W, LP_H, 48, 16,
                     "Virtual Desktops (Sys+Space)", 0x00FFFFFF);
    sp_draw_str(lp_buf, LP_W, LP_H, 28, 34,
                "Click a workspace or press 1-4  |  Ctrl+Wheel switches directly  |  Esc",
                0x0090A0B8);

    /* 2x2 grid of Desktop 1..4 */
    int gw = 340, gh = 214, gap_x = 32, gap_y = 26;
    int gx0 = (LP_W - (gw * 2 + gap_x)) / 2;
    int gy0 = 64;
    for (int d = 0; d < SPRACH_DESKTOPS; d++) {
        int col = d % 2, row = d / 2;
        int x = gx0 + col * (gw + gap_x);
        int y = gy0 + row * (gh + gap_y);
        int active = (d == ctx->desktop_idx);

        char lbl[16];
        lbl[0] = 'D'; lbl[1] = 'e'; lbl[2] = 's'; lbl[3] = 'k';
        lbl[4] = 't'; lbl[5] = 'o'; lbl[6] = 'p'; lbl[7] = ' ';
        lbl[8] = (char)('1' + d); lbl[9] = '\0';
        sp_overlay_card_chrome(ctx, x, y, gw, gh, 12, active, 22, 3, lbl);
        if (active)
            sf_draw(lp_buf, LP_W, LP_H, x + gw - 20, y + 6, SF_CHECKMARK, 0x005AC8FAu);

        /* Miniature window thumbnails belonging to desktop d */
        int mx = x + 16, my = y + 32;
        int count = 0;
        if (ctx->term_slot >= 0 && ctx->term_desktop == d) {
            sp_overlay_card_chrome(ctx, mx, my, 124, 74, 6, 1, 14, 2, "Terminal");
            (void)sp_overlay_blit_slot(ctx, ctx->term_slot, mx + 3, my + 17, 118, 54, 255u);
            mx += 136;
            count++;
        }
        for (int ci = 0; ci < SPRACH_CLIENT_MAX && count < 4; ci++) {
            struct sprach_client *c = &ctx->clients[ci];
            if (c->slot < 0 || c->desktop != d)
                continue;
            int wx = x + 16 + (count % 2) * 144;
            int wy = y + 32 + (count / 2) * 82;
            sp_overlay_card_chrome(ctx, wx, wy, 132, 72, 6, 0, 14, 2, c->title ? c->title : "App");
            (void)sp_overlay_blit_slot(ctx, c->slot, wx + 3, wy + 17, 126, 52, 255u);
            count++;
        }
        if (count == 0)
            sp_draw_str(lp_buf, LP_W, LP_H, x + 150, y + 108, "Empty", 0x00606C80);
    }

    /* Bottom pager dots */
    for (int d = 0; d < SPRACH_DESKTOPS; d++)
        sp_disc(lp_buf, LP_W, LP_H, (LP_W / 2 - 24) + d * 16, LP_H - 16, 4,
                d == ctx->desktop_idx ? UA_BLUE : 0x00505C6C,
                d == ctx->desktop_idx ? UA_BLUE : 0x00505C6C);
}

static void sprach_draw_lockscreen(struct sprach_ctx *ctx)
{
    sp_aqua_draw_lockscreen(ctx, lp_buf, LP_W, LP_H);
}

static void sprach_draw_bypass(struct sprach_ctx *ctx)
{
    (void)ctx;
    sp_aqua_fill_frosted_overlay(lp_buf, LP_W, LP_H, MENUBAR_H, 20, 0x000E131Cu, 180);

    /* Top quick tabs (Recent Pic | Paste Board | Files) */
    {
        int tx = (LP_W - 340) / 2;
        ua_fill_round_grad(lp_buf, LP_W, LP_H, tx, 36, 340, 34, 14,
                           0x00344250u, 0x001C2630u, 0x0064788Cu, 72);
        sf_draw(lp_buf, LP_W, LP_H, tx + 10, 46, SF_PHOTO, 0x00D8E4F0u);
        sp_draw_str(lp_buf, LP_W, LP_H, tx + 27, 49, "Recent Pic", 0x00D8E0EC);
        sp_rect(lp_buf, LP_W, LP_H, tx + 98, 44, 1, 18, 0x00546678u);
        sf_draw(lp_buf, LP_W, LP_H, tx + 108, 46, SF_STACK, 0x005AC8FAu);
        sp_draw_str_bold(lp_buf, LP_W, LP_H, tx + 126, 49, "Paste Board", 0x005AC8FA);
        sp_rect(lp_buf, LP_W, LP_H, tx + 226, 44, 1, 18, 0x00546678u);
        sf_draw(lp_buf, LP_W, LP_H, tx + 242, 46, SF_FOLDER, 0x00D8E4F0u);
        sp_draw_str(lp_buf, LP_W, LP_H, tx + 260, 49, "Files", 0x00D8E0EC);
    }

    /* Center drop zone (<20 GB instant transfer spec) */
    sp_overlay_card_chrome(ctx, 160, 110, 480, 220, 16, 1, 24, 3, "Bypass Instant Transfer");
    sf_draw(lp_buf, LP_W, LP_H, 198, 147, SF_SHARE, 0x005AC8FAu);
    sp_draw_str(lp_buf, LP_W, LP_H, 218, 151,
                "Zero-wait staging for files under 20 GB (Sys+Z)", 0x0090A4BE);

    /* Live kernel Bypass queue + clipboard preview inside Bypass (#3) */
    {
        struct m4k_bus_bypass_item bitems[4];
        int bn = m4k_bypass_list(bitems, 4);
        if (bn < 0) bn = 0;
        ua_fill_round_grad(lp_buf, LP_W, LP_H, 190, 180, 420, 122, 10,
                           0x001E2838u, 0x00151D2Au, 0x003D4E66u, 30);
        if (bn > 0) {
            sp_draw_str(lp_buf, LP_W, LP_H, 204, 192, "Staged Bypass Transfers:", 0x005AC8FA);
            for (int bi = 0; bi < bn && bi < 3; bi++) {
                const char *st = (bitems[bi].state == M4K_BYPASS_ST_DONE) ? "[DONE] " :
                                 (bitems[bi].state == M4K_BYPASS_ST_ERROR) ? "[ERR]  " :
                                 "[RDY]  ";
                char row[60];
                int k = 0;
                while (*st && k < 10) row[k++] = *st++;
                for (int j = 0; bitems[bi].src_path[j] && k < 56; j++)
                    row[k++] = bitems[bi].src_path[j];
                row[k] = '\0';
                sp_draw_str(lp_buf, LP_W, LP_H, 204, 212 + bi * 24, row,
                            bitems[bi].state == M4K_BYPASS_ST_DONE ? 0x0034C759 : 0x00FFFFFF);
            }
        } else {
            char cbuf[96];
            int clen = m4k_clipboard_get(cbuf, sizeof(cbuf) - 1, (char *)0, 0);
            sp_draw_str(lp_buf, LP_W, LP_H, 204, 196, "Staged Clipboard / Buffer:", 0x005AC8FA);
            if (clen > 0) {
                cbuf[clen > 56 ? 56 : clen] = '\0';
                sp_draw_str(lp_buf, LP_W, LP_H, 204, 220, cbuf, 0x00FFFFFF);
            } else {
                sp_draw_str(lp_buf, LP_W, LP_H, 204, 220, "(empty - stage in Files or copy text)", 0x008090A8);
            }
        }
    }

    /* Bottom Bypass action bar */
    ua_fill_round_grad(lp_buf, LP_W, LP_H, 190, 380, 420, 46, 16,
                       0x002B3646u, 0x001A222Eu, 0x004A5E7Au, 70);
    ua_fill_round_grad(lp_buf, LP_W, LP_H, 206, 390, 116, 26, 8,
                       UA_AQUA_HI, UA_AQUA_BOT, 0x0024589Au, 120);
    sf_draw(lp_buf, LP_W, LP_H, 210, 396, SF_SHARE, UA_LABEL_ON_BLUE);
    sp_draw_str(lp_buf, LP_W, LP_H, 228, 399, "Transfer/Files", 0x00FFFFFF);
    ua_fill_round_grad(lp_buf, LP_W, LP_H, 342, 390, 116, 26, 8,
                       0x0046566Eu, 0x002C384Au, 0x005E708Au, 60);
    sf_draw(lp_buf, LP_W, LP_H, 349, 396, SF_TRASH, 0x00FFFFFFu);
    sp_draw_str(lp_buf, LP_W, LP_H, 367, 399, "Clear Stage", 0x00FFFFFF);
    ua_fill_round_grad(lp_buf, LP_W, LP_H, 478, 390, 116, 26, 8,
                       0x0046566Eu, 0x002C384Au, 0x005E708Au, 60);
    sf_draw(lp_buf, LP_W, LP_H, 498, 396, SF_XMARK, 0x00FFFFFFu);
    sp_draw_str(lp_buf, LP_W, LP_H, 518, 399, "Close", 0x00FFFFFF);
}

void sprach_draw_launchpad(struct sprach_ctx *ctx)
{
    if (ctx->lp_slot < 0 || !ctx->lp_open)
        return;

    /* Dispatch non-Launchpad full-screen overlays on the shared surface */
    if (ctx->overlay_mode == OVERLAY_COVERFLOW) {
        sprach_draw_coverflow(ctx);
        ctx->shm->dirty = 1;
        return;
    }
    if (ctx->overlay_mode == OVERLAY_MISSION) {
        sprach_draw_mission(ctx);
        ctx->shm->dirty = 1;
        return;
    }
    if (ctx->overlay_mode == OVERLAY_VDESKS) {
        sprach_draw_vdesks(ctx);
        ctx->shm->dirty = 1;
        return;
    }
    if (ctx->overlay_mode == OVERLAY_LOCK) {
        sprach_draw_lockscreen(ctx);
        ctx->shm->dirty = 1;
        return;
    }
    if (ctx->overlay_mode == OVERLAY_BYPASS) {
        sprach_draw_bypass(ctx);
        ctx->shm->dirty = 1;
        return;
    }

    /* 2026-12 Manuscript Launchpad (Sys+R): 7x4 Desktop OR 4x4 Mobile Touch Grid */
    sp_aqua_fill_frosted_overlay(lp_buf, LP_W, LP_H, MENUBAR_H, 21, 0x000A141Cu, 152);
    sp_draw_str_bold(lp_buf, LP_W, LP_H,
                     (LP_W - sp_text_width(ctx->mobile_mode ? "Mobile Apps" : "Launchpad",1)) / 2, 12,
                     ctx->mobile_mode ? "Mobile Apps" : "Launchpad",
                     0x00FFFFFFu);
    /* Nordic dark-glass search capsule with real SF magnifyingglass */
    ua_fill_round_grad(lp_buf, LP_W, LP_H, LP_SRCH_X, LP_SRCH_Y,
                       LP_SRCH_W, LP_SRCH_H, LP_SRCH_H / 2,
                       0x00121C24u, 0x001E2A34u, 0x00546676u, 0);
    sf_draw(lp_buf, LP_W, LP_H, LP_SRCH_X + 7, LP_SRCH_Y + 4,
            SF_SEARCH, 0x00B8C6D4u);
    sp_draw_str(lp_buf, LP_W, LP_H, LP_SRCH_X + 24, LP_SRCH_Y + 7,
            lp_query_len ? lp_query : "Search",
            lp_query_len ? 0x00FFFFFFu : 0x009AA8B6u);

    int lp_cols = ctx->mobile_mode ? 4 : LP_COLS;
    int lp_rows = ctx->mobile_mode ? 4 : LP_ROWS;
    int lp_cw   = ctx->mobile_mode ? 88 : LP_CELL_W;
    int lp_ch   = ctx->mobile_mode ? 92 : LP_CELL_H;
    int lp_gx   = (LP_W - lp_cols * lp_cw) / 2;
    int lp_per_page = lp_cols * lp_rows;
    int pages = (lp_vis_count + lp_per_page - 1) / lp_per_page;
    if (pages < 1) pages = 1;
    if (ctx->lp_page >= pages) ctx->lp_page = pages - 1;
    if (ctx->lp_page < 0) ctx->lp_page = 0;
    int start_idx = ctx->lp_page * lp_per_page;
    int dark = (int)ua_theme_id();

    if (ctx->mobile_mode) {
        ua_fill_round_a(lp_buf, LP_W, LP_H, MOB_VIEW_X, 62,
                        MOB_VIEW_W, LP_H - 122, 18, 0x000F172Au, 96);
        ua_stroke_round(lp_buf, LP_W, LP_H, MOB_VIEW_X, 62,
                        MOB_VIEW_W, LP_H - 122, 18, 0x00334155u);
    }

    for (int cell = 0; cell < lp_per_page && (start_idx + cell) < lp_vis_count; cell++) {
        int c = start_idx + cell;
        int a = lp_visible[c];
        int cx = lp_gx + (cell % lp_cols) * lp_cw;
        int cy = LP_GRID_Y + (cell / lp_cols) * lp_ch;
        int sel = (c == lp_sel) ||
                  (ctx->mouse_x >= cx && ctx->mouse_x < cx + lp_cw &&
                   ctx->mouse_y - MENUBAR_H >= cy &&
                   ctx->mouse_y - MENUBAR_H < cy + lp_ch);
        int tx = cx + (lp_cw - 46) / 2;
        int ty = cy + 9;
        if (sel)
            sp_icon_glass_tile(lp_buf, LP_W, LP_H, tx-2, ty-2, 50, 14, sel, dark);
        sp_app_glass(lp_buf, LP_W, LP_H, tx+3, ty+3, lp_apps[a].name);
        int width = sp_text_width(lp_apps[a].name, 1);
        sp_draw_str_bold(lp_buf, LP_W, LP_H, cx + (lp_cw - width) / 2,
                         ty + 53, lp_apps[a].name, 0x00ffffffu);
    }
    if (lp_vis_count == 0) {
        sp_draw_str(lp_buf, LP_W, LP_H, (LP_W - sp_text_width("No matching applications",0)) / 2, LP_GRID_Y + 40,
                    "No matching applications", 0x00FFFFFFu);
    }

    /* Page indicator dots */
    for (int p = 0; p < pages; p++)
        sp_disc(lp_buf, LP_W, LP_H,
                (LP_W - pages * 14) / 2 + p * 14 + 5, LP_BAR_Y - 14, 3,
                p == ctx->lp_page ? 0x00FFFFFFu : 0x00586878u,
                p == ctx->lp_page ? 0x00FFFFFFu : 0x00586878u);

    /* Mavericks glass bottom quick bar (Recent Pic | Paste Board | Files) */
    {
        int qx = (LP_W - 336) / 2, qy = LP_BAR_Y;
        ua_fill_round_grad(lp_buf, LP_W, LP_H, qx, qy, 336, 34, 14,
                           0x00344250u, 0x001C2630u, 0x0064788Cu, 72);
        sf_draw(lp_buf, LP_W, LP_H, qx + 12, qy + 10, SF_PHOTO, 0x00D8E4F0u);
        sp_draw_str(lp_buf, LP_W, LP_H, qx + 30, qy + 13, "Recent Pic", 0x00E4ECF4u);
        sp_rect(lp_buf, LP_W, LP_H, qx + 102, qy + 8, 1, 18, 0x00546678u);
        sf_draw(lp_buf, LP_W, LP_H, qx + 112, qy + 10, SF_STACK, 0x00D8E4F0u);
        sp_draw_str(lp_buf, LP_W, LP_H, qx + 130, qy + 13, "Paste Board", 0x00E4ECF4u);
        sp_rect(lp_buf, LP_W, LP_H, qx + 226, qy + 8, 1, 18, 0x00546678u);
        sf_draw(lp_buf, LP_W, LP_H, qx + 242, qy + 10, SF_FOLDER, 0x007EC8FAu);
        sp_draw_str(lp_buf, LP_W, LP_H, qx + 260, qy + 13, "Files", 0x007EC8FAu);
    }

    ctx->shm->dirty = 1;
}

/* Launch the app at visible-cell index vc (keyboard path shares
 * this with the mouse path). */
void lp_activate_index(struct sprach_ctx *ctx, int vc)
{
    if (vc < 0 || vc >= lp_vis_count)
        return;
    int a = lp_visible[vc];
    ser_puts("[SPRACH] launchpad: launching ");
    ser_puts(lp_apps[a].name);
    ser_puts(" (");
    ser_puts(lp_apps[a].path);
    ser_puts(")\n");
    if (lp_apps[a].tab_file && lp_apps[a].tab_idx >= 0)
        sp_write_tab_file(lp_apps[a].tab_file, lp_apps[a].tab_idx);
    if (sp_name_is(lp_apps[a].path, "/bin/terminal")) {
        sprach_spawn_terminal(ctx);
    } else if (sp_name_is(lp_apps[a].path, "/bin/m4sh")) {
        int pid = musr_sc_fork();
        if (pid < 0) {
            sprach_notify(ctx, "Senseless", "Cannot start application");
            return;
        }
        if (pid == 0) {
            m4k_spawn("/bin/m4shg", 0);
            m4k_exit(1);
        }
    } else {
        int pid = musr_sc_fork();
        if (pid < 0) {
            sprach_notify(ctx, "Senseless", "Cannot start application");
            return;
        }
        if (pid == 0) {
            if (m4k_spawn(lp_apps[a].path, 0) < 0)
                ser_puts("[SENSELESS] spawn failed\n");
            m4k_exit(1);
        }
    }
    ctx->lp_open = 0;
    if (ctx->lp_slot >= 0)
        ctx->shm->surfaces[ctx->lp_slot].flags &=
            ~COPLAND_SURF_VISIBLE;
    ctx->shm->dirty = 1;
}

/* ── Real Multi-User Lock/Login Account Loader & Salted SHA-256 Auth (5.jpg) ── */
static int sp_has_substr(const char *hay, const char *needle)
{
    for (int i = 0; hay[i]; i++) {
        int j = 0;
        while (needle[j] && hay[i + j] == needle[j]) j++;
        if (!needle[j]) return 1;
    }
    return 0;
}

void sprach_lock_load_users(struct sprach_ctx *ctx)
{
    /* A running session can only be resumed by its owner. Account
     * selection belongs to MDM, where a fresh session is created. */
    passwd_entry_t owner;
    ctx->lock_user = 0;
    ctx->lock_user_count = 0;
    ctx->lock_err_msg[0] = 0;
    if (musr_getpwuid((uint32_t)m4k_getuid(), &owner) == 0) {
        musr_strncpy(ctx->lock_usernames[0], owner.username, 23);
        ctx->lock_usernames[0][23] = 0;
        ctx->lock_user_count = 1;
    }
    memset(&owner, 0, sizeof(owner));
}

void sprach_lock_cycle_user(struct sprach_ctx *ctx, int delta)
{
    if (ctx->lock_user_count <= 1)
        return;
    int n = ctx->lock_user_count;
    ctx->lock_user = (ctx->lock_user + delta + n * 4) % n;
    ctx->lock_pw_len = 0;
    ctx->lock_pw[0] = '\0';
    ctx->lock_err_msg[0] = '\0';
}

int sprach_lock_try_unlock(struct sprach_ctx *ctx)
{
    passwd_entry_t owner;
    int found = musr_getpwuid((uint32_t)m4k_getuid(), &owner) == 0;
    int verified = found && owner.password_hash[0] &&
                   musr_verify_password(ctx->lock_pw, owner.password_hash);
    memset(&owner, 0, sizeof(owner));
    memset(ctx->lock_pw, 0, sizeof(ctx->lock_pw));
    ctx->lock_pw_len = 0;
    if (!verified) {
        musr_strncpy(ctx->lock_err_msg, found ? "Incorrect password" : "Account unavailable",
                     sizeof(ctx->lock_err_msg) - 1);
        sprach_draw_launchpad(ctx);
        return 0;
    }
    ctx->lock_err_msg[0] = 0;
    ctx->overlay_mode = OVERLAY_NONE;
    sprach_overlay_close(ctx);
    return 1;
}

void sprach_overlay_open(struct sprach_ctx *ctx, int mode)
{
    if (ctx->lp_open && ctx->overlay_mode == OVERLAY_LOCK) return;
    if (ctx->lp_slot < 0)
        return;
    sprach_dismiss_popups(ctx, POP_KEEP_NONE);
    ctx->overlay_mode = mode;
    ctx->lp_open = 1;
    if (mode == OVERLAY_LAUNCHPAD) {
        lp_scan(ctx->mobile_mode);
        lp_query[0] = '\0';
        lp_query_len = 0;
        lp_sel = -1;
        ctx->lp_page = 0;
        lp_rebuild_visible();
    } else if (mode == OVERLAY_LOCK) {
        sp_sl_blank();
        sprach_lock_load_users(ctx);
        ctx->lock_stage = 0;
        ctx->lock_pw_len = 0;
        ctx->lock_pw[0] = '\0';
        ctx->lock_err_msg[0] = '\0';
    }
    ctx->shm->surfaces[ctx->lp_slot].flags |= COPLAND_SURF_VISIBLE;
    sprach_raise_surface(ctx, ctx->lp_slot);
    sprach_draw_launchpad(ctx);
}

void sprach_overlay_close(struct sprach_ctx *ctx)
{
    if (ctx->overlay_mode == OVERLAY_LOCK) return;
    ctx->lp_open = 0;
    ctx->overlay_mode = OVERLAY_NONE;
    if (ctx->lp_slot >= 0)
        ctx->shm->surfaces[ctx->lp_slot].flags &= ~COPLAND_SURF_VISIBLE;
    ctx->shm->dirty = 1;
}

/* Focus an entry from Coverflow or Mission Control */
void sprach_overlay_focus_slot(struct sprach_ctx *ctx, int slot)
{
    sprach_overlay_close(ctx);
    if (slot == -1) {
        if (ctx->term_slot >= 0) {
            if (ctx->term_hidden) {
                ctx->term_hidden = 0;
                ctx->shm->surfaces[ctx->term_slot].flags |= COPLAND_SURF_VISIBLE;
            }
            if (ctx->term_desktop != ctx->desktop_idx)
                sprach_switch_desktop(ctx, ctx->term_desktop);
            ctx->active = -1;
            sprach_raise_surface(ctx, ctx->term_slot);
            focus_fg_slot = -1;
        }
    } else {
        struct sprach_client *c = sprach_client_by_slot(ctx, slot);
        if (c) {
            sprach_client_restore(ctx, c);
            ctx->active = -1;
            focus_fg_slot = c->slot;
        }
    }
    ctx->shm->dirty = 1;
}

/* Launch / handle click inside the active full-screen overlay. */
void sprach_launchpad_activate(struct sprach_ctx *ctx)
{
    int lx = ctx->mouse_x;
    int ly = ctx->mouse_y - MENUBAR_H;

    if (ctx->overlay_mode == OVERLAY_LOCK) {
        /* Bottom-right circular Power button */
        int dx = lx - (LP_W - 34);
        int dy = ly - (LP_H - TASKBAR_H - 34);
        if (dx >= -16 && dx <= 16 && dy >= -16 && dy <= 16 &&
            dx*dx + dy*dy <= 16*16) {
            ser_puts("[SPRACH] lockscreen power shutdown\n");
            m4k_power_shutdown();
            return;
        }
        if (ctx->lock_stage == 0) {
            ctx->lock_stage = 1;
            ctx->lock_pw_len = 0;
            ctx->lock_pw[0] = '\0';
            sprach_draw_launchpad(ctx);
            ser_puts("[SPRACH] lockscreen -> login card-flip\n");
            return;
        }
        /* Stage 1: clicking behind-left or behind-right user card flips real accounts */
        if (lx >= LP_W / 2 - 114 && lx < LP_W / 2 - 58 &&
            ly >= 152 && ly < 268) {
            sprach_lock_cycle_user(ctx, -1);
            sprach_draw_launchpad(ctx);
            return;
        }
        if (ctx->lock_user_count >= 3 &&
            lx >= LP_W / 2 + 58 && lx < LP_W / 2 + 114 &&
            ly >= 152 && ly < 268) {
            sprach_lock_cycle_user(ctx, 1);
            sprach_draw_launchpad(ctx);
            return;
        }
        /* Submit chevron arrow inside password pill -> salted SHA-256 auth */
        if (lx >= (LP_W - 196) / 2 + 168 && lx <= (LP_W - 196) / 2 + 198 &&
            ly >= 276 && ly <= 306) {
            sprach_lock_try_unlock(ctx);
            return;
        }
        /* Clicking inside the password text area focuses input without closing */
        if (lx >= (LP_W - 196) / 2 && lx < (LP_W - 196) / 2 + 168 &&
            ly >= 276 && ly <= 306) {
            return;
        }
        /* A click outside the form never submits a password. */
        return;
    }
    if (ctx->overlay_mode == OVERLAY_VDESKS) {
        int gw = 340, gh = 214, gap_x = 32, gap_y = 26;
        int gx0 = (LP_W - (gw * 2 + gap_x)) / 2;
        int gy0 = 64;
        for (int d = 0; d < SPRACH_DESKTOPS; d++) {
            int x = gx0 + (d % 2) * (gw + gap_x);
            int y = gy0 + (d / 2) * (gh + gap_y);
            if (lx >= x && lx < x + gw && ly >= y && ly < y + gh) {
                sprach_overlay_close(ctx);
                sprach_switch_desktop(ctx, d);
                return;
            }
        }
        sprach_overlay_close(ctx);
        return;
    }
    if (ctx->overlay_mode == OVERLAY_MISSION) {
        int slots[SPRACH_CLIENT_MAX + 1];
        int n = 0;
        if (ctx->term_slot >= 0 && ctx->term_desktop == ctx->desktop_idx)
            slots[n++] = -1;
        for (int i = 0; i < SPRACH_CLIENT_MAX && n < SPRACH_CLIENT_MAX; i++)
            if (ctx->clients[i].slot >= 0 && ctx->clients[i].desktop == ctx->desktop_idx)
                slots[n++] = ctx->clients[i].slot;
        if (n > 0) {
            int cols = (n <= 2) ? n : 3;
            int rows = (n + cols - 1) / cols;
            int cw = (LP_W - 80 - (cols - 1) * 20) / cols;
            int ch = (LP_H - 120 - (rows - 1) * 20) / rows;
            if (cw > 320) cw = 320;
            if (ch > 210) ch = 210;
            for (int i = 0; i < n; i++) {
                int x = 40 + (i % cols) * (cw + 20);
                int y = 72 + (i / cols) * (ch + 20);
                if (lx >= x && lx < x + cw && ly >= y && ly < y + ch) {
                    sprach_overlay_focus_slot(ctx, slots[i]);
                    return;
                }
            }
        }
        sprach_overlay_close(ctx);
        return;
    }
    if (ctx->overlay_mode == OVERLAY_COVERFLOW) {
        int slots[SPRACH_CLIENT_MAX + 1];
        int n = sprach_alt_entries(ctx, slots, SPRACH_CLIENT_MAX + 1);
        if (n > 0 && ctx->cf_sel >= 0 && ctx->cf_sel < n) {
            if (lx < LP_W / 2 - 130 && ctx->cf_sel > 0) {
                ctx->cf_sel--;
                sprach_draw_launchpad(ctx);
                return;
            }
            if (lx > LP_W / 2 + 130 && ctx->cf_sel + 1 < n) {
                ctx->cf_sel++;
                sprach_draw_launchpad(ctx);
                return;
            }
            sprach_overlay_focus_slot(ctx, slots[ctx->cf_sel]);
            return;
        }
        sprach_overlay_close(ctx);
        return;
    }
    if (ctx->overlay_mode == OVERLAY_BYPASS) {
        if (ly >= 390 && ly < 416) {
            if (lx >= 206 && lx < 322) {
                /* Execute first staged Bypass transfer into /export/bypass_out,
                 * or open Files if nothing is staged. */
                struct m4k_bus_bypass_item bi[4];
                int bn = m4k_bypass_list(bi, 4);
                int ran = 0;
                if (bn > 0) {
                    musr_sc_mkdir("/export");
                    musr_sc_mkdir("/export/bypass");
                    for (int k = 0; k < bn; k++) {
                        if (bi[k].state == M4K_BYPASS_ST_STAGED) {
                            const char *base = bi[k].src_path;
                            for (const char *p = base; *p; p++)
                                if (*p == '/') base = p + 1;
                            char dst[128];
                            int o = 0;
                            const char *pre = "/export/bypass/";
                            while (*pre && o < 120) dst[o++] = *pre++;
                            while (*base && o < 126) dst[o++] = *base++;
                            dst[o] = '\0';
                            (void)m4k_bypass_exec(bi[k].id, dst);
                            ran = 1;
                            break;
                        }
                    }
                }
                if (ran) {
                    sprach_draw_launchpad(ctx);
                    return;
                }
                sprach_overlay_close(ctx);
                sprach_launch_fm(ctx);
                return;
            }
            if (lx >= 342 && lx < 458) {
                (void)m4k_bypass_clear();
                m4k_clipboard_set("", 0, "text/plain");
                sprach_draw_launchpad(ctx);
                return;
            }
        }
        sprach_overlay_close(ctx);
        return;
    }

    /* Launchpad bottom quick bar: Recent Pic | Paste Board | Files */
    if (ly >= LP_BAR_Y && ly < LP_BAR_Y + 34) {
        int qx = (LP_W - 336) / 2;
        if (lx >= qx + 226 && lx < qx + 336) {
            sprach_overlay_close(ctx);
            sprach_launch_fm(ctx);
            return;
        }
        if (lx >= qx + 102 && lx < qx + 226) {
            sprach_overlay_open(ctx, OVERLAY_BYPASS);
            return;
        }
        if (lx >= qx && lx < qx + 102) {
            int fd = musr_sc_open("/export/pictures/latest.txt", O_RDONLY);
            if (fd >= 0) {
                char pbuf[64];
                int n = musr_sc_read(fd, pbuf, (int)sizeof(pbuf) - 1);
                musr_sc_close(fd);
                if (n > 0) {
                    while (n > 0 && (pbuf[n - 1] == '\n' || pbuf[n - 1] == '\r'))
                        n--;
                    pbuf[n] = '\0';
                    sprach_notify(ctx, "Recent Pic", pbuf);
                } else {
                    sprach_notify(ctx, "Recent Pic", "No recent screenshots yet");
                }
            } else {
                sprach_notify(ctx, "Recent Pic", "No recent screenshots yet");
            }
            sprach_overlay_close(ctx);
            return;
        }
    }

    /* Launchpad icon cells (7x4 desktop or 4x4 mobile touch grid) */
    {
        int lp_cols = ctx->mobile_mode ? 4 : LP_COLS;
        int lp_rows = ctx->mobile_mode ? 4 : LP_ROWS;
        int lp_cw   = ctx->mobile_mode ? 88 : LP_CELL_W;
        int lp_ch   = ctx->mobile_mode ? 92 : LP_CELL_H;
        int lp_gx   = (LP_W - lp_cols * lp_cw) / 2;
        int lp_per_page = lp_cols * lp_rows;
        int start_idx = ctx->lp_page * lp_per_page;
        for (int cell = 0; cell < lp_per_page && (start_idx + cell) < lp_vis_count; cell++) {
            int cx = lp_gx + (cell % lp_cols) * lp_cw;
            int cy = LP_GRID_Y + (cell / lp_cols) * lp_ch;
            if (lx >= cx && lx < cx + lp_cw &&
                ly >= cy && ly < cy + lp_ch) {
                lp_activate_index(ctx, start_idx + cell);
                ctx->overlay_mode = OVERLAY_NONE;
                return;
            }
        }
    }
    /* background click closes the launchpad */
    sprach_overlay_close(ctx);
}


/** Launch only catalogued applications. Resolve package paths locally. */
int sp_launch_named(struct sprach_ctx *ctx, const char *name) {
	lp_scan(0);
	int match = -1;
	for (int i = 0; i < lp_app_count; i++) {
		if (sp_name_is(lp_apps[i].name, name)) {
			if (match >= 0)
				return -3;
			match = i;
		}
	}
	if (match < 0)
		return -3;
	if (ctx->mobile_mode)
		sprach_set_mobile_mode(ctx, 0);
	if (ctx->lp_open)
		sprach_overlay_close(ctx);
	lp_query[0] = 0;
	lp_query_len = 0;
	lp_rebuild_visible();
	for (int i = 0; i < lp_vis_count; i++) {
		if (lp_visible[i] == match) {
			lp_activate_index(ctx, i);
			return 0;
		}
	}
	return -3;
}
