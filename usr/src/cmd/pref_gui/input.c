/*
 * M4KK1 4P1 - usr/src/cmd/pref_gui/input.c
 * Description: Week 2 (12-16.jpg) System Preferences click & keyboard dispatch.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "pref.h"

static void activate_row(int slot)
{
	int changed = 1;
	if (tab == PF_IT_APPEAR) {
		if (slot == 1) { ui_dark = !ui_dark; apply_ui_theme(); }
		else if (slot == 2) {
			int total = PF_NSTATIC + PF_NDYN_BUILTIN + m4v_count;
			wp_theme = (wp_theme + 1) % (total > 0 ? total : 1);
			apply_wallpaper();
		} else if (slot == 3) { cfg.round_radius = (cfg.round_radius + 4) % 16; }
		else if (slot == 4) { cfg.gaps_in = (cfg.gaps_in == 2) ? 4 : (cfg.gaps_in == 4 ? 8 : 2); }
		else if (slot == 5) { cfg.dynamic_opacity = !cfg.dynamic_opacity; }
		else if (slot == 7) { cfg.blur_passes = (cfg.blur_passes + 1) % 5; }
		else if (slot == 8) { cfg.vibrancy = !cfg.vibrancy; }
		else if (slot == 9) { cfg.blur_xray = !cfg.blur_xray; }
		else if (slot == 11) { cfg.anim_speed = (cfg.anim_speed + 1) % 4; }
		else changed = 0;
	} else if (tab == PF_IT_DETAIL) {
		if (slot == 1) cfg.scheduler = (cfg.scheduler + 1) % 3;
		else if (slot == 2) cfg.preempt = (cfg.preempt + 1) % 3;
		else if (slot == 3) cfg.tickless_idle = !cfg.tickless_idle;
		else if (slot == 4) cfg.huge_pages = !cfg.huge_pages;
		else if (slot == 6) cfg.cow_cache = !cfg.cow_cache;
		else if (slot == 7) cfg.yafs_compress = (cfg.yafs_compress + 1) % 3;
		else if (slot == 8) cfg.block_size = (cfg.block_size + 1) % 3;
		else if (slot == 9) cfg.log_level = (cfg.log_level + 1) % 5;
		else if (slot == 10) cfg.kasan = !cfg.kasan;
		else if (slot == 12) cfg.dirty_merge = !cfg.dirty_merge;
		else if (slot == 13) cfg.aa_engine = (cfg.aa_engine + 1) % 3;
		else if (slot == 14) cfg.aa_scale = (cfg.aa_scale + 1) % 4;
		else if (slot == 15) cfg.lazy_render = !cfg.lazy_render;
		else if (slot == 16) cfg.cap_audit = !cfg.cap_audit;
		else if (slot == 17) cfg.update_branch = (cfg.update_branch + 1) % 3;
		else changed = 0;
	} else if (tab == PF_IT_PRIVACY) {
		if (slot == 1) cfg.onion_routing = (cfg.onion_routing + 1) % 4;
		else if (slot == 2) cfg.dns_proto = (cfg.dns_proto + 1) % 3;
		else if (slot == 3) cfg.dns_leak_prot = !cfg.dns_leak_prot;
		else if (slot == 4) cfg.kill_switch = !cfg.kill_switch;
		else if (slot == 5) cfg.mac_random = !cfg.mac_random;
		else if (slot == 6) cfg.tcp_ts_obf = !cfg.tcp_ts_obf;
		else if (slot == 8) cfg.anti_inject = !cfg.anti_inject;
		else if (slot == 9) cfg.no_handle_scan = !cfg.no_handle_scan;
		else if (slot == 10) cfg.strict_wx = !cfg.strict_wx;
		else if (slot == 11) cfg.bypass_integrity = !cfg.bypass_integrity;
		else if (slot == 12) cfg.syscall_ratelimit = !cfg.syscall_ratelimit;
		else if (slot == 14) cfg.ipc_eavesdrop = !cfg.ipc_eavesdrop;
		else if (slot == 15) cfg.zero_telemetry = !cfg.zero_telemetry;
		else if (slot == 16) cfg.port_lockdown = !cfg.port_lockdown;
		else if (slot == 17) cfg.cap_prompt = !cfg.cap_prompt;
		else if (slot == 18) cfg.invisible_mode = !cfg.invisible_mode;
		else changed = 0;
	} else if (tab == PF_IT_DEV) {
		if (slot == 1) cfg.compiler = (cfg.compiler + 1) % 2;
		else if (slot == 2) cfg.debugger = (cfg.debugger + 1) % 3;
		else if (slot == 3) cfg.opt_level = (cfg.opt_level + 1) % 5;
		else if (slot == 4) cfg.target_arch = (cfg.target_arch + 1) % 5;
		else if (slot == 6) cfg.live_target = (cfg.live_target + 1) % 3;
		else if (slot == 7) cfg.live_strategy = (cfg.live_strategy + 1) % 2;
		else if (slot == 8) cfg.auto_daemon = (cfg.auto_daemon + 1) % 3;
		else changed = 0;
	} else if (tab == PF_IT_USER) {
		if (slot == 1) { rename_mode = 1; rename_len = 0; changed = 0; }
		else changed = 0;
	} else if (tab == PF_IT_CONFIG) {
		if (slot == 3) { m4kk1_conf_load(); pf_copy_str(pf_status, sizeof(pf_status), "Reloaded /etc/m4kk1.conf"); changed = 0; }
		else if (slot == 4) { m4kk1_conf_save(); changed = 0; }
		else changed = 0;
	} else if (tab == PF_IT_QCTRL) {
		if (slot == 1) {
			sound_vol = (sound_vol % 8) + 1; sound_mute = 0;
			char vb[2] = { (char)('0' + sound_vol), '\0' };
			conf_write("sound", vb);
		} else if (slot == 2) { sound_mute = !sound_mute; }
		else if (slot == 3) { play_test_chime(); changed = 0; }
		else changed = 0;
	} else if (tab == PF_IT_NET) {
		if (slot == 4) { poll_network(); pf_copy_str(pf_status, sizeof(pf_status), "Network probed"); changed = 0; }
		else changed = 0;
	} else if (tab == PF_IT_MOUSE) {
		if (slot == 1) {
			mouse_speed = (mouse_speed % 8) + 1;
			char vb[2] = { (char)('0' + mouse_speed), '\0' };
			conf_write("mouse", vb);
		} else changed = 0;
	} else if (tab == PF_IT_SSH) {
		if (slot == 1) cfg.ssh_enabled = !cfg.ssh_enabled;
		else if (slot == 5) cfg.net_mount_enabled = !cfg.net_mount_enabled;
		else if (slot == 6) cfg.net_mount_verify = !cfg.net_mount_verify;
		else changed = 0;
	} else if (tab == PF_IT_BT) {
		if (slot == 1) cfg.bt_enabled = !cfg.bt_enabled; else changed = 0;
	} else if (tab == PF_IT_PROXY) {
		if (slot == 1) cfg.proxy_mode = (cfg.proxy_mode + 1) % 3; else changed = 0;
	} else if (tab == PF_IT_POWER) {
		if (slot == 1) cfg.power_prof = (cfg.power_prof + 1) % 3; else changed = 0;
	} else {
		if (slot == 3) { m4kk1_conf_save(); changed = 0; }
		else changed = 0;
	}

	if (changed)
		m4kk1_conf_save();
}

void pf_click(int lx, int ly)
{
	int w = app.w, h = app.h;

	/* Left sidebar */
	if (lx < PF_TAB_W) {
		int by = h - 22;
		int max_vis = (h - (GA_TITLE_H + 4) - 24) / 20;
		if (ly >= by) {
			if (lx < 68 && nav_scroll > 0) nav_scroll--;
			else if (lx >= 68 && nav_scroll + max_vis < PF_ITEMS) nav_scroll++;
			return;
		}
		int v = (ly - (GA_TITLE_H + 4)) / 20;
		int idx = nav_scroll + v;
		if (v >= 0 && idx >= 0 && idx < PF_ITEMS) {
			tab = idx;
			pane_scroll = 0;
			if (tab == PF_IT_MACHINE) poll_storage();
			if (tab == PF_IT_APPEAR) scan_wallpapers();
			if (tab == PF_IT_NET) poll_network();
		}
		return;
	}

	/* Pane header buttons (^, v, Save) */
	int hy = GA_TITLE_H + 4;
	if (ga_in(lx, ly, w - 106, hy, 20, 18)) {
		if (pane_scroll > 0) pane_scroll--;
		return;
	}
	if (ga_in(lx, ly, w - 82, hy, 20, 18)) {
		if (pane_scroll < 12) pane_scroll++;
		return;
	}
	if (ga_in(lx, ly, w - 58, hy, 48, 18)) {
		m4kk1_conf_save();
		return;
	}

	/* Interactive row click inside right pane */
	int y0 = GA_TITLE_H + 30;
	if (ly >= y0 && ly < h - 22) {
		int vis = (ly - y0) / 22;
		activate_row(pane_scroll + vis);
	}
}

static int pf_tab_rows(int t)
{
	if (t == PF_IT_APPEAR)  return 13;
	if (t == PF_IT_DETAIL)  return 18;
	if (t == PF_IT_PRIVACY) return 19;
	if (t == PF_IT_DEV)     return 11;
	if (t == PF_IT_MACHINE) return 0;
	return 5;
}

int pf_wheel(int lx, int ly, int dz)
{
	(void)ly;
	if (dz == 0)
		return 0;
	int step = dz > 0 ? 1 : -1;
	if (dz > 2) step = 2;
	if (dz < -2) step = -2;

	if (lx < PF_TAB_W) {
		int max_vis = (app.h - (GA_TITLE_H + 4) - 24) / 20;
		if (max_vis < 1) max_vis = 1;
		int max_nav = PF_ITEMS - max_vis;
		if (max_nav < 0) max_nav = 0;
		int nv = nav_scroll + step;
		if (nv < 0) nv = 0;
		if (nv > max_nav) nv = max_nav;
		if (nv != nav_scroll) {
			nav_scroll = nv;
			return 1;
		}
		return 0;
	}

	int total = pf_tab_rows(tab);
	int max_vis = (app.h - (GA_TITLE_H + 30) - 24) / 22;
	if (max_vis < 1) max_vis = 1;
	int max_pane = total - max_vis;
	if (max_pane < 0) max_pane = 0;
	int pv = pane_scroll + step;
	if (pv < 0) pv = 0;
	if (pv > max_pane) pv = max_pane;
	if (pv != pane_scroll) {
		pane_scroll = pv;
		return 1;
	}
	return 0;
}

void pf_handle_key(int ch, int *dirty)
{
	if (ch == 'q' || ch == 27) {
		if (rename_mode) { rename_mode = 0; rename_len = 0; *dirty = 1; }
		else m4k_exit(0);
		return;
	}
	if (rename_mode) {
		if (ch == '\n' || ch == '\r') {
			if (rename_len > 0) {
				input_tmp[rename_len] = '\0';
				pf_copy_str(account_name, sizeof(account_name), input_tmp);
				conf_write("account", account_name);
			}
			rename_mode = 0; rename_len = 0; *dirty = 1;
		} else if (ch == 8 || ch == 127) {
			if (rename_len > 0) rename_len--;
			*dirty = 1;
		} else if (ch >= 32 && ch < 127 && rename_len < 15) {
			input_tmp[rename_len++] = (char)ch;
			*dirty = 1;
		}
		return;
	}

	if (ch == 'd' || ch == 'D') {
		ui_dark = !ui_dark; apply_ui_theme(); *dirty = 1;
	} else if (ch == 's' || ch == 'S') {
		m4kk1_conf_save(); *dirty = 1;
	} else if (ch == ',' || ch == '[') {
		tab = (tab + PF_ITEMS - 1) % PF_ITEMS;
		pane_scroll = 0;
		if (tab < nav_scroll) nav_scroll = tab;
		*dirty = 1;
	} else if (ch == '.' || ch == ']') {
		tab = (tab + 1) % PF_ITEMS;
		pane_scroll = 0;
		int max_vis = (app.h - (GA_TITLE_H + 4) - 24) / 20;
		if (tab >= nav_scroll + max_vis) nav_scroll = tab - max_vis + 1;
		*dirty = 1;
	} else if (ch == 'j' || ch == 'J') {
		if (pane_scroll < 12) { pane_scroll++; *dirty = 1; }
	} else if (ch == 'k' || ch == 'K') {
		if (pane_scroll > 0) { pane_scroll--; *dirty = 1; }
	} else if (ch == 'n') {
		rename_mode = 1; rename_len = 0; *dirty = 1;
	}
}
