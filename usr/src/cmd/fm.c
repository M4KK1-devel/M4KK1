/*
 * ==== FILE MANAGER ====
 * M4KK1 4P1 - fm.c
 * Description: Graphical file manager with tab support
 *
 * A standalone Copland client (same model as /bin/terminal): owns a
 * pixel buffer rendered via m4k_gfx_blit, receives keyboard events
 * through the Sprach FM mailbox, and manages up to 16 directory tabs.
 *
 * Tabs: Ctrl+T new tab, Ctrl+W close tab, Ctrl+Tab next tab.
 * Address bar: Ctrl+L focus.  Hidden files: Ctrl+H toggle.
 * Navigation: single click enters a directory.
 * Back/Forward: Alt+Left / Alt+Right (kernel chord 0x1C/0x1D) or
 * the "<" ">" arrows in the address bar; breadcrumb segments jump
 * to an ancestor directory.  History is browser-style (forward
 * entries are truncated on every new push).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"
#include "../lib/libcopland.h"
#include "../lib/musr_inline.h"
#include "../lib/icons.h"
#include "../lib/icons_data.h"
#include "../lib/ui_apple.h"

/* Globals required by m4sh.h */
int out_fd = 1;
char cwd[256] = "/";

/* ── Window geometry ── */
#define FM_W          560
#define FM_H          400
#define FM_TITLE_H    UA_TITLE_H
#define FM_TAB_H      20
#define FM_ADDR_H     22
#define FM_ROW_H      16
#define FM_ROWS       ((FM_H - FM_TITLE_H - FM_TAB_H - FM_ADDR_H - 18) / FM_ROW_H)

/* Palette: design tokens, not local guesses.  The old orange titlebar
 * existed in this one app only — exactly the drift a token file
 * prevents. */
#define FM_COL_TITLE   UA_WINDOW_TITLE
#define FM_COL_BODY    UA_WINDOW_BG
#define FM_COL_TAB     UA_SIDEBAR
#define FM_COL_TABSEL  UA_WINDOW_BG
#define FM_COL_TEXT    UA_LABEL
#define FM_COL_SEL     UA_BLUE_TINT2

/* ── Tabs ── */
#define FM_MAX_TABS 16
struct fm_tab {
    int in_use;
    char path[200];
    int hidden_files;   /* per-tab Ctrl+H state */
    int sel;            /* selected row in the list */
};
static struct fm_tab fm_tabs[FM_MAX_TABS];
static int fm_cur_tab = 0;

/* ── Navigation history (browser-style Back/Forward) ──
 * One stack per tab.  hcur == hlen means "at the newest entry";
 * Back moves hcur back, Forward moves it forward.  Any new push
 * truncates the forward tail (hcur+1..) first.  8+1 slots: the
 * current path always lives at hist[hcur] so back is a pure index
 * move. */
#define FM_HIST_MAX 8
static int fm_streq(const char *a, const char *b);   /* fwd */
static char fm_hist[FM_MAX_TABS][FM_HIST_MAX + 1][200];
static int fm_hist_len[FM_MAX_TABS];
static int fm_hist_cur[FM_MAX_TABS];

/* Reset the history to exactly one entry (path) — used on tab
 * creation and when the last tab closes. */
static void fm_hist_reset(int tab, const char *path)
{
    musr_strncpy(fm_hist[tab][0], path, sizeof(fm_hist[tab][0]) - 1);
    fm_hist_len[tab] = 1;
    fm_hist_cur[tab] = 0;
}

/* Push a new location: truncate the forward tail, drop the oldest
 * entry when full, copy path in.  Caller reloads the directory. */
static void fm_hist_push(struct fm_tab *t, const char *path)
{
    int tab = (int)(t - fm_tabs);
    if (tab < 0 || tab >= FM_MAX_TABS)
        return;
    int len = fm_hist_len[tab];
    int cur = fm_hist_cur[tab];
    /* already there → no-op */
    if (len > 0 && cur < len && fm_streq(fm_hist[tab][cur], path))
        return;
    if (cur < len - 1)
        len = cur + 1;              /* truncate forward tail */
    if (len > FM_HIST_MAX) {
        for (int i = 1; i <= FM_HIST_MAX; i++)
            musr_strncpy(fm_hist[tab][i - 1], fm_hist[tab][i],
                         sizeof(fm_hist[tab][0]) - 1);
        len = FM_HIST_MAX;
    }
    musr_strncpy(fm_hist[tab][len], path, sizeof(fm_hist[tab][0]) - 1);
    fm_hist_len[tab] = len + 1;
    fm_hist_cur[tab] = len;
    ser_puts("[FM] NAV PUSH ");
    ser_puts(fm_hist[tab][len]);
    ser_puts(" (");
    print_u32((uint32_t)len);
    ser_puts("/");
    print_u32((uint32_t)len);
    ser_puts(")\n");
}

/* Back: move the cursor one entry back.  Returns 1 when the tab's
 * path changed (caller must fm_load_dir). */
static int fm_hist_back(struct fm_tab *t)
{
    int tab = (int)(t - fm_tabs);
    if (tab < 0 || tab >= FM_MAX_TABS || fm_hist_cur[tab] <= 0)
        return 0;
    fm_hist_cur[tab]--;
    musr_strncpy(t->path, fm_hist[tab][fm_hist_cur[tab]],
                 sizeof(t->path) - 1);
    ser_puts("[FM] NAV BACK ");
    ser_puts(t->path);
    ser_puts(" (");
    print_u32((uint32_t)fm_hist_cur[tab]);
    ser_puts("/");
    print_u32((uint32_t)(fm_hist_len[tab] - 1));
    ser_puts(")\n");
    return 1;
}

/* Forward: move the cursor one entry forward. */
static int fm_hist_forward(struct fm_tab *t)
{
    int tab = (int)(t - fm_tabs);
    if (tab < 0 || tab >= FM_MAX_TABS ||
        fm_hist_cur[tab] >= fm_hist_len[tab] - 1)
        return 0;
    fm_hist_cur[tab]++;
    musr_strncpy(t->path, fm_hist[tab][fm_hist_cur[tab]],
                 sizeof(t->path) - 1);
    ser_puts("[FM] NAV FWD ");
    ser_puts(t->path);
    ser_puts(" (");
    print_u32((uint32_t)fm_hist_cur[tab]);
    ser_puts("/");
    print_u32((uint32_t)(fm_hist_len[tab] - 1));
    ser_puts(")\n");
    return 1;
}

/* Directory listing cache (reloaded on navigation) */
struct fm_entry {
    char name[DIRENT_NAME_MAX];
    int is_dir;
};
static struct fm_entry fm_entries[48];
#define FM_MAX_ENTRIES 48
static int fm_count = 0;
static int fm_truncated = 0;  /* dir had ≥48 entries — list clipped */

/* Rename / new-folder input state: 0 = none, 1 = rename, 2 = mkdir */
static int fm_op_mode;
static char fm_op_buf[64];

/* Text preview mode (Enter on a .txt/.c/.h file): renders the first
 * PREVIEW_LINES lines read-only.  Esc/Enter returns to the listing. */
static int fm_preview = 0;
static char fm_preview_title[64];
static char fm_preview_lines[24][76];
static int fm_preview_count = 0;

/* Mouse click forwarding (Sprach → FM).  Same mailbox ring as keys,
 * but control codes 0xF1 (click) / 0xF2 (double click) arrive with
 * two payload bytes (lx, ly — window-local coords) that follow in
 * the ring. */
#define FM_MB_CLICK     0xF1
#define FM_MB_DBLCLICK  0xF2

/* Address-bar edit buffer (Ctrl+L activates) */
static int fm_addr_edit = 0;
static char fm_addr_buf[200];

/* Sprach → FM key mailbox (same protocol as the terminal mailbox;
 * Sprach writes keys of the focused FM window here). */
#define FM_MB_BACK     0x1C   /* Alt+Left  (kernel chord) */
#define FM_MB_FWD      0x1D   /* Alt+Right (kernel chord) */
struct fm_mailbox {
    uint32_t magic;
#define FM_MAILBOX_MAGIC 0x464D4B31u   /* "FMK1" */
    uint32_t write_idx;
    uint32_t read_idx;
    unsigned char buf[64];
};
#define FM_MAILBOX_BASE 0x00610000
static volatile struct fm_mailbox *fm_mb =
    (volatile struct fm_mailbox *)FM_MAILBOX_BASE;

/* ── 5x7 font: 5 COLUMNS x 7 ROWS, bit0 = top row ──
 *
 * The previous table carried only 91 of the 96 glyphs (three entries
 * were lost inside the lowercase block), so every character from 'h'
 * onward rendered as its neighbour three positions to the right --
 * "home" came out as "Ilohv".  This table is generated mechanically
 * from the row-major font shared by sprach/libui, which keeps the two
 * in step; 96 entries = 0x20..0x7F. */
static const uint8_t fm_font5x7[96][5] = {
    {0,0,0,0,0},{0,0,95,0,0},{0,7,0,7,0},{20,127,20,127,20},{36,42,127,42,18},{35,19,8,100,98},{54,73,85,34,80},{0,5,3,0,0},
    {0,28,34,65,0},{0,65,34,28,0},{20,8,62,8,20},{8,8,62,8,8},{0,80,48,0,0},{8,8,8,8,8},{0,96,96,0,0},{64,48,8,6,1},
    {62,81,73,69,62},{0,66,127,64,0},{66,97,81,73,70},{34,65,73,73,54},{24,20,18,127,16},{39,69,69,69,57},{60,74,73,73,48},{1,113,9,5,3},
    {54,73,73,73,54},{6,73,73,73,62},{0,54,54,0,0},{0,86,54,0,0},{8,20,34,65,0},{20,20,20,20,20},{0,65,34,20,8},{2,1,81,9,6},
    {50,73,121,65,62},{126,9,9,9,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,65,62},{127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},
    {127,8,8,8,127},{0,65,127,65,0},{32,64,65,63,1},{127,8,20,34,65},{127,64,64,64,64},{127,2,12,2,127},{127,2,4,8,127},{62,65,65,65,62},
    {127,9,9,9,6},{62,65,81,33,94},{127,9,25,41,70},{70,73,73,73,49},{1,1,127,1,1},{63,64,64,64,63},{31,32,64,32,31},{127,32,24,32,127},
    {99,20,8,20,99},{3,4,120,4,3},{97,81,73,69,67},{0,127,65,65,0},{1,6,8,48,64},{0,65,65,127,0},{4,2,1,2,4},{64,64,64,64,64},
    {0,1,2,4,0},{32,84,84,84,120},{127,68,68,68,56},{56,68,68,68,40},{56,68,68,68,127},{56,84,84,84,24},{8,126,9,1,2},{12,82,82,82,62},
    {127,4,4,4,120},{0,68,125,64,0},{32,64,68,61,0},{127,16,40,68,0},{0,65,127,64,0},{124,4,120,4,120},{124,4,4,4,120},{56,68,68,68,56},
    {124,20,20,20,8},{8,20,20,20,124},{124,8,4,4,8},{72,84,84,84,36},{4,63,68,64,32},{60,64,64,32,124},{28,32,64,32,28},{60,64,48,64,60},
    {68,40,16,40,68},{12,80,80,80,60},{68,100,84,76,68},{8,54,65,65,0},{0,0,127,0,0},{0,65,65,54,8},{2,1,2,4,2},{0,0,0,0,0},
};

static void fm_rect(uint32_t *buf, int bw, int x, int y, int w, int h,
                    uint32_t c)
{
    /* Clip against the framebuffer geometry (FM_W×FM_H).  bw is a
     * *pitch*, never a width bound — callers may legitimately pass
     * a stride that differs from the drawable width someday. */
    int x0 = x > 0 ? x : 0;
    int y0 = y > 0 ? y : 0;
    int x1 = x + w;
    int y1 = y + h;
    if (x1 > FM_W)
        x1 = FM_W;
    if (y1 > FM_H)
        y1 = FM_H;
    for (int r = y0; r < y1; r++)
        musr_fill32(buf + (size_t)r * bw + x0,
                    (size_t)(x1 - x0), c);
}

static void fm_char(uint32_t *buf, int bw, int x, int y, char ch,
                    uint32_t fg)
{
    if (ch < 0x20 || ch > 0x7F)
        return;
    const uint8_t *g = fm_font5x7[(int)ch - 0x20];
    /* Clip glyph box once against the framebuffer; pixels are
     * written directly — the old path made 35 fm_rect calls per
     * character, each redoing the full clip walkthrough. */
    int x0 = x > 0 ? x : 0;
    int y0 = y > 0 ? y : 0;
    int x1 = x + 5;
    int y1 = y + 7;
    if (x1 > FM_W)
        x1 = FM_W;
    if (y1 > FM_H)
        y1 = FM_H;
    for (int col = x0 - x; col < 5 && x + col < x1; col++)
        for (int row = y0 - y; row < 7 && y + row < y1; row++)
            if (g[col] & (1u << row))
                buf[(size_t)(y + row) * bw + x + col] = fg;
}

static void fm_str(uint32_t *buf, int bw, int x, int y, const char *s,
                   uint32_t fg)
{
    while (*s) {
        fm_char(buf, bw, x, y, *s++, fg);
        x += 6;
    }
}

static int fm_strlen(const char *s)
{
    int n = 0;
    while (s && s[n])
        n++;
    return n;
}

static int fm_streq(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

/* ── Home directory: mini passwd.db lookup ──
 * passwd.db lines are "name:uid:gid:home:shell:gecos:hash".  We only
 * need uid → home, so a minimal field walker suffices (musr_getpwuid
 * drags the whole m4sh shell along). */
static void fm_default_home(char *out, int cap)
{
    int uid = m4k_getuid();
    out[0] = '/'; out[1] = '\0';
    int fd = musr_sc_open("/export/cfg/passwd.db", O_RDONLY);
    if (fd < 0)
        return;
    static char buf[1024];
    int n = musr_sc_read(fd, buf, sizeof(buf) - 1);
    musr_sc_close(fd);
    if (n <= 0)
        return;
    buf[n] = '\0';
    /* walk lines */
    int i = 0;
    while (i < n) {
        int ls = i;
        while (i < n && buf[i] != '\n')
            i++;
        int le = i;
        if (i < n)
            i++;
        /* fields: name(0) uid(1) gid(2) home(3) ... */
        int f = 0, fs = ls, uid_v = -1, hs = -1, he = -1;
        for (int j = ls; j <= le; j++) {
            if (j == le || buf[j] == ':') {
                if (f == 1 && uid_v < 0) {
                    uid_v = 0;
                    for (int q = fs; q < j; q++)
                        if (buf[q] >= '0' && buf[q] <= '9')
                            uid_v = uid_v * 10 + (buf[q] - '0');
                }
                if (f == 3 && hs < 0) {
                    hs = fs; he = j;
                }
                f++;
                fs = j + 1;
            }
        }
        if (uid_v == uid && hs >= 0 && he > hs) {
            int len = he - hs;
            if (len > cap - 1)
                len = cap - 1;
            for (int q = 0; q < len; q++)
                out[q] = buf[hs + q];
            out[len] = '\0';
            return;
        }
    }
}

/* ── Rendering ── */
static uint32_t fm_buf[FM_W * FM_H];

static void fm_icon16(uint32_t *ic, int x, int y)
{
    for (int yy = 0; yy < 16; yy++)
        for (int xx = 0; xx < 16; xx++) {
            uint32_t px = ic[(yy * 2) * 32 + xx * 2];
            if (!(px >> 24))
                continue;   /* transparent */
            fm_buf[(y + yy) * FM_W + x + xx] = px;
        }
}

/* Entry icon by name: directory variants, extension match, generic. */
static uint32_t *fm_entry_icon(int idx)
{
    if (fm_entries[idx].is_dir) {
        /* Named folder variants (home/config/...) fall back to the
         * plain folder icon from the procedural set. */
        const char *nm = fm_entries[idx].name;
        uint32_t *dir_ic = (uint32_t *)icons_data_find("dir");
        if (!dir_ic)
            return icon_folder;
        if (fm_streq(nm, "home") || fm_streq(nm, "root"))
            dir_ic = (uint32_t *)icons_data_find("dir_home");
        else if (fm_streq(nm, "etc"))
            dir_ic = (uint32_t *)icons_data_find("dir_config");
        else if (fm_streq(nm, "doc") || fm_streq(nm, "docs")
                 || fm_streq(nm, "documents"))
            dir_ic = (uint32_t *)icons_data_find("dir_documents");
        else if (fm_streq(nm, "download") || fm_streq(nm, "downloads"))
            dir_ic = (uint32_t *)icons_data_find("dir_downloads");
        else if (fm_streq(nm, "music") || fm_streq(nm, "audio"))
            dir_ic = (uint32_t *)icons_data_find("dir_music");
        else if (fm_streq(nm, "desktop"))
            dir_ic = (uint32_t *)icons_data_find("dir_desktop");
        if (dir_ic)
            return dir_ic;
        return icon_folder;
    }
    const char *nm = fm_entries[idx].name;
    int len = fm_strlen(nm);
    if (len >= 4 && nm[len-4]=='.' && nm[len-3]=='t' && nm[len-2]=='x'
        && nm[len-1]=='t')
        return icon_text;
    if (len >= 2 && nm[len-2]=='.' && (nm[len-1]=='c' || nm[len-1]=='h'))
        return icon_code;
    return icon_file;
}

/* ── Directory loading ── */
static void fm_load_dir(struct fm_tab *t)
{
    fm_count = 0;
    int fd = musr_sc_open(t->path, O_RDONLY);
    if (fd < 0)
        return;
    /* Single call, capacity-sized: kernel getdents has no cookie —
     * repeated calls would re-walk the B-tree from entry 0 and
     * duplicate every name.  FM_MAX_ENTRIES == 48 slots. */
    struct dirent dbuf[48];
    int n = musr_sc_getdents(fd, dbuf, 48);
    musr_sc_close(fd);
    if (n < 0)
        n = 0;
    if (n > 48)
        n = 48;
    for (int i = 0; i < n && fm_count < 48; i++) {
        if (dbuf[i].name[0] == '.' && !t->hidden_files)
            continue;
        musr_strncpy(fm_entries[fm_count].name, dbuf[i].name,
                     DIRENT_NAME_MAX - 1);
        fm_entries[fm_count].is_dir = (dbuf[i].type == 2);
        fm_count++;
    }
    /* Surface truncation in the status bar instead of failing silent:
     * 48 shown of N means the dir is bigger than the cache. */
    fm_truncated = (n == 48);
    t->sel = 0;
}

static void fm_path_join(struct fm_tab *t, const char *sub)
{
    int n = fm_strlen(t->path);
    if (n > 1 && t->path[n - 1] == '/')
        t->path[n - 1] = '\0';
    /* handle ".." */
    if (sub[0] == '.' && sub[1] == '.' && sub[2] == '\0') {
        int i = fm_strlen(t->path);
        while (i > 0 && t->path[i] != '/')
            i--;
        if (i > 0)
            t->path[i] = '\0';
        else {
            t->path[0] = '/';
            t->path[1] = '\0';
        }
        return;
    }
    if (n + 1 + fm_strlen(sub) >= (int)sizeof(t->path) - 1)
        return;
    if (t->path[1] != '\0' || t->path[0] != '/') {
        t->path[n] = '/';
        n++;
    } else
        t->path[n] = '\0';
    musr_strncpy(t->path + n, sub, sizeof(t->path) - 1 - n);
}

/* ── Rendering ── */

/* Tab caption: the last path component, with root spelled out.  A lone
 * "/" tab reads as an empty tab, and "File System" is what the root
 * directory actually is. */
static const char *fm_tab_label(const struct fm_tab *t)
{
    const char *lbl = t->path;
    const char *p;

    for (p = lbl; *p; p++)
        if (*p == '/')
            lbl = p + 1;
    if (*lbl)
        return lbl;
    if (t->path[0] == '/' && t->path[1] == 0)
        return "File System";
    return "/";
}

static void fm_render(void)
{
    struct fm_tab *t = &fm_tabs[fm_cur_tab];

    /* Window chrome: one titlebar, traffic lights on the left, app
     * name centred.  This window used to carry the only orange bar and
     * the only top-right text "x" in the system, so it looked like a
     * program from another desktop.  Same geometry as every other
     * window now. */
    fm_rect(fm_buf, FM_W, 0, 0, FM_W, FM_TITLE_H, FM_COL_TITLE);
    fm_rect(fm_buf, FM_W, 0, FM_TITLE_H - 1, FM_W, 1, UA_SEP);
    ua_disc(fm_buf, FM_W, FM_H, UA_TRAFFIC_X0, FM_TITLE_H / 2,
            UA_TRAFFIC_R, UA_TL_CLOSE, UA_TL_CLOSE_RIM);
    ua_disc(fm_buf, FM_W, FM_H, UA_TRAFFIC_X0 + UA_TRAFFIC_GAP,
            FM_TITLE_H / 2, UA_TRAFFIC_R, UA_TL_MIN, UA_TL_MIN_RIM);
    ua_disc(fm_buf, FM_W, FM_H, UA_TRAFFIC_X0 + UA_TRAFFIC_GAP * 2,
            FM_TITLE_H / 2, UA_TRAFFIC_R, UA_TL_MAX, UA_TL_MAX_RIM);
    fm_str(fm_buf, FM_W, (FM_W - 5 * 6) / 2, FM_TITLE_H / 2 - 3,
           "Files", UA_LABEL2);

    /* Tab strip.  The strip background must be filled for the WHOLE
     * width first: only in-use tabs paint their own plate, so the rest
     * of the strip kept whatever the buffer held at boot (zeros =
     * black), which read as a rendering failure rather than "one tab
     * open". */
    fm_rect(fm_buf, FM_W, 0, FM_TITLE_H, FM_W, FM_TAB_H, FM_COL_TAB);
    int tx = 0;
    for (int i = 0; i < FM_MAX_TABS; i++) {
        if (!fm_tabs[i].in_use)
            continue;
        /* Width follows the caption instead of a fixed 64 px slot:
         * "root" and "File System" used to get the same box, so long
         * names ran into the next tab. */
        const char *lbl = fm_tab_label(&fm_tabs[i]);
        int nl = fm_strlen(lbl);
        int maxc;
        int tw = 12 + nl * 6;

        if (tw < 56)
            tw = 56;
        if (tw > 110)
            tw = 110;
        maxc = (tw - 8) / 6;
        fm_rect(fm_buf, FM_W, tx, FM_TITLE_H, tw, FM_TAB_H,
                (i == fm_cur_tab) ? FM_COL_TABSEL : FM_COL_TAB);
        for (int k = 0; k < nl && k < maxc; k++)
            fm_char(fm_buf, FM_W, tx + 4 + k * 6, FM_TITLE_H + 6, lbl[k],
                    (i == fm_cur_tab) ? FM_COL_TEXT : 0x00505050);
        if (nl > maxc && maxc >= 2)
            fm_str(fm_buf, FM_W, tx + 4 + (maxc - 2) * 6,
                   FM_TITLE_H + 6, "..", 0x00505050);
        tx += tw;
        if (tx >= FM_W - 70)
            break;
    }

    /* Address bar: [ < > ] breadcrumb path bar.  Back/Forward arrow
     * boxes (18x14) first, enabled only when history allows the move;
     * then the path as clickable segments (" / export / root ")
     * separated by '>' glyphs.  Edit mode (Ctrl+L) replaces it with
     * the plain editable line, as before. */
    fm_rect(fm_buf, FM_W, 0, FM_TITLE_H + FM_TAB_H, FM_W, FM_ADDR_H,
            fm_addr_edit ? 0x00FFFFFF : 0x00E0E0E8);
    fm_rect(fm_buf, FM_W, 0, FM_TITLE_H + FM_TAB_H + FM_ADDR_H - 1, FM_W, 1,
            0x00A0A0A8);
    if (fm_addr_edit) {
        fm_str(fm_buf, FM_W, 6, FM_TITLE_H + FM_TAB_H + 7,
               fm_addr_buf, FM_COL_TEXT);
    } else {
        int tab = fm_cur_tab;
        int can_back = fm_hist_cur[tab] > 0;
        int can_fwd = fm_hist_cur[tab] < fm_hist_len[tab] - 1;
        int by = FM_TITLE_H + FM_TAB_H + 4;
        /* back box */
        fm_rect(fm_buf, FM_W, 2, by, 18, 14, can_back ? 0x00FFFFFF
                                                      : 0x00C8C8D0);
        fm_char(fm_buf, FM_W, 8, by + 4, '<',
                can_back ? 0x003060C0 : 0x00888888);
        /* forward box */
        fm_rect(fm_buf, FM_W, 22, by, 18, 14, can_fwd ? 0x00FFFFFF
                                                      : 0x00C8C8D0);
        fm_char(fm_buf, FM_W, 28, by + 4, '>',
                can_fwd ? 0x003060C0 : 0x00888888);
        /* breadcrumb segments: walk path components, accumulate x */
        fm_str(fm_buf, FM_W, 44, by + 4, "/", FM_COL_TEXT);
        int x = 50;
        const char *p = t->path;
        while (*p && x < FM_W - 40) {
            while (*p == '/')
                p++;
            const char *seg = p;
            while (*p && *p != '/')
                p++;
            int slen = (int)(p - seg);
            if (slen > 0) {
                if (x + slen * 6 > FM_W - 24)
                    break;   /* clip long paths at the right edge */
                for (int q = 0; q < slen; q++)
                    fm_char(fm_buf, FM_W, x + q * 6, by + 4, seg[q],
                            0x002040A0);
                x += slen * 6;
                /* separator belongs BETWEEN components: draw it only
                 * when another component follows, or the path reads
                 * "/export/root>" with a dangling chevron. */
                {
                    const char *nxt = p;
                    while (*nxt == '/')
                        nxt++;
                    if (*nxt)
                        fm_char(fm_buf, FM_W, x, by + 4, '>',
                                0x00909090);
                }
                x += 6;
            }
        }
    }

    /* File rows (or the text preview when active) */
    fm_rect(fm_buf, FM_W, 0, FM_TITLE_H + FM_TAB_H + FM_ADDR_H,
            FM_W, FM_H - FM_TITLE_H - FM_TAB_H - FM_ADDR_H, FM_COL_BODY);
    if (fm_preview) {
        /* read-only text preview */
        fm_str(fm_buf, FM_W, 8, FM_TITLE_H + FM_TAB_H + FM_ADDR_H + 4,
               fm_preview_title, 0x002040A0);
        int y0 = FM_TITLE_H + FM_TAB_H + FM_ADDR_H + 18;
        for (int i = 0; i < fm_preview_count; i++)
            fm_str(fm_buf, FM_W, 8, y0 + i * 12, fm_preview_lines[i],
                   FM_COL_TEXT);
        fm_str(fm_buf, FM_W, 8, FM_H - 30,
               "Esc: back to listing", 0x00707070);
    } else {
    for (int i = 0; i < fm_count && i < FM_ROWS; i++) {
        int y = FM_TITLE_H + FM_TAB_H + FM_ADDR_H + 2 + i * FM_ROW_H;
        if (i == t->sel)
            fm_rect(fm_buf, FM_W, 2, y - 1, FM_W - 4, FM_ROW_H, FM_COL_SEL);
        /* typed icon from the shared icons.c set (16x16 scaled) */
        fm_icon16(fm_entry_icon(i), 6, y);
        fm_str(fm_buf, FM_W, 26, y + 3, fm_entries[i].name,
               fm_entries[i].is_dir ? 0x002040A0 : FM_COL_TEXT);
    }
    /* Empty directory: a centred empty state instead of a blank body —
     * an empty list otherwise reads as "FM is broken", not "folder is
     * empty" (root's home /export/root boots empty by design). */
    if (fm_count == 0) {
        int top = FM_TITLE_H + FM_TAB_H + FM_ADDR_H;
        int cy = top + (FM_H - 20 - top) / 2 - 26;
        const char *t1 = "This folder is empty";
        const char *t2 = "Nothing to show here yet";
        int bx = FM_W / 2 - 22;
        /* dashed folder plate: two rects read as a crate at this size */
        fm_rect(fm_buf, FM_W, bx, cy - 6, 44, 30, 0x00ECEDEF);
        fm_rect(fm_buf, FM_W, bx, cy - 6, 44, 1, 0x00C8CACE);
        fm_rect(fm_buf, FM_W, bx, cy + 23, 44, 1, 0x00C8CACE);
        fm_rect(fm_buf, FM_W, bx, cy - 6, 1, 30, 0x00C8CACE);
        fm_rect(fm_buf, FM_W, bx + 43, cy - 6, 1, 30, 0x00C8CACE);
        fm_rect(fm_buf, FM_W, bx + 12, cy + 4, 20, 12, 0x00D8DADD);
        fm_str(fm_buf, FM_W, (FM_W - fm_strlen(t1) * 6) / 2, cy + 40,
               t1, 0x00565A62);
        fm_str(fm_buf, FM_W, (FM_W - fm_strlen(t2) * 6) / 2, cy + 56,
               t2, 0x0090989C);
    }
    }

    /* Status bar: "items: N  tab M" — N printed with a generic digit
     * loop (the old /10 %10 form broke beyond 99 entries). */
    int sy = FM_H - 14;
    fm_rect(fm_buf, FM_W, 0, sy, FM_W, 14, 0x00D0D0D8);
    char st[48];
    int k = 0;
    const char *a = "items: ";
    while (*a && k < 40)
        st[k++] = *a++;
    char digits[12];
    int nd = 0;
    int cnt = fm_count;
    do {
        digits[nd++] = (char)('0' + cnt % 10);
        cnt /= 10;
    } while (cnt > 0 && nd < 11);
    while (nd > 0 && k < 42)
        st[k++] = digits[--nd];
    if (fm_truncated && k < 43)
        st[k++] = '+';   /* more than 48 entries — list is clipped */
    const char *b = "  tab ";
    while (*b && k < 46)
        st[k++] = *b++;
    st[k++] = '0' + (char)(fm_cur_tab + 1);
    st[k] = '\0';
    fm_str(fm_buf, FM_W, 6, sy + 4, st, 0x00404040);

    /* Operation input line (rename / new folder): replaces the
     * status text with a labelled prompt + live buffer. */
    if (fm_op_mode) {
        fm_rect(fm_buf, FM_W, 0, sy, FM_W, 14, 0x00F0F0C0);
        fm_str(fm_buf, FM_W, 6, sy + 4,
               fm_op_mode == 1 ? "rename: " : "new folder: ",
               0x00804010);
        fm_str(fm_buf, FM_W, 6 + 7 * 6, sy + 4, fm_op_buf,
               0x00202020);
    }
}

/* ── Input handling ── */
static void fm_new_tab(void)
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

static void fm_close_tab(void)
{
    fm_tabs[fm_cur_tab].in_use = 0;
    for (int i = 0; i < FM_MAX_TABS; i++) {
        if (fm_tabs[i].in_use) {
            fm_cur_tab = i;
            fm_load_dir(&fm_tabs[i]);
            return;
        }
    }
    /* last tab closed: open a fresh one at / */
    fm_tabs[fm_cur_tab].in_use = 1;
    musr_strncpy(fm_tabs[fm_cur_tab].path, "/", 2);
    fm_hist_reset(fm_cur_tab, "/");
    fm_load_dir(&fm_tabs[fm_cur_tab]);
}

static void fm_next_tab(void)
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

/* Build /path/to/file from the current tab + entry name. */
static void fm_full_path(struct fm_tab *t, const char *name, char *out,
                         int cap)
{
    int n = fm_strlen(t->path);
    int i = 0;
    for (; i < n && i < cap - 1; i++)
        out[i] = t->path[i];
    if (i > 0 && out[i - 1] != '/' && i < cap - 1)
        out[i++] = '/';
    for (const char *p = name; *p && i < cap - 1; p++)
        out[i++] = *p;
    out[i] = '\0';
}

/* Load a text file into the preview buffer (first 24 lines x 75 chars). */
static void fm_preview_load(struct fm_tab *t, const char *name)
{
    char path[232];
    fm_full_path(t, name, path, sizeof(path));
    int fd = musr_sc_open(path, O_RDONLY);
    if (fd < 0) {
        fm_preview_count = 0;
    } else {
        static char pbuf[4096];
        int n = musr_sc_read(fd, pbuf, sizeof(pbuf) - 1);
        musr_sc_close(fd);
        if (n < 0)
            n = 0;
        pbuf[n] = '\0';
        int line = 0, col = 0, i = 0;
        while (i < n && line < 24) {
            char c = pbuf[i];
            if (c == '\n') {
                fm_preview_lines[line][col] = '\0';
                line++; col = 0;
            } else if (c != '\r' && col < 75) {
                fm_preview_lines[line][col++] = (c < 0x20) ? ' ' : c;
            }
            i++;
        }
        if (col > 0 && line < 24)
            fm_preview_lines[line][col] = '\0';
        else if (col > 0)
            line++;   /* last partial line counts */
        fm_preview_count = (col > 0 && line <= 24) ? line :
                           (line > 24 ? 24 : line);
        if (fm_preview_count < 0)
            fm_preview_count = 0;
    }
    /* title: "[preview] name" */
    int k = 0;
    const char *p = "[preview] ";
    while (*p && k < 62) fm_preview_title[k++] = *p++;
    const char *q = name;
    while (*q && k < 62) fm_preview_title[k++] = *q++;
    fm_preview_title[k] = '\0';
    fm_preview = 1;
}

static void fm_open_selected(void)
{
    struct fm_tab *t = &fm_tabs[fm_cur_tab];
    if (t->sel < 0 || t->sel >= fm_count)
        return;
    if (fm_entries[t->sel].is_dir) {
        fm_path_join(t, fm_entries[t->sel].name);
        fm_hist_push(t, t->path);
        fm_load_dir(t);
        fm_preview = 0;
        return;
    }
    /* Regular file: extension → associated app.
     * .c/.h/.txt/.sh → altr / m4shg (as before)
     * .wav           → mpl4yer (path handoff via
     *                 /export/cfg/mpl4yer/now.txt, consumed on
     *                 player start — m4k_spawn has no argv)
     * .elf           → execute directly
     * anything else  → built-in preview + "no association" note */
    {
        const char *nm = fm_entries[t->sel].name;
        int len = fm_strlen(nm);
        int is_c  = len >= 2 && nm[len-2] == '.' && nm[len-1] == 'c';
        int is_h  = len >= 2 && nm[len-2] == '.' && nm[len-1] == 'h';
        int is_tx = len >= 4 && nm[len-4] == '.' && nm[len-3] == 't'
                    && nm[len-2] == 'x' && nm[len-1] == 't';
        int is_sh = len >= 3 && nm[len-3] == '.' && nm[len-2] == 's'
                    && nm[len-1] == 'h';
        int is_wav= len >= 4 && nm[len-4] == '.' && nm[len-3] == 'w'
                    && nm[len-2] == 'a' && nm[len-1] == 'v';
        int is_elf= len >= 4 && nm[len-4] == '.' && nm[len-3] == 'e'
                    && nm[len-2] == 'l' && nm[len-1] == 'f';
        if (is_c || is_h || is_tx || is_sh) {
            const char *app = is_sh ? "/bin/m4shg" : "/bin/altr";
            int pid = musr_sc_fork();
            if (pid == 0) {
                m4k_spawn(app, 0);
                m4k_exit(1);   /* spawn failed */
            }
            return;
        }
        if (is_wav) {
            /* hand the full path to the player via the cfg file */
            char path[232];
            fm_full_path(t, nm, path, sizeof(path));
            musr_sc_mkdir("/export/cfg");
            musr_sc_mkdir("/export/cfg/mpl4yer");
            int fd = musr_sc_open(
                "/export/cfg/mpl4yer/now.txt",
                O_CREAT | O_WRONLY | O_TRUNC);
            if (fd >= 0) {
                musr_sc_write(fd, path, fm_strlen(path));
                musr_sc_write(fd, "\n", 1);
                musr_sc_close(fd);
                ser_puts("[FM] handoff wav -> mpl4yer: ");
                ser_puts(path);
                ser_puts("\n");
            }
            int pid = musr_sc_fork();
            if (pid == 0) {
                m4k_spawn("/bin/mpl4yer", 0);
                m4k_exit(1);
            }
            return;
        }
        if (is_elf) {
            char path[232];
            fm_full_path(t, nm, path, sizeof(path));
            ser_puts("[FM] exec elf: ");
            ser_puts(path);
            ser_puts("\n");
            int pid = musr_sc_fork();
            if (pid == 0) {
                m4k_spawn(path, 0);
                m4k_exit(1);
            }
            return;
        }
    }
    fm_preview_load(t, fm_entries[t->sel].name);
    /* no association: preview title carries the hint */
    {
        const char *hint = " [no assoc]";
        int k = fm_strlen(fm_preview_title);
        for (const char *p = hint; *p && k < 74; p++)
            fm_preview_title[k++] = *p;
        fm_preview_title[k] = '\0';
    }
}

/* ── file operations (2026-09 suite round) ── */

/* Delete the selected entry (directories: rmdir only — refuses
 * non-empty dirs, matching musr_sc_rmdir semantics). */
static void fm_delete_selected(void)
{
    struct fm_tab *t = &fm_tabs[fm_cur_tab];
    if (t->sel < 0 || t->sel >= fm_count)
        return;
    char path[232];
    fm_full_path(t, fm_entries[t->sel].name, path, sizeof(path));
    ser_puts("[FM] delete ");
    ser_puts(path);
    ser_puts("\n");
    int r = fm_entries[t->sel].is_dir
        ? musr_sc_rmdir(path) : musr_sc_unlink(path);
    if (r != 0)
        ser_puts("[FM] delete failed\n");
    t->sel = -1;
    fm_load_dir(t);
}

/* Rename / new-folder helpers (state lives at the top of the file). */

static void fm_rename_selected(void)
{
    struct fm_tab *t = &fm_tabs[fm_cur_tab];
    if (t->sel < 0 || t->sel >= fm_count)
        return;
    fm_op_mode = 1;
    musr_strncpy(fm_op_buf, fm_entries[t->sel].name,
                 sizeof(fm_op_buf) - 1);
}

static void fm_new_folder(void)
{
    fm_op_mode = 2;
    fm_op_buf[0] = '\0';
}

/* commit rename / new-folder once Enter is pressed */
static void fm_op_commit(struct fm_tab *t)
{
    if (fm_op_buf[0] == '\0') {
        fm_op_mode = 0;
        return;
    }
    if (fm_op_mode == 1 && t->sel >= 0 && t->sel < fm_count) {
        char oldp[232], newp[232];
        fm_full_path(t, fm_entries[t->sel].name, oldp,
                     sizeof(oldp));
        fm_full_path(t, fm_op_buf, newp, sizeof(newp));
        ser_puts("[FM] rename -> ");
        ser_puts(fm_op_buf);
        ser_puts("\n");
        if (musr_sc_rename(oldp, newp) != 0)
            ser_puts("[FM] rename failed\n");
    } else if (fm_op_mode == 2) {
        char newp[232];
        fm_full_path(t, fm_op_buf, newp, sizeof(newp));
        ser_puts("[FM] mkdir ");
        ser_puts(newp);
        ser_puts("\n");
        if (musr_sc_mkdir(newp) != 0)
            ser_puts("[FM] mkdir failed\n");
    }
    fm_op_mode = 0;
    fm_load_dir(t);
}

/* Mouse click at window-local (lx, ly).  Single click selects the row
 * (or the tab under the strip); double click opens it. */
static void fm_click(int lx, int ly, int dbl)
{
    struct fm_tab *t = &fm_tabs[fm_cur_tab];

    if (fm_preview) {
        if (dbl || ly > FM_TITLE_H)
            fm_preview = 0;   /* any click leaves the preview */
        return;
    }

    /* Tab strip click: switch to the tab under the cursor */
    if (ly >= FM_TITLE_H && ly < FM_TITLE_H + FM_TAB_H) {
        int idx = lx / 64;
        if (idx >= 0 && idx < FM_MAX_TABS && fm_tabs[idx].in_use) {
            fm_cur_tab = idx;
            fm_load_dir(&fm_tabs[idx]);
        }
        return;
    }

    /* Address-bar click (not in edit mode): Back/Forward arrow
     * boxes, or a breadcrumb segment → jump to that ancestor. */
    if (!fm_addr_edit &&
        ly >= FM_TITLE_H + FM_TAB_H &&
        ly < FM_TITLE_H + FM_TAB_H + FM_ADDR_H) {
        int tab = fm_cur_tab;
        if (lx >= 2 && lx < 20 && fm_hist_cur[tab] > 0) {
            if (fm_hist_back(t))
                fm_load_dir(t);
            return;
        }
        if (lx >= 22 && lx < 40 &&
            fm_hist_cur[tab] < fm_hist_len[tab] - 1) {
            if (fm_hist_forward(t))
                fm_load_dir(t);
            return;
        }
        /* breadcrumb segment: re-walk the same layout as fm_render */
        if (lx >= 44) {
            int x = 50;
            const char *p = t->path;
            while (*p && x < FM_W - 40) {
                while (*p == '/')
                    p++;
                const char *seg = p;
                while (*p && *p != '/')
                    p++;
                int slen = (int)(p - seg);
                if (slen <= 0)
                    continue;
                if (x + slen * 6 > FM_W - 24)
                    break;
                if (lx >= x && lx < x + slen * 6) {
                    /* p has advanced past this segment, so the byte
                     * range t->path[0 .. p-t->path) is exactly the
                     * absolute path of this ancestor, separators
                     * included ("/export", "/export/root", ...). */
                    int plen = (int)(p - t->path);
                    char dest[200];
                    if (plen >= (int)sizeof(dest))
                        plen = (int)sizeof(dest) - 1;
                    musr_strncpy(dest, t->path, plen);
                    dest[plen] = '\0';
                    if (!fm_streq(dest, t->path)) {
                        musr_strncpy(t->path, dest, sizeof(t->path) - 1);
                        fm_hist_push(t, t->path);
                        fm_load_dir(t);
                    }
                    return;
                }
                x += slen * 6 + 6;
            }
        }
        return;
    }

    /* File row click: select / (double) open */
    int list_y = ly - (FM_TITLE_H + FM_TAB_H + FM_ADDR_H + 2);
    if (lx >= 0 && lx < FM_W && list_y >= 0) {
        int row = list_y / FM_ROW_H;
        if (row >= 0 && row < fm_count && row < FM_ROWS) {
            t->sel = row;
            if (dbl)
                fm_open_selected();
        }
    }
}

static void fm_key(unsigned char ch)
{
    struct fm_tab *t = &fm_tabs[fm_cur_tab];

    /* Preview mode: any of Esc/Enter/q returns to the listing */
    if (fm_preview) {
        if (ch == 0x1B || ch == '\r' || ch == '\n' || ch == 'q')
            fm_preview = 0;
        return;
    }

    /* Address-bar editing mode */
    if (fm_addr_edit) {
        if (ch == '\r' || ch == '\n') {
            musr_strncpy(t->path, fm_addr_buf, sizeof(t->path) - 1);
            fm_hist_push(t, t->path);
            fm_load_dir(t);
            fm_addr_edit = 0;
        } else if (ch == 0x1B) {
            fm_addr_edit = 0;
        } else if ((ch == '\b' || ch == 0x7F) && fm_strlen(fm_addr_buf) > 0) {
            fm_addr_buf[fm_strlen(fm_addr_buf) - 1] = '\0';
        } else if (ch >= 0x20 && ch < 0x7F &&
                   fm_strlen(fm_addr_buf) < (int)sizeof(fm_addr_buf) - 1) {
            fm_addr_buf[fm_strlen(fm_addr_buf)] = ch;
        }
        return;
    }

    /* Ctrl combos (ch arrives as raw control code from Sprach:
     * 0x14=Ctrl+T, 0x17=Ctrl+W, 0x0C=Ctrl+L, 0x08=Ctrl+H, 0x09=Tab) */
    if (ch == 0x14) { fm_new_tab(); return; }
    if (ch == 0x17) { fm_close_tab(); return; }
    if (ch == 0x0C) {
        fm_addr_edit = 1;
        musr_strncpy(fm_addr_buf, t->path, sizeof(fm_addr_buf) - 1);
        return;
    }
    if (ch == 0x08) { t->hidden_files = !t->hidden_files; fm_load_dir(t); return; }
    if (ch == 0x09) { fm_next_tab(); return; }

    /* Back/Forward (Alt+Left / Alt+Right, kernel chord codes) */
    if (ch == FM_MB_BACK) {
        if (fm_hist_back(t))
            fm_load_dir(t);
        return;
    }
    if (ch == FM_MB_FWD) {
        if (fm_hist_forward(t))
            fm_load_dir(t);
        return;
    }

    /* rename / new-folder input mode */
    if (fm_op_mode) {
        if (ch == '\r' || ch == '\n') {
            fm_op_commit(t);
        } else if (ch == 0x1B) {
            fm_op_mode = 0;
        } else if ((ch == '\b' || ch == 0x7F)
                   && fm_strlen(fm_op_buf) > 0) {
            fm_op_buf[fm_strlen(fm_op_buf) - 1] = '\0';
        } else if (ch >= 0x20 && ch < 0x7F
                   && fm_strlen(fm_op_buf) < 63) {
            fm_op_buf[fm_strlen(fm_op_buf)] = ch;
        }
        return;
    }

    if (ch == 0x7A || ch == 0x6A) {   /* F2 raw 0x7A; 'j' kept down */
        if (ch == 0x7A) { fm_rename_selected(); return; }
    }
    if (ch == 0x7F) { fm_delete_selected(); return; }  /* Del */
    if (ch == 'n' || ch == 'N') { fm_new_folder(); return; }
    if (ch == 'x' || ch == 'X') { fm_delete_selected(); return; }

    if (ch == '\r' || ch == '\n') { fm_open_selected(); return; }
    if (ch == 0x02 || ch == 'k') {   /* up */
        if (t->sel > 0) t->sel--;
        return;
    }
    if (ch == 0x06 || ch == 'j') {   /* down */
        if (t->sel < fm_count - 1) t->sel++;
        return;
    }
}

/* ── Main ── */
void _start(void)
{
    icons_init();
    ser_puts("[FM] file manager starting\n");

    struct copland_shm *shm = copland_shm_get();
    if (!shm || shm->magic != COPLAND_SHM_MAGIC) {
        ser_puts("[FM] copland not ready\n");
        m4k_exit(1);
    }

    /* Register the FM key mailbox */
    fm_mb->magic = FM_MAILBOX_MAGIC;
    fm_mb->write_idx = 0;
    fm_mb->read_idx = 0;

    /* Initial tab: the user's home directory from passwd.db
     * (root → /export/root, testuser → /home/testuser, ...).  Falls
     * back to "/" when the DB is unreadable. */
    {
        char home[200];
        fm_default_home(home, sizeof(home));
        musr_strncpy(fm_tabs[0].path, home, sizeof(fm_tabs[0].path) - 1);
    }
    fm_tabs[0].in_use = 1;
    fm_tabs[0].hidden_files = 0;
    fm_hist_reset(0, fm_tabs[0].path);
    fm_load_dir(&fm_tabs[0]);

    /* A file manager that opens on an empty home is a dead end: the
     * first thing a new user sees is "This folder is empty", which
     * reads as "the file manager is broken".  Root's home
     * (/export/root) boots empty by design, so fall back to the
     * filesystem root when the home directory has nothing in it. */
    if (fm_count == 0) {
        musr_strncpy(fm_tabs[0].path, "/", sizeof(fm_tabs[0].path) - 1);
        fm_hist_reset(0, fm_tabs[0].path);
        fm_load_dir(&fm_tabs[0]);
        ser_puts("[FM] home empty, opened /\n");
    }

    /* Create our surface */
    if (copland_cmd_push(shm, COPLAND_CMD_CREATE_SURFACE,
                         100, 60, FM_W, FM_H, (int32_t)FM_COL_TITLE,
                         COPLAND_SURF_VISIBLE) != 0) {
        ser_puts("[FM] cmd ring full\n");
        m4k_exit(1);
    }

    /* Wait for Copland to allocate our slot */
    int guard = 0;
    int my_slot = -1;
    while (guard++ < 200000) {
        m4k_yield();
        int before_slot = -1;
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
            if (shm->surfaces[i].in_use && !shm->surfaces[i].buffer_ptr &&
                shm->surfaces[i].w == FM_W) {
                before_slot = i;
                break;
            }
        if (before_slot >= 0) {
            my_slot = before_slot;
            break;
        }
    }
    if (my_slot < 0) {
        ser_puts("[FM] surface allocation timeout\n");
        m4k_exit(1);
    }
    shm->surfaces[my_slot].buffer_ptr = (uint32_t)(uintptr_t)fm_buf;
    /* Window material: rounded corners + drop shadow, clipped and
     * drawn by the compositor. */
    shm->surfaces[my_slot].radius = UA_R_WINDOW;
    shm->surfaces[my_slot].shadow = 6;
    ser_puts("[FM] surface ready (slot=");
    print_u32((uint32_t)my_slot);
    ser_puts(")\n");

    /* Main loop: poll mailbox keys; render ONLY on input (full-frame
     * repaint at 50 FPS wasted a composite every tick for a static
     * UI — see skill perf rule #1).  Damage is reported as the FM
     * window's own rect so Copland re-composites incrementally
     * instead of dirty-ing the whole screen. */
    int need_render = 1;   /* first frame */
    for (;;) {
        /* Lifetime, not visibility: minimise/show-desktop/workspace
         * switch clear VISIBLE and must not kill us. */
        if (!copland_client_alive(shm, &my_slot, (uint32_t)(uintptr_t)fm_buf))
            m4k_exit(0);   /* WM closed us */

        while (fm_mb->read_idx != fm_mb->write_idx) {
            unsigned char ch = fm_mb->buf[fm_mb->read_idx];
            fm_mb->read_idx = (fm_mb->read_idx + 1) % 64;
            if (ch == FM_MB_CLICK || ch == FM_MB_DBLCLICK) {
                /* click payload: lx, ly follow in the ring */
                if (fm_mb->read_idx != fm_mb->write_idx) {
                    int lx = fm_mb->buf[fm_mb->read_idx];
                    fm_mb->read_idx = (fm_mb->read_idx + 1) % 64;
                    if (fm_mb->read_idx != fm_mb->write_idx) {
                        int ly = fm_mb->buf[fm_mb->read_idx];
                        fm_mb->read_idx = (fm_mb->read_idx + 1) % 64;
                        fm_click(lx, ly, ch == FM_MB_DBLCLICK);
                    }
                }
                need_render = 1;
                continue;
            }
            fm_key(ch);
            need_render = 1;
        }

        if (need_render) {
            fm_render();
            shm->surfaces[my_slot].buffer_ptr = (uint32_t)(uintptr_t)fm_buf;
            shm->surfaces[my_slot].dmg_x = shm->surfaces[my_slot].x;
            shm->surfaces[my_slot].dmg_y = shm->surfaces[my_slot].y;
            shm->surfaces[my_slot].dmg_w = shm->surfaces[my_slot].w;
            shm->surfaces[my_slot].dmg_h = shm->surfaces[my_slot].h;
            need_render = 0;
        }
        m4k_yield();
    }
}
