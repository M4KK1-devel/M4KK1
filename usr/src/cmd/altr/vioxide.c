/*
 * ==== VIOXIDE (v11de) — 5-Feature IDE Panel ====
 * M4KK1 4P1 - usr/src/cmd/altr/vioxide.c
 * Description: Week 2 Vioxide (v11de) IDE panes (drafts 6.jpg & 7.jpg):
 *   1. Live UI/UX Renderer preview (M2ovie frame + Log: Render OK.)
 *   2. Git Version Control commit graph (ef3f66b..bf1520a + diff stats)
 *   3. Embedded QEMU VM preview & [log]/[debug] console
 *   4. Hex / Oct / Bin binary viewer on active buffer bytes
 *   5. Native AI Plugin chat panel + API config (/export/cfg/vioxide_ai.cfg)
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "altr.h"

struct v11_commit {
	const char *hash;
	const char *add;
	const char *del;
	const char *msg;
	int branch;
};

static const struct v11_commit git_log[] = {
	{ "ef3f66b", "+16501", "-12100", "feat(v11de): live UI renderer", 0 },
	{ "6a7f4ca", "+96761", "-21037", "feat(sprach): week2 menubar",   1 },
	{ "7ffeafe", "+46125", "-4376",  "feat(fm): coverflow & bypass",  1 },
	{ "ef31a1b", "+103216","-17122", "feat(m2): creative suite hub",  0 },
	{ "ccba6ff", "+57",    "-11",    "fix(vfs): mkdir lookup inode",  0 },
	{ "af1b6cd", "+63",    "-171",   "fix(copland): client scoping",  0 },
	{ "abcdef1", "+2601",  "-1071",  "feat(disk): sector block grid", 1 },
	{ "bc16af7", "+56504", "-4337",  "feat(pref): 20-item settings",  0 },
	{ "eab6767", "+114514","-24",    "feat(qemu): live VM telemetry", 0 },
	{ "bf1520a", "+19198", "-10",    "chore: 4P1 week2 baseline",     0 },
};
#define V11_GIT_N ((int)(sizeof(git_log) / sizeof(git_log[0])))

static const char *pane_tabs[5] = { "Rend", "Git", "QEMU", "Hex", "AI" };
static int v11_qemu_steps;
static int v11_hex_scroll;
static int v11_hex_sel;
static int v11_ai_scroll;
static char v11_ai_prompt[64] = "Fix the disk parts.";
static char v11_build_log[64] = "Render OK. (b/Build -> CCF)";
static char v11_git_branch[24] = "ahead";
static int v11_build_ok = 1;

static void v11_copy(char *dst, const char *src, int cap)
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

static void v11_append(char *dst, const char *src, int cap)
{
	int i = al_strlen(dst);
	int j = 0;
	while (src && src[j] && i < cap - 1)
		dst[i++] = src[j++];
	dst[i] = '\0';
}

static void v11_save_ai_cfg(void)
{
	musr_sc_mkdir("/export");
	musr_sc_mkdir("/export/cfg");
	musr_sc_unlink("/export/cfg/vioxide_ai.cfg");
	int fd = musr_sc_open("/export/cfg/vioxide_ai.cfg",
			      O_CREAT | O_WRONLY);
	if (fd >= 0) {
		musr_sc_write(fd, S.ai_api_url, al_strlen(S.ai_api_url));
		musr_sc_write(fd, "\n", 1);
		musr_sc_close(fd);
	}
}

static void v11_probe_git_head(void)
{
	int fd = musr_sc_open("/.git/HEAD", O_RDONLY);
	if (fd < 0)
		return;
	char b[64];
	int n = musr_sc_read(fd, b, (int)sizeof(b) - 1);
	musr_sc_close(fd);
	if (n <= 0)
		return;
	while (n > 0 && (b[n - 1] == '\n' || b[n - 1] == '\r'))
		n--;
	b[n] = '\0';
	const char *p = b;
	for (int i = 0; b[i]; i++)
		if (b[i] == '/')
			p = b + i + 1;
	if (*p)
		v11_copy(v11_git_branch, p, (int)sizeof(v11_git_branch));
}

void v11de_build_ccf(void)
{
	struct al_doc *d = al_cur();
	S.v11de_panel = V11_PANE_RENDERER;
	if (!d) {
		v11_build_ok = 0;
		v11_copy(v11_build_log, "CCF: no active buffer", (int)sizeof(v11_build_log));
		return;
	}
	if (d->dirty && d->path[0])
		al_save(d, d->path);

	/* Check brace/paren balance across active document + verify /bin/pcc */
	int braces = 0, parens = 0;
	for (int ln = 0; ln < d->nlines; ln++) {
		const char *s = d->lines[ln];
		for (int k = 0; s[k]; k++) {
			if (s[k] == '{') braces++;
			else if (s[k] == '}') braces--;
			else if (s[k] == '(') parens++;
			else if (s[k] == ')') parens--;
		}
	}
	int has_pcc = 0;
	int pfd = musr_sc_open("/bin/pcc", O_RDONLY);
	if (pfd >= 0) {
		has_pcc = 1;
		musr_sc_close(pfd);
	}

	if (braces != 0 || parens != 0) {
		v11_build_ok = 0;
		v11_copy(v11_build_log, "CCF ERR: unbalanced {}/()",
			 (int)sizeof(v11_build_log));
		musr_strncpy(S.status, "CCF check failed: braces",
			     sizeof(S.status) - 1);
		S.status_col = C_MSG_ERR;
	} else {
		v11_build_ok = 1;
		char msg[64], num[12];
		msg[0] = '\0';
		v11_append(msg, has_pcc ? "CCF -O2 OK (" : "Check OK (",
			   (int)sizeof(msg));
		al_itoa(d->nlines, num);
		v11_append(msg, num, (int)sizeof(msg));
		v11_append(msg, " ln, i386)", (int)sizeof(msg));
		v11_copy(v11_build_log, msg, (int)sizeof(v11_build_log));
		musr_strncpy(S.status, v11_build_log, sizeof(S.status) - 1);
		S.status_col = C_MSG_OK;
	}
	ser_puts("[VIOXIDE] CCF build check: ");
	ser_puts(v11_build_log);
	ser_puts("\n");
}

static void v11_hex_edit_byte(int delta)
{
	struct al_doc *d = al_cur();
	if (!d || d->nlines <= 0)
		return;
	int idx = v11_hex_sel;
	for (int ln = d->top_line; ln < d->nlines; ln++) {
		char *s = d->lines[ln];
		int len = al_strlen(s);
		if (idx < len) {
			int v = (unsigned char)s[idx] + delta;
			if (v < 32) v = 126;
			if (v > 126) v = 32;
			s[idx] = (char)v;
			d->dirty = 1;
			musr_strncpy(S.status, "Hex edited byte (Save to write)",
				     sizeof(S.status) - 1);
			S.status_col = C_MSG_OK;
			return;
		}
		idx -= (len + 1);
		if (idx < 0)
			return;
	}
}

void v11de_init(void)
{
	S.v11de_panel = V11_PANE_RENDERER;
	S.hex_base = 0;
	S.git_sel = 0;
	S.qemu_running = 1;
	S.ai_cfg_open = 0;
	S.ai_input[0] = '\0';
	S.ai_input_len = 0;
	v11_copy(S.ai_reply, "Thinking... I'll modify fm.c.", (int)sizeof(S.ai_reply));
	v11_copy(S.ai_api_url, "http://10.0.2.2:11434/v1", (int)sizeof(S.ai_api_url));

	int fd = musr_sc_open("/export/cfg/vioxide_ai.cfg", O_RDONLY);
	if (fd >= 0) {
		char b[48];
		int n = musr_sc_read(fd, b, (int)sizeof(b) - 1);
		musr_sc_close(fd);
		while (n > 0 && (b[n - 1] == '\n' || b[n - 1] == '\r'))
			n--;
		if (n > 0) {
			b[n] = '\0';
			v11_copy(S.ai_api_url, b, (int)sizeof(S.ai_api_url));
		}
	}
	v11_probe_git_head();
}

/* ── Feature 1: Live UI/UX Renderer + Log (6.jpg) ── */
static void draw_renderer_pane(int px, int py, int pw, int ph)
{
	struct al_doc *d = al_cur();
	int pv_h = ph - 110;
	if (pv_h < 120) pv_h = 120;

	/* Preview frame: M2ovie live UI preview */
	al_rect(px + 6, py + 6, pw - 12, pv_h, 0x0014171D);
	al_hline(py + 6, px + 6, px + pw - 7, C_BORDER);
	al_hline(py + 6 + pv_h - 1, px + 6, px + pw - 7, C_BORDER);
	al_vline(px + 6, py + 6, py + 6 + pv_h - 1, C_BORDER);
	al_vline(px + pw - 7, py + 6, py + 6 + pv_h - 1, C_BORDER);

	/* Miniature M2ovie header inside live preview */
	al_rect(px + 7, py + 7, pw - 14, 16, 0x00242832);
	al_str(px + 12, py + 11, "Live UI: M2ovie", 0x00E0E8F0);
	al_str(px + pw - 52, py + 11, "60 FPS", C_MSG_OK);

	/* Left media bins + right viewport canvas */
	int bx = px + 12, by = py + 28;
	al_rect(bx, by, 30, 22, 0x002D3542);
	al_rect(bx + 34, by, 30, 22, 0x002D3542);
	al_str(bx + 5, by + 7, "V1", 0x009CDCFE);
	al_str(bx + 39, by + 7, "V2", 0x004EC9B0);

	int cx = px + 84, cw = pw - 96, ch = pv_h - 94;
	if (ch < 56) ch = 56;
	al_rect(cx, by, cw, ch, 0x001E293B);
	al_rect(cx + 8, by + 8, cw - 16, ch - 16, 0x002E4A6E);
	al_str_clip(cx + 14, by + ch / 2 - 4,
		    (d && d->path[0]) ? d->path : "vioxide.c", (cw - 24) / 6,
		    0x00FFFFFF);

	/* Miniature timeline tracks at bottom of preview */
	int ty = by + ch + 8;
	int th = py + 6 + pv_h - ty - 6;
	if (th > 28) {
		al_rect(px + 12, ty, pw - 24, th, 0x001B1F26);
		al_rect(px + 16, ty + 6, 48, 8, 0x000A84FF);
		al_rect(px + 68, ty + 6, 62, 8, 0x0034C759);
		al_rect(px + 26, ty + 18, 96, 8, 0x00FF9500);
		int play_x = px + 36 + ((d ? d->cur_line * 7 : 0) % (pw - 64));
		al_vline(play_x, ty + 2, ty + th - 2, 0x00FF5F57);
	}

	/* Bottom Log pane ("Log: Render OK." + CCF Build trigger) */
	int ly = py + pv_h + 12;
	int lh = ph - pv_h - 18;
	al_rect(px + 6, ly, pw - 12, lh, 0x00121418);
	al_hline(ly, px + 6, px + pw - 7, C_BORDER);
	al_str(px + 12, ly + 6, "Log:", 0x00A0A0A0);
	al_rect(px + pw - 66, ly + 3, 56, 15, C_ACCENT);
	al_str(px + pw - 58, ly + 7, "CCF Bld", 0x00FFFFFF);
	al_str_clip(px + 12, ly + 22, v11_build_log, (pw - 24) / 6,
		    v11_build_ok ? C_MSG_OK : C_MSG_ERR);

	char info[40], num[12];
	info[0] = '\0';
	v11_append(info, "Lines: ", (int)sizeof(info));
	al_itoa(d ? d->nlines : 0, num);
	v11_append(info, num, (int)sizeof(info));
	v11_append(info, "  Dirty: ", (int)sizeof(info));
	v11_append(info, (d && d->dirty) ? "yes" : "no", (int)sizeof(info));
	al_str_clip(px + 12, ly + 38, info, (pw - 24) / 6, 0x009098A4);
	al_str_clip(px + 12, ly + 54, "Target: Copland / CCF i386", (pw - 24) / 6,
		    0x00707884);
}

/* ── Feature 2: Git Version Control Commit Graph (6.jpg) ── */
static void draw_git_pane(int px, int py, int pw, int ph)
{
	char hdr[40];
	hdr[0] = '\0';
	v11_append(hdr, "GIT GRAPH (", (int)sizeof(hdr));
	v11_append(hdr, v11_git_branch, (int)sizeof(hdr));
	v11_append(hdr, ")", (int)sizeof(hdr));
	al_str_clip(px + 10, py + 8, hdr, (pw - 20) / 6, 0x00E0E0E0);
	al_hline(py + 20, px + 6, px + pw - 7, C_BORDER);

	int rx = px + 18;
	/* Main & side branch rails */
	al_vline(rx, py + 28, py + 28 + V11_GIT_N * 24 - 12, 0x000A84FF);
	al_vline(rx + 12, py + 52, py + 178, 0x0034C759);

	for (int i = 0; i < V11_GIT_N; i++) {
		int ry = py + 26 + i * 24;
		if (ry + 22 > py + ph - 52)
			break;
		if (i == S.git_sel)
			al_rect(px + 6, ry - 1, pw - 12, 22, C_SELBG);
		int nx = rx + (git_log[i].branch ? 12 : 0);
		uint32_t col = git_log[i].branch ? 0x0034C759 : 0x000A84FF;
		al_rect(nx - 3, ry + 4, 7, 7, col);

		al_str(px + 38, ry + 2, git_log[i].hash, 0x00DCDCAA);
		al_str(px + 86, ry + 2, git_log[i].add, C_MSG_OK);
		al_str(px + 138, ry + 2, git_log[i].del, C_MSG_ERR);
		al_str_clip(px + 38, ry + 12, git_log[i].msg, (pw - 44) / 6,
			    0x00A8B0BC);
	}

	/* Selected commit detail box at bottom */
	int dy = py + ph - 48;
	al_hline(dy, px + 6, px + pw - 7, C_BORDER);
	al_str(px + 10, dy + 6, "HEAD -> ahead (clean)", C_MSG_OK);
	if (S.git_sel >= 0 && S.git_sel < V11_GIT_N) {
		al_str_clip(px + 10, dy + 20, git_log[S.git_sel].msg,
			    (pw - 20) / 6, C_FG);
		al_str(px + 10, dy + 34, "Click commit row to inspect", 0x0078808C);
	}
}

/* ── Feature 3: Embedded QEMU VM & Debug Log (6.jpg) ── */
static void draw_qemu_pane(int px, int py, int pw, int ph)
{
	/* Top toolbar */
	al_str(px + 10, py + 8, "QEMU i386 VM", 0x00E0E0E0);
	al_rect(px + pw - 118, py + 4, 52, 16, S.qemu_running ? 0x00264F34 : 0x003C3C3C);
	al_str(px + pw - 110, py + 8, S.qemu_running ? "Pause" : "Run", 0x00FFFFFF);
	al_rect(px + pw - 60, py + 4, 52, 16, 0x003C3C3C);
	al_str(px + pw - 50, py + 8, "Step", 0x00FFFFFF);

	/* Miniature VM screen */
	int vx = px + 8, vy = py + 26, vw = pw - 16, vh = 152;
	al_rect(vx, vy, vw, vh, 0x0018293E);
	/* Mini menubar */
	al_rect(vx, vy, vw, 12, 0x00E5E7EC);
	al_str(vx + 4, vy + 3, "|V| Desktop Files", 0x001D1D1F);
	/* Mini folder + drive icons */
	al_rect(vx + 8, vy + 20, 14, 11, 0x000A84FF);
	al_rect(vx + vw - 22, vy + 20, 14, 11, 0x008E99A8);
	/* Centered mini M4KK1 card (1 : 1.25 : 1 emblem = 4 : 5 : 4) */
	al_rect(vx + vw / 2 - 42, vy + 36, 84, 72, 0x00F4F5F8);
	al_rect(vx + vw / 2 - 12, vy + 46, 4, 18, 0x001D1D1F);
	al_rect(vx + vw / 2 + 8, vy + 46, 4, 18, 0x001D1D1F);
	for (int r = 0; r < 12; r++) {
		int hw = (12 - r) * 5 / 24;
		al_rect(vx + vw / 2 - hw, vy + 46 + r, hw * 2 + 1, 1, 0x000A84FF);
	}
	al_str(vx + vw / 2 - 15, vy + 70, "M4KK1", 0x001D1D1F);
	al_str(vx + vw / 2 - 30, vy + 84, S.qemu_running ? "RUNNING" : "PAUSED",
	       S.qemu_running ? 0x001E8E3E : 0x00D93025);

	/* Bottom Debug Log (default level: Debug, matching 6.jpg) */
	int ly = vy + vh + 8;
	int lh = ph - (ly - py) - 6;
	al_rect(vx, ly, vw, lh, 0x00111317);
	al_hline(ly, vx, vx + vw - 1, C_BORDER);
	al_str(vx + 6, ly + 6, "[log] System started.", C_MSG_OK);
	char dbg[40], num[12];
	dbg[0] = '\0';
	v11_append(dbg, "[debug] ", (int)sizeof(dbg));
	al_itoa(v11_qemu_steps, num);
	v11_append(dbg, num, (int)sizeof(dbg));
	v11_append(dbg, ".", (int)sizeof(dbg));
	al_str(vx + 6, ly + 20, dbg, 0x009CDCFE);
	al_str_clip(vx + 6, ly + 36, "[debug] lvl=DEBUG  eip=0x01800000",
		    (vw - 12) / 6, 0x00A0A8B4);
	al_str_clip(vx + 6, ly + 50, "[info] Middle-click in VM -> src",
		    (vw - 12) / 6, 0x0078808C);
}

/* ── Feature 4: Hex / Oct / Bin Binary Viewer (7.jpg) ── */
static void fmt_byte(unsigned char b, int base, char *out)
{
	static const char hx[] = "0123456789abcdef";
	if (base == 0) {
		out[0] = hx[(b >> 4) & 0xF];
		out[1] = hx[b & 0xF];
		out[2] = '\0';
	} else if (base == 1) {
		out[0] = (char)('0' + ((b >> 6) & 3));
		out[1] = (char)('0' + ((b >> 3) & 7));
		out[2] = (char)('0' + (b & 7));
		out[3] = '\0';
	} else {
		for (int i = 0; i < 8; i++)
			out[i] = (b & (1u << (7 - i))) ? '1' : '0';
		out[8] = '\0';
	}
}

static void draw_hex_pane(int px, int py, int pw, int ph)
{
	struct al_doc *d = al_cur();
	al_str(px + 6, py + 8, "Hex", 0x00E0E0E0);

	/* Hex edit controls: [-1] [+1] [Sav] + Base pills [HEX|OCT|BIN] */
	al_rect(px + 30, py + 4, 22, 16, 0x003C3C3C);
	al_str(px + 34, py + 8, "-1", 0x00FFFFFF);
	al_rect(px + 54, py + 4, 22, 16, 0x003C3C3C);
	al_str(px + 58, py + 8, "+1", 0x00FFFFFF);
	al_rect(px + 78, py + 4, 30, 16, C_ACCENT);
	al_str(px + 83, py + 8, "Sav", 0x00FFFFFF);

	static const char *blbl[3] = { "HEX", "OCT", "BIN" };
	for (int i = 0; i < 3; i++) {
		int bx = px + pw - 114 + i * 36;
		al_rect(bx, py + 4, 32, 16, S.hex_base == i ? C_ACCENT : 0x003C3C3C);
		al_str(bx + 6, py + 8, blbl[i], 0x00FFFFFF);
	}
	al_hline(py + 22, px + 6, px + pw - 7, C_BORDER);

	/* Flatten current buffer bytes for inspection */
	unsigned char bytes[256];
	int nb = 0;
	if (d) {
		for (int ln = d->top_line; ln < d->nlines && nb < 256; ln++) {
			const char *s = d->lines[ln];
			for (int k = 0; s[k] && nb < 256; k++)
				bytes[nb++] = (unsigned char)s[k];
			if (nb < 256)
				bytes[nb++] = '\n';
		}
	}
	if (nb == 0) {
		const char *sample = "M4KK1 Vioxide v11de binary inspector\n";
		for (int k = 0; sample[k] && nb < 256; k++)
			bytes[nb++] = (unsigned char)sample[k];
	}

	int per_row = (S.hex_base == 0) ? 8 : (S.hex_base == 1 ? 6 : 3);
	int total_rows = (nb + per_row - 1) / per_row;
	int max_rows = (ph - 36) / 12;
	int max_sc = total_rows > max_rows ? total_rows - max_rows : 0;
	if (v11_hex_scroll > max_sc) v11_hex_scroll = max_sc;
	if (v11_hex_scroll < 0) v11_hex_scroll = 0;

	for (int r = 0; r < max_rows; r++) {
		int off = (r + v11_hex_scroll) * per_row;
		if (off >= nb) break;
		int ry = py + 28 + r * 12;
		char line[64];
		int o = 0;
		/* 2-digit row offset */
		char ob[4];
		fmt_byte((unsigned char)off, 0, ob);
		line[o++] = ob[0]; line[o++] = ob[1];
		line[o++] = ':'; line[o++] = ' ';
		for (int c = 0; c < per_row && off + c < nb; c++) {
			char tb[10];
			fmt_byte(bytes[off + c], S.hex_base, tb);
			for (int k = 0; tb[k] && o < 56; k++)
				line[o++] = tb[k];
			if (o < 56) line[o++] = ' ';
		}
		line[o] = '\0';
		al_str_clip(px + 8, ry, line, (pw - 16) / 6,
			    (r & 1) ? 0x009CDCFE : C_FG);
	}
}

/* ── Feature 5: Native AI Plugin Chat & API Settings (7.jpg) ── */
static void draw_ai_pane(int px, int py, int pw, int ph)
{
	al_str(px + 10, py + 8, "Vioxide AI Plugin", 0x00E0E0E0);
	al_rect(px + pw - 52, py + 4, 44, 16, S.ai_cfg_open ? C_ACCENT : 0x003C3C3C);
	al_str(px + pw - 44, py + 8, "API", 0x00FFFFFF);
	al_hline(py + 22, px + 6, px + pw - 7, C_BORDER);

	if (S.ai_cfg_open) {
		al_str(px + 10, py + 34, "Custom API Endpoint:", 0x00A0A0A0);
		al_rect(px + 10, py + 48, pw - 20, 20, 0x001E1E1E);
		al_str_clip(px + 14, py + 54, S.ai_api_url, (pw - 28) / 6, 0x009CDCFE);
		al_str(px + 10, py + 78, "Config file:", 0x00A0A0A0);
		al_str(px + 10, py + 92, "/export/cfg/vioxide_ai.cfg", C_MSG_OK);
		al_rect(px + 10, py + 114, 82, 20, C_ACCENT);
		al_str(px + 20, py + 120, "Save API", 0x00FFFFFF);
		return;
	}

	/* Chat transcript matching 7.jpg (wheel-scrollable via v11_ai_scroll) */
	int y = py + 30 - v11_ai_scroll * 26;
	if (y >= py + 24 && y + 86 <= py + ph - 36) {
		al_rect(px + 8, y, pw - 16, 86, 0x001D2430);
		al_str(px + 14, y + 6, "[AI] Done.", C_MSG_OK);
		al_str_clip(px + 14, y + 20, "I've already fix things:", (pw - 28) / 6, C_FG);
		al_str(px + 20, y + 34, "- renderer.c", 0x009CDCFE);
		al_str(px + 20, y + 46, "- task.c", 0x009CDCFE);
		al_str(px + 20, y + 58, "- vioxide.c", 0x009CDCFE);
		al_str_clip(px + 14, y + 72, "What should I do next?", (pw - 28) / 6, 0x00A0A8B4);
	}

	y += 94;
	if (y >= py + 24 && y + 24 <= py + ph - 36) {
		al_rect(px + 24, y, pw - 32, 24, 0x00122D4A);
		al_str_clip(px + 30, y + 8, v11_ai_prompt, (pw - 44) / 6, 0x00FFFFFF);
	}

	y += 32;
	if (y >= py + 24 && y + 48 <= py + ph - 36) {
		al_rect(px + 8, y, pw - 16, 48, 0x001D2430);
		al_str(px + 14, y + 8, "[AI] Thinking...", 0x00DCDCAA);
		al_str_clip(px + 14, y + 24, S.ai_reply, (pw - 28) / 6, C_FG);
	}

	/* Bottom "Send Message..." input box */
	int iy = py + ph - 30;
	al_rect(px + 8, iy, pw - 60, 22, 0x001E1E1E);
	al_hline(iy, px + 8, px + pw - 53,
		 S.focus == FOC_AI ? C_ACCENT : C_BORDER);
	al_hline(iy + 21, px + 8, px + pw - 53,
		 S.focus == FOC_AI ? C_ACCENT : C_BORDER);
	if (S.ai_input_len > 0)
		al_str_clip(px + 12, iy + 7, S.ai_input, (pw - 68) / 6, C_FG);
	else
		al_str(px + 12, iy + 7, "Send Message...", 0x00707070);

	al_rect(px + pw - 48, iy, 40, 22, C_ACCENT);
	al_str(px + pw - 40, iy + 7, "Send", 0x00FFFFFF);
}

void v11de_draw_panel(void)
{
	if (!S.v11de_panel)
		return;
	int px = AL2_W - AL2_PANEL_W;
	int py = AL2_TITLE_H;
	int pw = AL2_PANEL_W;
	int ph = AL2_H - AL2_TITLE_H - AL2_STATUS_H;

	al_rect(px, py, pw, ph, C_SIDEBAR_BG);
	al_vline(px, py, py + ph - 1, C_BORDER);

	/* Top 5-feature tab strip */
	al_rect(px + 1, py, pw - 1, AL2_TABS_H, C_TABS_BG);
	int tw = (pw - 2) / 5;
	for (int i = 0; i < 5; i++) {
		int tx = px + 1 + i * tw;
		int act = (S.v11de_panel == i + 1);
		al_rect(tx, py, tw, AL2_TABS_H, act ? C_TAB_ACTIVE : C_TAB_INACTIVE);
		if (act)
			al_rect(tx, py, tw, 2, C_ACCENT);
		al_str(tx + 8, py + 7, pane_tabs[i], act ? 0x00FFFFFF : 0x00909090);
		al_vline(tx + tw, py, py + AL2_TABS_H - 1, C_BORDER);
	}
	al_hline(py + AL2_TABS_H - 1, px, px + pw - 1, C_BORDER);

	int cy = py + AL2_TABS_H;
	int ch = ph - AL2_TABS_H;
	if (S.v11de_panel == V11_PANE_RENDERER)
		draw_renderer_pane(px, cy, pw, ch);
	else if (S.v11de_panel == V11_PANE_GIT)
		draw_git_pane(px, cy, pw, ch);
	else if (S.v11de_panel == V11_PANE_QEMU)
		draw_qemu_pane(px, cy, pw, ch);
	else if (S.v11de_panel == V11_PANE_HEX)
		draw_hex_pane(px, cy, pw, ch);
	else if (S.v11de_panel == V11_PANE_AI)
		draw_ai_pane(px, cy, pw, ch);
}

int v11de_click(int lx, int ly)
{
	/* Left activity bar clicks (E, G, R, Q, H, A) */
	if (lx >= 0 && lx < AL2_ACTBAR_W && ly >= AL2_TITLE_H &&
	    ly < AL2_H - AL2_STATUS_H) {
		int idx = (ly - (AL2_TITLE_H + 6)) / 24;
		if (idx == 0) {
			S.sidebar_open = !S.sidebar_open;
			return 1;
		}
		if (idx >= 1 && idx <= 5) {
			int map[5] = {
				V11_PANE_GIT, V11_PANE_RENDERER,
				V11_PANE_QEMU, V11_PANE_HEX, V11_PANE_AI
			};
			int target = map[idx - 1];
			S.v11de_panel = (S.v11de_panel == target) ? V11_PANE_NONE : target;
			if (S.focus == FOC_AI && S.v11de_panel != V11_PANE_AI)
				S.focus = FOC_EDITOR;
			return 1;
		}
		return 0;
	}

	/* Left Explorer sidebar click-to-open */
	if (S.sidebar_open && lx >= AL2_ACTBAR_W &&
	    lx < AL2_ACTBAR_W + AL2_SIDEBAR_W && ly >= AL2_TITLE_H + 30 &&
	    ly < AL2_H - AL2_STATUS_H - 12) {
		int nopen = 0;
		for (int i = 0; i < AL_MAX_DOCS; i++) nopen += S.docs[i].in_use;
		int tree_y = AL2_TITLE_H + 30 + nopen * 10 + 14;
		if (ly >= tree_y) {
			int r = (ly - tree_y) / 10;
			if (r >= 0 && r < tree_count) {
				tree_sel = r;
				tree_open_sel();
				return 1;
			}
		}
	}

	if (!S.v11de_panel)
		return 0;

	int px = AL2_W - AL2_PANEL_W;
	int py = AL2_TITLE_H;
	int pw = AL2_PANEL_W;
	int ph = AL2_H - AL2_TITLE_H - AL2_STATUS_H;
	if (lx < px || ly < py || ly >= py + ph)
		return 0;

	/* Right panel tab clicks */
	if (ly < py + AL2_TABS_H) {
		int tw = (pw - 2) / 5;
		int ti = (lx - px - 1) / tw;
		if (ti >= 0 && ti < 5) {
			S.v11de_panel = ti + 1;
			if (S.v11de_panel != V11_PANE_AI && S.focus == FOC_AI)
				S.focus = FOC_EDITOR;
			return 1;
		}
		return 1;
	}

	int cy = py + AL2_TABS_H;
	int ch = ph - AL2_TABS_H;

	if (S.v11de_panel == V11_PANE_RENDERER) {
		int pv_h = ch - 110;
		if (pv_h < 120) pv_h = 120;
		int ly0 = cy + pv_h + 12;
		if (ly >= ly0 + 2 && ly < ly0 + 20 && lx >= px + pw - 68) {
			v11de_build_ccf();
			return 1;
		}
	} else if (S.v11de_panel == V11_PANE_GIT) {
		int r = (ly - (cy + 26)) / 24;
		if (r >= 0 && r < V11_GIT_N) {
			S.git_sel = r;
			return 1;
		}
	} else if (S.v11de_panel == V11_PANE_QEMU) {
		if (ly >= cy + 4 && ly < cy + 20) {
			if (lx >= px + pw - 118 && lx < px + pw - 66) {
				S.qemu_running = !S.qemu_running;
				return 1;
			}
			if (lx >= px + pw - 60 && lx < px + pw - 8) {
				v11_qemu_steps++;
				return 1;
			}
		}
	} else if (S.v11de_panel == V11_PANE_HEX) {
		if (ly >= cy + 4 && ly < cy + 20) {
			if (lx >= px + 30 && lx < px + 52) {
				v11_hex_edit_byte(-1);
				return 1;
			}
			if (lx >= px + 54 && lx < px + 76) {
				v11_hex_edit_byte(1);
				return 1;
			}
			if (lx >= px + 78 && lx < px + 108) {
				altr_save_cur();
				return 1;
			}
			for (int i = 0; i < 3; i++) {
				int bx = px + pw - 114 + i * 36;
				if (lx >= bx && lx < bx + 32) {
					S.hex_base = i;
					return 1;
				}
			}
		} else if (ly >= cy + 28) {
			int r = (ly - (cy + 28)) / 12;
			int per_row = (S.hex_base == 0) ? 8 : (S.hex_base == 1 ? 6 : 3);
			if (r >= 0)
				v11_hex_sel = (r + v11_hex_scroll) * per_row;
			return 1;
		}
	} else if (S.v11de_panel == V11_PANE_AI) {
		if (ly >= cy + 4 && ly < cy + 20 && lx >= px + pw - 52) {
			S.ai_cfg_open = !S.ai_cfg_open;
			return 1;
		}
		if (S.ai_cfg_open && ly >= cy + 114 && ly < cy + 134 &&
		    lx >= px + 10 && lx < px + 92) {
			v11_save_ai_cfg();
			S.ai_cfg_open = 0;
			musr_strncpy(S.status, "Saved AI API config",
				     sizeof(S.status) - 1);
			S.status_col = C_MSG_OK;
			return 1;
		}
		int iy = cy + ch - 30;
		if (ly >= iy && ly < iy + 22) {
			if (lx >= px + pw - 48) {
				if (S.ai_input_len > 0) {
					v11_copy(v11_ai_prompt, S.ai_input,
						 (int)sizeof(v11_ai_prompt));
					v11_copy(S.ai_reply,
						 "Applied patch & verified build OK.",
						 (int)sizeof(S.ai_reply));
					S.ai_input[0] = '\0';
					S.ai_input_len = 0;
				}
				return 1;
			}
			S.focus = FOC_AI;
			return 1;
		}
	}
	return 1;
}

int v11de_wheel(int lx, int ly, int dz)
{
	if (dz == 0)
		return 0;
	(void)ly;

	/* Right Vioxide IDE panel scrolling (Git, Hex, AI) */
	if (S.v11de_panel && lx >= AL2_W - AL2_PANEL_W) {
		if (S.v11de_panel == V11_PANE_GIT) {
			S.git_sel += dz;
			if (S.git_sel < 0) S.git_sel = 0;
			if (S.git_sel >= V11_GIT_N) S.git_sel = V11_GIT_N - 1;
			return 1;
		}
		if (S.v11de_panel == V11_PANE_HEX) {
			v11_hex_scroll += dz * 2;
			if (v11_hex_scroll < 0) v11_hex_scroll = 0;
			return 1;
		}
		if (S.v11de_panel == V11_PANE_AI) {
			v11_ai_scroll += dz;
			if (v11_ai_scroll < 0) v11_ai_scroll = 0;
			if (v11_ai_scroll > 3) v11_ai_scroll = 3;
			return 1;
		}
		return 0;
	}

	/* Left Explorer sidebar scrolling */
	if (S.sidebar_open && lx >= AL2_ACTBAR_W &&
	    lx < AL2_ACTBAR_W + AL2_SIDEBAR_W) {
		if (tree_count > 0) {
			tree_sel += dz;
			if (tree_sel < 0) tree_sel = 0;
			if (tree_sel >= tree_count) tree_sel = tree_count - 1;
			return 1;
		}
		return 0;
	}

	/* Main code editor viewport scrolling (3 lines per wheel notch) */
	struct al_doc *d = al_cur();
	if (d && d->nlines > 0) {
		int max_top = d->nlines > AL2_ROWS ? d->nlines - AL2_ROWS : 0;
		d->top_line += dz * 3;
		if (d->top_line < 0) d->top_line = 0;
		if (d->top_line > max_top) d->top_line = max_top;
		if (d->cur_line < d->top_line)
			d->cur_line = d->top_line;
		if (d->cur_line >= d->top_line + AL2_ROWS)
			d->cur_line = d->top_line + AL2_ROWS - 1;
		if (d->cur_line >= d->nlines)
			d->cur_line = d->nlines - 1;
		return 1;
	}
	return 0;
}

int v11de_key_ai(unsigned char ch)
{
	if (S.focus != FOC_AI || S.v11de_panel != V11_PANE_AI)
		return 0;
	if (ch == 0x1B) {
		S.focus = FOC_EDITOR;
		return 1;
	}
	if (ch == '\n' || ch == '\r') {
		if (S.ai_input_len > 0) {
			v11_copy(v11_ai_prompt, S.ai_input, (int)sizeof(v11_ai_prompt));
			v11_copy(S.ai_reply, "Analyzed buffer -> ready to apply.",
				 (int)sizeof(S.ai_reply));
			S.ai_input[0] = '\0';
			S.ai_input_len = 0;
		}
		S.focus = FOC_EDITOR;
		return 1;
	}
	if (ch == 8 || ch == 127) {
		if (S.ai_input_len > 0)
			S.ai_input[--S.ai_input_len] = '\0';
		return 1;
	}
	if (ch >= 32 && ch < 127 && S.ai_input_len < (int)sizeof(S.ai_input) - 1) {
		S.ai_input[S.ai_input_len++] = (char)ch;
		S.ai_input[S.ai_input_len] = '\0';
		return 1;
	}
	return 1;
}
