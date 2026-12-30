/*
 * ==== ALTR2 keys.c — key routing, find widget, command palette ====
 * M4KK1 4P1 - usr/src/cmd/altr/keys.c
 * Description: VSCode-style shortcuts over a modal core:
 *   Ctrl+S save, Ctrl+O open (palette), Ctrl+F find, Ctrl+B sidebar,
 *   Ctrl+M minimap, Ctrl+Tab next tab, Ctrl+W close tab, Ctrl+Q quit,
 *   Ctrl+Shift+P / F1 command palette.
 *   Insert-mode editing is always-on when focus is the editor and
 *   mode==MODE_INSERT (i toggles, Esc back to NORMAL).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "altr.h"

static void set_status(const char *msg, uint32_t col)
{
    musr_strncpy(S.status, msg, sizeof(S.status) - 1);
    S.status_col = col;
}

/* ── find widget actions ── */
void al_do_find(int dir)
{
    struct al_doc *d = al_cur();
    if (!d || !S.find_pat[0]) return;
    int ml, mc;
    int hit = (dir > 0)
        ? al_find_next(S.find_pat, d->cur_line, d->cur_col + 1, &ml, &mc)
          || al_find_next(S.find_pat, 0, 0, &ml, &mc)
        : al_find_prev(S.find_pat, d->cur_line, d->cur_col - 1, &ml, &mc)
          || al_find_prev(S.find_pat, d->nlines - 1,
                          al_line_len(d, d->nlines - 1), &ml, &mc);
    if (hit) {
        d->cur_line = ml;
        d->cur_col = mc;
        al_scroll(d);
    } else {
        set_status("no matches", C_MSG_ERR);
    }
    S.nmatches = al_count_matches(S.find_pat);
    S.match_line = hit ? ml : -1;
    S.match_col = hit ? mc : 0;
}

/* ── command palette ──
 * draw.c reads the same table, so the highlighted row is the row Enter
 * runs.  No more `palette_sel` that only ever meant "Save file". */
enum {
    CMD_SAVE = 1, CMD_SAVEAS, CMD_OPEN, CMD_NEW, CMD_FIND,
    CMD_REPLACE, CMD_REPLACEALL, CMD_CASE, CMD_SIDEBAR, CMD_MINIMAP,
    CMD_NEXTTAB, CMD_CLOSETAB, CMD_GOTOLINE, CMD_QUIT
};

const struct al_cmd al_cmds[AL_NCMDS] = {
    { CMD_SAVE,       "Save file",          "Ctrl+S" },
    { CMD_SAVEAS,     "Save as...",         "" },
    { CMD_OPEN,       "Open file...",       "Ctrl+O" },
    { CMD_NEW,        "New untitled file",  "" },
    { CMD_FIND,       "Find...",            "Ctrl+F" },
    { CMD_REPLACE,    "Replace next",       "" },
    { CMD_REPLACEALL, "Replace all",        "" },
    { CMD_CASE,       "Toggle match case",  "" },
    { CMD_SIDEBAR,    "Toggle explorer",    "Ctrl+B" },
    { CMD_MINIMAP,    "Toggle minimap",     "Ctrl+M" },
    { CMD_NEXTTAB,    "Next editor",        "Ctrl+Tab" },
    { CMD_CLOSETAB,   "Close editor",       "Ctrl+W" },
    { CMD_GOTOLINE,   "Go to line...",      "" },
    { CMD_QUIT,       "Quit editor",        "Ctrl+Q" },
};

static char ascii_lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

static int same_ci(const char *a, const char *b)
{
    while (*a && *b) {
        if (ascii_lower(*a) != ascii_lower(*b)) return 0;
        a++; b++;
    }
    return *a == *b;
}

/* VSCodium-style quick pick: order-insensitive subsequence of the query
 * against the label (and its shortcut hint). */
static int subseq_ci(const char *q, const char *t)
{
    for (; *q; q++) {
        int found = 0;
        for (; *t; t++) {
            if (ascii_lower(*t) == ascii_lower(*q)) { found = 1; t++; break; }
        }
        if (!found) return 0;
    }
    return 1;
}

int al_cmd_match(int i, const char *q)
{
    if (i < 0 || i >= AL_NCMDS) return 0;
    if (!q[0]) return 1;
    return subseq_ci(q, al_cmds[i].label) ||
           (al_cmds[i].hint[0] && subseq_ci(q, al_cmds[i].hint));
}

int al_cmd_visible_rows(void)
{
    int n = 0;
    for (int i = 0; i < AL_NCMDS; i++)
        n += al_cmd_match(i, S.palette_buf);
    return n;
}

int al_cmd_visible(int row)
{
    int n = 0;
    for (int i = 0; i < AL_NCMDS; i++) {
        if (!al_cmd_match(i, S.palette_buf)) continue;
        if (n == row) return i;
        n++;
    }
    return -1;
}

int al_palette_arg_mode(void)
{
    const char *b = S.palette_buf;
    if (S.palette_len < 5 || b[4] != ' ') return 0;
    return (ascii_lower(b[0]) == 's' && ascii_lower(b[1]) == 'a' &&
            ascii_lower(b[2]) == 'v' && ascii_lower(b[3]) == 'e') ||
           (ascii_lower(b[0]) == 'o' && ascii_lower(b[1]) == 'p' &&
            ascii_lower(b[2]) == 'e' && ascii_lower(b[3]) == 'n') ||
           (ascii_lower(b[0]) == 'g' && ascii_lower(b[1]) == 'o' &&
            ascii_lower(b[2]) == 't' && ascii_lower(b[3]) == 'o');
}

void al_palette_seed(const char *text)
{
    S.palette_on = 1;
    S.focus = FOC_PALETTE;
    musr_strncpy(S.palette_buf, text, sizeof(S.palette_buf) - 1);
    S.palette_len = al_strlen(S.palette_buf);
    S.palette_sel = 0;
}

static void set_status_num(const char *pre, int n, const char *post,
                           uint32_t col)
{
    char t[96], num[12];
    int o = 0;
    while (*pre && o < 90) t[o++] = *pre++;
    al_itoa(n, num);
    for (int i = 0; num[i] && o < 90; i++) t[o++] = num[i];
    while (*post && o < 90) t[o++] = *post++;
    t[o] = 0;
    set_status(t, col);
}

static int open_count(void)
{
    int n = 0;
    for (int i = 0; i < AL_MAX_DOCS; i++) n += S.docs[i].in_use;
    return n;
}

static int open_at(int row)
{
    int n = 0;
    for (int i = 0; i < AL_MAX_DOCS; i++) {
        if (!S.docs[i].in_use) continue;
        if (n == row) return i;
        n++;
    }
    return -1;
}

/* shared by Ctrl+W and the palette command */
static void close_cur_tab(void)
{
    if (S.cur_doc >= 0 && S.docs[S.cur_doc].in_use &&
        S.docs[S.cur_doc].dirty) {
        altr_confirm_open(2, S.cur_doc);
        return;
    }
    al_doc_close(S.cur_doc);
}

static void open_find(void)
{
    S.find_on = 1;
    S.find_len = 0;
    S.find_pat[0] = 0;
    S.find_rep_on = 1;
    S.find_field = 0;
    S.nmatches = 0;
    S.match_line = S.match_col = -1;
    S.focus = FOC_FIND;
}

void al_cmd_run(int i)
{
    struct al_doc *d = al_cur();
    switch (i) {
    case CMD_SAVE:
        altr_save_cur();
        break;
    case CMD_SAVEAS:
        al_palette_seed("save ");
        set_status("type a path, Tab completes", C_MSG_OK);
        break;
    case CMD_OPEN:
        al_palette_seed("open ");
        set_status("type a path, Tab completes", C_MSG_OK);
        break;
    case CMD_NEW:
        if (al_doc_new()) set_status("new untitled file", C_MSG_OK);
        else set_status("no free editor slots", C_MSG_ERR);
        break;
    case CMD_FIND:
        open_find();
        break;
    case CMD_REPLACE:
        if (!S.find_on) open_find();
        if (al_replace_one()) set_status("replaced 1", C_MSG_OK);
        else set_status("no match to replace", C_MSG_ERR);
        break;
    case CMD_REPLACEALL: {
        int n;
        if (!S.find_on) open_find();
        n = al_replace_all();
        set_status_num("replaced ", n, " matches", n ? C_MSG_OK : C_MSG_ERR);
        break;
    }
    case CMD_CASE:
        S.find_case = !S.find_case;
        S.nmatches = al_count_matches(S.find_pat);
        set_status(S.find_case ? "match case: on" : "match case: off",
                   C_MSG_OK);
        break;
    case CMD_SIDEBAR:
        S.sidebar_open = !S.sidebar_open;
        break;
    case CMD_MINIMAP:
        S.minimap_on = !S.minimap_on;
        break;
    case CMD_NEXTTAB:
        for (int k = 1; k <= AL_MAX_DOCS; k++) {
            int j = (S.cur_doc + k) % AL_MAX_DOCS;
            if (S.docs[j].in_use) { S.cur_doc = j; break; }
        }
        break;
    case CMD_CLOSETAB:
        close_cur_tab();
        break;
    case CMD_GOTOLINE:
        al_palette_seed("goto ");
        set_status("type a line number", C_MSG_OK);
        break;
    case CMD_QUIT:
        altr_quit();
        break;
    default:
        break;
    }
    (void)d;
}

void al_exec_palette(void)
{
    const char *c = S.palette_buf;
    char verb[8];
    int o = 0, cmd;

    while (*c && *c != ' ' && o < 7) verb[o++] = *c++;
    verb[o] = 0;
    while (*c == ' ') c++;

    if (same_ci(verb, "save") && *c) {
        struct al_doc *d = al_cur();
        if (d && al_save(d, c) == 0) {
            musr_strncpy(d->path, c, AL_MAX_PATH - 1);
            set_status("saved", C_MSG_OK);
        } else {
            set_status("save failed", C_MSG_ERR);
        }
    } else if (same_ci(verb, "open") && *c) {
        altr_load(c);
        set_status("opened", C_MSG_OK);
    } else if (same_ci(verb, "goto") && *c) {
        struct al_doc *d = al_cur();
        int n = 0;
        for (; *c >= '0' && *c <= '9' && n < 100000; c++) n = n * 10 + (*c - '0');
        if (d && n > 0) {
            d->cur_line = n - 1 < d->nlines - 1 ? n - 1 : d->nlines - 1;
            d->cur_col = 0;
            al_scroll(d);
            set_status_num("went to line ", d->cur_line + 1, "", C_MSG_OK);
        } else {
            set_status("usage: goto <line>", C_MSG_ERR);
        }
    } else {
        int rows = al_cmd_visible_rows();
        int row = S.palette_sel;
        if (rows <= 0) {
            set_status("no matching command", C_MSG_ERR);
        } else {
            if (row < 0 || row >= rows) row = 0;
            cmd = al_cmd_visible(row);
            /* al_cmd_run may seed another prompt; keep that one open. */
            S.palette_on = 0;
            S.focus = FOC_EDITOR;
            al_cmd_run(cmd);
            if (S.palette_on) return;
            S.palette_len = 0;
            S.palette_buf[0] = 0;
            return;
        }
    }
    S.palette_on = 0;
    S.palette_len = 0;
    S.palette_buf[0] = 0;
    S.focus = FOC_EDITOR;
}

/* ── key routing ── */

static void key_palette(unsigned char ch)
{
    if (ch == '\r' || ch == '\n') {
        al_exec_palette();
        return;
    }
    if (ch == 0x1B) {
        S.palette_on = 0;
        S.palette_len = 0;
        S.palette_buf[0] = 0;
        S.focus = FOC_EDITOR;
        return;
    }
    if (ch == 0x09 || ch == 0x0E || ch == 0x10) {
        if (ch == 0x09 && al_palette_arg_mode()) {
            al_tab_complete_path(S.palette_buf, sizeof(S.palette_buf));
            S.palette_len = al_strlen(S.palette_buf);
            return;
        }
        if (al_palette_arg_mode()) return;
        {
            int rows = al_cmd_visible_rows();
            if (rows > 0) {
                int d = (ch == 0x10) ? -1 : 1;
                S.palette_sel += d;
                if (S.palette_sel < 0) S.palette_sel = rows - 1;
                if (S.palette_sel >= rows) S.palette_sel = 0;
            }
        }
        return;
    }
    /* 1..9 = VSCodium quick-pick number keys */
    if (ch >= '1' && ch <= '9' && !al_palette_arg_mode()) {
        int row = ch - '1';
        if (al_cmd_visible(row) >= 0) {
            S.palette_sel = row;
            al_exec_palette();
        }
        return;
    }
    if ((ch == '\b' || ch == 0x7F) && S.palette_len > 0) {
        S.palette_buf[--S.palette_len] = 0;
        S.palette_sel = 0;
        return;
    }
    if (ch == '\t') {
        al_tab_complete_path(S.palette_buf, sizeof(S.palette_buf));
        S.palette_len = al_strlen(S.palette_buf);
        return;
    }
    if (ch >= 0x20 && ch < 0x7F &&
        S.palette_len < (int)sizeof(S.palette_buf) - 1) {
        S.palette_buf[S.palette_len++] = ch;
        S.palette_buf[S.palette_len] = 0;
        S.palette_sel = 0;
    }
}

static void key_find(unsigned char ch)
{
    char *field = S.find_field ? S.find_rep : S.find_pat;
    int cap = S.find_field ? (int)sizeof(S.find_rep)
                           : (int)sizeof(S.find_pat);

    if (ch == 0x1B) {
        S.find_on = 0;
        S.focus = FOC_EDITOR;
        return;
    }
    if (ch == '\r' || ch == '\n') {
        if (S.find_field) {
            if (al_replace_one()) set_status("replaced 1", C_MSG_OK);
            else set_status("no match to replace", C_MSG_ERR);
        } else {
            al_do_find(1);
        }
        return;
    }
    if (ch == 0x09) {                 /* Tab: pattern <-> replace */
        if (!S.find_rep_on) {
            S.find_rep_on = 1;
            S.find_field = 1;
        } else {
            S.find_field = S.find_field ? 0 : 1;
        }
        return;
    }
    if (ch == 0x0E || ch == 0x06) { al_do_find(1); return; }
    if (ch == 0x10) { al_do_find(-1); return; }
    if (ch == '\b' || ch == 0x7F) {
        if (S.find_field) {
            if (S.find_rep_len > 0) S.find_rep[--S.find_rep_len] = 0;
        } else if (S.find_len > 0) {
            S.find_pat[--S.find_len] = 0;
            S.nmatches = al_count_matches(S.find_pat);
        }
        return;
    }
    if (ch >= 0x20 && ch < 0x7F) {
        int n = S.find_field ? S.find_rep_len : S.find_len;
        if (n >= cap - 1) return;
        field[n++] = ch;
        field[n] = 0;
        if (S.find_field) {
            S.find_rep_len = n;
            S.find_rep_on = 1;
        } else {
            S.find_len = n;
            S.nmatches = al_count_matches(S.find_pat);
            al_do_find(1);            /* incremental find */
        }
    }
}

static void key_tree(unsigned char ch)
{
    switch (ch) {
    case 'j':
        tree_sel = (tree_sel < tree_count - 1) ? tree_sel + 1 : tree_sel;
        break;
    case 'k':
        tree_sel = tree_sel > 0 ? tree_sel - 1 : tree_sel;
        break;
    case '\r':
    case '\n':
        tree_open_sel();
        break;
    case 'h':
    case 'l':
    case 0x1B:
        S.focus = FOC_EDITOR;
        break;
    default:
        break;
    }
}

/* Open Editors behaves like VSCodium's top explorer section: j/k move,
 * Enter activates, d closes (with the same dirty guard as Ctrl+W). */
static void key_open(unsigned char ch)
{
    int n = open_count();
    int idx;

    if (n <= 0) { S.focus = FOC_EDITOR; return; }
    if (S.open_sel < 0) S.open_sel = 0;
    if (S.open_sel >= n) S.open_sel = n - 1;
    idx = open_at(S.open_sel);
    switch (ch) {
    case 'j':
        S.open_sel = S.open_sel < n - 1 ? S.open_sel + 1 : S.open_sel;
        break;
    case 'k':
        S.open_sel = S.open_sel > 0 ? S.open_sel - 1 : S.open_sel;
        break;
    case '\r':
    case '\n':
        if (idx >= 0) {
            S.cur_doc = idx;
            S.focus = FOC_EDITOR;
        }
        break;
    case 'd':
        if (idx >= 0 && S.docs[idx].dirty)
            altr_confirm_open(2, idx);
        else
            al_doc_close(idx);
        break;
    case 0x1B:
    case 'e':
    case 'h':
    case 'l':
        S.focus = FOC_EDITOR;
        break;
    default:
        break;
    }
}

static void key_editor(unsigned char ch)
{
    struct al_doc *d = al_cur();
    if (!d) return;

    if (S.mode == MODE_INSERT) {
        switch (ch) {
        case 0x1B:
            S.mode = MODE_NORMAL;
            break;
        case '\r':
        case '\n':
            al_split_line(d);
            break;
        case '\b':
        case 0x7F:
            al_backspace(d);
            break;
        case '\t': {                  /* 4-space indent */
            for (int k = 0; k < 4; k++)
                al_insert_ch(d, ' ');
            break;
        }
        case 0x16: {                  /* Ctrl+V: paste from system clipboard */
            static char cbuf[512];
            int cn = m4k_clipboard_get(cbuf, sizeof(cbuf) - 1, 0, 0);
            for (int ci = 0; ci < cn; ci++) {
                if (cbuf[ci] == '\n')
                    al_split_line(d);
                else if (cbuf[ci] >= 32 && cbuf[ci] < 127)
                    al_insert_ch(d, cbuf[ci]);
            }
            if (cn > 0)
                set_status("pasted from clipboard", C_MSG_OK);
            break;
        }
        default:
            al_insert_ch(d, ch);
            break;
        }
        al_scroll(d);
        return;
    }

    /* NORMAL mode */
    switch (ch) {
    case ':':                        /* command palette (vim-style
                                      * alias for Ctrl+P — HMP/probe
                                      * keyboards cannot reliably
                                      * deliver Ctrl chords) */
        al_palette_seed("");
        return;
    case 'e':                        /* focus Open Editors */
        S.focus = FOC_OPEN;
        return;
    case 's':                        /* focus Find (VSCodium Ctrl+F) */
        open_find();
        return;
    case 'r':                        /* replace next match */
        if (S.find_on) al_replace_one();
        return;
    case 'R':                        /* replace all matches */
        if (S.find_on)
            set_status_num("replaced ", al_replace_all(), " matches",
                           C_MSG_OK);
        return;
    case 'h':
        d->cur_col = d->cur_col > 0 ? d->cur_col - 1 : 0;
        break;
    case 'l':
        d->cur_col = (d->cur_col < al_line_len(d, d->cur_line))
                     ? d->cur_col + 1 : d->cur_col;
        break;
    case 'j':
        if (d->cur_line < d->nlines - 1) d->cur_line++;
        d->cur_col = (d->cur_col > al_line_len(d, d->cur_line))
                     ? al_line_len(d, d->cur_line) : d->cur_col;
        break;
    case 'k':
        if (d->cur_line > 0) d->cur_line--;
        d->cur_col = (d->cur_col > al_line_len(d, d->cur_line))
                     ? al_line_len(d, d->cur_line) : d->cur_col;
        break;
    case 'g':
        d->cur_line = 0;
        d->cur_col = 0;
        break;
    case 'G':
        d->cur_line = d->nlines - 1;
        d->cur_col = 0;
        break;
    case '0':
        d->cur_col = 0;
        break;
    case '$': {
        int l = al_line_len(d, d->cur_line);
        d->cur_col = l > 0 ? l - 1 : 0;
        break;
    }
    case 'i':
        S.mode = MODE_INSERT;
        break;
    case 'y': {                      /* yank current line to clipboard (M2) */
        const char *ln = d->lines[d->cur_line];
        int len = al_strlen(ln);
        m4k_clipboard_set(ln, (uint32_t)len, "text/plain");
        set_status("yanked line to clipboard", C_MSG_OK);
        return;
    }
    case 'p': {                      /* paste clipboard at cursor (M2) */
        static char cbuf[512];
        int cn = m4k_clipboard_get(cbuf, sizeof(cbuf) - 1, 0, 0);
        for (int ci = 0; ci < cn; ci++) {
            if (cbuf[ci] == '\n')
                al_split_line(d);
            else if (cbuf[ci] >= 32 && cbuf[ci] < 127)
                al_insert_ch(d, cbuf[ci]);
        }
        if (cn > 0)
            set_status("pasted from clipboard", C_MSG_OK);
        break;
    }
    case 'a':
        if (d->cur_col < al_line_len(d, d->cur_line))
            d->cur_col++;
        S.mode = MODE_INSERT;
        break;
    case 'o':
    case 'O': {
        if (d->nlines >= AL_MAX_LINES) break;
        int at = (ch == 'o') ? d->cur_line + 1 : d->cur_line;
        for (int i = d->nlines; i > at; i--)
            musr_strncpy(d->lines[i], d->lines[i - 1],
                         AL_MAX_LINELEN - 1);
        d->lines[at][0] = 0;
        d->nlines++;
        d->cur_line = at;
        d->cur_col = 0;
        d->dirty = 1;
        S.mode = MODE_INSERT;
        break;
    }
    case 'x': {
        char *line = d->lines[d->cur_line];
        int len = al_strlen(line);
        if (d->cur_col < len) {
            for (int i = d->cur_col; i < len; i++)
                line[i] = line[i + 1];
            d->dirty = 1;
        }
        break;
    }
    case 'd':                         /* dd = delete line */
        al_del_line(d, d->cur_line);
        break;
    case 'n':
        al_do_find(1);
        break;
    case 'N':
        al_do_find(-1);
        break;
    case 'f':                         /* focus explorer tree */
        S.focus = FOC_TREE;
        break;
    case 'v':                         /* toggle Vioxide IDE panel */
        S.v11de_panel = S.v11de_panel ? V11_PANE_NONE : V11_PANE_RENDERER;
        break;
    case 'b':                         /* F5 / b: Vioxide CCF Build */
        v11de_build_ccf();
        break;
    case '1': S.v11de_panel = V11_PANE_RENDERER; break;
    case '2': S.v11de_panel = V11_PANE_GIT; break;
    case '3': S.v11de_panel = V11_PANE_QEMU; break;
    case '4': S.v11de_panel = V11_PANE_HEX; break;
    case '5': S.v11de_panel = V11_PANE_AI; break;
    default:
        break;
    }
    al_scroll(d);
}

/* raw control codes the sprach keyboard layer forwards:
 *  0x11 Ctrl+Q, 0x13 Ctrl+S, 0x0F Ctrl+O, 0x06 Ctrl+F,
 *  0x02 Ctrl+B, 0x0D Ctrl+M, 0x17 Ctrl+W, 0x09 Ctrl+Tab,
 *  0x10 Ctrl+P, 0x0E Ctrl+N.  Tab/0x0E/0x10 are context-sensitive:
 *  inside the palette they move the selection, inside Find they move
 *  between matches, and only in the editor keep their global meaning. */
static void key_ctrl(unsigned char ch)
{
    struct al_doc *d = al_cur();
    switch (ch) {
    case 0x11:                        /* Ctrl+Q quit */
        altr_quit();
        break;
    case 0x13:                        /* Ctrl+S save */
        altr_save_cur();
        break;
    case 0x0F:                        /* Ctrl+O open palette */
        al_palette_seed("open ");
        break;
    case 0x06:                        /* Ctrl+F find */
        open_find();
        break;
    case 0x0E:                        /* Ctrl+N new untitled buffer */
        if (al_doc_new()) set_status("new untitled file", C_MSG_OK);
        else set_status("no free editor slots", C_MSG_ERR);
        break;
    case 0x02:                        /* Ctrl+B sidebar */
        S.sidebar_open = !S.sidebar_open;
        break;
    case 0x0D:                        /* Ctrl+M minimap */
        S.minimap_on = !S.minimap_on;
        break;
    case 0x17:                        /* Ctrl+W close tab */
        close_cur_tab();
        d = al_cur();
        break;
    case 0x09:                        /* Ctrl+Tab next tab */
        al_cmd_run(CMD_NEXTTAB);
        break;
    case 0x10:                        /* Ctrl+P palette */
        al_palette_seed("");
        break;
    default:
        break;
    }
    (void)d;
}

static int is_ctrl_code(unsigned char ch)
{
    return ch == 0x11 || ch == 0x13 || ch == 0x0F || ch == 0x06 ||
           ch == 0x02 || ch == 0x0D || ch == 0x17 || ch == 0x09 ||
           ch == 0x10 || ch == 0x0E;
}

void al_key(unsigned char ch)
{
    /* The unsaved-changes prompt is modal: it owns every key while it
     * is up, otherwise Ctrl+Q would race past it and exit anyway. */
    if (S.confirm_kind)
        { altr_confirm_key(ch); return; }

    /* Palette and Find are modal focus contexts: Tab / Ctrl+N / Ctrl+P
     * mean "next result / previous result" there, not "next tab". */
    if (S.palette_on || S.focus == FOC_PALETTE) {
        if (!is_ctrl_code(ch) || ch == 0x09 || ch == 0x0E || ch == 0x10)
            { key_palette(ch); return; }
        key_ctrl(ch);
        return;
    }
    if (S.find_on && S.focus == FOC_FIND) {
        if (!is_ctrl_code(ch) || ch == 0x09 || ch == 0x0E ||
            ch == 0x10 || ch == 0x06)
            { key_find(ch); return; }
        key_ctrl(ch);
        return;
    }
    if (is_ctrl_code(ch)) { key_ctrl(ch); return; }
    if (v11de_key_ai(ch)) return;
    if (S.focus == FOC_TREE) { key_tree(ch); return; }
    if (S.focus == FOC_OPEN) { key_open(ch); return; }
    key_editor(ch);
}
