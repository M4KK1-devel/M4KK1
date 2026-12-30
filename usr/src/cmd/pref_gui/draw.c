/*
 * M4KK1 4P1 - usr/src/cmd/pref_gui/draw.c
 * Description: Week 2 (12-16.jpg) 21-item 5-group System Preferences renderer.
 *              Includes interactive Appearance (15.jpg), Detail Preference (13.jpg),
 *              Privacy & Invisible (14.jpg), Developer & Automation (16.jpg),
 *              This Machine (|V| 1:1.25:1 + live ATA0/RAM0 bars), plus all
 *              remaining sidebar panels.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "pref.h"
#include <m4k_version.h>

/* ── Option label tables matching 13.jpg - 16.jpg ── */
static const char *const opt_sched[3]  = { "LNN+EEVDF", "CFS", "RT" };
static const char *const opt_preempt[3]= { "None", "Voluntary", "Preempt" };
static const char *const opt_comp[3]   = { "LZ4", "Zstd", "M-Compress" };
static const char *const opt_blksz[3]  = { "4K", "8K", "16K" };
static const char *const opt_log[5]    = { "INFO", "ERROR", "WARNING", "DEBUG", "VERBOSE" };
static const char *const opt_aa[3]     = { "SIMD", "CNN", "Transformer" };
static const char *const opt_aascl[4]  = { "None", "2x", "4x", "8x" };
static const char *const opt_branch[3] = { "main", "ahead", "lts" };
static const char *const opt_onion[4]  = { "Off", "Tor-Circuit", "obfs4", "Shadowsocks" };
static const char *const opt_dns[3]    = { "None", "DoH", "DoT" };
static const char *const opt_cc[2]     = { "CCF", "Clangd(Legacy)" };
static const char *const opt_dbg[3]    = { "MDB", "GDB(Legacy)", "Valkyrie" };
static const char *const opt_opt[5]    = { "-O0", "-O1", "-O2", "-O3", "-Of" };
static const char *const opt_arch[5]   = { "x86-64", "x86-64-v3", "RISC-V 64", "AArch64", "i386" };
static const char *const opt_lvtgt[3]  = { "Ring 0", "Ring 3", "Full" };
static const char *const opt_lvstr[2]  = { "Adding", "Replace" };
static const char *const opt_autd[3]   = { "Always On", "Idle", "Disable" };
static const char *const opt_anim[4]   = { "Off", "Fast", "Normal", "Smooth" };
static const char *const opt_proxy[3]  = { "Off", "HTTP", "SOCKS5" };
static const char *const opt_pwr[3]    = { "Balanced", "Performance", "Eco" };

static void draw_m4k_logo_125(int cx, int cy, int bar_w, int bar_h, int gap)
{
	int st = ga_stride(&app);
	int v_w = (bar_w * 5 + 2) / 4; /* Exact 1 : 1.25 : 1 logo ratio */
	int total = bar_w + gap + v_w + gap + bar_w;
	int x0 = cx - total / 2;
	int y0 = cy - bar_h / 2;
	ua_fill_round(app.buf, st, app.h, x0, y0, bar_w, bar_h, 2, UA_LABEL);
	ua_fill_round(app.buf, st, app.h, x0 + bar_w + gap + v_w + gap, y0,
	              bar_w, bar_h, 2, UA_LABEL);
	int vh = (bar_h * 5) / 6;
	int vx = x0 + bar_w + gap + v_w / 2;
	for (int r = 0; r < vh; r++) {
		int cw = v_w - (r * (v_w - 2)) / (vh > 1 ? vh - 1 : 1);
		if (cw < 2) cw = 2;
		ga_rect(&app, vx - cw / 2, y0 + r, cw, 1, UA_BLUE);
	}
}

/* Draw one settings row inside the scrollable right pane.
 * is_hdr=1 renders a bold section heading; otherwise interactive row with value pill. */
static void draw_row(int slot, int px, int pw, int is_hdr,
                     const char *label, const char *val, int is_on)
{
	int vis = slot - pane_scroll;
	int row_h = 22;
	int y0 = GA_TITLE_H + 30;
	int max_rows = (app.h - y0 - 24) / row_h;
	if (vis < 0 || vis >= max_rows)
		return;

	int ry = y0 + vis * row_h;
	int st = ga_stride(&app);
	if (is_hdr) {
		ga_str_bold(&app, px, ry + 7, label, UA_BLUE);
		ua_hline(app.buf, st, app.h, px, ry + 19, pw, UA_SEP);
		return;
	}

	ua_fill_round(app.buf, st, app.h, px, ry + 1, pw, row_h - 3, 4, UA_WELL);
	ga_str_clip(&app, px + 8, ry + 7, label, (pw - 102) / 6, UA_LABEL);
	if (val) {
		int vw = ga_strlen(val) * 6 + 12;
		if (vw < 44) vw = 44;
		if (vw > 96) vw = 96;
		uint32_t bg = (is_on == 1) ? UA_BLUE_TINT2
		            : ((is_on == 0) ? UA_FILL3 : UA_WINDOW_BG);
		uint32_t fg = (is_on == 1) ? UA_BLUE
		            : ((is_on == 0) ? UA_LABEL3 : UA_LABEL);
		ua_fill_round(app.buf, st, app.h, px + pw - vw - 4, ry + 3,
		              vw, row_h - 7, 4, bg);
		ga_str_clip(&app, px + pw - vw + 2, ry + 7, val, (vw - 8) / 6, fg);
	}
}

static void draw_sidebar(void)
{
	int st = ga_stride(&app);
	int h = app.h;
	int y0 = GA_TITLE_H;
	ga_rect(&app, 0, y0, PF_TAB_W, h - y0, UA_SIDEBAR);
	ua_vline(app.buf, st, h, PF_TAB_W - 1, y0, h - y0, UA_SEP);

	int row_h = 20;
	int list_y = y0 + 4;
	int list_h = h - list_y - 24;
	int max_vis = list_h / row_h;
	if (nav_scroll > PF_ITEMS - max_vis)
		nav_scroll = PF_ITEMS - max_vis;
	if (nav_scroll < 0)
		nav_scroll = 0;

	int prev_grp = -1;
	for (int v = 0; v < max_vis && (nav_scroll + v) < PF_ITEMS; v++) {
		int idx = nav_scroll + v;
		int ry = list_y + v * row_h;
		if (prev_grp >= 0 && nav_items[idx].group != prev_grp)
			ua_hline(app.buf, st, h, 8, ry - 1, PF_TAB_W - 16, UA_SEP_STRONG);
		prev_grp = nav_items[idx].group;

		int active = (idx == tab);
		if (active) {
			ua_fill_round(app.buf, st, h, 4, ry + 1, PF_TAB_W - 9, row_h - 2,
			              4, UA_BLUE);
		}
		/* Small monochrome bullet / indicator */
		ga_rect(&app, 10, ry + 7, 4, 4,
		        active ? UA_LABEL_ON_BLUE : UA_LABEL3);
		ga_str_clip(&app, 18, ry + 6, nav_items[idx].label, 18,
		            active ? UA_LABEL_ON_BLUE : UA_LABEL);
	}

	/* Sidebar scroll up/down controls at bottom */
	int by = h - 22;
	ua_hline(app.buf, st, h, 0, by, PF_TAB_W - 1, UA_SEP);
	ga_button_state(&app, 6, by + 2, 58, 18, "^ Up",
	                nav_scroll > 0 ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);
	ga_button_state(&app, 70, by + 2, 62, 18, "v Down",
	                nav_scroll + max_vis < PF_ITEMS ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);
}

static void draw_this_machine(int px, int pw)
{
	int st = ga_stride(&app);
	int y0 = GA_TITLE_H + 34;

	/* Header card with |V| 1:1.25:1 emblem */
	ua_fill_round(app.buf, st, app.h, px, y0, pw, 62, UA_R_CARD, UA_WELL);
	ua_stroke_round(app.buf, st, app.h, px, y0, pw, 62, UA_R_CARD, UA_SEP);
	draw_m4k_logo_125(px + 34, y0 + 31, 12, 28, 3);
	ga_str_bold(&app, px + 70, y0 + 12, "M4KK1 4P1 OS", UA_LABEL);
	ga_str(&app, px + 70, y0 + 26, M4K_VERSION_LABEL " / " M4K_VERSION_DATE, UA_BLUE);
	ga_str(&app, px + 70, y0 + 40, "i386  /  Monolithic kernel", UA_LABEL2);

	/* Live ATA0 / RAM0 bars */
	int sy = y0 + 72;
	ua_fill_round(app.buf, st, app.h, px, sy, pw, 114, UA_R_CARD, UA_WELL);
	ua_stroke_round(app.buf, st, app.h, px, sy, pw, 114, UA_R_CARD, UA_SEP);
	ga_str_bold(&app, px + 10, sy + 8, "Storage & Memory (Live)", UA_LABEL);

	int ata_perm = st_total_kb ? (int)((st_used_kb * 1000u) / st_total_kb) : 0;
	int ram_perm = ram_total_kb ? (int)((ram_used_kb * 1000u) / ram_total_kb) : 0;
	char r1[32], r2[32];
	pf_fmt_short_ratio(st_used_kb, st_total_kb, r1, sizeof(r1));
	pf_fmt_short_ratio(ram_used_kb, ram_total_kb, r2, sizeof(r2));

	ga_str_clip(&app, px + 10, sy + 26, mount_src, 24, UA_LABEL2);
	ga_str(&app, px + pw - 68, sy + 26, st_total_kb ? r1 : "N/A", UA_LABEL);
	ga_progress(&app, px + 10, sy + 38, pw - 20, 10, ata_perm);

	ga_str(&app, px + 10, sy + 56, "RAM 0 (System Memory)", UA_LABEL2);
	ga_str(&app, px + pw - 68, sy + 56, ram_total_kb ? r2 : "N/A", UA_LABEL);
	ga_progress(&app, px + 10, sy + 68, pw - 20, 10, ram_perm);

	char b[48], s1[16], s2[16];
	pf_fmt_size(st_prog_kb, s1, sizeof(s1));
	pf_fmt_size(st_files_kb, s2, sizeof(s2));
	b[0] = '\0';
	pf_append(b, sizeof(b), "Programs: ");
	pf_append(b, sizeof(b), s1);
	pf_append(b, sizeof(b), "  Files: ");
	pf_append(b, sizeof(b), s2);
	ga_str_clip(&app, px + 10, sy + 90, b, (pw - 20) / 6, UA_LABEL3);
}

void pf_render(void)
{
	int st = ga_stride(&app);
	int w = app.w, h = app.h;
	int px = PF_TAB_W + 10;
	int pw = w - px - 10;
	char num[12];

	ga_rect(&app, 0, 0, w, h, UA_WINDOW_BG);
	ga_chrome(&app, "Preferences");
	draw_sidebar();

	/* Pane header bar: active section title + pane scroll + Save */
	int hy = GA_TITLE_H + 4;
	ga_str_bold(&app, px, hy + 5, nav_items[tab].label, UA_LABEL);
	ga_button_state(&app, w - 106, hy, 20, 18, "^", GA_BTN_NORMAL, 0);
	ga_button_state(&app, w - 82,  hy, 20, 18, "v", GA_BTN_NORMAL, 0);
	ga_button_state(&app, w - 58,  hy, 48, 18, "Save", GA_BTN_PRESSED, 0);
	ua_hline(app.buf, st, h, px, GA_TITLE_H + 26, pw, UA_SEP);

	if (tab == PF_IT_APPEAR) {
		/* Exact 15.jpg Appearance rows */
		char wp_lbl[20];
		if (wp_theme < PF_NSTATIC) {
			wp_lbl[0] = '\0';
			pf_append(wp_lbl, sizeof(wp_lbl), "Theme #");
			ga_itoa(wp_theme, num);
			pf_append(wp_lbl, sizeof(wp_lbl), num);
		} else if (wp_theme < PF_NSTATIC + PF_NDYN_BUILTIN) {
			pf_copy_str(wp_lbl, sizeof(wp_lbl), dyn_labels[wp_theme - PF_NSTATIC]);
		} else {
			pf_copy_str(wp_lbl, sizeof(wp_lbl), "Custom .m4v");
		}
		draw_row(0,  px, pw, 1, "General & Decoration", NULL, -1);
		draw_row(1,  px, pw, 0, "Theme Engine", ui_dark ? "Dark" : "Light", ui_dark);
		draw_row(2,  px, pw, 0, "Wallpaper & Palette", wp_lbl, 1);
		ga_itoa(cfg.round_radius, num);
		draw_row(3,  px, pw, 0, "Round Radius (px)", num, -1);
		ga_itoa(cfg.gaps_in, num);
		draw_row(4,  px, pw, 0, "Gaps In/Out (px)", num, -1);
		draw_row(5,  px, pw, 0, "Dynamic Opacity", cfg.dynamic_opacity ? "ON" : "OFF", cfg.dynamic_opacity);
		draw_row(6,  px, pw, 1, "Blur & Shadows", NULL, -1);
		ga_itoa(cfg.blur_passes, num);
		draw_row(7,  px, pw, 0, "Blur Sizes & Passes", num, cfg.blur_passes > 0);
		draw_row(8,  px, pw, 0, "Vibrancy", cfg.vibrancy ? "ON" : "OFF", cfg.vibrancy);
		draw_row(9,  px, pw, 0, "Blur X-ray", cfg.blur_xray ? "ON" : "OFF", cfg.blur_xray);
		draw_row(10, px, pw, 1, "Animations & Beziers", NULL, -1);
		draw_row(11, px, pw, 0, "Animation Speed", opt_anim[cfg.anim_speed % 4], 1);
		draw_row(12, px, pw, 0, "Window / Layer Rules", "Active", 1);
	} else if (tab == PF_IT_DETAIL) {
		/* Exact 13.jpg Detail Preference rows */
		draw_row(0,  px, pw, 1, "Kernel & Memory", NULL, -1);
		draw_row(1,  px, pw, 0, "Scheduler", opt_sched[cfg.scheduler % 3], 1);
		draw_row(2,  px, pw, 0, "Preemption Model", opt_preempt[cfg.preempt % 3], 1);
		draw_row(3,  px, pw, 0, "Tickless Idle", cfg.tickless_idle ? "ON" : "OFF", cfg.tickless_idle);
		draw_row(4,  px, pw, 0, "Huge Pages", cfg.huge_pages ? "ON" : "OFF", cfg.huge_pages);
		draw_row(5,  px, pw, 1, "YAFS Tweaks & Debug", NULL, -1);
		draw_row(6,  px, pw, 0, "CoW Cache", cfg.cow_cache ? "ON" : "OFF", cfg.cow_cache);
		draw_row(7,  px, pw, 0, "Compress Option", opt_comp[cfg.yafs_compress % 3], 1);
		draw_row(8,  px, pw, 0, "Block Size", opt_blksz[cfg.block_size % 3], -1);
		draw_row(9,  px, pw, 0, "Debug Info Level", opt_log[cfg.log_level % 5], 1);
		draw_row(10, px, pw, 0, "KASAN Detect", cfg.kasan ? "ON" : "OFF", cfg.kasan);
		draw_row(11, px, pw, 1, "Rendering, IPC & Update", NULL, -1);
		draw_row(12, px, pw, 0, "Dirty Rectangle Merge", cfg.dirty_merge ? "ON" : "OFF", cfg.dirty_merge);
		draw_row(13, px, pw, 0, "AA-Engine", opt_aa[cfg.aa_engine % 3], 1);
		draw_row(14, px, pw, 0, "AA Scale", opt_aascl[cfg.aa_scale % 4], -1);
		draw_row(15, px, pw, 0, "Lazy Rendering", cfg.lazy_render ? "ON" : "OFF", cfg.lazy_render);
		draw_row(16, px, pw, 0, "Capability Audit Log", cfg.cap_audit ? "ON" : "OFF", cfg.cap_audit);
		draw_row(17, px, pw, 0, "Update Branch", opt_branch[cfg.update_branch % 3], 1);
	} else if (tab == PF_IT_PRIVACY) {
		/* Exact 14.jpg Privacy & Invisible rows */
		draw_row(0,  px, pw, 1, "Network Anonymity", NULL, -1);
		draw_row(1,  px, pw, 0, "Global Onion Routing", opt_onion[cfg.onion_routing % 4], cfg.onion_routing > 0);
		draw_row(2,  px, pw, 0, "DNS over HTTPS/TLS", opt_dns[cfg.dns_proto % 3], cfg.dns_proto > 0);
		draw_row(3,  px, pw, 0, "DNS Leak Protection", cfg.dns_leak_prot ? "ON" : "OFF", cfg.dns_leak_prot);
		draw_row(4,  px, pw, 0, "Kill Switch", cfg.kill_switch ? "ON" : "OFF", cfg.kill_switch);
		draw_row(5,  px, pw, 0, "MAC Randomization", cfg.mac_random ? "ON" : "OFF", cfg.mac_random);
		draw_row(6,  px, pw, 0, "TCP Timestamp Obfusc.", cfg.tcp_ts_obf ? "ON" : "OFF", cfg.tcp_ts_obf);
		draw_row(7,  px, pw, 1, "Anti Exploit", NULL, -1);
		draw_row(8,  px, pw, 0, "Anti Code Injection", cfg.anti_inject ? "ON" : "OFF", cfg.anti_inject);
		draw_row(9,  px, pw, 0, "Disable Handle Scan", cfg.no_handle_scan ? "ON" : "OFF", cfg.no_handle_scan);
		draw_row(10, px, pw, 0, "Strict Memory W^X", cfg.strict_wx ? "ON" : "OFF", cfg.strict_wx);
		draw_row(11, px, pw, 0, "Bypass Integrity", cfg.bypass_integrity ? "ON" : "OFF", cfg.bypass_integrity);
		draw_row(12, px, pw, 0, "Syscall Rate Limiting", cfg.syscall_ratelimit ? "ON" : "OFF", cfg.syscall_ratelimit);
		draw_row(13, px, pw, 1, "Auditing & Telemetry", NULL, -1);
		draw_row(14, px, pw, 0, "IPC Eavesdrop Alert", cfg.ipc_eavesdrop ? "ON" : "OFF", cfg.ipc_eavesdrop);
		draw_row(15, px, pw, 0, "Zero Telemetry Mode", cfg.zero_telemetry ? "ON" : "OFF", cfg.zero_telemetry);
		draw_row(16, px, pw, 0, "HW Port Lockdown", cfg.port_lockdown ? "ON" : "OFF", cfg.port_lockdown);
		draw_row(17, px, pw, 0, "Prompt Capability Req", cfg.cap_prompt ? "ON" : "OFF", cfg.cap_prompt);
		draw_row(18, px, pw, 0, "Invisible Mode", cfg.invisible_mode ? "ON" : "OFF", cfg.invisible_mode);
	} else if (tab == PF_IT_DEV) {
		/* Exact 16.jpg Developer & Automation rows */
		draw_row(0,  px, pw, 1, "Toolchain & Target", NULL, -1);
		draw_row(1,  px, pw, 0, "Default Compiler", opt_cc[cfg.compiler % 2], 1);
		draw_row(2,  px, pw, 0, "Default Debugger", opt_dbg[cfg.debugger % 3], 1);
		draw_row(3,  px, pw, 0, "Optimization Level", opt_opt[cfg.opt_level % 5], 1);
		draw_row(4,  px, pw, 0, "Target Architecture", opt_arch[cfg.target_arch % 5], 1);
		draw_row(5,  px, pw, 1, "Live Building & Daemon", NULL, -1);
		draw_row(6,  px, pw, 0, "Live Build Target", opt_lvtgt[cfg.live_target % 3], 1);
		draw_row(7,  px, pw, 0, "Building Strategy", opt_lvstr[cfg.live_strategy % 2], 1);
		draw_row(8,  px, pw, 0, "Autonomous Daemon", opt_autd[cfg.auto_daemon % 3], cfg.auto_daemon < 2);
		draw_row(9,  px, pw, 0, "Local Service Ports", "22,8080", -1);
		draw_row(10, px, pw, 0, "Language Runtimes", "CCF/Py/Node", 1);
	} else if (tab == PF_IT_MACHINE) {
		draw_this_machine(px, pw);
	} else if (tab == PF_IT_USER) {
		draw_row(0, px, pw, 1, "User Account", NULL, -1);
		draw_row(1, px, pw, 0, "Account Name (click)", account_name, 1);
		ga_itoa(m4k_getuid(), num);
		draw_row(2, px, pw, 0, "Active UID", num, -1);
		draw_row(3, px, pw, 0, "Primary Group", "prime (1001)", 1);
		draw_row(4, px, pw, 0, "Passwd DB", "/etc/passwd.db", -1);
	} else if (tab == PF_IT_CONFIG) {
		draw_row(0, px, pw, 1, "System Configuration Files", NULL, -1);
		draw_row(1, px, pw, 0, "Main Config", "/etc/m4kk1.conf", 1);
		draw_row(2, px, pw, 0, "User Prefs", "/export/cfg/pref", -1);
		draw_row(3, px, pw, 0, "Reload /etc/m4kk1.conf", "Reload", 1);
		draw_row(4, px, pw, 0, "Write /etc/m4kk1.conf", "Save Now", 1);
	} else if (tab == PF_IT_QCTRL) {
		char vl[12];
		ga_itoa(sound_vol, vl);
		pf_append(vl, sizeof(vl), " / 8");
		draw_row(0, px, pw, 1, "Quick Control & Audio", NULL, -1);
		draw_row(1, px, pw, 0, "Sound Volume (click +)", sound_mute ? "Muted" : vl, !sound_mute);
		draw_row(2, px, pw, 0, "Mute Audio", sound_mute ? "ON" : "OFF", sound_mute);
		draw_row(3, px, pw, 0, "SB16 Test Chime", "Play >", 1);
		draw_row(4, px, pw, 0, "Display Brightness", "67%", 1);
	} else if (tab == PF_IT_NET) {
		char ip_s[20], gw_s[20];
		if (net_up) { pf_ip_str(net_ip, ip_s); pf_ip_str(net_gw, gw_s); }
		else { pf_copy_str(ip_s, sizeof(ip_s), "10.0.2.15"); pf_copy_str(gw_s, sizeof(gw_s), "10.0.2.2"); }
		draw_row(0, px, pw, 1, "Ethernet / WLAN (eth0)", NULL, -1);
		draw_row(1, px, pw, 0, "Link Status", net_up ? "UP" : "Static", net_up ? 1 : 0);
		draw_row(2, px, pw, 0, "IPv4 Address", ip_s, -1);
		draw_row(3, px, pw, 0, "Gateway", gw_s, -1);
		draw_row(4, px, pw, 0, "Re-probe Network", "Probe", 1);
	} else if (tab == PF_IT_MOUSE) {
		ga_itoa(mouse_speed, num);
		draw_row(0, px, pw, 1, "Mouse, Touchpad & TrackPoint", NULL, -1);
		draw_row(1, px, pw, 0, "Pointer Speed (1-8)", num, 1);
		draw_row(2, px, pw, 0, "Natural Scroll", "ON", 1);
		draw_row(3, px, pw, 0, "TrackPoint Sensitivity", "Medium", -1);
	} else if (tab == PF_IT_SSH) {
		draw_row(0, px, pw, 1, "SSH Server", NULL, -1);
		draw_row(1, px, pw, 0, "OpenSSH Daemon", cfg.ssh_enabled ? "ON" : "OFF", cfg.ssh_enabled);
		draw_row(2, px, pw, 0, "Listen Port", "22", -1);
		draw_row(3, px, pw, 0, "Key-Only Auth", "ON", 1);
		draw_row(4, px, pw, 1, "Mount Connection (Plan 9 import)", NULL, -1);
		draw_row(5, px, pw, 0, "Allow --net-mount (/net)", cfg.net_mount_enabled ? "ON" : "OFF", cfg.net_mount_enabled);
		draw_row(6, px, pw, 0, "Require Local Verify (--verify-req)", cfg.net_mount_verify ? "ON" : "OFF", cfg.net_mount_verify);
		draw_row(7, px, pw, 0, "Remote Device Share (--device)", "Camera / Audio", -1);
	} else if (tab == PF_IT_BT) {
		draw_row(0, px, pw, 1, "Bluetooth", NULL, -1);
		draw_row(1, px, pw, 0, "Bluetooth Radio", cfg.bt_enabled ? "ON" : "OFF", cfg.bt_enabled);
		draw_row(2, px, pw, 0, "Discoverable", "OFF", 0);
	} else if (tab == PF_IT_PROXY) {
		draw_row(0, px, pw, 1, "System Proxy", NULL, -1);
		draw_row(1, px, pw, 0, "Proxy Mode", opt_proxy[cfg.proxy_mode % 3], cfg.proxy_mode > 0);
		draw_row(2, px, pw, 0, "Bypass Local", "127.0.0.1", -1);
	} else if (tab == PF_IT_POWER) {
		draw_row(0, px, pw, 1, "Power Management", NULL, -1);
		draw_row(1, px, pw, 0, "Power Profile", opt_pwr[cfg.power_prof % 3], 1);
		draw_row(2, px, pw, 0, "Battery Telemetry", "Desktop AC", -1);
	} else {
		/* Notification, Search, Region, Date/Time, Display, Wacom, Printer */
		draw_row(0, px, pw, 1, nav_items[tab].label, NULL, -1);
		draw_row(1, px, pw, 0, "Module Status", "Active", 1);
		draw_row(2, px, pw, 0, "Config Target", "/etc/m4kk1.conf", -1);
		draw_row(3, px, pw, 0, "Persist Changes", "Save", 1);
	}

	/* Bottom status bar */
	int by = h - 22;
	ua_hline(app.buf, st, h, PF_TAB_W, by, w - PF_TAB_W, UA_SEP);
	ga_str_clip(&app, px, by + 7, pf_status, (pw - 4) / 6, UA_LABEL2);
}
