/*
 * ==== ALTR2 draw.c — pixel primitives + VSCode layout ====
 * M4KK1 4P1 - usr/src/cmd/altr/draw.c
 * Description: 5x7 font, clipped rect/hline/vline, and the full
 *              editor chrome painter (activity bar, sidebar, tabs,
 *              gutter, find widget, status bar, minimap).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "altr.h"
#include "../../lib/ui_apple.h"

/* Globals required by m4sh.h ABI (defined once for all altr objects) */
int out_fd = 1;
char cwd[256] = "/";

/* editor-wide state (owned here, used everywhere) */
struct al_state S;

/* ── pixel buffer ── */
uint32_t al_buf[AL2_W * AL2_H];

/* ══════════════ tiny 5x7 font (same subset as altr v1) ══════════════ */
static const uint8_t al_font5x7[96][5] = {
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

/* ══════════════ primitives ══════════════ */

void al_rect(int x, int y, int w, int h, uint32_t c)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > AL2_W) w = AL2_W - x;
    if (y + h > AL2_H) h = AL2_H - y;
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++)
            al_buf[yy * AL2_W + xx] = c;
}

void al_char(int x, int y, char ch, uint32_t c)
{
    if (ch < 32 || ch > 126 || x < 0 || y < 0 ||
        x + 5 > AL2_W || y + 7 > AL2_H)
        return;
    const uint8_t *g = al_font5x7[ch - 32];
    for (int col = 0; col < 5; col++) {
        uint8_t bits = g[col];
        for (int row = 0; row < 7; row++)
            if (bits & (1u << row))
                al_buf[(y + row) * AL2_W + x + col] = c;
    }
}

int al_strlen(const char *s)
{
    int n = 0;
    while (s && s[n]) n++;
    return n;
}

void al_str(int x, int y, const char *s, uint32_t c)
{
    for (int i = 0; s && s[i]; i++)
        al_char(x + i * 6, y, s[i], c);
}

void al_str_clip(int x, int y, const char *s, int maxch, uint32_t c)
{
    for (int i = 0; s && s[i] && i < maxch; i++)
        al_char(x + i * 6, y, s[i], c);
}

void al_hline(int y, int x0, int x1, uint32_t c)
{
    al_rect(x0 < 0 ? 0 : x0, y, (x1 - x0) + 1, 1, c);
}

void al_vline(int x, int y0, int y1, uint32_t c)
{
    al_rect(x, y0 < 0 ? 0 : y0, 1, (y1 - y0) + 1, c);
}

void al_itoa(int v, char *out)
{
    char tmp[12];
    int neg = v < 0;
    unsigned uv = neg ? -v : v;
    int i = 0;
    do { tmp[i++] = '0' + uv % 10; uv /= 10; } while (uv);
    int o = 0;
    if (neg) out[o++] = '-';
    while (i > 0) out[o++] = tmp[--i];
    out[o] = 0;
}

/* ══════════════ VSCode chrome ══════════════ */

/* file-name tail of a path (after the last '/') */
static const char *path_tail(const char *p)
{
    const char *t = p;
    for (const char *q = p; *q; q++)
        t = (*q == '/') ? q + 1 : t;
    return t;
}

/* right-align helper: x for drawing s at right edge x1 */
static int right_x(const char *s, int x1)
{
    return x1 - al_strlen(s) * 6;
}

void draw_frame(void)
{
    struct al_doc *d = al_cur();

    /* base */
    al_rect(0, 0, AL2_W, AL2_H, C_BG);

    /* ── title bar ──
     * altr keeps a dark editor theme on purpose (it is a modal text
     * editor; a light surface behind 5x7 monospace cells is harder to
     * read than a terminal), but the *window controls* are not a
     * themeable surface: close is always the leftmost dot, and the WM
     * already hit-tests the top 20 px for exactly those three
     * targets.  Without drawing them the window had an invisible close
     * button -- discoverable only by guessing.
     *
     * The title is the document, centred. The app name is no longer
     * duplicated here: the menubar's context slot names the front
     * app, which is where a Mac user reads it. */
    al_rect(0, 0, AL2_W, AL2_TITLE_H, C_TITLE_BG);
    ua_hline(al_buf, AL2_W, AL2_H, 0, AL2_TITLE_H - 1, AL2_W, UA_SEP);
    ua_disc(al_buf, AL2_W, AL2_H, UA_TRAFFIC_X0, UA_TRAFFIC_Y,
            UA_TRAFFIC_R, UA_TL_CLOSE, UA_TL_CLOSE_RIM);
    ua_disc(al_buf, AL2_W, AL2_H, UA_TRAFFIC_X0 + UA_TRAFFIC_GAP,
            UA_TRAFFIC_Y, UA_TRAFFIC_R, UA_TL_MIN, UA_TL_MIN_RIM);
    ua_disc(al_buf, AL2_W, AL2_H, UA_TRAFFIC_X0 + 2 * UA_TRAFFIC_GAP,
            UA_TRAFFIC_Y, UA_TRAFFIC_R, UA_TL_MAX, UA_TL_MAX_RIM);
    {
        char t[64];
        int o = 0;
        const char *p = (d && d->path[0]) ? d->path : "Untitled";
        for (int i = 0; p[i] && o < 63; i++) t[o++] = p[i];
        t[o] = 0;
        al_str((AL2_W - o * 6) / 2, (AL2_TITLE_H - 7) / 2, t, C_FG);
    }

    /* ── activity bar (left icon strip) ── */
    al_rect(0, AL2_TITLE_H, AL2_ACTBAR_W,
            AL2_H - AL2_TITLE_H - AL2_STATUS_H, C_ACTBAR_BG);
    /* explorer icon: a stylized "document" glyph */
    al_str(8, AL2_TITLE_H + 10, "E", S.sidebar_open ? 0x00FFFFFF : 0x00909090);
    al_rect(0, AL2_TITLE_H + 24, AL2_ACTBAR_W, 2,
            S.sidebar_open ? C_ACCENT : C_ACTBAR_BG);
    /* search icon (decorative; find via Ctrl+F) */
    al_str(8, AL2_TITLE_H + 34, "S", 0x00909090);

    /* ── sidebar (explorer) ── */
    int sb_w = S.sidebar_open ? AL2_SIDEBAR_W : 0;
    if (S.sidebar_open) {
        al_rect(AL2_ACTBAR_W, AL2_TITLE_H, AL2_SIDEBAR_W,
                AL2_H - AL2_TITLE_H - AL2_STATUS_H, C_SIDEBAR_BG);
        al_str(AL2_ACTBAR_W + 8, AL2_TITLE_H + 6,
               "EXPLORER", 0x00BBBBBB);
        al_hline(AL2_TITLE_H + 16, AL2_ACTBAR_W,
                 AL2_ACTBAR_W + AL2_SIDEBAR_W - 1, C_BORDER);
        /* tree rows (from files.c) */
        int trows = (AL2_H - AL2_TITLE_H - 26 - AL2_STATUS_H) / 10;
        for (int i = 0; i < tree_count && i < trows; i++) {
            int y = AL2_TITLE_H + 26 + i * 10;
            int sel = (i == tree_sel) && (S.focus == FOC_TREE);
            if (sel)
                al_rect(AL2_ACTBAR_W + 2, y - 1, AL2_SIDEBAR_W - 4, 10,
                        C_SELBG);
            else if (i == tree_sel)
                al_rect(AL2_ACTBAR_W + 2, y - 1, AL2_SIDEBAR_W - 4, 10,
                        0x00373737);
            char nm[DIRENT_NAME_MAX + 4];
            int o = 0;
            nm[o++] = tree_ents[i].is_dir ? '>' : ' ';
            for (int k = 0; tree_ents[i].name[k] && o < (int)sizeof(nm) - 1; k++)
                nm[o++] = tree_ents[i].name[k];
            nm[o] = 0;
            al_str_clip(AL2_ACTBAR_W + 6, y, nm,
                        (AL2_SIDEBAR_W - 12) / 6,
                        tree_ents[i].is_dir ? C_TREE_DIR : C_TREE_FILE);
        }
        /* empty folder: say so instead of leaving the panel blank */
        if (tree_count == 0) {
            al_str(AL2_ACTBAR_W + 8, AL2_TITLE_H + 28,
                   "Empty folder", 0x00808080);
            al_str_clip(AL2_ACTBAR_W + 8, AL2_TITLE_H + 42,
                        "No files here", (AL2_SIDEBAR_W - 16) / 6,
                        0x00686868);
        }
        /* cwd footer */
        al_str_clip(AL2_ACTBAR_W + 4, AL2_H - AL2_STATUS_H - 12,
                    tree_cwd, (AL2_SIDEBAR_W - 8) / 6, 0x00707070);
    }
    al_vline(AL2_ACTBAR_W + sb_w, AL2_TITLE_H,
             AL2_H - AL2_STATUS_H, C_BORDER);

    /* ── tab strip ── */
    int tabs_x0 = AL2_ACTBAR_W + sb_w;
    al_rect(tabs_x0, AL2_TITLE_H, AL2_W - tabs_x0, AL2_TABS_H, C_TABS_BG);
    {
        int tx = tabs_x0 + 2;
        int tw_max = (AL2_W - tabs_x0 - 8) / AL_MAX_DOCS;
        for (int i = 0; i < AL_MAX_DOCS; i++) {
            if (!S.docs[i].in_use) continue;
            int act = (i == S.cur_doc);
            al_rect(tx, AL2_TITLE_H, tw_max, AL2_TABS_H,
                    act ? C_TAB_ACTIVE : C_TAB_INACTIVE);
            if (act)
                al_rect(tx, AL2_TITLE_H, tw_max, 1, C_ACCENT);
            const char *nm = (S.docs[i].path[0])
                             ? path_tail(S.docs[i].path) : "Untitled";
            al_str_clip(tx + 4, AL2_TITLE_H + 7, nm, (tw_max - 20) / 6,
                        act ? 0x00FFFFFF : 0x00909090);
            if (S.docs[i].dirty)
                al_str(tx + tw_max - 10, AL2_TITLE_H + 7, "*", 0x00E0C060);
            al_vline(tx + tw_max, AL2_TITLE_H,
                     AL2_TITLE_H + AL2_TABS_H - 1, C_BORDER);
            tx += tw_max;
        }
    }

    /* ── gutter + text area background ── */
    /* (text painted in draw_text_area) */

    /* ── find widget ── */
    if (S.find_on) {
        int fy = AL2_H - AL2_STATUS_H - AL2_FIND_H - 2;
        al_rect(AL2_TEXT_X - 8, fy, AL2_TEXT_W + 24, AL2_FIND_H, C_FIND_BG);
        al_rect(AL2_TEXT_X - 8, fy, AL2_TEXT_W + 24, 1, C_BORDER);
        al_str(AL2_TEXT_X - 2, fy + 5, "Find", 0x00BBBBBB);
        al_rect(AL2_TEXT_X + 24, fy + 3, 150, 12, 0x003C3C3C);
        al_str_clip(AL2_TEXT_X + 26, fy + 5, S.find_pat, 24, C_FG);
        if (S.find_rep_on) {
            al_str(AL2_TEXT_X + 180, fy + 5, "Rep", 0x00BBBBBB);
            al_rect(AL2_TEXT_X + 202, fy + 3, 120, 12, 0x003C3C3C);
            al_str_clip(AL2_TEXT_X + 204, fy + 5, S.find_rep, 19, C_FG);
        }
        char cnt[24];
        int o = 0;
        for (const char *s = "  matches: "; *s; s++) cnt[o++] = *s;
        char num[8];
        al_itoa(S.nmatches, num);
        for (int k = 0; num[k] && o < 22; k++) cnt[o++] = num[k];
        cnt[o] = 0;
        al_str(AL2_TEXT_X + (S.find_rep_on ? 330 : 200), fy + 5,
               cnt, 0x00909090);
    }

    /* ── command palette (overlay dropdown) ── */
    if (S.palette_on) {
        int px = AL2_TEXT_X - 8;
        int py = AL2_TITLE_H + AL2_TABS_H + 2;
        int pw = AL2_TEXT_W + 24;
        al_rect(px, py, pw, 118, 0x00252626);
        al_rect(px, py, pw, 1, C_ACCENT);
        al_rect(px + 8, py + 8, pw - 16, 16, 0x003C3C3C);
        al_str(px + 12, py + 12, ">", 0x00BBBBBB);
        al_str_clip(px + 24, py + 12, S.palette_buf, (pw - 40) / 6, C_FG);
        static const char *const cmds[] = {
            "Save file            Ctrl+S",
            "Open file...         Ctrl+O",
            "Find...              Ctrl+F",
            "Toggle sidebar       Ctrl+B",
            "Toggle minimap       Ctrl+M",
            "Next tab             Ctrl+Tab",
            "Close tab            Ctrl+W",
            "Quit                 Ctrl+Q",
        };
        int ncmd = (int)(sizeof(cmds) / sizeof(cmds[0]));
        for (int i = 0; i < ncmd; i++) {
            int hit = S.palette_buf[0] == 0;
            if (!hit) {
                /* simple prefix-insensitive substring filter */
                const char *q = S.palette_buf;
                const char *t = cmds[i];
                int oksub = 1;
                for (int k = 0; q[k]; k++) {
                    int found = 0;
                    for (; *t; t++)
                        if (*t == q[k]) { found = 1; break; }
                    if (!found) { oksub = 0; break; }
                }
                hit = oksub;
            }
            if (!hit) continue;
            al_str(px + 12, py + 30 + i * 10, cmds[i],
                   (i == S.palette_sel) ? 0x00FFFFFF : 0x00A0A0A0);
        }
    }

    /* ── status bar ── */
    {
        int sy = AL2_H - AL2_STATUS_H;
        al_rect(0, sy, AL2_W, AL2_STATUS_H, C_STATUS_BG);
        const char *mode = (S.mode == MODE_INSERT) ? " INSERT "
                           : (S.focus == FOC_TREE) ? " FILES "
                           : " NORMAL ";
        al_str(6, sy + 5, mode, 0x00FFFFFF);
        /* Real document facts where a decorative "ahead*" (a git branch
         * that this system does not have) used to sit: line count and
         * whether the buffer differs from disk. */
        {
            char info[28];
            char num[12];
            int o = 0;
            if (d) {
                al_itoa(d->nlines, num);
                for (int k = 0; num[k] && o < 8; k++) info[o++] = num[k];
                for (const char *s = " lines"; *s && o < 20; s++)
                    info[o++] = *s;
                /* "1 lines" was the first thing the new status segment
                 * said; singular/plural is cheap here. */
                if (d->nlines == 1) {
                    o -= 1;
                    info[o++] = 'e';
                }
                if (d->dirty) {
                    info[o++] = ' ';
                    info[o++] = ' ';
                    for (const char *s = "modified"; *s && o < 26; s++)
                        info[o++] = *s;
                }
            } else {
                for (const char *s = "no buffer"; *s; s++) info[o++] = *s;
            }
            info[o] = 0;
            al_str(70, sy + 5, info, d && d->dirty ? 0x00E0C060 : 0x00B0D0B0);
        }
        char pos[40];
        int o = 0;
        for (const char *s = "Ln "; *s; s++) pos[o++] = *s;
        char num[12];
        al_itoa(d ? d->cur_line + 1 : 1, num);
        for (int k = 0; num[k] && o < 36; k++) pos[o++] = num[k];
        for (const char *s = ", Col "; *s && o < 36; s++) pos[o++] = *s;
        al_itoa(d ? d->cur_col + 1 : 1, num);
        for (int k = 0; num[k] && o < 36; k++) pos[o++] = num[k];
        pos[o] = 0;
        al_str(right_x(pos, AL2_W - 8), sy + 5, pos, 0x00FFFFFF);
        if (S.status[0])
            al_str_clip(150, sy + 5, S.status, 30,
                        S.status_col ? S.status_col : C_FG);
    }
}

void draw_text_area(void)
{
    struct al_doc *d = al_cur();
    enum al_syn syn = al_syn_of(d ? d->path : "");
    int text_h = AL2_H - AL2_TEXT_Y - AL2_STATUS_H
                 - (S.find_on ? AL2_FIND_H + 4 : 4);

    /* current-line highlight (VSCode subtle) */
    if (d)
        al_rect(AL2_TEXT_X - AL2_GUTTER_W, 
                AL2_TEXT_Y + (d->cur_line - d->top_line) * AL2_CH_H,
                AL2_TEXT_W + AL2_GUTTER_W, AL2_CH_H, 0x00222228);

    for (int r = 0; r < AL2_ROWS; r++) {
        int ln = d ? d->top_line + r : r;
        if (!d || ln >= d->nlines) break;
        int y = AL2_TEXT_Y + r * AL2_CH_H;
        /* gutter number, right-aligned into the gutter column */
        char num[8];
        al_itoa(ln + 1, num);
        al_str(AL2_TEXT_X - 10 - al_strlen(num) * 6, y, num,
               (ln == d->cur_line) ? C_LINENO_CUR : C_LINENO);
        /* syntax-colored line */
        al_draw_syn_line(AL2_TEXT_X, y,
                         d->lines[ln] + d->left_col, AL2_COLS, syn);
        /* find-match highlight */
        if (S.find_on && S.find_pat[0] && ln == S.match_line) {
            int c = S.match_col - d->left_col;
            if (c >= 0 && c < AL2_COLS)
                for (int k = 0; k < al_strlen(S.find_pat) && c + k < AL2_COLS; k++)
                    al_char(AL2_TEXT_X + (c + k) * 6, y,
                            d->lines[ln][d->left_col + c + k],
                            0x00FFFFFF);
        }
        /* cursor */
        if (ln == d->cur_line) {
            int cx = AL2_TEXT_X + (d->cur_col - d->left_col) * 6;
            if (S.mode == MODE_INSERT)
                al_rect(cx, y, 1, 9, C_CURSOR);
            else
                al_rect(cx, y, 5, 9, C_CURSOR);
        }
    }

    /* ── minimap ── */
    if (S.minimap_on && d) {
        int mx = AL2_W - AL2_MINIMAP_W - 4;
        al_vline(mx - 4, AL2_TEXT_Y, AL2_H - AL2_STATUS_H, C_BORDER);
        int mrows = AL2_H - AL2_TEXT_Y - AL2_STATUS_H - 4;
        int step = d->nlines > mrows ? d->nlines / mrows + 1 : 1;
        for (int i = 0; i * step < d->nlines; i++) {
            int y = AL2_TEXT_Y + i;
            if (y >= AL2_TEXT_Y + mrows) break;
            int ll = al_line_len(d, i * step);
            int w = ll * (AL2_MINIMAP_W - 8) / AL_MAX_LINELEN;
            al_rect(mx, y, w > 0 ? w : 1, 1, C_MINIMAP_FG);
        }
        /* Viewport indicator — only meaningful once there are more
         * lines than rows; on an empty or one-line document it drew a
         * stray bar across the top of the strip. */
        if (d->nlines > mrows) {
            int vy = AL2_TEXT_Y +
                     d->top_line * mrows / (d->nlines > 0 ? d->nlines : 1);
            al_rect(mx - 1, vy, AL2_MINIMAP_W + 2, 1, 0x00808080);
        }
    }
}

void draw_all(void)
{
    draw_frame();
    draw_text_area();
    if (S.confirm_kind)
        draw_confirm();
}

/* ── Unsaved-changes prompt ──
 * Modal, keyboard-driven, drawn last so it sits above the whole editor.
 * Kept deliberately small and text-explicit: this editor takes no
 * pointer input anywhere else, so pretending the buttons are clickable
 * would be a lie — the key letter is printed on each one instead. */
void draw_confirm(void)
{
    const int pw = 392, ph = 108;
    const int px = (AL2_W - pw) / 2;
    const int py = (AL2_H - ph) / 2;
    struct al_doc *d = &S.docs[S.confirm_doc];
    const char *nm = (d->path[0]) ? path_tail(d->path) : "Untitled";
    char line[80];
    int k = 0;

    /* Scrim: darken the 2-px frame around the panel so it separates from
     * the editor without needing alpha blending (which Copland has no
     * support for on this path). */
    al_rect(px - 3, py - 3, pw + 6, ph + 6, 0x00080808);
    /* Panel body is darker than the buttons on purpose: with the panel
     * at C_TITLE_BG the two secondary buttons (also C_TITLE_BG) were
     * invisible — only their 1-px edges showed, so the dialog looked
     * like one blue button and two stray underlines. */
    al_rect(px, py, pw, ph, C_PANEL_BG);
    al_rect(px, py, pw, 1, C_ACCENT);
    al_vline(px, py, py + ph - 1, C_ACCENT);
    al_vline(px + pw - 1, py, py + ph - 1, C_ACCENT);
    al_hline(py + ph - 1, px, px + pw - 1, C_ACCENT);

    al_str(px + 12, py + 10, "Unsaved changes", 0x00FFFFFF);
    al_hline(py + 24, px + 10, px + pw - 11, C_BORDER);

    /* "Save changes to foo.c?" — that file name is the whole point of
     * the dialog, so it is built explicitly rather than left implicit. */
    for (const char *p = "Save changes to "; *p && k < 60; p++)
        line[k++] = *p;
    for (int i = 0; nm[i] && k < 74; i++)
        line[k++] = nm[i];
    line[k++] = '?';
    line[k] = '\0';
    al_str(px + 12, py + 36, line, C_FG);

    al_str(px + 12, py + 52,
           S.confirm_kind == 2 ? "Closing this tab discards them."
                               : "Quitting discards them.",
           C_LINENO);

    /* Buttons: [S] Save  [D] Discard  [Esc] Cancel */
    {
        int by = py + ph - 26;
        int bx = px + 12;
        struct { const char *lbl; uint32_t bg; uint32_t fg; int w; } bt[3];
        bt[0].lbl = "S  Save";     bt[0].bg = C_ACCENT;    bt[0].fg = 0x00FFFFFF; bt[0].w = 76;
        bt[1].lbl = "D  Discard";  bt[1].bg = 0x004A4A4A;  bt[1].fg = C_FG;       bt[1].w = 92;
        bt[2].lbl = "Esc  Cancel"; bt[2].bg = 0x004A4A4A;  bt[2].fg = C_FG;       bt[2].w = 100;
        for (int i = 0; i < 3; i++) {
            al_rect(bx, by, bt[i].w, 16, bt[i].bg);
            al_rect(bx, by, bt[i].w, 1, 0x006A6A6A);
            al_rect(bx, by + 15, bt[i].w, 1, 0x00202020);
            al_rect(bx + bt[i].w - 1, by, 1, 16, 0x00202020);
            al_str(bx + 6, by + 5, bt[i].lbl, bt[i].fg);
            bx += bt[i].w + 8;
        }
    }
}
