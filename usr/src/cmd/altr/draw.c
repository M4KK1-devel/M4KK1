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
uint32_t *al_buf;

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
    /* Week 2 monochrome three-dot controls (zero macOS traffic lights) */
    ua_disc(al_buf, AL2_W, AL2_H, UA_TRAFFIC_X0, UA_TRAFFIC_Y,
            UA_TRAFFIC_R, C_TITLE_BG, 0x00A0A0A6u);
    ua_disc(al_buf, AL2_W, AL2_H, UA_TRAFFIC_X0 + UA_TRAFFIC_GAP,
            UA_TRAFFIC_Y, UA_TRAFFIC_R, C_TITLE_BG, 0x00A0A0A6u);
    ua_disc(al_buf, AL2_W, AL2_H, UA_TRAFFIC_X0 + 2 * UA_TRAFFIC_GAP,
            UA_TRAFFIC_Y, UA_TRAFFIC_R, C_TITLE_BG, 0x00A0A0A6u);
    {
        char t[72];
        int o = 0;
        const char *pfx = "Vioxide (v11de) - ";
        while (*pfx && o < 24) t[o++] = *pfx++;
        const char *p = (d && d->path[0]) ? d->path : "Untitled";
        for (int i = 0; p[i] && o < 71; i++) t[o++] = p[i];
        t[o] = 0;
        al_str((AL2_W - o * 6) / 2, (AL2_TITLE_H - 7) / 2, t, C_FG);
    }

    /* ── activity bar (left icon strip: Explorer, Git, Renderer, QEMU, Hex, AI) ── */
    al_rect(0, AL2_TITLE_H, AL2_ACTBAR_W,
            AL2_H - AL2_TITLE_H - AL2_STATUS_H, C_ACTBAR_BG);
    {
        static const char act_ch[6] = { 'E', 'G', 'R', 'Q', 'H', 'A' };
        int act_on[6];
        act_on[0] = S.sidebar_open;
        act_on[1] = (S.v11de_panel == V11_PANE_GIT);
        act_on[2] = (S.v11de_panel == V11_PANE_RENDERER);
        act_on[3] = (S.v11de_panel == V11_PANE_QEMU);
        act_on[4] = (S.v11de_panel == V11_PANE_HEX);
        act_on[5] = (S.v11de_panel == V11_PANE_AI);
        for (int i = 0; i < 6; i++) {
            int ay = AL2_TITLE_H + 10 + i * 24;
            al_char(9, ay, act_ch[i], act_on[i] ? 0x00FFFFFF : 0x00787878);
            al_rect(0, ay - 3, 2, 13, act_on[i] ? C_ACCENT : C_ACTBAR_BG);
        }
    }

    /* ── sidebar: OPEN EDITORS + folder tree (VSCodium layout) ── */
    int sb_w = S.sidebar_open ? AL2_SIDEBAR_W : 0;
    if (S.sidebar_open) {
        int sx = AL2_ACTBAR_W;
        int nopen = 0, shown = 0, di;
        for (int i = 0; i < AL_MAX_DOCS; i++) nopen += S.docs[i].in_use;

        al_rect(sx, AL2_TITLE_H, AL2_SIDEBAR_W,
                AL2_H - AL2_TITLE_H - AL2_STATUS_H, C_SIDEBAR_BG);
        al_str(sx + 8, AL2_TITLE_H + 6, "EXPLORER", 0x00BBBBBB);
        al_hline(AL2_TITLE_H + 16, sx, sx + AL2_SIDEBAR_W - 1, C_BORDER);

        al_str(sx + 8, AL2_TITLE_H + 19, "OPEN EDITORS", 0x00808080);
        int oy = AL2_TITLE_H + 30;
        for (int r = 0; r < nopen && r < AL_MAX_DOCS; r++) {
            di = -1;
            for (int i = 0, n = 0; i < AL_MAX_DOCS; i++) {
                if (!S.docs[i].in_use) continue;
                if (n == r) { di = i; break; }
                n++;
            }
            if (di < 0) break;
            int y = oy + r * 10;
            int focused = (S.focus == FOC_OPEN && r == S.open_sel);
            if (focused)
                al_rect(sx + 2, y - 1, AL2_SIDEBAR_W - 4, 10, C_SELBG);
            else if (di == S.cur_doc)
                al_rect(sx + 2, y - 1, AL2_SIDEBAR_W - 4, 10, C_SELBG_DIM);
            const char *nm = S.docs[di].path[0]
                             ? path_tail(S.docs[di].path) : "Untitled";
            char row[DIRENT_NAME_MAX + 6];
            int o = 0;
            row[o++] = (di == S.cur_doc) ? '>' : ' ';
            for (int k = 0; nm[k] && o < (int)sizeof(row) - 3; k++)
                row[o++] = nm[k];
            if (S.docs[di].dirty) row[o++] = '*';
            row[o] = 0;
            al_str_clip(sx + 6, y, row, (AL2_SIDEBAR_W - 12) / 6,
                        focused ? 0x00FFFFFF : C_TREE_FILE);
            shown++;
        }
        int fy = oy + shown * 10;
        al_hline(fy, sx, sx + AL2_SIDEBAR_W - 1, C_BORDER);
        al_str(sx + 8, fy + 3, "FOLDER", 0x00808080);
        int tree_y = fy + 14;

        int trows = (AL2_H - AL2_STATUS_H - 12 - tree_y) / 10;
        if (trows < 0) trows = 0;
        for (int i = 0; i < tree_count && i < trows; i++) {
            int y = tree_y + i * 10;
            int sel = (i == tree_sel) && (S.focus == FOC_TREE);
            if (sel)
                al_rect(sx + 2, y - 1, AL2_SIDEBAR_W - 4, 10, C_SELBG);
            else if (i == tree_sel)
                al_rect(sx + 2, y - 1, AL2_SIDEBAR_W - 4, 10, C_SELBG_DIM);
            char nm[DIRENT_NAME_MAX + 4];
            int o = 0;
            nm[o++] = tree_ents[i].is_dir ? '>' : ' ';
            for (int k = 0; tree_ents[i].name[k] && o < (int)sizeof(nm) - 1; k++)
                nm[o++] = tree_ents[i].name[k];
            nm[o] = 0;
            al_str_clip(sx + 6, y, nm, (AL2_SIDEBAR_W - 12) / 6,
                        tree_ents[i].is_dir ? C_TREE_DIR : C_TREE_FILE);
        }
        if (tree_count == 0) {
            al_str(sx + 8, tree_y + 2, "Empty folder", 0x00808080);
            al_str_clip(sx + 8, tree_y + 16, "No files here",
                        (AL2_SIDEBAR_W - 16) / 6, 0x00686868);
        }
        al_str_clip(sx + 4, AL2_H - AL2_STATUS_H - 12, tree_cwd,
                    (AL2_SIDEBAR_W - 8) / 6, 0x00707070);
    }
    al_vline(AL2_ACTBAR_W + sb_w, AL2_TITLE_H,
             AL2_H - AL2_STATUS_H, C_BORDER);

    /* ── tab strip: adaptive widths inside code column ── */
    int tabs_x0 = AL2_ACTBAR_W + sb_w;
    int code_r = AL2_W - (S.v11de_panel ? AL2_PANEL_W : 0);
    al_rect(tabs_x0, AL2_TITLE_H, code_r - tabs_x0, AL2_TABS_H, C_TABS_BG);
    {
        int used = 0, tx = tabs_x0 + 2;
        for (int i = 0; i < AL_MAX_DOCS; i++) used += S.docs[i].in_use;
        int room = code_r - tabs_x0 - 8;
        int tw_max = used ? room / used : room;
        if (tw_max < 44) tw_max = 44;
        if (tw_max > 96) tw_max = 96;
        for (int i = 0; i < AL_MAX_DOCS; i++) {
            if (!S.docs[i].in_use) continue;
            if (tx + 30 > code_r) break;
            int act = (i == S.cur_doc);
            al_rect(tx, AL2_TITLE_H, tw_max, AL2_TABS_H,
                    act ? C_TAB_ACTIVE : C_TAB_INACTIVE);
            if (act) {
                al_rect(tx, AL2_TITLE_H, tw_max, 1, C_ACCENT);
                al_rect(tx + tw_max - 10, AL2_TITLE_H + 8, 7, 7, C_BORDER);
                al_str(tx + tw_max - 9, AL2_TITLE_H + 8, "x", 0x00707070);
            }
            const char *nm = (S.docs[i].path[0])
                             ? path_tail(S.docs[i].path) : "Untitled";
            al_str_clip(tx + 4, AL2_TITLE_H + 7, nm, (tw_max - 18) / 6,
                        act ? 0x00FFFFFF : 0x00909090);
            if (S.docs[i].dirty)
                al_str(tx + tw_max - 17, AL2_TITLE_H + 7, "*", 0x00E0C060);
            al_vline(tx + tw_max, AL2_TITLE_H,
                     AL2_TITLE_H + AL2_TABS_H - 1, C_BORDER);
            tx += tw_max;
        }
    }

    /* ── gutter + text area background ── */
    /* (text painted in draw_text_area) */

    /* ── find / replace widget ── */
    if (S.find_on) {
        int fy = AL2_H - AL2_STATUS_H - AL2_FIND_H - 2;
        int fx = AL2_TEXT_X - 8;
        int fw = AL2_TEXT_W + 24;
        char pos[20], num[12];
        int o = 0;

        al_rect(fx, fy, fw, AL2_FIND_H, C_FIND_BG);
        al_rect(fx, fy, fw, 1, C_BORDER);
        al_str(fx + 4, fy + 4, "Find", 0x00BBBBBB);
        al_rect(fx + 32, fy + 2, 164, 13, 0x003C3C3C);
        if (!S.find_field) al_rect(fx + 32, fy + 2, 164, 1, C_ACCENT);
        al_str_clip(fx + 35, fy + 5, S.find_pat, 26, C_FG);

        al_itoa(al_match_ordinal(), num);
        for (int k = 0; num[k] && o < 8; k++) pos[o++] = num[k];
        pos[o++] = '/';
        al_itoa(S.nmatches, num);
        for (int k = 0; num[k] && o < 16; k++) pos[o++] = num[k];
        pos[o] = 0;
        al_str(fx + 202, fy + 5, pos,
               S.nmatches ? 0x00B0D0B0 : 0x00808080);
        al_str(fx + 230, fy + 5, "Aa",
               S.find_case ? C_MSG_OK : 0x00686868);

        al_str(fx + 4, fy + 22, "Rep", 0x00BBBBBB);
        al_rect(fx + 32, fy + 20, 164, 13, 0x003C3C3C);
        if (S.find_field && S.find_rep_on)
            al_rect(fx + 32, fy + 20, 164, 1, C_ACCENT);
        al_str_clip(fx + 35, fy + 23, S.find_rep, 26, C_FG);
        al_str(fx + 202, fy + 23, "Tab field  Enter next", 0x00707070);
    }

    /* ── command palette (VSCodium quick pick) ── */
    if (S.palette_on) {
        int px = AL2_TEXT_X - 8;
        int py = AL2_TITLE_H + AL2_TABS_H + 2;
        int pw = AL2_TEXT_W + 24;
        al_rect(px, py, pw, 132, 0x00252626);
        al_rect(px, py, pw, 1, C_ACCENT);
        al_rect(px + 8, py + 8, pw - 16, 16, 0x003C3C3C);
        al_str(px + 12, py + 12, ">", 0x00BBBBBB);
        al_str_clip(px + 24, py + 12, S.palette_buf, (pw - 40) / 6, C_FG);

        if (al_palette_arg_mode()) {
            al_str(px + 12, py + 36,
                   "Tab completes path - Enter runs - Esc cancels",
                   0x00A0A0A0);
        } else {
            int rows = al_cmd_visible_rows();
            for (int r = 0; r < rows && r < 8; r++) {
                int i = al_cmd_visible(r);
                int y = py + 30 + r * 10;
                char key[4];
                if (r == S.palette_sel)
                    al_rect(px + 6, y - 1, pw - 12, 10, C_SELBG);
                key[0] = (char)('1' + r);
                key[1] = ' ';
                key[2] = 0;
                al_str(px + 10, y, key,
                       r == S.palette_sel ? C_ACCENT : 0x00686868);
                al_str_clip(px + 24, y, al_cmds[i].label,
                            (pw - 100) / 6,
                            r == S.palette_sel ? 0x00FFFFFF : 0x00A0A0A0);
                if (al_cmds[i].hint[0])
                    al_str_clip(right_x(al_cmds[i].hint, px + pw - 10), y,
                                al_cmds[i].hint, 10, 0x00787878);
            }
            if (rows == 0)
                al_str(px + 12, py + 34, "no matching command", C_MSG_ERR);
            al_str(px + 12, py + 120,
                   "1-9 run  Tab/Ctrl+N/P move  Enter run  Esc close",
                   0x00707070);
        }
    }

    /* ── status bar ── */
    {
        int sy = AL2_H - AL2_STATUS_H;
        al_rect(0, sy, AL2_W, AL2_STATUS_H, C_STATUS_BG);
        /* Focus is part of the status line now: the palette and find
         * widget are real modal contexts, so showing "NORMAL" while a
         * command is being typed was a lie. */
        const char *mode =
            S.confirm_kind ? " MODAL " :
            (S.palette_on || S.focus == FOC_PALETTE) ? " COMMAND " :
            (S.find_on && S.focus == FOC_FIND) ? " FIND " :
            (S.focus == FOC_OPEN) ? " EDITORS " :
            (S.focus == FOC_TREE) ? " FILES " :
            (S.mode == MODE_INSERT) ? " INSERT " : " NORMAL ";
        al_str(6, sy + 5, mode, 0x00FFFFFF);

        /* Document facts (was overlapping the status message at x=150). */
        {
            char info[32];
            char num[12];
            int o = 0;
            if (d) {
                al_itoa(d->nlines, num);
                for (int k = 0; num[k] && o < 8; k++) info[o++] = num[k];
                for (const char *s = (d->nlines == 1) ? " line" : " lines";
                     *s && o < 20; s++) info[o++] = *s;
                if (d->dirty) {
                    info[o++] = ' ';
                    for (const char *s = "modified"; *s && o < 28; s++)
                        info[o++] = *s;
                }
            } else {
                for (const char *s = "no buffer"; *s && o < 28; s++)
                    info[o++] = *s;
            }
            info[o] = 0;
            al_str_clip(64, sy + 5, info, 20,
                        d && d->dirty ? 0x00E0C060 : 0x00B0D0B0);
        }
        if (S.status[0])
            al_str_clip(190, sy + 5, S.status, 28,
                        S.status_col ? S.status_col : C_FG);

        /* VSCodium right-hand language / indentation / encoding cluster. */
        {
            enum al_syn syn = al_syn_of(d ? d->path : "");
            const char *lang = syn == SYN_C ? "C" : syn == SYN_ASM ? "ASM"
                             : syn == SYN_SH ? "SH" : syn == SYN_MD ? "MD"
                                             : "TEXT";
            al_str(430, sy + 5, lang, 0x00B0D0B0);
            al_str(462, sy + 5, "4sp", 0x00B0D0B0);
            al_str(492, sy + 5, "UTF-8 LF", 0x00B0D0B0);
        }
        {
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
        }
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
        int code_r = AL2_W - (S.v11de_panel ? AL2_PANEL_W : 0);
        int mx = code_r - AL2_MINIMAP_W - 2;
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
    v11de_draw_panel();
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
