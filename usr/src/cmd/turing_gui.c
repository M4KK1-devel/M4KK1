/*
 * ==== TURING — M4KK1 Web Browser ====
 * M4KK1 4P1 - usr/src/cmd/turing_gui.c
 * Description: Tier III Web Browser with 4 release channels
 *              (Turing, Turing Ahead, Turing Nightly, Turing LTS),
 *              turing:// built-in pages, file:// local HTML/text viewer,
 *              real HTTP/1.0 GET over M4KK1 DNS+TCP syscalls, and a
 *              lightweight HTML renderer with clickable links & scrolling.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"
#include "../lib/libcopland.h"

int out_fd = 1;
char cwd[256] = "/";

#define TR_W          600
#define TR_H          420
#define TR_MB_ADDR    0x04056000u
#define TR_MB_MAGIC   0x54555231u   /* "TUR1" */

static struct ga_app app = {
    .w = TR_W, .h = TR_H,
    .mb_addr = TR_MB_ADDR, .mb_magic = TR_MB_MAGIC,
    .title = "Turing Browser",
};

/* ── Release Channels ── */
#define CH_STABLE   0
#define CH_AHEAD    1
#define CH_NIGHTLY  2
#define CH_LTS      3

static int channel = CH_STABLE;
static const char *chan_names[4] = {
    "Turing", "Turing Ahead", "Turing Nightly", "Turing LTS"
};
static const uint32_t chan_cols[4] = {
    0x000A84FFu, 0x0034C759u, 0x00AF52DEu, 0x00FF9500u
};

/* ── Navigation & History ── */
#define URL_MAX   160
#define HIST_MAX  16
static char url_buf[URL_MAX];
static char cur_url[URL_MAX];
static char page_title[64];
static char status_line[96];
static char hist_stack[HIST_MAX][URL_MAX];
static int hist_top = 0;
static int url_focus = 0;

/* Week 2 Turing layout state (10.jpg): right Pinned + Tabs sidebar, home search, Random Website */
#define TR_MAX_TABS  6
#define TR_MAX_PINS  4
#define TR_PIN_DB    "/export/cfg/turing/pinned.db"
struct tr_tab {
    int in_use;
    char title[24];
    char url[URL_MAX];
    int scroll_y;
};
struct tr_pin {
    char label[12];
    char url[URL_MAX];
    uint32_t col;
};
static struct tr_tab tabs[TR_MAX_TABS];
static struct tr_pin pins[TR_MAX_PINS];
static int cur_tab = 0;
static int side_open = 1;
static int chan_menu_open = 0;
static int home_search_focus = 0;
static char home_search_buf[96];
static int rand_idx = 0;
static char fwd_stack[HIST_MAX][URL_MAX];
static int fwd_top = 0;

static const char *const rand_sites[5] = {
    "turing://github",
    "turing://channels",
    "turing://about",
    "file:///etc/motd",
    "http://10.0.2.2:80/"
};

#define LINE_KIND_QUOTE 8
#define LINE_KIND_CARD  9

/* ── Raw HTML & Layout Buffers (.bss) ── */
#define HTML_CAP  16384
static char html_buf[HTML_CAP];
static int html_len = 0;

#define LINE_KIND_P     0
#define LINE_KIND_H1    1
#define LINE_KIND_H2    2
#define LINE_KIND_H3    3
#define LINE_KIND_LI    4
#define LINE_KIND_PRE   5
#define LINE_KIND_HR    6
#define LINE_KIND_LINK  7

#define MAX_LINES 240
#define LINE_CHARS 92

struct tr_line {
    uint8_t kind;
    int16_t y;
    int16_t h;
    int16_t link_idx;
    char text[LINE_CHARS];
};

#define MAX_LINKS 64
struct tr_link {
    int16_t x, y, w, h;
    char href[128];
};

static struct tr_line layout_lines[MAX_LINES];
static int num_lines = 0;
static struct tr_link layout_links[MAX_LINKS];
static int num_links = 0;
static int content_h = 0;
static int scroll_y = 0;

/* ── String helpers ── */
static int tr_tolower(int c)
{
    if (c >= 'A' && c <= 'Z')
        return c - 'A' + 'a';
    return c;
}

static int tr_ieq_n(const char *a, const char *b, int n)
{
    for (int i = 0; i < n; i++) {
        if (tr_tolower((unsigned char)a[i]) != tr_tolower((unsigned char)b[i]))
            return 0;
        if (!a[i])
            return 1;
    }
    return 1;
}

static void tr_set_status(const char *s)
{
    musr_strncpy(status_line, s, sizeof(status_line) - 1);
    status_line[sizeof(status_line) - 1] = '\0';
}

/* ── Built-in HTML pages ── */
static void load_builtin_home(void)
{
    const char *doc =
        "<title>Turing Start Page</title>"
        "<h1>Turing Web Browser</h1>"
        "<p>Official M4KK1 4P1 Tier III Web Browser. Select your release "
        "channel above: Turing (Stable), Turing Ahead, Turing Nightly, or "
        "Turing LTS (2-month verify + 10-month support).</p>"
        "<hr>"
        "<h2>Quick Links</h2>"
        "<li><a href=\"turing://channels\">Release Channels &amp; LTS Policy</a></li>"
        "<li><a href=\"turing://about\">About Turing &amp; HTTP/1.0 Engine</a></li>"
        "<li><a href=\"file:///etc/motd\">Local: /etc/motd</a></li>"
        "<li><a href=\"file:///etc/pkgmgr.db\">Local: /etc/pkgmgr.db</a></li>"
        "<li><a href=\"file:///export/docs/doc.txt\">Local: Office Document</a></li>"
        "<li><a href=\"http://10.0.2.2:80/\">Network: http://10.0.2.2:80/ (QEMU Host)</a></li>"
        "<hr>"
        "<h3>Tips</h3>"
        "<pre>Click URL bar to type http://, file://, or turing:// URLs.\n"
        "Press Enter or click Go to fetch. Use Up/Dn or j/k to scroll.</pre>";
    html_len = ga_strlen(doc);
    if (html_len >= HTML_CAP) html_len = HTML_CAP - 1;
    memcpy(html_buf, doc, html_len);
    html_buf[html_len] = '\0';
    tr_set_status("Loaded built-in turing://home");
}

static void load_builtin_channels(void)
{
    const char *doc =
        "<title>Turing Release Channels</title>"
        "<h1>Turing Release Channels</h1>"
        "<p>Per the M4KK1 2026-12 specification, Turing ships in 4 tracks:</p>"
        "<li>Turing (Stable): verified release for daily browsing.</li>"
        "<li>Turing Ahead: early features merged from ahead branch.</li>"
        "<li>Turing Nightly: daily builds from bleeding-edge engine work.</li>"
        "<li>Turing LTS: 2-month stabilization + 10-month security maintenance.</li>"
        "<hr>"
        "<p><a href=\"turing://home\">Back to Turing Start Page</a></p>";
    html_len = ga_strlen(doc);
    memcpy(html_buf, doc, html_len);
    html_buf[html_len] = '\0';
    tr_set_status("Loaded turing://channels");
}

static void load_builtin_about(void)
{
    const char *doc =
        "<title>About Turing Browser</title>"
        "<h1>About Turing</h1>"
        "<p>Turing is a freestanding M4KK1 Copland application written in C "
        "and compiled with PCC.</p>"
        "<h2>Supported Protocols</h2>"
        "<li>turing:// built-in internal pages</li>"
        "<li>file:// local VFS HTML and plain-text viewer</li>"
        "<li>http:// real HTTP/1.0 GET via S_DNSRESOLVE &amp; S_TCP*</li>"
        "<h2>HTML Renderer</h2>"
        "<p>Supports title, h1-h3, p, br, li, pre, hr, clickable links, "
        "and vertical scrolling.</p>"
        "<p><a href=\"turing://home\">Return Home</a></p>";
    html_len = ga_strlen(doc);
    memcpy(html_buf, doc, html_len);
    html_buf[html_len] = '\0';
    tr_set_status("Loaded turing://about");
}

/* ── IPv4 parser & real HTTP/1.0 client ── */
static uint32_t parse_ipv4(const char *s)
{
    uint32_t ip = 0;
    int parts = 0;
    while (parts < 4) {
        int v = 0, digits = 0;
        while (*s >= '0' && *s <= '9') {
            v = v * 10 + (*s - '0');
            s++;
            digits++;
        }
        if (v > 255 || digits == 0 || digits > 3)
            return 0;
        ip = (ip << 8) | (uint32_t)v;
        parts++;
        if (parts < 4) {
            if (*s != '.') return 0;
            s++;
        }
    }
    return (*s == '\0') ? ip : 0;
}

static void set_error_html(const char *title, const char *msg, const char *detail)
{
    int o = 0;
    const char *p;
    p = "<title>"; while (*p && o < HTML_CAP - 1) html_buf[o++] = *p++;
    p = title; while (*p && o < HTML_CAP - 1) html_buf[o++] = *p++;
    p = "</title><h1>"; while (*p && o < HTML_CAP - 1) html_buf[o++] = *p++;
    p = title; while (*p && o < HTML_CAP - 1) html_buf[o++] = *p++;
    p = "</h1><p>"; while (*p && o < HTML_CAP - 1) html_buf[o++] = *p++;
    p = msg; while (*p && o < HTML_CAP - 1) html_buf[o++] = *p++;
    p = "</p><pre>"; while (*p && o < HTML_CAP - 1) html_buf[o++] = *p++;
    p = detail; while (*p && o < HTML_CAP - 1) html_buf[o++] = *p++;
    p = "</pre><p><a href=\"turing://home\">Back to Turing Home</a></p>";
    while (*p && o < HTML_CAP - 1) html_buf[o++] = *p++;
    html_buf[o] = '\0';
    html_len = o;
}

static void fetch_http(const char *url)
{
    const char *p = url + 7; /* skip "http://" */
    char host[128];
    int hn = 0;
    while (*p && *p != ':' && *p != '/' && hn < 127)
        host[hn++] = *p++;
    host[hn] = '\0';

    uint16_t port = 80;
    if (*p == ':') {
        p++;
        int pv = 0;
        while (*p >= '0' && *p <= '9') {
            pv = pv * 10 + (*p - '0');
            p++;
        }
        if (pv > 0 && pv < 65536)
            port = (uint16_t)pv;
    }
    const char *path = (*p == '/') ? p : "/";

    if (!host[0]) {
        set_error_html("Invalid URL", "Missing host name.", url);
        tr_set_status("Error: empty host");
        return;
    }

    uint32_t ip = parse_ipv4(host);
    if (!ip) {
        tr_set_status("Resolving DNS...");
        ip = musr_sc_dns_resolve(host, 2000);
        if (!ip) {
            set_error_html("DNS Lookup Failed",
                           "Could not resolve hostname via S_DNSRESOLVE.",
                           host);
            tr_set_status("DNS lookup failed");
            return;
        }
    }

    uint32_t cid = musr_sc2(S_TCPCONN, ip, port);
    if (cid == 0xFFFFFFFFu) {
        set_error_html("Connection Failed",
                       "TCP connect (S_TCPCONN) failed or refused.",
                       url);
        tr_set_status("TCP connect failed");
        return;
    }

    static char req[512];
    int rn = 0;
    const char *s;
    s = "GET "; while (*s && rn < 480) req[rn++] = *s++;
    s = path; while (*s && rn < 480) req[rn++] = *s++;
    s = " HTTP/1.0\r\nHost: "; while (*s && rn < 480) req[rn++] = *s++;
    s = host; while (*s && rn < 480) req[rn++] = *s++;
    s = "\r\nUser-Agent: "; while (*s && rn < 480) req[rn++] = *s++;
    s = chan_names[channel]; while (*s && rn < 480) req[rn++] = *s++;
    s = "/1.0 (M4KK1)\r\nConnection: close\r\n\r\n";
    while (*s && rn < 510) req[rn++] = *s++;

    if (musr_sc3(S_TCPSEND, cid, (uint32_t)req, (uint32_t)rn) == 0xFFFFFFFFu) {
        musr_sc1(S_TCPCLOSE, cid);
        set_error_html("Send Failed", "S_TCPSEND returned error.", url);
        tr_set_status("HTTP send failed");
        return;
    }

    static char raw[HTML_CAP];
    int total = 0;
    int idle = 0;
    while (total < HTML_CAP - 1) {
        uint32_t n = musr_sc3(S_TCPRECV, cid,
                              (uint32_t)(raw + total),
                              (uint32_t)(HTML_CAP - 1 - total));
        if (n == 0xFFFFFFFFu)
            break;
        if (n == 0) {
            m4k_sleep(15);
            if (++idle > 100)
                break;
            continue;
        }
        idle = 0;
        total += (int)n;
    }
    musr_sc1(S_TCPCLOSE, cid);
    raw[total] = '\0';

    if (total <= 0) {
        set_error_html("Empty Response",
                       "Connected, but no HTTP data received.", url);
        tr_set_status("Empty HTTP response");
        return;
    }

    /* Strip HTTP headers */
    int body_off = 0;
    for (int i = 0; i + 3 < total; i++) {
        if (raw[i] == '\r' && raw[i + 1] == '\n' &&
            raw[i + 2] == '\r' && raw[i + 3] == '\n') {
            body_off = i + 4;
            break;
        }
        if (raw[i] == '\n' && raw[i + 1] == '\n') {
            body_off = i + 2;
            break;
        }
    }
    int blen = total - body_off;
    if (blen >= HTML_CAP) blen = HTML_CAP - 1;
    memcpy(html_buf, raw + body_off, blen);
    html_buf[blen] = '\0';
    html_len = blen;
    tr_set_status("HTTP/1.0 200 OK");
}

static void fetch_file(const char *url)
{
    const char *path = url + 7; /* skip "file://" */
    if (!path[0]) path = "/etc/motd";
    int fd = musr_sc_open(path, O_RDONLY);
    if (fd < 0) {
        set_error_html("File Not Found",
                       "Could not open local VFS path.", path);
        tr_set_status("file:// open failed");
        return;
    }
    static char tmp[HTML_CAP - 64];
    int n = musr_sc_read(fd, tmp, (int)sizeof(tmp) - 1);
    musr_sc_close(fd);
    if (n < 0) n = 0;
    tmp[n] = '\0';

    /* Detect HTML vs plain text */
    int is_html = 0;
    for (int i = 0; i + 3 < n; i++) {
        if (tmp[i] == '<' &&
            (tr_ieq_n(tmp + i, "<htm", 4) || tr_ieq_n(tmp + i, "<h1", 3) ||
             tr_ieq_n(tmp + i, "<p>", 3) || tr_ieq_n(tmp + i, "<bod", 4))) {
            is_html = 1;
            break;
        }
    }
    if (is_html) {
        memcpy(html_buf, tmp, n + 1);
        html_len = n;
    } else {
        int o = 0;
        const char *p = "<title>";
        while (*p) html_buf[o++] = *p++;
        p = path;
        while (*p && o < 120) html_buf[o++] = *p++;
        p = "</title><h3>";
        while (*p) html_buf[o++] = *p++;
        p = path;
        while (*p && o < 260) html_buf[o++] = *p++;
        p = "</h3><pre>";
        while (*p) html_buf[o++] = *p++;
        for (int i = 0; i < n && o < HTML_CAP - 16; i++)
            html_buf[o++] = tmp[i];
        p = "</pre>";
        while (*p && o < HTML_CAP - 1) html_buf[o++] = *p++;
        html_buf[o] = '\0';
        html_len = o;
    }
    tr_set_status("Loaded local file");
}

/* ── Lightweight HTML Parser & Layout Engine ── */
static void layout_push_line(uint8_t kind, const char *txt, int link_idx,
                             int *cur_y)
{
    if (num_lines >= MAX_LINES)
        return;
    struct tr_line *ln = &layout_lines[num_lines++];
    ln->kind = kind;
    ln->y = (int16_t)(*cur_y);
    ln->link_idx = (int16_t)link_idx;
    musr_strncpy(ln->text, txt, LINE_CHARS - 1);
    ln->text[LINE_CHARS - 1] = '\0';

    int h = 13;
    if (kind == LINE_KIND_H1) h = 22;
    else if (kind == LINE_KIND_H2) h = 16;
    else if (kind == LINE_KIND_H3) h = 14;
    else if (kind == LINE_KIND_HR) h = 10;
    else if (kind == LINE_KIND_PRE) h = 12;
    else if (kind == LINE_KIND_QUOTE) h = 15;
    else if (kind == LINE_KIND_CARD) h = 16;
    ln->h = (int16_t)h;

    if (link_idx >= 0 && link_idx < num_links) {
        layout_links[link_idx].x = (kind == LINE_KIND_LI) ? 26 : 14;
        layout_links[link_idx].y = ln->y;
        layout_links[link_idx].w = (int16_t)(ga_strlen(ln->text) * 6 + 6);
        layout_links[link_idx].h = ln->h;
    }
    *cur_y += h;
}

static char decode_entity(const char *s, int *adv)
{
    if (musr_strncmp(s, "&amp;", 5) == 0) { *adv = 5; return '&'; }
    if (musr_strncmp(s, "&lt;", 4) == 0) { *adv = 4; return '<'; }
    if (musr_strncmp(s, "&gt;", 4) == 0) { *adv = 4; return '>'; }
    if (musr_strncmp(s, "&quot;", 6) == 0) { *adv = 6; return '"'; }
    if (musr_strncmp(s, "&nbsp;", 6) == 0) { *adv = 6; return ' '; }
    *adv = 1;
    return *s;
}

static void layout_document(void)
{
    num_lines = 0;
    num_links = 0;
    page_title[0] = '\0';

    int cur_y = 8;
    int max_cols = (app.w - 44) / 6;
    if (max_cols > LINE_CHARS - 2) max_cols = LINE_CHARS - 2;
    if (max_cols < 20) max_cols = 20;

    char line[LINE_CHARS];
    int llen = 0;
    uint8_t cur_kind = LINE_KIND_P;
    int in_pre = 0;
    int in_title = 0;
    int in_skip = 0;
    int cur_link = -1;
    int title_len = 0;

    int i = 0;
    while (i < html_len) {
        if (html_buf[i] == '<') {
            int j = i + 1;
            while (j < html_len && html_buf[j] != '>') j++;
            int tlen = j - (i + 1);
            const char *tag = html_buf + i + 1;

            if (tlen >= 5 && tr_ieq_n(tag, "title", 5)) {
                in_title = 1; title_len = 0;
            } else if (tlen >= 6 && tr_ieq_n(tag, "/title", 6)) {
                in_title = 0; page_title[title_len] = '\0';
            } else if ((tlen >= 6 && tr_ieq_n(tag, "script", 6)) ||
                       (tlen >= 5 && tr_ieq_n(tag, "style", 5))) {
                in_skip = 1;
            } else if ((tlen >= 7 && tr_ieq_n(tag, "/script", 7)) ||
                       (tlen >= 6 && tr_ieq_n(tag, "/style", 6))) {
                in_skip = 0;
            } else if (!in_skip) {
                /* Flush current line on block boundaries */
                int is_block = 0;
                uint8_t next_kind = cur_kind;
                if (tlen >= 2 && tr_ieq_n(tag, "h1", 2)) { is_block = 1; next_kind = LINE_KIND_H1; }
                else if (tlen >= 2 && tr_ieq_n(tag, "h2", 2)) { is_block = 1; next_kind = LINE_KIND_H2; }
                else if (tlen >= 2 && tr_ieq_n(tag, "h3", 2)) { is_block = 1; next_kind = LINE_KIND_H3; }
                else if (tlen >= 1 && tr_ieq_n(tag, "p", 1) && (tlen == 1 || tag[1] == ' ')) { is_block = 1; next_kind = LINE_KIND_P; }
                else if (tlen >= 2 && tr_ieq_n(tag, "li", 2)) { is_block = 1; next_kind = LINE_KIND_LI; }
                else if (tlen >= 10 && tr_ieq_n(tag, "blockquote", 10)) { is_block = 1; next_kind = LINE_KIND_QUOTE; }
                else if (tlen >= 11 && tr_ieq_n(tag, "/blockquote", 11)) { is_block = 1; next_kind = LINE_KIND_P; }
                else if (tlen >= 3 && tr_ieq_n(tag, "div", 3)) { is_block = 1; next_kind = LINE_KIND_CARD; }
                else if (tlen >= 4 && tr_ieq_n(tag, "/div", 4)) { is_block = 1; next_kind = LINE_KIND_P; }
                else if (tlen >= 2 && tr_ieq_n(tag, "br", 2)) { is_block = 1; }
                else if (tlen >= 2 && tr_ieq_n(tag, "hr", 2)) {
                    if (llen > 0) { line[llen] = '\0'; layout_push_line(cur_kind, line, cur_link, &cur_y); llen = 0; }
                    layout_push_line(LINE_KIND_HR, "", -1, &cur_y);
                } else if (tlen >= 3 && tr_ieq_n(tag, "pre", 3)) {
                    is_block = 1; in_pre = 1; next_kind = LINE_KIND_PRE;
                } else if (tlen >= 4 && tr_ieq_n(tag, "/pre", 4)) {
                    is_block = 1; in_pre = 0; next_kind = LINE_KIND_P;
                } else if (tlen >= 3 && (tr_ieq_n(tag, "/h1", 3) || tr_ieq_n(tag, "/h2", 3) ||
                                         tr_ieq_n(tag, "/h3", 3) || tr_ieq_n(tag, "/li", 3) ||
                                         tr_ieq_n(tag, "/p", 2))) {
                    is_block = 1; next_kind = LINE_KIND_P;
                } else if (tlen >= 2 && (tag[0] == 'a' || tag[0] == 'A') && tag[1] == ' ') {
                    /* Extract href="..." */
                    if (llen > 0) {
                        line[llen] = '\0';
                        layout_push_line(cur_kind, line, cur_link, &cur_y);
                        llen = 0;
                    }
                    const char *hp = tag + 2;
                    const char *end = tag + tlen;
                    while (hp + 5 < end) {
                        if (tr_ieq_n(hp, "href=", 5)) {
                            hp += 5;
                            char q = 0;
                            if (*hp == '"' || *hp == '\'') q = *hp++;
                            if (num_links < MAX_LINKS) {
                                int li = num_links++;
                                int k = 0;
                                while (hp < end && k < 127 &&
                                       (q ? (*hp != q) : (*hp != ' ' && *hp != '>')))
                                    layout_links[li].href[k++] = *hp++;
                                layout_links[li].href[k] = '\0';
                                cur_link = li;
                            }
                            break;
                        }
                        hp++;
                    }
                } else if (tlen >= 2 && tr_ieq_n(tag, "/a", 2)) {
                    if (llen > 0) {
                        line[llen] = '\0';
                        layout_push_line(cur_kind == LINE_KIND_LI ? LINE_KIND_LI : LINE_KIND_LINK,
                                         line, cur_link, &cur_y);
                        llen = 0;
                    }
                    cur_link = -1;
                }

                if (is_block) {
                    if (llen > 0) {
                        line[llen] = '\0';
                        layout_push_line(cur_link >= 0 && cur_kind == LINE_KIND_P ? LINE_KIND_LINK : cur_kind,
                                         line, cur_link, &cur_y);
                        llen = 0;
                    }
                    if (next_kind == LINE_KIND_H1 || next_kind == LINE_KIND_H2)
                        cur_y += 4;
                    cur_kind = next_kind;
                }
            }
            i = (j < html_len) ? j + 1 : html_len;
            continue;
        }

        if (in_skip) {
            i++;
            continue;
        }

        int adv = 1;
        char c = (html_buf[i] == '&') ? decode_entity(html_buf + i, &adv) : html_buf[i];
        i += adv;

        if (in_title) {
            if (c >= 32 && c < 127 && title_len < 62)
                page_title[title_len++] = c;
            continue;
        }

        if (in_pre) {
            if (c == '\r') continue;
            if (c == '\n') {
                line[llen] = '\0';
                layout_push_line(LINE_KIND_PRE, line, -1, &cur_y);
                llen = 0;
            } else if (c >= 32 && c < 127 && llen < max_cols) {
                line[llen++] = c;
            }
            continue;
        }

        if (c == '\n' || c == '\r' || c == '\t')
            c = ' ';
        if (c == ' ' && (llen == 0 || line[llen - 1] == ' '))
            continue;
        if (c < 32 || c >= 127)
            continue;

        int lim = (cur_kind == LINE_KIND_H1) ? (max_cols / 2) : max_cols;
        if (lim < 12) lim = 12;
        if (llen >= lim) {
            int brk = llen;
            while (brk > lim / 2 && line[brk - 1] != ' ')
                brk--;
            if (brk > lim / 2) {
                line[brk - 1] = '\0';
                layout_push_line(cur_link >= 0 ? LINE_KIND_LINK : cur_kind,
                                 line, cur_link, &cur_y);
                int rem = llen - brk;
                for (int k = 0; k < rem; k++)
                    line[k] = line[brk + k];
                llen = rem;
            } else {
                line[llen] = '\0';
                layout_push_line(cur_link >= 0 ? LINE_KIND_LINK : cur_kind,
                                 line, cur_link, &cur_y);
                llen = 0;
            }
        }
        line[llen++] = c;
    }

    if (llen > 0) {
        line[llen] = '\0';
        layout_push_line(cur_link >= 0 ? LINE_KIND_LINK : cur_kind,
                         line, cur_link, &cur_y);
    }
    if (!page_title[0])
        musr_strncpy(page_title, chan_names[channel], sizeof(page_title) - 1);
    content_h = cur_y + 16;
    scroll_y = 0;
}

/* ── Persistent Pinned Bookmarks (/export/cfg/turing/pinned.db) ── */
static void tr_pins_init_defaults(void)
{
    static const char *const dl[4] = { "Home", "Chan", "About", "MOTD" };
    static const char *const du[4] = {
        "turing://home", "turing://channels", "turing://about", "file:///etc/motd"
    };
    static const uint32_t dc[4] = {
        0x000A84FFu, 0x0034C759u, 0x00AF52DEu, 0x00FF9500u
    };
    for (int i = 0; i < TR_MAX_PINS; i++) {
        musr_strncpy(pins[i].label, dl[i], sizeof(pins[i].label) - 1);
        pins[i].label[sizeof(pins[i].label) - 1] = '\0';
        musr_strncpy(pins[i].url, du[i], sizeof(pins[i].url) - 1);
        pins[i].url[sizeof(pins[i].url) - 1] = '\0';
        pins[i].col = dc[i];
    }
}

static void tr_pins_load(void)
{
    tr_pins_init_defaults();
    int fd = musr_sc_open(TR_PIN_DB, O_RDONLY);
    if (fd < 0) return;
    static char pbuf[1024];
    int n = musr_sc_read(fd, pbuf, (int)sizeof(pbuf) - 1);
    musr_sc_close(fd);
    if (n <= 0) return;
    pbuf[n] = '\0';
    int i = 0, idx = 0;
    while (i < n && idx < TR_MAX_PINS) {
        int ls = i;
        while (i < n && pbuf[i] != '\n') i++;
        int le = i;
        if (i < n) i++;
        int bar = -1;
        for (int k = ls; k < le; k++)
            if (pbuf[k] == '|') { bar = k; break; }
        if (bar > ls && bar + 1 < le) {
            int ll = bar - ls;
            if (ll > (int)sizeof(pins[idx].label) - 1) ll = (int)sizeof(pins[idx].label) - 1;
            for (int k = 0; k < ll; k++) pins[idx].label[k] = pbuf[ls + k];
            pins[idx].label[ll] = '\0';
            int ul = le - (bar + 1);
            if (ul > (int)sizeof(pins[idx].url) - 1) ul = (int)sizeof(pins[idx].url) - 1;
            for (int k = 0; k < ul; k++) pins[idx].url[k] = pbuf[bar + 1 + k];
            pins[idx].url[ul] = '\0';
            idx++;
        }
    }
}

static void tr_pins_save(void)
{
    musr_sc_mkdir("/export");
    musr_sc_mkdir("/export/cfg");
    musr_sc_mkdir("/export/cfg/turing");
    musr_sc_unlink(TR_PIN_DB);
    int fd = musr_sc_open(TR_PIN_DB, O_CREAT | O_WRONLY);
    if (fd < 0) return;
    for (int i = 0; i < TR_MAX_PINS; i++) {
        musr_sc_write(fd, pins[i].label, ga_strlen(pins[i].label));
        musr_sc_write(fd, "|", 1);
        musr_sc_write(fd, pins[i].url, ga_strlen(pins[i].url));
        musr_sc_write(fd, "\n", 1);
    }
    musr_sc_close(fd);
}

static void tr_pin_current_page(void)
{
    /* Rotate slot 3 (or reuse matching URL) with the current page */
    int slot = TR_MAX_PINS - 1;
    for (int i = 0; i < TR_MAX_PINS; i++)
        if (musr_strcmp(pins[i].url, cur_url) == 0) { slot = i; break; }
    const char *lbl = page_title[0] ? page_title : cur_url;
    if (musr_strcmp(cur_url, "turing://github") == 0) lbl = "GitHub";
    else if (musr_strcmp(cur_url, "turing://home") == 0) lbl = "Home";
    musr_strncpy(pins[slot].label, lbl, 6);
    pins[slot].label[6] = '\0';
    musr_strncpy(pins[slot].url, cur_url, URL_MAX - 1);
    pins[slot].url[URL_MAX - 1] = '\0';
    tr_pins_save();
    tr_set_status("Pinned current page to /export/cfg/turing/pinned.db");
}

static int tr_substr_ci(const char *hay, const char *ndl)
{
    if (!ndl || !ndl[0]) return 1;
    int lh = ga_strlen(hay), ln = ga_strlen(ndl);
    if (ln > lh) return 0;
    for (int i = 0; i <= lh - ln; i++) {
        int ok = 1;
        for (int j = 0; j < ln; j++) {
            char a = hay[i + j], b = ndl[j];
            if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            if (a != b) { ok = 0; break; }
        }
        if (ok) return 1;
    }
    return 0;
}

static void tr_html_cat(int *o, const char *s)
{
    while (s && *s && *o < HTML_CAP - 1)
        html_buf[(*o)++] = *s++;
}

static void run_local_search(const char *q)
{
    int o = 0;
    tr_html_cat(&o, "<title>Search: ");
    tr_html_cat(&o, q);
    tr_html_cat(&o, "</title><h1>Local Search</h1><blockquote>Query: ");
    tr_html_cat(&o, q);
    tr_html_cat(&o, "</blockquote><h2>Bookmarks &amp; Built-in Pages</h2><ul>");
    int hits = 0;
    for (int i = 0; i < TR_MAX_PINS; i++) {
        if (tr_substr_ci(pins[i].label, q) || tr_substr_ci(pins[i].url, q)) {
            tr_html_cat(&o, "<li><a href=\"");
            tr_html_cat(&o, pins[i].url);
            tr_html_cat(&o, "\">");
            tr_html_cat(&o, pins[i].label);
            tr_html_cat(&o, " - ");
            tr_html_cat(&o, pins[i].url);
            tr_html_cat(&o, "</a></li>");
            hits++;
        }
    }
    static const char *const scan_dirs[3] = { "/etc", "/export", "/export/docs" };
    tr_html_cat(&o, "</ul><h2>Local VFS Documents</h2><ul>");
    for (int d = 0; d < 3; d++) {
        int fd = musr_sc_open(scan_dirs[d], O_RDONLY);
        if (fd < 0) continue;
        static struct dirent dbuf[32];
        int n = musr_sc_getdents(fd, dbuf, 32);
        musr_sc_close(fd);
        if (n <= 0) continue;
        if (n > 32) n = 32;
        for (int i = 0; i < n; i++) {
            if (dbuf[i].type == 2 || dbuf[i].name[0] == '.') continue;
            if (tr_substr_ci(dbuf[i].name, q)) {
                tr_html_cat(&o, "<li><a href=\"file://");
                tr_html_cat(&o, scan_dirs[d]);
                tr_html_cat(&o, "/");
                tr_html_cat(&o, dbuf[i].name);
                tr_html_cat(&o, "\">");
                tr_html_cat(&o, scan_dirs[d]);
                tr_html_cat(&o, "/");
                tr_html_cat(&o, dbuf[i].name);
                tr_html_cat(&o, "</a></li>");
                hits++;
            }
        }
    }
    if (hits == 0)
        tr_html_cat(&o, "<li>No local docs or bookmarks matched.</li>");
    tr_html_cat(&o, "</ul><p><a href=\"turing://home\">Back to Turing Home</a></p>");
    html_buf[o] = '\0';
    html_len = o;
    musr_strncpy(cur_url, "turing://search", URL_MAX - 1);
    musr_strncpy(url_buf, "turing://search", URL_MAX - 1);
    scroll_y = 0;
    layout_document();
    tr_set_status("Local docs & bookmarks search complete");
}

static void load_builtin_github(void)
{
    static const char gh_html[] =
        "<html><head><title>Github.com - M4KK1</title></head><body>"
        "<h1>YakuMakki / M4KK1</h1>"
        "<p>4P1 Unix-like Operating System - ahead branch (Week 2).</p>"
        "<hr>"
        "<h2>Repository Highlights</h2>"
        "<ul>"
        "<li>sys/src/ - Monolithic i386 &amp; amd64 kernel + YAFS + Passby</li>"
        "<li>usr/src/sprach/ - Copland window manager &amp; Desktop shell</li>"
        "<li>usr/src/cmd/ - Files, Player, Terminal, Turing, Calendar, Vioxide</li>"
        "</ul>"
        "<h2>Quick Navigation</h2>"
        "<ul>"
        "<li><a href=\"turing://home\">Back to Turing Home</a></li>"
        "<li><a href=\"turing://channels\">Release Channels</a></li>"
        "<li><a href=\"file:///etc/motd\">View Local /etc/motd</a></li>"
        "</ul></body></html>";
    musr_strncpy(html_buf, gh_html, sizeof(html_buf) - 1);
    html_buf[sizeof(html_buf) - 1] = '\0';
    html_len = ga_strlen(html_buf);
    tr_set_status("Loaded Github.com preview (offline)");
}

static void tr_sync_tab_meta(void)
{
    if (cur_tab < 0 || cur_tab >= TR_MAX_TABS) return;
    tabs[cur_tab].in_use = 1;
    musr_strncpy(tabs[cur_tab].url, cur_url, URL_MAX - 1);
    tabs[cur_tab].url[URL_MAX - 1] = '\0';
    const char *lbl = page_title[0] ? page_title : cur_url;
    if (musr_strcmp(cur_url, "turing://github") == 0) lbl = "Github.com";
    else if (musr_strcmp(cur_url, "turing://home") == 0) lbl = "turing://home";
    musr_strncpy(tabs[cur_tab].title, lbl, sizeof(tabs[cur_tab].title) - 1);
    tabs[cur_tab].title[sizeof(tabs[cur_tab].title) - 1] = '\0';
}

static void navigate(const char *raw_url, int push_hist)
{
    if (!raw_url || !raw_url[0])
        return;

    /* Normalize bare URLs: /path -> file:///path, host -> http://host */
    char norm[URL_MAX];
    int has_scheme = 0;
    for (int i = 0; raw_url[i] && raw_url[i + 1] && raw_url[i + 2]; i++) {
        if (raw_url[i] == ':' && raw_url[i + 1] == '/' && raw_url[i + 2] == '/') {
            has_scheme = 1;
            break;
        }
    }
    if (!has_scheme) {
        if (raw_url[0] == '/') {
            musr_strncpy(norm, "file://", sizeof(norm) - 1);
            norm[sizeof(norm) - 1] = '\0';
            musr_strncat(norm, raw_url, sizeof(norm) - 8);
        } else {
            musr_strncpy(norm, "http://", sizeof(norm) - 1);
            norm[sizeof(norm) - 1] = '\0';
            musr_strncat(norm, raw_url, sizeof(norm) - 8);
        }
    } else {
        musr_strncpy(norm, raw_url, sizeof(norm) - 1);
        norm[sizeof(norm) - 1] = '\0';
    }
    const char *url = norm;

    if (push_hist && cur_url[0] && musr_strcmp(cur_url, url) != 0) {
        if (hist_top < HIST_MAX)
            musr_strncpy(hist_stack[hist_top++], cur_url, URL_MAX - 1);
        fwd_top = 0;
    }
    musr_strncpy(cur_url, url, URL_MAX - 1);
    cur_url[URL_MAX - 1] = '\0';
    musr_strncpy(url_buf, url, URL_MAX - 1);
    url_buf[URL_MAX - 1] = '\0';

    if (musr_strcmp(url, "turing://home") == 0) {
        load_builtin_home();
    } else if (musr_strcmp(url, "turing://channels") == 0) {
        load_builtin_channels();
    } else if (musr_strcmp(url, "turing://about") == 0) {
        load_builtin_about();
    } else if (musr_strcmp(url, "turing://github") == 0) {
        load_builtin_github();
    } else if (musr_strpref(url, "file://")) {
        fetch_file(url);
    } else if (musr_strpref(url, "http://")) {
        fetch_http(url);
    } else {
        set_error_html("Unsupported Scheme",
                       "Use turing://, file://, or http:// URLs.", url);
        tr_set_status("Unsupported URL scheme");
    }
    layout_document();
    tr_sync_tab_meta();
}

static void tr_open_new_tab(const char *url)
{
    for (int i = 0; i < TR_MAX_TABS; i++) {
        if (!tabs[i].in_use) {
            cur_tab = i;
            tabs[i].in_use = 1;
            navigate(url, 0);
            return;
        }
    }
    navigate(url, 1);
}

/* ── Minimal Monochrome Titlebar (zero macOS colored traffic lights) ── */
static void tr_chrome(const char *title)
{
    int st = ga_stride(&app);
    int dark = (int)ua_theme_id();
    int cy = GA_TITLE_H / 2;
    ua_aqua_titlebar(app.buf, st, app.h, 0, 0, app.w, GA_TITLE_H);
    for (int i = 0; i < 3; i++) {
        int cx = UA_TRAFFIC_X0 + i * UA_TRAFFIC_GAP;
        ua_disc(app.buf, st, app.h, cx, cy, UA_TRAFFIC_R,
                dark ? 0x002B2F38u : 0x00EFEFF3u,
                dark ? 0x008A92A0u : 0x00727A86u);
    }
    int n = ga_strlen(title);
    int tw = n * 6;
    if (!dark)
        ga_str_clip(&app, (app.w - tw) / 2, cy - 2, title, n, 0x00FFFFFFu);
    ga_str_clip(&app, (app.w - tw) / 2, cy - 3, title, n,
                dark ? UA_LABEL : 0x003E4044u);
}

/* ── Week 2 Geometric Turing Logo (10.jpg: square-corner open loop + dot) ── */
static void draw_turing_logo(int cx, int cy, uint32_t col)
{
    int st = ga_stride(&app);
    int r = 24;
    int t = 4;
    ga_rect(&app, cx - r, cy - r, r * 2, t, col);
    ga_rect(&app, cx - r, cy - r, t, r * 2, col);
    ga_rect(&app, cx + r - t, cy - r, t, r + 4, col);
    ga_rect(&app, cx - r, cy + r - t, r + 8, t, col);
    ga_rect(&app, cx + 4, cy + 4, r - 4, t, col);
    ga_rect(&app, cx + 4, cy + 4, t, r - 4, col);
    ua_disc(app.buf, st, app.h, cx - 2, cy - 2, 5, col, col);
}

/* ── Week 2 turing://home Visual Start Page (10.jpg) ── */
static void render_home_startpage(int vy, int main_w, int vh)
{
    int st = ga_stride(&app);
    int dark = (int)ua_theme_id();
    int cx = main_w / 2;
    int cy = vy + vh / 2 - 42;

    draw_turing_logo(cx, cy, chan_cols[channel]);
    ga_str_bold(&app, cx - 18, cy + 32, "Turing", UA_LABEL);

    int sb_w = main_w - 156;
    if (sb_w > 246) sb_w = 246;
    if (sb_w < 140) sb_w = 140;
    int rb_w = 104;
    int total_w = sb_w + 8 + rb_w;
    int sb_x = cx - total_w / 2;
    int sb_y = cy + 56;

    ua_fill_round(app.buf, st, app.h, sb_x, sb_y, sb_w, 26, 12,
                  dark ? 0x00242934u : 0x00FFFFFFu);
    ua_stroke_round(app.buf, st, app.h, sb_x, sb_y, sb_w, 26, 12,
                    home_search_focus ? chan_cols[channel] : UA_SEP_STRONG);
    if (home_search_buf[0]) {
        ga_str_clip(&app, sb_x + 12, sb_y + 9, home_search_buf,
                    (sb_w - 36) / 6, UA_LABEL);
    } else {
        ga_str_clip(&app, sb_x + 12, sb_y + 9, "Search the web or ...",
                    (sb_w - 36) / 6, UA_LABEL3);
    }
    if (home_search_focus) {
        int curx = sb_x + 12 + ga_strlen(home_search_buf) * 6;
        if (curx < sb_x + sb_w - 24)
            ga_rect(&app, curx, sb_y + 7, 2, 12, chan_cols[channel]);
    }
    ua_fill_round(app.buf, st, app.h, sb_x + sb_w - 22, sb_y + 4, 18, 18, 9,
                  chan_cols[channel]);
    ga_char(&app, sb_x + sb_w - 15, sb_y + 9, '>', UA_LABEL_ON_BLUE);

    /* Random Website button (10.jpg) */
    int rb_x = sb_x + sb_w + 8;
    ua_fill_round(app.buf, st, app.h, rb_x, sb_y, rb_w, 26, 12,
                  dark ? 0x002A303Cu : 0x00F0F3F8u);
    ua_stroke_round(app.buf, st, app.h, rb_x, sb_y, rb_w, 26, 12, UA_SEP_STRONG);
    ga_str(&app, rb_x + 10, sb_y + 9, "Random Website", UA_LABEL);

    ga_str(&app, cx - 64, sb_y + 40, "Channel:", UA_LABEL3);
    ga_str_bold(&app, cx - 12, sb_y + 40, chan_names[channel], chan_cols[channel]);
}

/* ── Rendering (Week 2 10.jpg: top bar + right Pinned/Tabs sidebar) ── */
static void render(void)
{
    int st = ga_stride(&app);
    int dark = (int)ua_theme_id();
    int side_w = side_open ? 132 : 24;
    int main_w = app.w - side_w;

    ga_rect(&app, 0, 0, app.w, app.h, UA_WINDOW_BG);
    tr_chrome(page_title[0] ? page_title : "Turing");

    int bar_h = 28;
    int r2 = GA_TITLE_H + 4;
    ga_rect(&app, 0, GA_TITLE_H, app.w, bar_h, UA_SIDEBAR);
    ga_button_state(&app, 8, r2, 22, 20, "<",
                    hist_top > 0 ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);
    ga_button_state(&app, 33, r2, 22, 20, ">",
                    fwd_top > 0 ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);
    ga_button(&app, 58, r2, 24, 20, "R", 0);
    ga_button(&app, 85, r2, 24, 20, "H", 0);

    int ux = 116;
    int uw = app.w - ux - 40;
    ua_fill_round(app.buf, st, app.h, ux, r2, uw, 20, 10, UA_WINDOW_BG);
    ua_stroke_round(app.buf, st, app.h, ux, r2, uw, 20, 10,
                    url_focus ? chan_cols[channel] : UA_SEP_STRONG);
    ga_str_clip(&app, ux + 8, r2 + 6, url_buf, (uw - 16) / 6, UA_LABEL);
    if (url_focus) {
        int cx = ux + 8 + ga_strlen(url_buf) * 6;
        if (cx < ux + uw - 8)
            ga_rect(&app, cx, r2 + 5, 2, 10, chan_cols[channel]);
    }

    ga_button_state(&app, app.w - 32, r2, 24, 20, "=",
                    chan_menu_open ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
    ga_rect(&app, 0, GA_TITLE_H + bar_h, app.w, 1, UA_SEP);

    int vy = GA_TITLE_H + bar_h + 1;
    if (chan_menu_open) {
        ga_rect(&app, 0, vy, main_w, 24, UA_SIDEBAR);
        int px = 10;
        for (int i = 0; i < 4; i++) {
            int pw = ga_strlen(chan_names[i]) * 6 + 14;
            int sel = (channel == i);
            ua_fill_round(app.buf, st, app.h, px, vy + 3, pw, 18, 9,
                          sel ? chan_cols[i] : UA_FILL3);
            ga_str(&app, px + 7, vy + 9, chan_names[i],
                   sel ? UA_LABEL_ON_BLUE : UA_LABEL);
            px += pw + 6;
        }
        ga_rect(&app, 0, vy + 24, main_w, 1, UA_SEP);
        vy += 25;
    }

    int vh = app.h - vy - 18;
    ga_rect(&app, 0, vy, main_w, vh, UA_WINDOW_BG);

    if (musr_strcmp(cur_url, "turing://home") == 0) {
        render_home_startpage(vy, main_w, vh);
    } else {
        for (int i = 0; i < num_lines; i++) {
            struct tr_line *ln = &layout_lines[i];
            int dy = vy + ln->y - scroll_y;
            if (dy + ln->h < vy || dy > vy + vh - 6)
                continue;
            int max_ch = (main_w - 28) / 6;
            if (max_ch < 10) max_ch = 10;
            if (ln->kind == LINE_KIND_H1) {
                int max_h1 = (main_w - 28) / 12;
                for (int k = 0; ln->text[k] && k < max_h1; k++)
                    ga_char2(&app, 14 + k * 12, dy + 2, ln->text[k],
                             chan_cols[channel]);
            } else if (ln->kind == LINE_KIND_H2) {
                ga_str_bold(&app, 14, dy + 4, ln->text, UA_LABEL);
            } else if (ln->kind == LINE_KIND_H3) {
                ga_str_bold(&app, 14, dy + 3, ln->text, UA_LABEL2);
            } else if (ln->kind == LINE_KIND_HR) {
                ga_rect(&app, 14, dy + 4, main_w - 28, 1, UA_SEP_STRONG);
            } else if (ln->kind == LINE_KIND_QUOTE) {
                ga_rect(&app, 14, dy, 3, ln->h, chan_cols[channel]);
                ga_rect(&app, 17, dy, main_w - 31, ln->h, UA_WELL);
                ga_str_clip(&app, 22, dy + 3, ln->text, max_ch - 2, UA_LABEL2);
            } else if (ln->kind == LINE_KIND_CARD) {
                ga_rect(&app, 14, dy, main_w - 28, ln->h - 1, UA_WELL);
                ga_str_clip(&app, 18, dy + 3, ln->text, max_ch - 1, UA_LABEL);
            } else if (ln->kind == LINE_KIND_PRE) {
                ga_rect(&app, 14, dy, main_w - 28, ln->h, UA_WELL);
                ga_str_clip(&app, 18, dy + 2, ln->text, max_ch - 1, UA_LABEL);
            } else if (ln->kind == LINE_KIND_LI) {
                ga_rect(&app, 18, dy + 5, 4, 4, chan_cols[channel]);
                uint32_t col = (ln->link_idx >= 0) ? UA_BLUE : UA_LABEL;
                ga_str_clip(&app, 28, dy + 2, ln->text, max_ch - 3, col);
                if (ln->link_idx >= 0) {
                    int ul = ga_strlen(ln->text);
                    if (ul > max_ch - 3) ul = max_ch - 3;
                    ga_rect(&app, 28, dy + 10, ul * 6, 1, UA_BLUE);
                }
            } else if (ln->kind == LINE_KIND_LINK || ln->link_idx >= 0) {
                ga_str_clip(&app, 14, dy + 2, ln->text, max_ch, UA_BLUE);
                int ul = ga_strlen(ln->text);
                if (ul > max_ch) ul = max_ch;
                ga_rect(&app, 14, dy + 10, ul * 6, 1, UA_BLUE);
            } else {
                ga_str_clip(&app, 14, dy + 2, ln->text, max_ch, UA_LABEL);
            }
        }
        if (content_h > vh) {
            int sx = main_w - 8;
            ga_rect(&app, sx, vy + 2, 5, vh - 4, UA_FILL3);
            int th = vh * vh / content_h;
            if (th < 18) th = 18;
            int maxs = content_h - vh;
            int ty = vy + 2 + (vh - 4 - th) * scroll_y / (maxs > 0 ? maxs : 1);
            ga_rect(&app, sx, ty, 5, th, chan_cols[channel]);
        }
    }

    /* Right Vertical Sidebar (10.jpg: Pinned + Tabs + bottom controls) */
    int sx = main_w;
    int sy = GA_TITLE_H + bar_h + 1;
    int sh = app.h - sy - 18;
    ua_vgrad_rect(app.buf, st, app.h, sx, sy, side_w, sh,
                  dark ? 0x00232730u : 0x00EEF1F6u,
                  dark ? 0x001B1E26u : 0x00E4E8F0u);
    ua_vline(app.buf, st, app.h, sx, sy, sh, UA_SEP);

    if (!side_open) {
        ua_fill_round(app.buf, st, app.h, sx + 4, sy + sh - 24, 16, 18, 4, UA_FILL3);
        ga_char(&app, sx + 9, sy + sh - 19, '<', UA_LABEL);
    } else {
        ga_str_bold(&app, sx + 10, sy + 8, "Pinned", UA_LABEL2);
        ga_button(&app, sx + side_w - 36, sy + 5, 28, 14, "Pin", 0);
        for (int p = 0; p < TR_MAX_PINS; p++) {
            int px = sx + 8 + (p % 2) * 58;
            int py = sy + 22 + (p / 2) * 28;
            ua_fill_round(app.buf, st, app.h, px, py, 54, 24, 6,
                          dark ? 0x002C323Eu : 0x00FFFFFFu);
            ua_stroke_round(app.buf, st, app.h, px, py, 54, 24, 6, UA_SEP);
            ua_disc(app.buf, st, app.h, px + 10, py + 12, 4, pins[p].col, pins[p].col);
            ga_str_clip(&app, px + 18, py + 8, pins[p].label, 6, UA_LABEL);
        }

        int ty0 = sy + 84;
        ua_hline(app.buf, st, app.h, sx + 8, ty0 - 4, side_w - 16, UA_SEP);
        ga_str_bold(&app, sx + 10, ty0, "Tabs", UA_LABEL2);
        int row = 0;
        for (int i = 0; i < TR_MAX_TABS; i++) {
            if (!tabs[i].in_use) continue;
            int ty = ty0 + 16 + row * 26;
            if (ty + 22 > sy + sh - 30) break;
            int act = (i == cur_tab);
            ua_fill_round(app.buf, st, app.h, sx + 8, ty, side_w - 16, 22, 6,
                          act ? chan_cols[channel] : (dark ? 0x00282D38u : 0x00FFFFFFu));
            if (!act)
                ua_stroke_round(app.buf, st, app.h, sx + 8, ty, side_w - 16, 22, 6, UA_SEP);
            ga_str_clip(&app, sx + 14, ty + 7, tabs[i].title, 16,
                        act ? UA_LABEL_ON_BLUE : UA_LABEL);
            row++;
        }

        int fy = sy + sh - 26;
        ua_hline(app.buf, st, app.h, sx + 8, fy - 4, side_w - 16, UA_SEP);
        ga_button(&app, sx + 8, fy, 32, 20, ">", 0);
        ga_button(&app, sx + 48, fy, 36, 20, "+", 0);
        ga_button(&app, sx + 92, fy, 32, 20, "?", 0);
    }

    /* Status bar */
    ga_rect(&app, 0, app.h - 17, app.w, 17, UA_STATUS_BAR);
    ga_rect(&app, 0, app.h - 17, app.w, 1, UA_SEP);
    ga_str_clip(&app, 10, app.h - 12, chan_names[channel], 16, chan_cols[channel]);
    ga_str_clip(&app, 118, app.h - 12, status_line, 70, UA_LABEL2);
}

static void scroll_by(int dy)
{
    int vh = app.h - (GA_TITLE_H + 30) - 18;
    int maxs = content_h - vh;
    if (maxs < 0) maxs = 0;
    scroll_y += dy;
    if (scroll_y < 0) scroll_y = 0;
    if (scroll_y > maxs) scroll_y = maxs;
}

static void submit_home_search(void)
{
    if (!home_search_buf[0]) {
        navigate("turing://channels", 1);
        return;
    }
    home_search_focus = 0;
    int is_url = (home_search_buf[0] == '/');
    for (int i = 0; home_search_buf[i]; i++) {
        if (home_search_buf[i] == '.' || home_search_buf[i] == ':') {
            is_url = 1;
            break;
        }
    }
    if (is_url) navigate(home_search_buf, 1);
    else run_local_search(home_search_buf);
}

static void handle_click(int lx, int ly)
{
    int side_w = side_open ? 132 : 24;
    int main_w = app.w - side_w;
    int bar_h = 28;
    int r2 = GA_TITLE_H + 4;
    int ux = 116;
    int uw = app.w - ux - 40;

    if (ly >= GA_TITLE_H && ly < GA_TITLE_H + bar_h) {
        home_search_focus = 0;
        if (ga_in(lx, ly, 8, r2, 22, 20)) {
            if (hist_top > 0) {
                if (fwd_top < HIST_MAX)
                    musr_strncpy(fwd_stack[fwd_top++], cur_url, URL_MAX - 1);
                url_focus = 0;
                navigate(hist_stack[--hist_top], 0);
            }
            return;
        }
        if (ga_in(lx, ly, 33, r2, 22, 20)) {
            if (fwd_top > 0) {
                if (hist_top < HIST_MAX)
                    musr_strncpy(hist_stack[hist_top++], cur_url, URL_MAX - 1);
                url_focus = 0;
                navigate(fwd_stack[--fwd_top], 0);
            }
            return;
        }
        if (ga_in(lx, ly, 58, r2, 24, 20)) {
            url_focus = 0;
            navigate(cur_url, 0);
            return;
        }
        if (ga_in(lx, ly, 85, r2, 24, 20)) {
            url_focus = 0;
            navigate("turing://home", 1);
            return;
        }
        if (ga_in(lx, ly, ux, r2, uw, 20)) {
            url_focus = 1;
            return;
        }
        if (ga_in(lx, ly, app.w - 32, r2, 24, 20)) {
            chan_menu_open = !chan_menu_open;
            return;
        }
        return;
    }

    int vy = GA_TITLE_H + bar_h + 1;
    if (chan_menu_open && ly >= vy && ly < vy + 24 && lx < main_w) {
        int px = 10;
        for (int i = 0; i < 4; i++) {
            int pw = ga_strlen(chan_names[i]) * 6 + 14;
            if (ga_in(lx, ly, px, vy + 3, pw, 18)) {
                channel = i;
                chan_menu_open = 0;
                tr_set_status("Switched release channel");
                return;
            }
            px += pw + 6;
        }
        return;
    }
    if (chan_menu_open) vy += 25;

    url_focus = 0;

    int sx = main_w;
    int sy = GA_TITLE_H + bar_h + 1;
    int sh = app.h - sy - 18;
    if (lx >= sx && ly >= sy && ly < sy + sh) {
        home_search_focus = 0;
        if (!side_open) {
            side_open = 1;
            return;
        }
        if (ga_in(lx, ly, sx + side_w - 36, sy + 5, 28, 14)) {
            tr_pin_current_page();
            return;
        }
        for (int p = 0; p < TR_MAX_PINS; p++) {
            int px = sx + 8 + (p % 2) * 58;
            int py = sy + 22 + (p / 2) * 28;
            if (ga_in(lx, ly, px, py, 54, 24)) {
                navigate(pins[p].url, 1);
                return;
            }
        }
        int ty0 = sy + 84;
        int row = 0;
        for (int i = 0; i < TR_MAX_TABS; i++) {
            if (!tabs[i].in_use) continue;
            int ty = ty0 + 16 + row * 26;
            if (ga_in(lx, ly, sx + 8, ty, side_w - 16, 22)) {
                tabs[cur_tab].scroll_y = scroll_y;
                cur_tab = i;
                navigate(tabs[i].url, 0);
                scroll_y = tabs[i].scroll_y;
                return;
            }
            row++;
        }
        int fy = sy + sh - 26;
        if (ga_in(lx, ly, sx + 8, fy, 32, 20)) { side_open = 0; return; }
        if (ga_in(lx, ly, sx + 48, fy, 36, 20)) {
            tr_open_new_tab("turing://home");
            return;
        }
        if (ga_in(lx, ly, sx + 92, fy, 32, 20)) {
            url_focus = 1;
            return;
        }
        return;
    }

    int vh = app.h - vy - 18;
    if (ly >= vy && ly < vy + vh && lx < main_w) {
        if (musr_strcmp(cur_url, "turing://home") == 0) {
            int cx = main_w / 2;
            int cy = vy + vh / 2 - 42;
            int sb_w = main_w - 156;
            if (sb_w > 246) sb_w = 246;
            if (sb_w < 140) sb_w = 140;
            int rb_w = 104;
            int sb_x = cx - (sb_w + 8 + rb_w) / 2;
            int sb_y = cy + 56;
            if (ga_in(lx, ly, sb_x + sb_w - 22, sb_y, 22, 26)) {
                submit_home_search();
                return;
            }
            if (ga_in(lx, ly, sb_x, sb_y, sb_w, 26)) {
                home_search_focus = 1;
                return;
            }
            if (ga_in(lx, ly, sb_x + sb_w + 8, sb_y, rb_w, 26)) {
                home_search_focus = 0;
                const char *dst = rand_sites[rand_idx % 5];
                rand_idx = (rand_idx + 1) % 5;
                navigate(dst, 1);
                return;
            }
            home_search_focus = 0;
            return;
        }

        int doc_y = (ly - vy) + scroll_y;
        for (int i = 0; i < num_links; i++) {
            struct tr_link *lk = &layout_links[i];
            if (lx >= lk->x && lx <= lk->x + lk->w &&
                doc_y >= lk->y && doc_y <= lk->y + lk->h) {
                navigate(lk->href, 1);
                return;
            }
        }
    }
}

static void handle_key(int ch)
{
    if (ch == 27) {
        if (url_focus || home_search_focus || chan_menu_open) {
            url_focus = 0;
            home_search_focus = 0;
            chan_menu_open = 0;
            return;
        }
        ser_puts("[TURING] exit\n");
        m4k_exit(0);
    }
    if (home_search_focus) {
        int l = ga_strlen(home_search_buf);
        if (ch == '\n' || ch == '\r') {
            submit_home_search();
        } else if (ch == 8 || ch == 127) {
            if (l > 0) home_search_buf[l - 1] = '\0';
        } else if (ch >= 32 && ch < 127 && l < (int)sizeof(home_search_buf) - 1) {
            home_search_buf[l] = (char)ch;
            home_search_buf[l + 1] = '\0';
        }
        return;
    }
    if (url_focus) {
        int l = ga_strlen(url_buf);
        if (ch == '\n' || ch == '\r') {
            url_focus = 0;
            navigate(url_buf, 1);
        } else if (ch == 21) {
            url_buf[0] = '\0';
        } else if (ch == 8 || ch == 127) {
            if (l > 0) url_buf[l - 1] = '\0';
        } else if (ch >= 32 && ch < 127 && l < URL_MAX - 1) {
            url_buf[l] = (char)ch;
            url_buf[l + 1] = '\0';
        }
        return;
    }
    if (ch == 'l' || ch == 'L') {
        url_focus = 1;
    } else if (ch == '/') {
        if (musr_strcmp(cur_url, "turing://home") == 0) home_search_focus = 1;
        else url_focus = 1;
    } else if (ch == 'j' || ch == ' ') {
        scroll_by(48);
    } else if (ch == 'k') {
        scroll_by(-48);
    } else if (ch == 'r') {
        navigate(cur_url, 0);
    } else if (ch == 'b' && hist_top > 0) {
        navigate(hist_stack[--hist_top], 0);
    } else if (ch == 'h') {
        navigate("turing://home", 1);
    } else if (ch == 't') {
        tabs[cur_tab].scroll_y = scroll_y;
        tr_open_new_tab("turing://home");
    } else if (ch == 'p' || ch == 'P') {
        tr_pin_current_page();
    } else if (ch >= '1' && ch <= '4') {
        channel = ch - '1';
    }
}

void _start(void)
{
    ser_puts("[TURING] starting\n");
    app.stride = 640;
    app.buf = ga_surface_pixels(640, 480);
    if (ga_init(&app) != 0) {
        ser_puts("[TURING] copland not ready\n");
        m4k_exit(1);
    }
    ga_bind_source(app);
    ga_enable_resize(&app, TR_W, TR_H, 640, 480);

    tr_pins_load();

    tabs[0].in_use = 1;
    musr_strncpy(tabs[0].title, "Github.com", sizeof(tabs[0].title) - 1);
    musr_strncpy(tabs[0].url, "turing://github", URL_MAX - 1);
    tabs[1].in_use = 1;
    musr_strncpy(tabs[1].title, "turing://home", sizeof(tabs[1].title) - 1);
    musr_strncpy(tabs[1].url, "turing://home", URL_MAX - 1);
    cur_tab = 1;

    navigate("turing://home", 0);
    render();
    ga_flip(&app);
    ser_puts("[TURING] ready\n");

    uint32_t prev_btn = 0;
    int32_t last_mx = 0, last_my = 0;
    for (;;) {
        if (ga_dead(&app))
            break;
        int dirty = 0;
        if (ga_sync_resize(&app) || ga_theme_changed(&app)) {
            layout_document();
            dirty = 1;
        }

        int32_t mx = last_mx, my = last_my;
        uint32_t mb = 0;
        int dz = 0;
        if (ga_mouse_ex(&app, &mx, &my, &mb, &dz)) {
            last_mx = mx;
            last_my = my;
            if ((mb & 1u) && !(prev_btn & 1u)) {
                handle_click((int)mx, (int)my);
                dirty = 1;
            }
            prev_btn = mb;
            if (dz != 0) {
                int side_w = side_open ? 132 : 24;
                if (side_open && mx >= app.w - side_w) {
                    int step = dz > 0 ? 1 : -1;
                    for (int k = 1; k < TR_MAX_TABS; k++) {
                        int ni = (cur_tab + step * k + TR_MAX_TABS * 4) % TR_MAX_TABS;
                        if (tabs[ni].in_use) {
                            cur_tab = ni;
                            navigate(tabs[ni].url, 0);
                            dirty = 1;
                            break;
                        }
                    }
                } else if (musr_strcmp(cur_url, "turing://home") != 0) {
                    int old_sy = scroll_y;
                    scroll_by(dz * 36);
                    if (scroll_y != old_sy)
                        dirty = 1;
                }
            }
        }

        int ch;
        int pend = 0, cx = 0;
        while ((ch = ga_getkey(&app)) >= 0) {
            if (pend == 1) { cx = ch; pend = 2; continue; }
            if (pend == 2) {
                handle_click(cx, ch);
                dirty = 1;
                pend = 0;
                continue;
            }
            if (ch == 0xF1 || ch == 0xF2) { pend = 1; continue; }
            handle_key(ch);
            dirty = 1;
        }

        if (dirty) {
            render();
            ga_flip(&app);
        }
        m4k_sleep(32);
    }
    m4k_exit(0);
}
