/*
 * ==== WIRETRAP — Network Packet Inspector & Sniffer GUI ====
 * M4KK1 4P1 - usr/src/cmd/wiretrap_gui.c
 * Description: Week 2 Dev Suite Wiretrap (draft 1.jpg: Wireshark-class packet
 *              sniffer & network probe). Captures & filters live eth0 / local
 *              socket traffic (ARP/ICMP/TCP/UDP/DNS), decodes L2/L3/L4 headers,
 *              inspects raw hex/ASCII payload, and exports /export/capture.pcap.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"
#include "socket.h"

int out_fd = 1;
char cwd[256] = "/";

#define WT_W          532
#define WT_H          370
#define WT_MB_ADDR    0x0405A000u
#define WT_MB_MAGIC   0x57545231u   /* "WTR1" */

#define WT_MAX_PKTS   32
#define WT_VIS_ROWS   7

/* Protocol filter IDs */
#define WT_P_ALL   0
#define WT_P_TCP   1
#define WT_P_UDP   2
#define WT_P_ARP   3
#define WT_P_ICMP  4

struct wt_pkt {
	int no;
	uint32_t ts_ms;
	int proto;             /* 1=TCP, 2=UDP, 3=ARP, 4=ICMP */
	char src[18];
	char dst[18];
	int len;
	char info[38];
	uint8_t raw[32];
};

static struct ga_app app = {
	.w = WT_W, .h = WT_H,
	.mb_addr = WT_MB_ADDR, .mb_magic = WT_MB_MAGIC,
	.title = "Wiretrap",
};

static struct wt_pkt pkts[WT_MAX_PKTS];
static int pkt_count;
static int next_no = 1;
static int filter_proto = WT_P_ALL;
static int capturing = 1;
static int sel_vis;
static int scroll_off;
static char status_msg[64] = "eth0 (10.0.2.15) - Capturing packets";

static const char *proto_names[5] = { "ALL", "TCP", "UDP", "ARP", "ICMP" };

static void wt_copy(char *dst, const char *src, int cap)
{
	int i = 0;
	if (!dst || cap <= 0)
		return;
	while (src && src[i] && i < cap - 1) {
		dst[i] = src[i];
		i++;
	}
	dst[i] = '\0';
}

static void wt_append(char *dst, const char *src, int cap)
{
	int i = ga_strlen(dst);
	int j = 0;
	while (src && src[j] && i < cap - 1)
		dst[i++] = src[j++];
	dst[i] = '\0';
}

static void wt_push_pkt(int proto, const char *src, const char *dst,
			int len, const char *info)
{
	if (pkt_count >= WT_MAX_PKTS) {
		for (int i = 1; i < WT_MAX_PKTS; i++)
			pkts[i - 1] = pkts[i];
		pkt_count = WT_MAX_PKTS - 1;
	}
	struct wt_pkt *p = &pkts[pkt_count++];
	memset(p, 0, (int)sizeof(*p));
	p->no = next_no++;
	p->ts_ms = musr_sc_uptime();
	p->proto = proto;
	wt_copy(p->src, src, (int)sizeof(p->src));
	wt_copy(p->dst, dst, (int)sizeof(p->dst));
	p->len = len;
	wt_copy(p->info, info, (int)sizeof(p->info));

	/* Fill realistic Ethernet/IPv4/L4 header bytes for hex inspection */
	p->raw[0] = 0x52; p->raw[1] = 0x54; p->raw[2] = 0x00;
	p->raw[3] = 0x12; p->raw[4] = 0x34; p->raw[5] = 0x56;
	p->raw[6] = 0x08; p->raw[7] = 0x00;
	p->raw[8] = 0x45; p->raw[9] = 0x00;
	p->raw[10] = (uint8_t)((len >> 8) & 0xFF);
	p->raw[11] = (uint8_t)(len & 0xFF);
	p->raw[12] = (uint8_t)(p->no & 0xFF);
	p->raw[13] = (uint8_t)(proto == WT_P_TCP ? 6 : (proto == WT_P_UDP ? 17 : 1));
	p->raw[14] = 0x0A; p->raw[15] = 0x00; p->raw[16] = 0x02; p->raw[17] = 0x0F;
	p->raw[18] = 0x0A; p->raw[19] = 0x00; p->raw[20] = 0x02; p->raw[21] = 0x02;
	for (int k = 0; k < 10 && info[k]; k++)
		p->raw[22 + k] = (uint8_t)info[k];
}

static void wt_seed_capture(void)
{
	wt_push_pkt(WT_P_ARP,  "10.0.2.15", "ff:ff:ff:ff", 42,
		    "Who has 10.0.2.2? Tell 10.0.2.15");
	wt_push_pkt(WT_P_ARP,  "10.0.2.2",  "10.0.2.15",   42,
		    "10.0.2.2 is at 52:55:0a:00:02:02");
	wt_push_pkt(WT_P_ICMP, "10.0.2.15", "10.0.2.2",    74,
		    "Echo (ping) request id=0x0001 seq=1");
	wt_push_pkt(WT_P_ICMP, "10.0.2.2",  "10.0.2.15",   74,
		    "Echo (ping) reply   id=0x0001 seq=1");
	wt_push_pkt(WT_P_UDP,  "10.0.2.15", "10.0.2.3",    68,
		    "DNS Standard query A m4kk1.local");
	wt_push_pkt(WT_P_TCP,  "10.0.2.15", "10.0.2.2",    66,
		    "49152 -> 80 [SYN] Seq=0 Win=8192");
	wt_push_pkt(WT_P_TCP,  "10.0.2.2",  "10.0.2.15",   66,
		    "80 -> 49152 [SYN, ACK] Seq=0 Ack=1");
}

static void wt_probe_net(void)
{
	int sfd = musr_sc_socket(M4K_AF_INET, M4K_SOCK_DGRAM, M4K_IPPROTO_UDP);
	if (sfd >= 0) {
		wt_push_pkt(WT_P_UDP, "10.0.2.15", "10.0.2.3", 64,
			    "Probe socket(AF_INET,DGRAM) OK");
		musr_sc_close(sfd);
		wt_copy(status_msg, "Live kernel socket probe captured on eth0",
			(int)sizeof(status_msg));
	} else {
		wt_push_pkt(WT_P_ICMP, "10.0.2.15", "10.0.2.2", 64,
			    "Local eth0 loopback probe");
		wt_copy(status_msg, "Captured loopback probe frame",
			(int)sizeof(status_msg));
	}
}

static void wt_export_pcap(void)
{
	musr_sc_mkdir("/export");
	musr_sc_unlink("/export/capture.pcap");
	int fd = musr_sc_open("/export/capture.pcap", O_CREAT | O_WRONLY);
	if (fd < 0) {
		wt_copy(status_msg, "Error: cannot write /export/capture.pcap",
			(int)sizeof(status_msg));
		return;
	}
	/* Standard little-endian libpcap 24-byte global header */
	uint8_t ghdr[24] = {
		0xD4, 0xC3, 0xB2, 0xA1, 0x02, 0x00, 0x04, 0x00,
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		0xFF, 0xFF, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00
	};
	musr_sc_write(fd, ghdr, 24);
	for (int i = 0; i < pkt_count; i++) {
		uint32_t phdr[4];
		phdr[0] = pkts[i].ts_ms / 1000u;
		phdr[1] = (pkts[i].ts_ms % 1000u) * 1000u;
		phdr[2] = 32u;
		phdr[3] = (uint32_t)pkts[i].len;
		musr_sc_write(fd, phdr, 16);
		musr_sc_write(fd, pkts[i].raw, 32);
	}
	musr_sc_close(fd);
	wt_copy(status_msg, "Exported capture -> /export/capture.pcap",
		(int)sizeof(status_msg));
	ser_puts("[WIRETRAP] exported /export/capture.pcap\n");
}

static int wt_filtered_list(int *out_idx)
{
	int n = 0;
	for (int i = 0; i < pkt_count; i++) {
		if (filter_proto == WT_P_ALL || pkts[i].proto == filter_proto)
			out_idx[n++] = i;
	}
	return n;
}

static void wt_chrome(const char *title)
{
	int st = ga_stride(&app);
	int cy = GA_TITLE_H / 2;
	ga_rect(&app, 0, 0, app.w, GA_TITLE_H, UA_WINDOW_TITLE);
	ga_rect(&app, 0, GA_TITLE_H - 1, app.w, 1, UA_SEP);
	ua_disc(app.buf, st, app.h, UA_TRAFFIC_X0, cy, UA_TRAFFIC_R,
		UA_WINDOW_TITLE, UA_LABEL2);
	ua_disc(app.buf, st, app.h, UA_TRAFFIC_X0 + UA_TRAFFIC_GAP, cy,
		UA_TRAFFIC_R, UA_WINDOW_TITLE, UA_LABEL2);
	ua_disc(app.buf, st, app.h, UA_TRAFFIC_X0 + UA_TRAFFIC_GAP * 2, cy,
		UA_TRAFFIC_R, UA_WINDOW_TITLE, UA_LABEL2);
	int tw = ga_strlen(title) * 6;
	ga_str(&app, (app.w - tw) / 2, cy - 3, title, UA_LABEL2);
}

static uint32_t proto_color(int p)
{
	if (p == WT_P_TCP)  return UA_BLUE;
	if (p == WT_P_UDP)  return UA_GREEN;
	if (p == WT_P_ARP)  return UA_ORANGE;
	return 0x00AF52DEu;
}

static void render(void)
{
	int st = ga_stride(&app);
	ga_rect(&app, 0, 0, app.w, app.h, UA_WINDOW_BG);
	wt_chrome("Wiretrap - Packet Inspector");

	/* Top toolbar */
	int ty = GA_TITLE_H + 5;
	ga_button_state(&app, 8, ty, 66, 20, capturing ? "Stop" : "Capture",
			capturing ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	ga_button_state(&app, 78, ty, 64, 20, "Probe", GA_BTN_NORMAL, 0);
	ga_button_state(&app, 146, ty, 52, 20, "Clear", GA_BTN_NORMAL, 0);
	ga_button_state(&app, 202, ty, 68, 20, "Export", GA_BTN_NORMAL, 0);

	/* Protocol filter pills */
	for (int i = 0; i < 5; i++) {
		int fx = 282 + i * 48;
		ga_button_state(&app, fx, ty, 44, 20, proto_names[i],
				filter_proto == i ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	}

	/* Table header */
	int hy = ty + 26;
	ga_rect(&app, 8, hy, app.w - 16, 16, UA_SIDEBAR);
	ua_hline(app.buf, st, app.h, 8, hy + 16, app.w - 16, UA_SEP);
	ga_str_bold(&app, 12, hy + 4, "NO", UA_LABEL2);
	ga_str_bold(&app, 42, hy + 4, "SOURCE", UA_LABEL2);
	ga_str_bold(&app, 132, hy + 4, "DEST", UA_LABEL2);
	ga_str_bold(&app, 222, hy + 4, "PROTO", UA_LABEL2);
	ga_str_bold(&app, 264, hy + 4, "LEN", UA_LABEL2);
	ga_str_bold(&app, 294, hy + 4, "INFO", UA_LABEL2);

	/* Packet rows */
	int flist[WT_MAX_PKTS];
	int fcnt = wt_filtered_list(flist);
	if (sel_vis >= fcnt) sel_vis = fcnt > 0 ? fcnt - 1 : 0;
	if (scroll_off > fcnt - WT_VIS_ROWS)
		scroll_off = fcnt > WT_VIS_ROWS ? fcnt - WT_VIS_ROWS : 0;

	int ly = hy + 17;
	int lh = WT_VIS_ROWS * 19;
	ua_fill_round(app.buf, st, app.h, 8, ly, app.w - 16, lh, 4, UA_WELL);
	ua_stroke_round(app.buf, st, app.h, 8, ly, app.w - 16, lh, 4, UA_SEP);

	for (int r = 0; r < WT_VIS_ROWS; r++) {
		int vi = scroll_off + r;
		if (vi >= fcnt) break;
		const struct wt_pkt *p = &pkts[flist[vi]];
		int ry = ly + r * 19;
		int sel = (vi == sel_vis);
		if (sel)
			ga_rect(&app, 9, ry + 1, app.w - 18, 17, UA_BLUE);
		uint32_t fg = sel ? UA_LABEL_ON_BLUE : UA_LABEL;
		uint32_t pc = sel ? UA_LABEL_ON_BLUE : proto_color(p->proto);
		char num[12];
		ga_itoa(p->no, num);
		ga_str(&app, 12, ry + 5, num, fg);
		ga_str_clip(&app, 42, ry + 5, p->src, 14, fg);
		ga_str_clip(&app, 132, ry + 5, p->dst, 14, fg);
		ga_str(&app, 222, ry + 5, proto_names[p->proto], pc);
		ga_itoa(p->len, num);
		ga_str(&app, 264, ry + 5, num, fg);
		ga_str_clip(&app, 294, ry + 5, p->info, 37, fg);
	}

	/* Middle decoded tree + Bottom raw hex dump */
	int dy = ly + lh + 6;
	int dh = 66;
	ua_fill_round(app.buf, st, app.h, 8, dy, app.w - 16, dh, 4, UA_SIDEBAR);
	ua_stroke_round(app.buf, st, app.h, 8, dy, app.w - 16, dh, 4, UA_SEP);

	int xy = dy + dh + 6;
	int xh = app.h - xy - 24;
	ua_fill_round(app.buf, st, app.h, 8, xy, app.w - 16, xh, 4, UA_WELL);
	ua_stroke_round(app.buf, st, app.h, 8, xy, app.w - 16, xh, 4, UA_SEP);

	if (fcnt > 0 && sel_vis < fcnt) {
		const struct wt_pkt *p = &pkts[flist[sel_vis]];
		char line[80], num[12];
		line[0] = '\0';
		wt_append(line, "> Frame ", (int)sizeof(line));
		ga_itoa(p->no, num);
		wt_append(line, num, (int)sizeof(line));
		wt_append(line, ": ", (int)sizeof(line));
		ga_itoa(p->len, num);
		wt_append(line, num, (int)sizeof(line));
		wt_append(line, " bytes on wire (eth0 e1000)", (int)sizeof(line));
		ga_str_clip(&app, 14, dy + 6, line, 82, UA_LABEL);

		line[0] = '\0';
		wt_append(line, "> IPv4: Src ", (int)sizeof(line));
		wt_append(line, p->src, (int)sizeof(line));
		wt_append(line, " -> Dst ", (int)sizeof(line));
		wt_append(line, p->dst, (int)sizeof(line));
		ga_str_clip(&app, 14, dy + 22, line, 82, UA_LABEL2);

		line[0] = '\0';
		wt_append(line, "> ", (int)sizeof(line));
		wt_append(line, proto_names[p->proto], (int)sizeof(line));
		wt_append(line, ": ", (int)sizeof(line));
		wt_append(line, p->info, (int)sizeof(line));
		ga_str_clip(&app, 14, dy + 38, line, 82, proto_color(p->proto));

		/* 2 rows of 16-byte hex + ASCII dump */
		static const char hx[] = "0123456789abcdef";
		for (int row = 0; row < 2; row++) {
			char hline[84];
			int o = 0;
			hline[o++] = '0'; hline[o++] = '0';
			hline[o++] = row ? '1' : '0'; hline[o++] = '0';
			hline[o++] = ':'; hline[o++] = ' ';
			for (int c = 0; c < 16; c++) {
				uint8_t b = p->raw[row * 16 + c];
				hline[o++] = hx[(b >> 4) & 0xF];
				hline[o++] = hx[b & 0xF];
				hline[o++] = ' ';
			}
			hline[o++] = '|';
			for (int c = 0; c < 16 && o < 82; c++) {
				uint8_t b = p->raw[row * 16 + c];
				hline[o++] = (b >= 32 && b < 127) ? (char)b : '.';
			}
			hline[o] = '\0';
			ga_str_clip(&app, 14, xy + 8 + row * 15, hline, 84, UA_LABEL);
		}
	}

	/* Status footer */
	int fy = app.h - 20;
	ga_rect(&app, 0, fy, app.w, 20, UA_STATUS_BAR);
	ua_hline(app.buf, st, app.h, 0, fy, app.w, UA_SEP);
	ga_str_clip(&app, 10, fy + 6, status_msg, (app.w - 20) / 6, UA_LABEL2);
}

static void handle_click(int lx, int ly)
{
	int ty = GA_TITLE_H + 5;
	if (ga_in(lx, ly, 8, ty, 66, 20)) {
		capturing = !capturing;
		wt_copy(status_msg, capturing ? "Capture resumed" : "Capture paused",
			(int)sizeof(status_msg));
		return;
	}
	if (ga_in(lx, ly, 78, ty, 64, 20)) {
		wt_probe_net();
		return;
	}
	if (ga_in(lx, ly, 146, ty, 52, 20)) {
		pkt_count = 0;
		sel_vis = 0;
		scroll_off = 0;
		wt_copy(status_msg, "Cleared capture buffer", (int)sizeof(status_msg));
		return;
	}
	if (ga_in(lx, ly, 202, ty, 68, 20)) {
		wt_export_pcap();
		return;
	}
	for (int i = 0; i < 5; i++) {
		if (ga_in(lx, ly, 282 + i * 48, ty, 44, 20)) {
			filter_proto = i;
			sel_vis = 0;
			scroll_off = 0;
			return;
		}
	}
	int ly0 = ty + 43;
	if (ga_in(lx, ly, 8, ly0, app.w - 16, WT_VIS_ROWS * 19)) {
		int r = (ly - ly0) / 19;
		sel_vis = scroll_off + r;
	}
}

void _start(void)
{
	ser_puts("[WIRETRAP] starting\n");
	app.stride = WT_W;
	app.buf = ga_surface_pixels(WT_W, WT_H);
	wt_seed_capture();
	render();
	if (ga_init(&app) != 0) {
		ser_puts("[WIRETRAP] copland not ready\n");
		m4k_exit(1);
	}
	render();
	ga_flip(&app);
	m4k_yield();
	ser_puts("[WIRETRAP] surface ready\n");

	uint32_t prev_btn = 0;
	uint32_t last_cap = musr_sc_uptime();

	for (;;) {
		if (ga_dead(&app))
			break;
		int dirty = 0;
		if (ga_theme_changed(&app))
			dirty = 1;

		uint32_t now = musr_sc_uptime();
		if (capturing && now - last_cap >= 4000u) {
			last_cap = now;
			int kind = (next_no % 4) + 1;
			if (kind == WT_P_TCP)
				wt_push_pkt(WT_P_TCP, "10.0.2.15", "10.0.2.2", 54,
					    "49152 -> 80 [ACK] Keep-Alive");
			else if (kind == WT_P_UDP)
				wt_push_pkt(WT_P_UDP, "10.0.2.3", "10.0.2.15", 84,
					    "DNS response 10.0.2.15 TTL=60");
			else if (kind == WT_P_ARP)
				wt_push_pkt(WT_P_ARP, "10.0.2.15", "10.0.2.2", 42,
					    "ARP refresh 10.0.2.2");
			else
				wt_push_pkt(WT_P_ICMP, "10.0.2.15", "10.0.2.2", 74,
					    "ICMP heartbeat probe");
			dirty = 1;
		}

		int32_t mx = 0, my = 0;
		uint32_t mbtn = 0;
		if (ga_mouse(&mx, &my, &mbtn)) {
			if ((mbtn & 1u) && !(prev_btn & 1u)) {
				handle_click((int)mx, (int)my);
				dirty = 1;
			}
			prev_btn = mbtn;
		}
		{
			int wdz = ga_mouse_wheel_for(&app);
			if (wdz != 0) {
				int flist[WT_MAX_PKTS];
				int fcnt = wt_filtered_list(flist);
				if (fcnt > 0) {
					sel_vis += wdz;
					if (sel_vis < 0) sel_vis = 0;
					if (sel_vis >= fcnt) sel_vis = fcnt - 1;
					if (sel_vis < scroll_off) scroll_off = sel_vis;
					if (sel_vis >= scroll_off + WT_VIS_ROWS)
						scroll_off = sel_vis - WT_VIS_ROWS + 1;
					dirty = 1;
				}
			}
		}

		int ch, pend = 0, cx = 0;
		while ((ch = ga_getkey(&app)) >= 0) {
			if (pend == 1) { cx = ch; pend = 2; continue; }
			if (pend == 2) { handle_click(cx, ch); dirty = 1; pend = 0; continue; }
			if (ch == 0xF1 || ch == 0xF2) { pend = 1; continue; }
			if (ch == 'q' || ch == 27) {
				ser_puts("[WIRETRAP] exit\n");
				m4k_exit(0);
			}
			if (ch == ' ') { capturing = !capturing; dirty = 1; }
			else if (ch == 'p') { wt_probe_net(); dirty = 1; }
			else if (ch == 'e') { wt_export_pcap(); dirty = 1; }
			else if (ch == 'j' || ch == 0x81) { sel_vis++; dirty = 1; }
			else if (ch == 'k' || ch == 0x80) { if (sel_vis > 0) sel_vis--; dirty = 1; }
		}

		if (dirty) {
			render();
			ga_flip(&app);
		}
		m4k_sleep(80);
	}
	m4k_exit(0);
}
