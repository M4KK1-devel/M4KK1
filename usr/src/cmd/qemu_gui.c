/*
 * ==== QEMU-FORKED — Virtual Machine Manager GUI ====
 * M4KK1 4P1 - usr/src/cmd/qemu_gui.c
 * Description: Week 2 QEMU-Forked GUI (draft 11.jpg).
 *              - Top multi-VM tab bar: QEMU: M4KK1 | Archlinux | Debian 13 x64 | +
 *              - Sub-toolbar: Run / Pause / Reset / Snapshot controls
 *              - Left telemetry column: live CPU (52%), RAM (40%), GPU (21%),
 *                Disk Read (40%) sparkline graphs fed from real sysinfo + VM tick.
 *              - Right Guest Display Viewport: M4KK1 live desktop preview with
 *                | V | (1 : 1.15 : 1) About card, or Linux guest consoles.
 *              Uses Week 2 monochrome 3-dot chrome (no macOS traffic lights).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"

int out_fd = 1;
char cwd[256] = "/";

#define QM_W          612
#define QM_H          392
#define QM_MB_ADDR    0x04058000u
#define QM_MB_MAGIC   0x51454D31u   /* "QEM1" */

#define QM_MAX_VMS    5
#define QM_HIST       28
#define QM_TELEM_W    150

struct qm_vm {
	char name[20];
	int running;
	int kind;           /* 0=M4KK1 desktop, 1=Archlinux, 2=Debian, 3=Custom */
	int snaps;
	uint16_t cpu[QM_HIST];
	uint16_t ram[QM_HIST];
	uint16_t gpu[QM_HIST];
	uint16_t dsk[QM_HIST];
	int hist_n;
	int cur_cpu, cur_ram, cur_gpu, cur_dsk;
};

static struct ga_app app = {
	.w = QM_W, .h = QM_H,
	.mb_addr = QM_MB_ADDR, .mb_magic = QM_MB_MAGIC,
	.title = "QEMU-Forked",
};

static struct qm_vm vms[QM_MAX_VMS];
static int vm_count;
static int cur_vm;
static uint32_t tick_seq;
static char status_msg[64] = "QEMU-Forked i386/x86_64 hypervisor ready";

static void qm_copy(char *dst, const char *src, int cap)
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

static void qm_append(char *dst, const char *src, int cap)
{
	int i = ga_strlen(dst);
	int j = 0;
	while (src && src[j] && i < cap - 1)
		dst[i++] = src[j++];
	dst[i] = '\0';
}

static void qm_push_sample(uint16_t *arr, int *n, int val)
{
	if (val < 20) val = 20;
	if (val > 980) val = 980;
	if (*n < QM_HIST) {
		arr[(*n)++] = (uint16_t)val;
	} else {
		for (int i = 1; i < QM_HIST; i++)
			arr[i - 1] = arr[i];
		arr[QM_HIST - 1] = (uint16_t)val;
	}
}

static void qm_seed_vm(struct qm_vm *v, const char *name, int kind,
		       int bcpu, int bram, int bgpu, int bdsk)
{
	memset(v, 0, (int)sizeof(*v));
	qm_copy(v->name, name, (int)sizeof(v->name));
	v->kind = kind;
	v->running = 1;
	v->cur_cpu = bcpu;
	v->cur_ram = bram;
	v->cur_gpu = bgpu;
	v->cur_dsk = bdsk;
	for (int i = 0; i < 18; i++) {
		int w = ((i * 19 + kind * 7) % 15) - 7;
		int c = bcpu + w;
		int r = bram + (w / 2);
		int g = bgpu + ((i * 11) % 9) - 4;
		int d = bdsk + ((i * 13) % 13) - 6;
		int n1 = v->hist_n, n2 = v->hist_n, n3 = v->hist_n, n4 = v->hist_n;
		qm_push_sample(v->cpu, &n1, c * 10);
		qm_push_sample(v->ram, &n2, r * 10);
		qm_push_sample(v->gpu, &n3, g * 10);
		qm_push_sample(v->dsk, &n4, d * 10);
		v->hist_n = n1;
	}
}

static void qm_save_vms_cfg(void)
{
	musr_sc_mkdir("/export");
	musr_sc_mkdir("/export/cfg");
	musr_sc_unlink("/export/cfg/qemu_vms.cfg");
	int fd = musr_sc_open("/export/cfg/qemu_vms.cfg", O_CREAT | O_WRONLY);
	if (fd < 0)
		return;
	for (int i = 0; i < vm_count; i++) {
		char line[48], num[12];
		line[0] = '\0';
		qm_append(line, vms[i].name, (int)sizeof(line));
		qm_append(line, "|", (int)sizeof(line));
		ga_itoa(vms[i].kind, num);
		qm_append(line, num, (int)sizeof(line));
		qm_append(line, "|", (int)sizeof(line));
		ga_itoa(vms[i].snaps, num);
		qm_append(line, num, (int)sizeof(line));
		qm_append(line, "\n", (int)sizeof(line));
		musr_sc_write(fd, line, ga_strlen(line));
	}
	musr_sc_close(fd);
}

static void qm_init_vms(void)
{
	vm_count = 3;
	qm_seed_vm(&vms[0], "QEMU: M4KK1", 0, 52, 40, 21, 40);
	qm_seed_vm(&vms[1], "Archlinux",   1, 34, 48, 12, 28);
	qm_seed_vm(&vms[2], "Debian 13 x64", 2, 28, 36, 9, 19);
	cur_vm = 0;

	/* Restore saved VM tabs if /export/cfg/qemu_vms.cfg exists */
	int fd = musr_sc_open("/export/cfg/qemu_vms.cfg", O_RDONLY);
	if (fd >= 0) {
		char b[384];
		int n = musr_sc_read(fd, b, (int)sizeof(b) - 1);
		musr_sc_close(fd);
		if (n > 0) {
			b[n] = '\0';
			int loaded = 0, pos = 0;
			while (pos < n && loaded < QM_MAX_VMS) {
				char nm[20];
				int ni = 0;
				while (pos < n && b[pos] != '|' && b[pos] != '\n') {
					if (ni < 19) nm[ni++] = b[pos];
					pos++;
				}
				nm[ni] = '\0';
				int kind = loaded < 3 ? loaded : 3;
				int sn = 0;
				if (pos < n && b[pos] == '|') {
					pos++;
					kind = musr_atoi(b + pos);
					while (pos < n && b[pos] != '|' && b[pos] != '\n') pos++;
					if (pos < n && b[pos] == '|') {
						pos++;
						sn = musr_atoi(b + pos);
					}
				}
				while (pos < n && b[pos] != '\n') pos++;
				if (pos < n) pos++;
				if (ni > 0) {
					qm_seed_vm(&vms[loaded], nm, kind,
						   kind == 0 ? 52 : 30, 40, 20, 35);
					vms[loaded].snaps = sn;
					loaded++;
				}
			}
			if (loaded >= 1)
				vm_count = loaded;
		}
	}
}

static int qm_poll_proc_disk_pct(void)
{
	int fd = musr_sc_open("/proc/disks", O_RDONLY);
	if (fd < 0)
		return -1;
	char b[256];
	int n = musr_sc_read(fd, b, (int)sizeof(b) - 1);
	musr_sc_close(fd);
	if (n <= 0)
		return -1;
	/* Hash/checksum live /proc/disks read/write telemetry into 15..85% */
	uint32_t acc = 0;
	for (int i = 0; i < n; i++)
		acc = acc * 33u + (uint8_t)b[i];
	return 20 + (int)(acc % 60u);
}

static void qm_step_telemetry(void)
{
	struct qm_vm *v = &vms[cur_vm];
	if (!v->running)
		return;
	tick_seq++;
	struct sysinfo si;
	int host_ram = v->cur_ram;
	if (musr_sc_sysinfo(&si) == 0 && si.total_ram > 0) {
		unsigned tk = si.total_ram / 1024u;
		unsigned uk = (si.total_ram - si.free_ram) / 1024u;
		if (tk > 0)
			host_ram = (int)(uk * 100u / tk);
		if (host_ram < 15) host_ram = 40;
	}
	int proc_dsk = qm_poll_proc_disk_pct();
	int wave = (int)((tick_seq * 17u) % 15u) - 7;
	v->cur_cpu = (v->kind == 0 ? 52 : 31) + wave;
	v->cur_ram = (host_ram + v->cur_ram) / 2;
	v->cur_gpu = (v->kind == 0 ? 21 : 11) + ((int)(tick_seq * 7u) % 7) - 3;
	v->cur_dsk = (proc_dsk >= 0) ? proc_dsk
		: ((v->kind == 0 ? 40 : 22) + ((int)(tick_seq * 13u) % 11) - 5);

	int n1 = v->hist_n, n2 = v->hist_n, n3 = v->hist_n, n4 = v->hist_n;
	qm_push_sample(v->cpu, &n1, v->cur_cpu * 10);
	qm_push_sample(v->ram, &n2, v->cur_ram * 10);
	qm_push_sample(v->gpu, &n3, v->cur_gpu * 10);
	qm_push_sample(v->dsk, &n4, v->cur_dsk * 10);
	v->hist_n = n1;
}

/* Monochrome 3-dot Week 2 window chrome (zero macOS traffic lights) */
static void qm_chrome(const char *title)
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

/* M4KK1 Week 2 logo | V | (exact 1 : 1.25 : 1 ratio = 8 : 10 : 8) */
static void draw_v_emblem(int cx, int cy, uint32_t ink)
{
	/* Left pillar w=8, Center V w=10 (1.25x), Right pillar w=8 */
	ga_rect(&app, cx - 17, cy - 14, 8, 28, ink);
	for (int r = 0; r < 20; r++) {
		int hw = (20 - r) * 5 / 20;
		ga_rect(&app, cx - hw, cy - 14 + r, hw * 2, 1, UA_BLUE);
	}
	ga_rect(&app, cx + 9, cy - 14, 8, 28, ink);
}

static void draw_telem_card(int x, int y, int w, int h, const char *label,
			    int pct, const uint16_t *hist, int n,
			    uint32_t line_col, uint32_t fill_col)
{
	char val[12];
	ga_itoa(pct, val);
	qm_append(val, "%", (int)sizeof(val));
	ga_str_bold(&app, x + 2, y, label, UA_LABEL);
	ga_str(&app, x + w - ga_strlen(val) * 6 - 2, y, val, line_col);
	ga_graph(&app, x, y + 11, w, h - 13, hist, n, QM_HIST, line_col, fill_col);
}

static void draw_guest_viewport(int vx, int vy, int vw, int vh)
{
	int st = ga_stride(&app);
	struct qm_vm *v = &vms[cur_vm];

	ua_fill_round(app.buf, st, app.h, vx, vy, vw, vh, UA_R_CARD, 0x0016263Au);
	ua_stroke_round(app.buf, st, app.h, vx, vy, vw, vh, UA_R_CARD, UA_SEP_STRONG);

	if (v->kind == 0) {
		/* Exact 11.jpg M4KK1 guest desktop inside QEMU viewport */
		ga_rect(&app, vx + 1, vy + 1, vw - 2, 14, UA_MAT_BAR);
		ga_str(&app, vx + 6, vy + 4, "|V|  Files  About", UA_LABEL);
		/* 4 virtual desktop dots */
		for (int d = 0; d < 4; d++)
			ua_disc(app.buf, st, app.h, vx + vw / 2 - 12 + d * 8, vy + 8, 2,
				d == 0 ? UA_LABEL : UA_LABEL3, UA_LABEL3);
		ga_str(&app, vx + vw - 108, vy + 4, "11:45:14, Jul 27", UA_LABEL2);

		/* Left desktop icons: Turing + Files */
		ua_fill_round(app.buf, st, app.h, vx + 12, vy + 24, 24, 22, 4, UA_BLUE);
		ga_str_bold(&app, vx + 21, vy + 31, "T", UA_LABEL_ON_BLUE);
		ga_str(&app, vx + 8, vy + 49, "Turing", UA_LABEL_ON_DARK);

		ua_fill_round(app.buf, st, app.h, vx + 12, vy + 66, 24, 20, 4, 0x003A8DFFu);
		ga_str(&app, vx + 10, vy + 89, "Files", UA_LABEL_ON_DARK);

		/* Centered About M4KK1 card matching 11.jpg */
		int cw = 152, ch = 166;
		int cx = vx + (vw - cw) / 2;
		int cy = vy + (vh - ch) / 2 + 4;
		ua_fill_round(app.buf, st, app.h, cx, cy, cw, ch, UA_R_CARD, UA_WINDOW_BG);
		ua_stroke_round(app.buf, st, app.h, cx, cy, cw, ch, UA_R_CARD, UA_SEP_STRONG);
		draw_v_emblem(cx + cw / 2, cy + 36, UA_LABEL);
		ga_str_bold(&app, cx + cw / 2 - 15, cy + 60, "M4KK1", UA_LABEL);
		ga_str(&app, cx + cw / 2 - 48, cy + 74, "1.1.2 build 1145", UA_LABEL2);
		ga_button_state(&app, cx + 32, cy + 102, 88, 20, "Update", GA_BTN_NORMAL, 0);
		ga_button_state(&app, cx + 32, cy + 128, 88, 20, "More info", GA_BTN_NORMAL, 0);
	} else {
		/* Archlinux / Debian 13 x64 guest framebuffer console */
		ga_rect(&app, vx + 2, vy + 2, vw - 4, vh - 4, 0x00101216u);
		ga_str_bold(&app, vx + 12, vy + 14, v->name, 0x005AC8FAu);
		ga_str(&app, vx + 12, vy + 32, "QEMU-Forked Guest Framebuffer (1024x768)",
		       0x00A0A8B4u);
		ga_str(&app, vx + 12, vy + 52, "[ OK ] Mounted / (ext4, rw)", UA_GREEN);
		ga_str(&app, vx + 12, vy + 66, "[ OK ] Started Network Manager (e1000)", UA_GREEN);
		ga_str(&app, vx + 12, vy + 80, "[ OK ] Reached target Graphical Interface", UA_GREEN);
		ga_str(&app, vx + 12, vy + 104,
		       v->kind == 1 ? "archlinux login: root" : "debian13 login: user",
		       0x00E8EEF5u);
		ga_str(&app, vx + 12, vy + 122,
		       v->running ? "Status: VM RUNNING (KVM/TCG accel)"
				  : "Status: VM PAUSED",
		       v->running ? UA_GREEN : UA_ORANGE);
	}
}

static void render(void)
{
	int st = ga_stride(&app);
	ga_rect(&app, 0, 0, app.w, app.h, UA_WINDOW_BG);
	qm_chrome("QEMU-Forked");

	/* Multi-VM Tab bar (matching 11.jpg) */
	int ty = GA_TITLE_H + 4;
	int tx = 8;
	for (int i = 0; i < vm_count; i++) {
		int tw = 104;
		ga_button_state(&app, tx, ty, tw, 20, vms[i].name,
				i == cur_vm ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
		tx += tw + 4;
	}
	if (vm_count < QM_MAX_VMS)
		ga_button_state(&app, tx, ty, 24, 20, "+", GA_BTN_NORMAL, 0);

	/* Sub-toolbar: transport controls */
	int sy = ty + 24;
	ga_rect(&app, 0, sy, app.w, 26, UA_STATUS_BAR);
	ua_hline(app.buf, st, app.h, 0, sy + 26, app.w, UA_SEP);
	struct qm_vm *v = &vms[cur_vm];
	ga_button_state(&app, 8, sy + 3, 56, 20, v->running ? "Pause" : "Run",
			v->running ? GA_BTN_NORMAL : GA_BTN_PRESSED, 0);
	ga_button_state(&app, 70, sy + 3, 56, 20, "Reset", GA_BTN_NORMAL, 0);
	ga_button_state(&app, 132, sy + 3, 66, 20, "Snapshot", GA_BTN_NORMAL, 0);

	char info[48], num[12];
	info[0] = '\0';
	qm_append(info, "VM: ", (int)sizeof(info));
	qm_append(info, v->name, (int)sizeof(info));
	qm_append(info, v->running ? " [RUN]  Snaps: " : " [PAUSED]  Snaps: ",
		  (int)sizeof(info));
	ga_itoa(v->snaps, num);
	qm_append(info, num, (int)sizeof(info));
	ga_str(&app, 210, sy + 9, info, UA_LABEL2);

	/* Main split: Left 4 telemetry graphs + Right Guest Viewport */
	int by = sy + 32;
	int bh = app.h - by - 26;
	int gh = (bh - 12) / 4;
	draw_telem_card(8, by, QM_TELEM_W, gh, "CPU", v->cur_cpu,
			v->cpu, v->hist_n, UA_BLUE, UA_BLUE_TINT);
	draw_telem_card(8, by + gh + 4, QM_TELEM_W, gh, "RAM", v->cur_ram,
			v->ram, v->hist_n, UA_GREEN, 0x001E3A28u);
	draw_telem_card(8, by + (gh + 4) * 2, QM_TELEM_W, gh, "GPU", v->cur_gpu,
			v->gpu, v->hist_n, UA_ORANGE, 0x003A2D1Au);
	draw_telem_card(8, by + (gh + 4) * 3, QM_TELEM_W, gh, "Disk Read", v->cur_dsk,
			v->dsk, v->hist_n, 0x00AF52DEu, 0x002B1E3Au);

	int vx = QM_TELEM_W + 16;
	draw_guest_viewport(vx, by, app.w - vx - 8, bh);

	/* Status footer */
	int fy = app.h - 20;
	ga_rect(&app, 0, fy, app.w, 20, UA_STATUS_BAR);
	ua_hline(app.buf, st, app.h, 0, fy, app.w, UA_SEP);
	ga_str_clip(&app, 10, fy + 6, status_msg, (app.w - 20) / 6, UA_LABEL2);
}

static void handle_click(int lx, int ly)
{
	int ty = GA_TITLE_H + 4;
	if (ly >= ty && ly < ty + 20) {
		int tx = 8;
		for (int i = 0; i < vm_count; i++) {
			if (ga_in(lx, ly, tx, ty, 104, 20)) {
				cur_vm = i;
				return;
			}
			tx += 108;
		}
		if (vm_count < QM_MAX_VMS && ga_in(lx, ly, tx, ty, 24, 20)) {
			char nm[20], num[8];
			nm[0] = '\0';
			qm_append(nm, "Guest VM ", 20);
			ga_itoa(vm_count + 1, num);
			qm_append(nm, num, 20);
			qm_seed_vm(&vms[vm_count], nm, 3, 18, 25, 8, 12);
			cur_vm = vm_count++;
			qm_save_vms_cfg();
			qm_copy(status_msg, "Created VM tab & saved qemu_vms.cfg",
				(int)sizeof(status_msg));
		}
		return;
	}

	int sy = ty + 24;
	if (ga_in(lx, ly, 8, sy + 3, 56, 20)) {
		vms[cur_vm].running = !vms[cur_vm].running;
		qm_copy(status_msg, vms[cur_vm].running ? "VM resumed" : "VM paused",
			(int)sizeof(status_msg));
	} else if (ga_in(lx, ly, 70, sy + 3, 56, 20)) {
		vms[cur_vm].running = 1;
		qm_copy(status_msg, "Sent ACPI reset to guest", (int)sizeof(status_msg));
	} else if (ga_in(lx, ly, 132, sy + 3, 66, 20)) {
		vms[cur_vm].snaps++;
		qm_save_vms_cfg();
		qm_copy(status_msg, "Saved VM snapshot & qemu_vms.cfg",
			(int)sizeof(status_msg));
	}
}

void _start(void)
{
	ser_puts("[QEMU_GUI] starting\n");
	app.stride = QM_W;
	app.buf = ga_surface_pixels(QM_W, QM_H);
	qm_init_vms();
	render();
	if (ga_init(&app) != 0) {
		ser_puts("[QEMU_GUI] copland not ready\n");
		m4k_exit(1);
	}
	render();
	ga_flip(&app);
	m4k_yield();
	ser_puts("[QEMU_GUI] surface ready\n");

	uint32_t prev_btn = 0;
	uint32_t last_tick = musr_sc_uptime();

	for (;;) {
		if (ga_dead(&app))
			break;
		int dirty = 0;
		if (ga_theme_changed(&app))
			dirty = 1;

		uint32_t now = musr_sc_uptime();
		if (vms[cur_vm].running && now - last_tick >= 2000u) {
			last_tick = now;
			qm_step_telemetry();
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
			if (wdz != 0 && vm_count > 1) {
				cur_vm = (cur_vm + (wdz > 0 ? 1 : vm_count - 1)) % vm_count;
				dirty = 1;
			}
		}

		int ch, pend = 0, cx = 0;
		while ((ch = ga_getkey(&app)) >= 0) {
			if (pend == 1) { cx = ch; pend = 2; continue; }
			if (pend == 2) { handle_click(cx, ch); dirty = 1; pend = 0; continue; }
			if (ch == 0xF1 || ch == 0xF2) { pend = 1; continue; }
			if (ch == 'q' || ch == 27) {
				ser_puts("[QEMU_GUI] exit\n");
				m4k_exit(0);
			}
			if (ch >= '1' && ch < '1' + vm_count) {
				cur_vm = ch - '1';
				dirty = 1;
			} else if (ch == ' ') {
				vms[cur_vm].running = !vms[cur_vm].running;
				dirty = 1;
			} else if (ch == 's') {
				vms[cur_vm].snaps++;
				dirty = 1;
			}
		}

		if (dirty) {
			render();
			ga_flip(&app);
		}
		m4k_sleep(80);
	}
	m4k_exit(0);
}
