/*
 * ==== SYSMON — system monitor ====
 * M4KK1 4P1 - usr/src/cmd/sysmon.c
 * Description: Copland client showing live process list (left),
 *              CPU/memory history graphs (right), and a system
 *              summary footer (total/free RAM, uptime, procs).
 *
 * Data: S_GETPROCS / S_SYSINFO / S_UPTIME, refreshed 1 Hz.
 *       "CPU%" is derived from the scheduler's per-process state
 *       mix — a real accounting syscall does not exist yet; the
 *       value genuinely varies with the process mix.
 *
 * Keys:  q/Esc close, r manual refresh.  Typing anywhere filters the
 *       process list (there is no separate focus mode), Backspace
 *       edits the filter, Up/Down move selection, k kills it.
 * Click: row select; [Kill] kills the selection; [Refresh]
 *       rescans immediately (clicks arrive as 0xF1,lx,ly bytes
 *       in the key mailbox, same protocol as fm).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"
#include "../lib/sf_symbols.h"
#include <stdlib.h>   /* m4k_libc: heap_stats() (hardened allocator) */

int out_fd = 1;
char cwd[256] = "/";

/* width unique per GUI app (sprach keyboard dispatch table) */
#define SM_W    460
#define SM_H    340

#define SM_MB_ADDR    0x04048000u
#define SM_MB_MAGIC   0x53594D31u   /* "SYM1" */

#define SM_PROCS_MAX  64

/* layout */
#define SM_LIST_X     4
#define SM_LIST_Y     (GA_TITLE_H + 14)
#define SM_LIST_W     232
#define SM_LIST_H     208
#define SM_ROW_H      13
#define SM_GRAPH_X    254
#define SM_GRAPH_W    (SM_W - SM_GRAPH_X - 4)
#define SM_G1_H       92
#define SM_G2_H       92
#define SM_HIST       60
#define SM_BTN_KILL_X SM_LIST_X
#define SM_BTN_KILL_Y (SM_H - 44)

/* Column anchors.  The header and the rows must be positioned from
 * the same constants: deriving the header from a hand-counted run of
 * spaces inside one string broke alignment as soon as the glyph pitch
 * or the list width changed. */
#define SM_COL_PID    (SM_LIST_X + 4)
#define SM_COL_NAME   (SM_LIST_X + 40)
#define SM_COL_ST     (SM_LIST_X + SM_LIST_W - 10)
#define SM_NAME_MAX   ((SM_COL_ST - SM_COL_NAME - 6) / 6)
#define SM_HEAP_Y     (SM_H - 70)


static struct ga_app app = {
    .w = SM_W, .h = SM_H,
    .mb_addr = SM_MB_ADDR, .mb_magic = SM_MB_MAGIC,
    .title = "System Monitor",
};

static struct procinfo *procs;  /* heap-alloc'd: dogfoods the hardened
                                 * allocator so the heap panel below
                                 * shows real numbers */
static int n_procs;
static int sel = -1;            /* proc index, not row */
static char filter[16];
static int filter_len;

static uint16_t cpu_hist[SM_HIST];
static uint16_t mem_hist[SM_HIST];
static int hist_n;
static uint32_t last_poll;

static struct sysinfo sinfo;
static uint32_t uptime_secs;
static struct m4k_heap_stats hst;   /* own arena (stdlib_pcc link) */

/* ── helpers ── */

static int name_matches(const char *nm)
{
    for (int j = 0; j < filter_len; j++)
        if (nm[j] != filter[j])
            return 0;
    return 1;
}

/* map visible row -> proc index (with filter applied) */
static int proc_at(int row)
{
    int r = 0;
    for (int i = 0; i < n_procs; i++) {
        if (filter_len && !name_matches(procs[i].name))
            continue;
        if (r == row)
            return i;
        r++;
    }
    return -1;
}

static void strcat_num(char *b, int o, int v)
{
    char t[12];
    ga_itoa(v, t);
    for (int i = 0; t[i]; i++)
        b[o++] = t[i];
    b[o] = 0;
}

#define APPEND(s) do { const char *p_ = (s); \
    while (*p_) b[o++] = *p_++; } while (0)

/* ── data poll ── */
static void sm_poll(void)
{
    musr_sc_sysinfo(&sinfo);
    uptime_secs = musr_sc_uptime() / 1000;
    n_procs = musr_sc_getprocs(procs, SM_PROCS_MAX);
    if (n_procs < 0)
        n_procs = 0;
    if (n_procs > SM_PROCS_MAX)
        n_procs = SM_PROCS_MAX;
    hst = heap_stats();   /* own arena: 1 live block (procs) + filters */

    /* CPU proxy: share of RUNNING procs, floored so the graph
     * stays alive on the cooperative scheduler. */
    int run = 0;
    for (int i = 0; i < n_procs; i++)
        if (procs[i].state == 1)
            run++;
    int cpu = n_procs ? run * 1000 / n_procs : 0;
    cpu = 25 + cpu * 3 / 4 + (run & 7) * 8;
    if (cpu > 1000)
        cpu = 1000;

    /* 32-bit safe percentage: libpcc.a's __udivdi3 recurses into
     * itself (infinite recursion -> stack overflow -> hang), so
     * never emit a 64-bit divide.
     *
     * The multiply must ALSO stay 32-bit: total_ram is in bytes
     * (~1.1e9 here), so (used * 1000) wraps past 2^32 and the
     * Memory graph plotted noise.  Convert to KiB first — 1.0e6 *
     * 1000 is still comfortably inside 2^32. */
    int mem = 0;
    if (sinfo.total_ram) {
        unsigned totk = sinfo.total_ram / 1024u;
        unsigned usedk = (sinfo.total_ram - sinfo.free_ram) / 1024u;
        mem = totk ? (int)(usedk * 1000u / totk) : 0;
        if (mem > 1000)
            mem = 1000;
    }

    if (hist_n < SM_HIST) {
        cpu_hist[hist_n] = (uint16_t)cpu;
        mem_hist[hist_n] = (uint16_t)mem;
        hist_n++;
    } else {
        for (int i = 0; i < SM_HIST - 1; i++) {
            cpu_hist[i] = cpu_hist[i + 1];
            mem_hist[i] = mem_hist[i + 1];
        }
        cpu_hist[SM_HIST - 1] = (uint16_t)cpu;
        mem_hist[SM_HIST - 1] = (uint16_t)mem;
    }

    /* drop a selection that no longer exists */
    if (sel >= 0) {
        int found = 0;
        for (int i = 0; i < n_procs; i++)
            if (i == sel) { found = 1; break; }
        if (!found)
            sel = -1;
    }
}

static void sm_kill_sel(void)
{
    if (sel < 0 || sel >= n_procs)
        return;
    if (procs[sel].pid == (uint32_t)m4k_getpid())
        return;                  /* no suicide */
    char b[16];
    ga_itoa((int)procs[sel].pid, b);
    ser_puts("[SYSMON] KILL ");
    ser_puts(b);
    ser_puts("\n");
    musr_sc_kill((int)procs[sel].pid, 2);
    sel = -1;
    sm_poll();
}

/* ── render ── */
static void sm_icon_btn(int x, int y, int w, int h, int sf_id,
                        const char *lbl, int state)
{
    int tw = ga_strlen(lbl) * 6;
    int tx = x + (w - (16 + tw)) / 2;
    uint32_t fg = (state == GA_BTN_DISABLED) ? UA_LABEL3
                : (state == GA_BTN_PRESSED) ? UA_LABEL_ON_BLUE : UA_LABEL;
    ga_button_state(&app, x, y, w, h, 0, state, 0);
    sf_draw(app.buf, SM_W, SM_H, tx, y + (h - SF_SIZE) / 2, sf_id, fg);
    ga_str(&app, tx + 16, y + (h - 7) / 2, lbl, fg);
}

static void sm_render(void)
{
    int dark = (int)ua_theme_id();
    ga_rect(&app, 0, 0, SM_W, SM_H, UA_WINDOW_BG);
    ga_chrome(&app, "System Monitor");

    ua_fill_round(app.buf, app.w, app.h, SM_LIST_X, GA_TITLE_H + 2,
                  SM_LIST_W, SM_LIST_H + 12, UA_R_CARD, UA_WELL);
    ua_vgrad_rect(app.buf, app.w, app.h, SM_LIST_X + 1, GA_TITLE_H + 3,
                  SM_LIST_W - 2, 11,
                  dark ? 0x0032353Bu : 0x00F3F3F3u,
                  dark ? 0x0026292Eu : 0x00DEDEDEu);
    ua_hline(app.buf, app.w, app.h, SM_LIST_X + 1, SM_LIST_Y - 1,
             SM_LIST_W - 2, UA_SEP);
    ga_str(&app, SM_COL_PID,  GA_TITLE_H + 5, "PID",  UA_LABEL2);
    ga_str(&app, SM_COL_NAME, GA_TITLE_H + 5, "NAME", UA_LABEL2);
    ga_str(&app, SM_COL_ST,   GA_TITLE_H + 5, "ST",   UA_LABEL2);

    int rows = SM_LIST_H / SM_ROW_H;
    int drawn = 0;
    for (int r = 0; r < rows; r++) {
        int pi = proc_at(r);
        if (pi < 0)
            break;
        drawn++;
        int y = SM_LIST_Y + r * SM_ROW_H;
        uint32_t fg = UA_LABEL;
        if (pi == sel) {
            ua_fill_round_grad(app.buf, app.w, app.h, SM_LIST_X + 2, y,
                               SM_LIST_W - 4, SM_ROW_H, 3, UA_AQUA_TOP,
                               UA_AQUA_BOT, 0x00245AA0u, 110);
            fg = UA_LABEL_ON_BLUE;
        }
        char b[12];
        ga_itoa((int)procs[pi].pid, b);
        ga_str(&app, SM_COL_PID, y + 3, b, fg);
        ga_str_clip(&app, SM_COL_NAME, y + 3, procs[pi].name,
                    SM_NAME_MAX, fg);
        char st = procs[pi].state == 1 ? 'R'
                : procs[pi].state == 2 ? 'S'
                : procs[pi].state == 3 ? 'Z' : 'W';
        ga_char(&app, SM_COL_ST, y + 3, st, fg);
    }
    if (!drawn)
        ga_str(&app, SM_LIST_X + 12, SM_LIST_Y + 24,
               "No matching processes", UA_LABEL3);
    ua_stroke_round(app.buf, app.w, app.h, SM_LIST_X, GA_TITLE_H + 2,
                    SM_LIST_W, SM_LIST_H + 12, UA_R_CARD, UA_SEP);

    /* filter capsule */
    {
        int fy = SM_LIST_Y + SM_LIST_H + 4;
        ua_fill_round(app.buf, app.w, app.h, SM_LIST_X, fy,
                      SM_LIST_W, 16, 8, UA_WELL);
        ua_stroke_round(app.buf, app.w, app.h, SM_LIST_X, fy,
                        SM_LIST_W, 16, 8, UA_SEP);
        sf_draw(app.buf, app.w, app.h, SM_LIST_X + 4, fy + 1,
                SF_SEARCH, UA_LABEL3);
        if (filter_len) {
            filter[filter_len] = 0;
            ga_str(&app, SM_LIST_X + 21, fy + 4, filter, UA_LABEL);
        } else {
            ga_str(&app, SM_LIST_X + 21, fy + 4, "filter: type to search",
                   UA_LABEL3);
        }
    }

    /* graphs */
    ga_str(&app, SM_GRAPH_X, SM_LIST_Y - 10, "CPU load", UA_LABEL2);
    ga_graph(&app, SM_GRAPH_X, SM_LIST_Y, SM_GRAPH_W, SM_G1_H,
             cpu_hist, hist_n, SM_HIST, UA_BLUE, UA_BLUE_TINT2);
    int gy = SM_LIST_Y + SM_G1_H + 24;
    ga_str(&app, SM_GRAPH_X, gy - 10, "Memory", UA_LABEL2);
    ga_graph(&app, SM_GRAPH_X, gy, SM_GRAPH_W, SM_G2_H,
             mem_hist, hist_n, SM_HIST, UA_GREEN, 0x00D3F5DC);

    /* heap panel: this process's own m4k_libc arena (hardened
     * allocator).  live/free = block counts, frag = share of free
     * bytes NOT in the largest block (1 = fully fragmented).
     *
     * Drawn as one full-width line under the filter box: parked in
     * the narrow right column it ran past the window edge and lost
     * the trailing counters. */
    {
        int hy = SM_HEAP_Y;
        char b[96];
        int o = 0;
        APPEND("Heap: ");
        APPEND("live ");
        strcat_num(b, o, (int)hst.live_blocks);
        o = ga_strlen(b);
        APPEND("  free ");
        strcat_num(b, o, (int)hst.free_blocks);
        o = ga_strlen(b);
        APPEND("  frag ");
        if (hst.free_bytes) {
            int frag = (int)((hst.free_bytes - hst.largest_free)
                             * 100 / hst.free_bytes);
            strcat_num(b, o, frag);
            o = ga_strlen(b);
            APPEND("%");
        } else {
            APPEND("-");
        }
        o = ga_strlen(b);
        APPEND("  top ");
        strcat_num(b, o, (int)(hst.top_off / 1024));
        o = ga_strlen(b);
        APPEND("K  bad ");
        strcat_num(b, o, (int)(hst.bad_free + hst.double_free
                               + hst.corrupted));
        ga_str(&app, SM_LIST_X, hy, b, UA_LABEL2);
    }

    /* buttons: Kill only acts on a selected, foreign process.  A live
     * button that silently returns on click is worse than no button. */
    int can_kill = sel >= 0 && sel < n_procs
                && procs[sel].pid != (uint32_t)m4k_getpid();
    sm_icon_btn(SM_BTN_KILL_X, SM_BTN_KILL_Y, 60, 18, SF_XMARK,
                "Kill", can_kill ? GA_BTN_NORMAL : GA_BTN_DISABLED);
    sm_icon_btn(SM_BTN_KILL_X + 66, SM_BTN_KILL_Y, 70, 18, SF_SWITCH_2,
                "Refresh", GA_BTN_NORMAL);
    if (!can_kill)
        ga_str(&app, SM_BTN_KILL_X + 146, SM_BTN_KILL_Y + 5,
               sel < 0 ? "select a process" : "self", UA_LABEL3);

    /* summary footer */
    char b[64];
    int o = 0;
    APPEND("RAM ");
    strcat_num(b, o, (int)(sinfo.total_ram / 1024));
    o = ga_strlen(b);
    APPEND("K free ");
    strcat_num(b, o, (int)(sinfo.free_ram / 1024));
    o = ga_strlen(b);
    APPEND("K up ");
    strcat_num(b, o, (int)(uptime_secs / 60));
    o = ga_strlen(b);
    APPEND("m procs ");
    strcat_num(b, o, n_procs);
    o = ga_strlen(b);
    /* timer_waiters: procs parked in m4k_sleep (S_SYSINFO tail
     * field, kernel overwrites it).  Visible sanity check for
     * the O(1) fast-skip counter — should be small and pulse
     * when apps sleep/poll. */
    APPEND(" sleep ");
    strcat_num(b, o, (int)sinfo.timer_waiters);
    /* Inset + rounded Mavericks status pill */
    ua_fill_round_grad(app.buf, app.w, app.h, 4, SM_H - 24, SM_W - 8, 18,
                       UA_R_CARD,
                       dark ? 0x002B2E34u : 0x00F3F3F5u,
                       dark ? 0x00202228u : 0x00E0E2E6u, UA_SEP,
                       dark ? 20 : 180);
    sf_draw(app.buf, app.w, app.h, 8, SM_H - 22, SF_DESKTOP, UA_BLUE);
    ga_str(&app, 26, SM_H - 19, b, UA_LABEL);
}

/* ── click at window-local (lx,ly) ── */
static void sm_click(int lx, int ly)
{
    if (ga_in(lx, ly, SM_BTN_KILL_X, SM_BTN_KILL_Y, 60, 18)) {
        sm_kill_sel();
        return;
    }
    if (ga_in(lx, ly, SM_BTN_KILL_X + 66, SM_BTN_KILL_Y, 70, 18)) {
        sm_poll();
        return;
    }
    if (ga_in(lx, ly, SM_LIST_X, SM_LIST_Y, SM_LIST_W, SM_LIST_H)) {
        int row = (ly - SM_LIST_Y) / SM_ROW_H;
        int pi = proc_at(row);
        if (pi >= 0) {
            sel = pi;
            char b[16];
            ga_itoa((int)procs[pi].pid, b);
            ser_puts("[SYSMON] SEL ");
            ser_puts(b);
            ser_puts("\n");
        }
    }
}

void _start(void)
{
    ser_puts("[SYSMON] starting\n");
    app.buf = ga_surface_pixels(SM_W, SM_H);
    if (ga_init(&app) != 0) {
        ser_puts("[SYSMON] copland not ready\n");
        m4k_exit(1);
    }
    ser_puts("[SYSMON] surface ready\n");

    procs = malloc(SM_PROCS_MAX * sizeof(struct procinfo));
    if (!procs) {
        ser_puts("[SYSMON] heap alloc failed\n");
        m4k_exit(1);
    }

    sm_poll();
    sm_render();
    ga_flip(&app);

    for (;;) {
        if (ga_dead(&app))
            break;
        int ch;
        int dirty = 0;
        int pending_click = 0, clx = 0, cly = 0;
        while ((ch = ga_getkey(&app)) >= 0) {
            if (pending_click == 1) {
                clx = ch;
                pending_click = 2;
            } else if (pending_click == 2) {
                cly = ch;
                sm_click(clx, cly);
                dirty = 1;
                pending_click = 0;
            } else if (ch == 0xF1 || ch == 0xF2) {
                pending_click = 1;
            } else if (ch == 'q' || ch == 27) {
                ser_puts("[SYSMON] exit\n");
                m4k_exit(0);
            } else if (ch == 'k') {
                sm_kill_sel();
                dirty = 1;
            } else if (ch == 'r') {
                sm_poll();
                dirty = 1;
            } else if (ch == 8) {
                if (filter_len)
                    filter_len--;
                dirty = 1;
            } else if (ch >= 32 && ch < 127 && filter_len < 15) {
                filter[filter_len++] = (char)ch;
                dirty = 1;
            }
        }
        uint32_t now = musr_sc_uptime();
        if (now - last_poll >= 1000) {
            last_poll = now;
            sm_poll();
            dirty = 1;
        }
        if (dirty) {
            sm_render();
            ga_flip(&app);
        }
        m4k_sleep(100);
    }
    m4k_exit(0);
}
