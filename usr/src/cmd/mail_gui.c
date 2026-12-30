/*
 * ==== MAIL — Tier I local spool & SMTP mail client ====
 * M4KK1 4P1 - usr/src/cmd/mail_gui.c
 * Description: Tier I Mail client (2026-12 manuscript).
 *              Views: Inbox, Sent, Compose.
 *              Local spool under /export/mail/inbox and /export/mail/sent (.eml), seeded with
 *              a welcome message from system@m4kk1.local on first run.
 *              Supports local delivery and optional TCP port 25 connect via
 *              M1 S_SOCKET (musr_sc_socket / musr_sc_connect).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"
#include "socket.h"

int out_fd = 1;
char cwd[256] = "/";

#define ML_W          504
#define ML_H          360
#define ML_MB_ADDR    0x04053000u
#define ML_MB_MAGIC   0x4D414931u   /* "MAI1" */

#define ML_SIDE_W     94
#define ML_LIST_W     148
#define ML_MAX_MSGS   16

#define ML_VIEW_INBOX   0
#define ML_VIEW_SENT    1
#define ML_VIEW_COMPOSE 2

struct ml_msg {
	char filename[28];
	char from[36];
	char to[36];
	char subject[44];
	char body[256];
};

static struct ga_app app = {
	.w = ML_W, .h = ML_H,
	.mb_addr = ML_MB_ADDR, .mb_magic = ML_MB_MAGIC,
	.title = "Mail",
};

static int view_mode = ML_VIEW_INBOX;
static struct ml_msg msgs[ML_MAX_MSGS];
static int msg_count;
static int sel_msg;
static int next_msg_id = 2;

/* Compose fields */
static char cmp_to[36] = "user@m4kk1.local";
static char cmp_subj[44] = "Hello from M4KK1";
static char cmp_body[200] = "Sent from M4KK1 Mail client.";
static int cmp_field = 2; /* 0=To, 1=Subject, 2=Body */

static char status_msg[64] = "Spool: /export/mail/";

/* ── string helpers ── */

static void ml_copy(char *dst, const char *src, int cap)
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

static void ml_append(char *dst, const char *src, int cap)
{
	int i = ga_strlen(dst);
	int j = 0;
	while (src && src[j] && i < cap - 1)
		dst[i++] = src[j++];
	dst[i] = '\0';
}

/* ── spool I/O ── */

static void ml_ensure_dirs(void)
{
	musr_sc_mkdir("/export");
	musr_sc_mkdir("/export/mail");
	musr_sc_mkdir("/export/mail/inbox");
	musr_sc_mkdir("/export/mail/sent");
}

static void ml_seed_welcome(void)
{
	const char *wpath = "/export/mail/inbox/001.eml";
	int fd = musr_sc_open(wpath, O_RDONLY);
	if (fd >= 0) {
		musr_sc_close(fd);
		return;
	}
	fd = musr_sc_open(wpath, O_CREAT | O_WRONLY | O_TRUNC);
	if (fd < 0)
		return;
	const char *welcome =
		"From: system@m4kk1.local\n"
		"To: user@m4kk1.local\n"
		"Subject: Welcome to M4KK1 Mail\n"
		"\n"
		"Welcome to M4KK1 4P1 Mail!\n"
		"Messages are stored in /export/mail/ on your persistent YAFS disk.\n"
		"Click Compose to send local mail or test TCP port 25 SMTP relay.\n";
	musr_sc_write(fd, welcome, ga_strlen(welcome));
	musr_sc_close(fd);
}

static void ml_parse_file(const char *dir, const char *fname, struct ml_msg *m)
{
	char path[96];
	char buf[512];
	memset(m, 0, (int)sizeof(*m));
	ml_copy(m->filename, fname, (int)sizeof(m->filename));
	ml_copy(m->from, "unknown@m4kk1.local", (int)sizeof(m->from));
	ml_copy(m->to, "user@m4kk1.local", (int)sizeof(m->to));
	ml_copy(m->subject, "(no subject)", (int)sizeof(m->subject));

	path[0] = '\0';
	ml_append(path, dir, (int)sizeof(path));
	ml_append(path, "/", (int)sizeof(path));
	ml_append(path, fname, (int)sizeof(path));

	int fd = musr_sc_open(path, O_RDONLY);
	if (fd < 0)
		return;
	int n = musr_sc_read(fd, buf, (int)sizeof(buf) - 1);
	musr_sc_close(fd);
	if (n <= 0)
		return;
	buf[n] = '\0';

	int pos = 0;
	int in_body = 0;
	while (pos < n) {
		if (!in_body) {
			char line[96];
			int li = 0;
			while (pos < n && buf[pos] != '\n' && buf[pos] != '\r') {
				if (li < (int)sizeof(line) - 1)
					line[li++] = buf[pos];
				pos++;
			}
			line[li] = '\0';
			while (pos < n && (buf[pos] == '\n' || buf[pos] == '\r'))
				pos++;
			if (li == 0) {
				in_body = 1;
				continue;
			}
			if (musr_strpref(line, "From: "))
				ml_copy(m->from, line + 6, (int)sizeof(m->from));
			else if (musr_strpref(line, "To: "))
				ml_copy(m->to, line + 4, (int)sizeof(m->to));
			else if (musr_strpref(line, "Subject: "))
				ml_copy(m->subject, line + 9, (int)sizeof(m->subject));
		} else {
			ml_copy(m->body, buf + pos, (int)sizeof(m->body));
			break;
		}
	}
}

static void ml_load_folder(int folder)
{
	const char *dir = (folder == ML_VIEW_SENT)
		? "/export/mail/sent" : "/export/mail/inbox";
	msg_count = 0;
	int fd = musr_sc_open(dir, O_RDONLY);
	if (fd < 0)
		return;
	struct dirent de;
	while (msg_count < ML_MAX_MSGS && musr_sc_getdents(fd, &de, 1) > 0) {
		if (de.name[0] == '.')
			continue;
		ml_parse_file(dir, de.name, &msgs[msg_count]);
		msg_count++;
	}
	musr_sc_close(fd);
	if (sel_msg >= msg_count)
		sel_msg = msg_count > 0 ? msg_count - 1 : 0;
}

static void ml_write_eml(const char *path)
{
	int fd = musr_sc_open(path, O_CREAT | O_WRONLY | O_TRUNC);
	if (fd < 0)
		return;
	musr_sc_write(fd, "From: user@m4kk1.local\nTo: ", 27);
	musr_sc_write(fd, cmp_to, ga_strlen(cmp_to));
	musr_sc_write(fd, "\nSubject: ", 10);
	musr_sc_write(fd, cmp_subj, ga_strlen(cmp_subj));
	musr_sc_write(fd, "\n\n", 2);
	musr_sc_write(fd, cmp_body, ga_strlen(cmp_body));
	musr_sc_write(fd, "\n", 1);
	musr_sc_close(fd);
}

static void ml_send_message(int try_smtp)
{
	ml_ensure_dirs();
	char fname[24], num[12], spath[96], ipath[96];
	fname[0] = '\0';
	ml_append(fname, "msg_", (int)sizeof(fname));
	ga_itoa(next_msg_id++, num);
	ml_append(fname, num, (int)sizeof(fname));
	ml_append(fname, ".eml", (int)sizeof(fname));

	spath[0] = '\0';
	ml_append(spath, "/export/mail/sent/", (int)sizeof(spath));
	ml_append(spath, fname, (int)sizeof(spath));
	ml_write_eml(spath);

	/* Local loopback delivery into inbox */
	ipath[0] = '\0';
	ml_append(ipath, "/export/mail/inbox/", (int)sizeof(ipath));
	ml_append(ipath, fname, (int)sizeof(ipath));
	ml_write_eml(ipath);

	if (try_smtp) {
		int sfd = musr_sc_socket(M4K_AF_INET, M4K_SOCK_STREAM, M4K_IPPROTO_TCP);
		if (sfd >= 0) {
			struct m4k_sockaddr_in sa;
			memset(&sa, 0, (int)sizeof(sa));
			sa.sin_family = M4K_AF_INET;
			sa.sin_port = m4k_htons(25);
			/* 10.0.2.2 in network byte order */
			sa.sin_addr = m4k_htonl(0x0A000202u);
			int cr = musr_sc_connect(sfd, &sa, (uint32_t)sizeof(sa));
			if (cr == 0) {
				char rbuf[64];
				const char *helo = "HELO m4kk1.local\r\nQUIT\r\n";
				int sn = musr_sc_send(sfd, helo, (uint32_t)ga_strlen(helo), 0);
				int rn = (sn > 0) ? musr_sc_recv(sfd, rbuf, sizeof(rbuf) - 1, 0) : -1;
				if (rn > 0 && rbuf[0] == '2') {
					ml_copy(status_msg, "SMTP :25 handshake OK; queued locally",
						(int)sizeof(status_msg));
				} else {
					ml_copy(status_msg, "SMTP :25 no 2xx ack; saved as draft",
						(int)sizeof(status_msg));
				}
			} else {
				ml_copy(status_msg, "SMTP :25 offline; saved to local draft",
					(int)sizeof(status_msg));
			}
			musr_sc_shutdown(sfd, M4K_SHUT_RDWR);
			musr_sc_close(sfd);
		} else {
			ml_copy(status_msg, "Socket N/A; saved to local draft",
				(int)sizeof(status_msg));
		}
	} else {
		ml_copy(status_msg, "Saved to local spool (/export/mail/sent)",
			(int)sizeof(status_msg));
	}

	ser_puts("[MAIL] sent message ");
	ser_puts(fname);
	ser_puts("\n");

	view_mode = ML_VIEW_SENT;
	ml_load_folder(ML_VIEW_SENT);
}

/* ── render ── */

static void draw_wrapped_text(int x, int y, int max_cols, int max_lines,
			      const char *txt, uint32_t col)
{
	int line = 0;
	int col_i = 0;
	int i = 0;
	while (txt && txt[i] && line < max_lines) {
		char c = txt[i++];
		if (c == '\r')
			continue;
		if (c == '\n' || col_i >= max_cols) {
			line++;
			col_i = 0;
			if (c == '\n')
				continue;
		}
		if (line < max_lines)
			ga_char(&app, x + col_i * 6, y + line * 11, c, col);
		col_i++;
	}
}

static void render(void)
{
	int st = ga_stride(&app);
	ga_rect(&app, 0, 0, app.w, app.h, UA_WINDOW_BG);
	ga_chrome(&app, "Mail");

	/* Left folder sidebar */
	ga_rect(&app, 0, GA_TITLE_H, ML_SIDE_W, app.h - GA_TITLE_H - 22, UA_SIDEBAR);
	ua_vline(app.buf, st, app.h, ML_SIDE_W, GA_TITLE_H, app.h - GA_TITLE_H - 22, UA_SEP);

	static const char *nav[3] = { "Inbox", "Sent", "Compose" };
	for (int i = 0; i < 3; i++) {
		int ny = GA_TITLE_H + 10 + i * 28;
		ga_button_state(&app, 8, ny, ML_SIDE_W - 16, 22, nav[i],
				view_mode == i ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
	}
	ga_button_state(&app, 8, GA_TITLE_H + 106, ML_SIDE_W - 16, 20, "Refresh",
			GA_BTN_NORMAL, 0);

	int cx = ML_SIDE_W + 1;
	int cw = app.w - cx;

	if (view_mode == ML_VIEW_COMPOSE) {
		/* Compose Form */
		int fx = cx + 12;
		int fw = cw - 24;
		ga_str_bold(&app, fx, GA_TITLE_H + 10, "Compose New Message", UA_LABEL);

		/* To field */
		ga_str(&app, fx, GA_TITLE_H + 30, "To:", UA_LABEL2);
		ua_fill_round(app.buf, st, app.h, fx + 54, GA_TITLE_H + 26, fw - 54, 20,
			      UA_R_CONTROL, UA_WELL);
		ua_stroke_round(app.buf, st, app.h, fx + 54, GA_TITLE_H + 26, fw - 54, 20,
				UA_R_CONTROL, cmp_field == 0 ? UA_BLUE : UA_SEP);
		ga_str_clip(&app, fx + 60, GA_TITLE_H + 32, cmp_to, (fw - 68) / 6, UA_LABEL);
		if (cmp_field == 0) {
			int cx0 = fx + 60 + ga_strlen(cmp_to) * 6;
			if (cx0 < fx + fw - 8)
				ga_rect(&app, cx0, GA_TITLE_H + 30, 2, 11, UA_BLUE);
		}

		/* Subject field */
		ga_str(&app, fx, GA_TITLE_H + 56, "Subject:", UA_LABEL2);
		ua_fill_round(app.buf, st, app.h, fx + 54, GA_TITLE_H + 52, fw - 54, 20,
			      UA_R_CONTROL, UA_WELL);
		ua_stroke_round(app.buf, st, app.h, fx + 54, GA_TITLE_H + 52, fw - 54, 20,
				UA_R_CONTROL, cmp_field == 1 ? UA_BLUE : UA_SEP);
		ga_str_clip(&app, fx + 60, GA_TITLE_H + 58, cmp_subj, (fw - 68) / 6, UA_LABEL);
		if (cmp_field == 1) {
			int cx1 = fx + 60 + ga_strlen(cmp_subj) * 6;
			if (cx1 < fx + fw - 8)
				ga_rect(&app, cx1, GA_TITLE_H + 56, 2, 11, UA_BLUE);
		}

		/* Body field */
		ga_str(&app, fx, GA_TITLE_H + 80, "Message (Tab to switch field):", UA_LABEL2);
		ua_fill_round(app.buf, st, app.h, fx, GA_TITLE_H + 94, fw, 174,
			      UA_R_CARD, UA_WELL);
		ua_stroke_round(app.buf, st, app.h, fx, GA_TITLE_H + 94, fw, 174,
				UA_R_CARD, cmp_field == 2 ? UA_BLUE : UA_SEP);
		draw_wrapped_text(fx + 8, GA_TITLE_H + 102, (fw - 16) / 6, 14,
				  cmp_body, UA_LABEL);

		/* Send buttons */
		int by = app.h - 56;
		ga_button_state(&app, fx, by, 108, 22, "Send Local", GA_BTN_PRESSED, 0);
		ga_button_state(&app, fx + 116, by, 118, 22, "Send SMTP :25", GA_BTN_NORMAL, 0);
		ga_button_state(&app, fx + 242, by, 72, 22, "Clear", GA_BTN_NORMAL, 0);
	} else {
		/* Message list column */
		ga_rect(&app, cx, GA_TITLE_H, ML_LIST_W, app.h - GA_TITLE_H - 22, UA_WELL);
		ua_vline(app.buf, st, app.h, cx + ML_LIST_W, GA_TITLE_H,
			 app.h - GA_TITLE_H - 22, UA_SEP);

		ga_str_bold(&app, cx + 8, GA_TITLE_H + 8,
			    view_mode == ML_VIEW_INBOX ? "INBOX" : "SENT", UA_LABEL2);
		ua_hline(app.buf, st, app.h, cx, GA_TITLE_H + 22, ML_LIST_W, UA_SEP);

		if (msg_count == 0) {
			ga_str(&app, cx + 10, GA_TITLE_H + 34, "(empty)", UA_LABEL3);
		} else {
			for (int i = 0; i < msg_count && i < 8; i++) {
				int my = GA_TITLE_H + 26 + i * 34;
				int sel = (i == sel_msg);
				if (sel) {
					ua_fill_round(app.buf, st, app.h, cx + 4, my,
						      ML_LIST_W - 8, 30, 5, UA_BLUE);
				} else {
					ua_hline(app.buf, st, app.h, cx + 6, my + 31,
						 ML_LIST_W - 12, UA_SEP);
				}
				ga_str_clip(&app, cx + 10, my + 5, msgs[i].subject, 21,
					    sel ? UA_LABEL_ON_BLUE : UA_LABEL);
				ga_str_clip(&app, cx + 10, my + 17,
					    view_mode == ML_VIEW_SENT ? msgs[i].to : msgs[i].from,
					    21, sel ? UA_LABEL_ON_BLUE : UA_LABEL2);
			}
		}

		/* Right reading pane */
		int rx = cx + ML_LIST_W + 10;
		int rw = app.w - rx - 10;
		if (msg_count > 0 && sel_msg >= 0 && sel_msg < msg_count) {
			struct ml_msg *m = &msgs[sel_msg];
			ga_str_clip(&app, rx, GA_TITLE_H + 10, m->subject, rw / 6, UA_LABEL);
			ga_str_clip(&app, rx + 1, GA_TITLE_H + 10, m->subject, rw / 6, UA_LABEL);

			char hdr[64];
			hdr[0] = '\0';
			ml_append(hdr, "From: ", (int)sizeof(hdr));
			ml_append(hdr, m->from, (int)sizeof(hdr));
			ga_str_clip(&app, rx, GA_TITLE_H + 26, hdr, rw / 6, UA_LABEL2);

			hdr[0] = '\0';
			ml_append(hdr, "To:   ", (int)sizeof(hdr));
			ml_append(hdr, m->to, (int)sizeof(hdr));
			ga_str_clip(&app, rx, GA_TITLE_H + 38, hdr, rw / 6, UA_LABEL2);

			ua_hline(app.buf, st, app.h, rx, GA_TITLE_H + 52, rw, UA_SEP);
			draw_wrapped_text(rx, GA_TITLE_H + 62, rw / 6, 20, m->body, UA_LABEL);

			ga_button_state(&app, app.w - 84, app.h - 52, 74, 20, "Reply",
					GA_BTN_NORMAL, 0);
		} else {
			ga_str(&app, rx, GA_TITLE_H + 40, "Select a message to read.", UA_LABEL3);
		}
	}

	/* Bottom status bar */
	int fy = app.h - 22;
	ga_rect(&app, 0, fy, app.w, 22, UA_STATUS_BAR);
	ua_hline(app.buf, st, app.h, 0, fy, app.w, UA_SEP);
	ga_str_clip(&app, 10, fy + 7, status_msg, (app.w - 20) / 6, UA_LABEL2);
}

/* ── click handling ── */

static void handle_click(int lx, int ly)
{
	/* Left sidebar */
	if (lx < ML_SIDE_W) {
		for (int i = 0; i < 3; i++) {
			int ny = GA_TITLE_H + 10 + i * 28;
			if (ga_in(lx, ly, 8, ny, ML_SIDE_W - 16, 22)) {
				view_mode = i;
				if (i != ML_VIEW_COMPOSE)
					ml_load_folder(i);
				return;
			}
		}
		if (ga_in(lx, ly, 8, GA_TITLE_H + 106, ML_SIDE_W - 16, 20)) {
			if (view_mode != ML_VIEW_COMPOSE)
				ml_load_folder(view_mode);
			ml_copy(status_msg, "Refreshed /export/mail/", (int)sizeof(status_msg));
			return;
		}
		return;
	}

	int cx = ML_SIDE_W + 1;
	int cw = app.w - cx;

	if (view_mode == ML_VIEW_COMPOSE) {
		int fx = cx + 12;
		int fw = cw - 24;
		if (ga_in(lx, ly, fx + 54, GA_TITLE_H + 26, fw - 54, 20)) {
			cmp_field = 0;
			return;
		}
		if (ga_in(lx, ly, fx + 54, GA_TITLE_H + 52, fw - 54, 20)) {
			cmp_field = 1;
			return;
		}
		if (ga_in(lx, ly, fx, GA_TITLE_H + 94, fw, 174)) {
			cmp_field = 2;
			return;
		}
		int by = app.h - 56;
		if (ga_in(lx, ly, fx, by, 108, 22)) {
			ml_send_message(0);
			return;
		}
		if (ga_in(lx, ly, fx + 116, by, 118, 22)) {
			ml_send_message(1);
			return;
		}
		if (ga_in(lx, ly, fx + 242, by, 72, 22)) {
			cmp_body[0] = '\0';
			return;
		}
		return;
	}

	/* Message list selection */
	if (ga_in(lx, ly, cx, GA_TITLE_H + 26, ML_LIST_W, app.h - GA_TITLE_H - 48)) {
		int idx = (ly - (GA_TITLE_H + 26)) / 34;
		if (idx >= 0 && idx < msg_count)
			sel_msg = idx;
		return;
	}

	/* Reply button */
	if (ga_in(lx, ly, app.w - 84, app.h - 52, 74, 20) &&
	    msg_count > 0 && sel_msg < msg_count) {
		ml_copy(cmp_to, msgs[sel_msg].from, (int)sizeof(cmp_to));
		cmp_subj[0] = '\0';
		ml_append(cmp_subj, "Re: ", (int)sizeof(cmp_subj));
		ml_append(cmp_subj, msgs[sel_msg].subject, (int)sizeof(cmp_subj));
		cmp_body[0] = '\0';
		cmp_field = 2;
		view_mode = ML_VIEW_COMPOSE;
	}
}

static void ml_edit_active(int ch)
{
	char *buf = cmp_field == 0 ? cmp_to : (cmp_field == 1 ? cmp_subj : cmp_body);
	int cap = cmp_field == 0 ? (int)sizeof(cmp_to)
		: (cmp_field == 1 ? (int)sizeof(cmp_subj) : (int)sizeof(cmp_body));
	int len = ga_strlen(buf);

	if (ch == 8 || ch == 127) {
		if (len > 0) buf[len - 1] = '\0';
	} else if ((ch == '\n' || ch == '\r') && cmp_field == 2) {
		if (len < cap - 1) {
			buf[len] = '\n';
			buf[len + 1] = '\0';
		}
	} else if (ch >= 32 && ch < 127 && len < cap - 1) {
		buf[len] = (char)ch;
		buf[len + 1] = '\0';
	}
}

void _start(void)
{
	ser_puts("[MAIL] starting\n");
	app.stride = ML_W;
	app.buf = ga_surface_pixels(ML_W, ML_H);
	ml_ensure_dirs();
	ml_seed_welcome();
	ml_load_folder(ML_VIEW_INBOX);
	render();
	if (ga_init(&app) != 0) {
		ser_puts("[MAIL] copland not ready\n");
		m4k_exit(1);
	}
	render();
	ga_flip(&app);
	m4k_yield();
	ser_puts("[MAIL] surface ready\n");

	uint32_t prev_btn = 0;

	for (;;) {
		if (ga_dead(&app))
			break;
		int dirty = 0;
		if (ga_theme_changed(&app))
			dirty = 1;

		int32_t mx = 0, my = 0;
		uint32_t mbtn = 0;
		if (ga_mouse(&mx, &my, &mbtn)) {
			if ((mbtn & 1u) && !(prev_btn & 1u)) {
				handle_click((int)mx, (int)my);
				dirty = 1;
			}
			prev_btn = mbtn;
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
			if (ch == 27) {
				ser_puts("[MAIL] exit\n");
				m4k_exit(0);
			}
			if (view_mode == ML_VIEW_COMPOSE) {
				if (ch == '\t') {
					cmp_field = (cmp_field + 1) % 3;
					dirty = 1;
				} else {
					ml_edit_active(ch);
					dirty = 1;
				}
			} else {
				if (ch == 'q') {
					ser_puts("[MAIL] exit\n");
					m4k_exit(0);
				} else if (ch == '1') {
					view_mode = ML_VIEW_INBOX;
					ml_load_folder(ML_VIEW_INBOX);
					dirty = 1;
				} else if (ch == '2') {
					view_mode = ML_VIEW_SENT;
					ml_load_folder(ML_VIEW_SENT);
					dirty = 1;
				} else if (ch == '3' || ch == 'c') {
					view_mode = ML_VIEW_COMPOSE;
					dirty = 1;
				} else if (ch == 'j' || ch == 0x81) {
					if (sel_msg + 1 < msg_count) {
						sel_msg++;
						dirty = 1;
					}
				} else if (ch == 'k' || ch == 0x80) {
					if (sel_msg > 0) {
						sel_msg--;
						dirty = 1;
					}
				}
			}
		}

		if (dirty) {
			render();
			ga_flip(&app);
		}
		m4k_sleep(50);
	}
	m4k_exit(0);
}
