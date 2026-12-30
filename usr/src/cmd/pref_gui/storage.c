/*
 * M4KK1 4P1 - usr/src/cmd/pref_gui/storage.c
 * Description: System Preferences config persistence, storage/network polling,
 *              wallpaper scanning, theme application, and audio test chime.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "pref.h"

void pf_copy_str(char *dst, int cap, const char *src)
{
	int i = 0;
	while (src && src[i] && i < cap - 1) {
		dst[i] = src[i];
		i++;
	}
	dst[i] = '\0';
}

void pf_append(char *dst, int cap, const char *src)
{
	int o = ga_strlen(dst);
	int i = 0;
	while (src && src[i] && o < cap - 1)
		dst[o++] = src[i++];
	dst[o] = '\0';
}

void pf_fmt_size(uint32_t kb, char *out, int cap)
{
	char num[16];
	out[0] = '\0';
	if (kb >= 2048u) {
		uint32_t mb = (kb + 512u) / 1024u;
		ga_itoa((int)mb, num);
		pf_append(out, cap, num);
		pf_append(out, cap, " MB");
	} else {
		ga_itoa((int)kb, num);
		pf_append(out, cap, num);
		pf_append(out, cap, " KB");
	}
}

void pf_fmt_short_ratio(uint32_t used_kb, uint32_t tot_kb,
                        char *out, int cap)
{
	char n1[12], n2[12];
	out[0] = '\0';
	if (tot_kb >= 2048u) {
		ga_itoa((int)((used_kb + 512u) / 1024u), n1);
		ga_itoa((int)((tot_kb + 512u) / 1024u), n2);
		pf_append(out, cap, n1);
		pf_append(out, cap, "/");
		pf_append(out, cap, n2);
		pf_append(out, cap, "M");
	} else {
		ga_itoa((int)used_kb, n1);
		ga_itoa((int)tot_kb, n2);
		pf_append(out, cap, n1);
		pf_append(out, cap, "/");
		pf_append(out, cap, n2);
		pf_append(out, cap, "K");
	}
}

void pf_ip_str(uint32_t ip, char *out)
{
	uint8_t *o = (uint8_t *)&ip;
	int n = 0;
	for (int i = 3; i >= 0; i--) {
		int v = o[i];
		if (v >= 100) { out[n++] = (char)('0' + v / 100); v %= 100; }
		if (v >= 10 || o[i] >= 100) out[n++] = (char)('0' + v / 10);
		out[n++] = (char)('0' + v % 10);
		if (i > 0) out[n++] = '.';
	}
	out[n] = '\0';
}

/* ── persistence ── */
void conf_write(const char *key, const char *val)
{
	char path[48];
	path[0] = '\0';
	pf_append(path, sizeof(path), "/export/cfg/pref/");
	pf_append(path, sizeof(path), key);
	pf_append(path, sizeof(path), ".conf");

	int fd = musr_sc_open(path, 0x102); /* O_CREAT|O_WRONLY (no O_TRUNC on YAFS) */
	if (fd < 0) fd = musr_sc_open(path, 0x01);
	if (fd < 0) return;
	musr_sc_write(fd, val, ga_strlen(val));
	musr_sc_write(fd, "\n", 1);
	musr_sc_close(fd);
}

int conf_read(const char *key, char *out, int max)
{
	char path[48];
	path[0] = '\0';
	pf_append(path, sizeof(path), "/export/cfg/pref/");
	pf_append(path, sizeof(path), key);
	pf_append(path, sizeof(path), ".conf");

	int fd = musr_sc_open(path, 0);
	if (fd < 0) fd = musr_sc_open(path, O_RDONLY);
	if (fd < 0) return -1;
	int n = musr_sc_read(fd, out, max - 1);
	musr_sc_close(fd);
	if (n <= 0) return -1;
	while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r'))
		n--;
	out[n] = '\0';
	return n;
}

void m4kk1_conf_defaults(void)
{
	cfg.round_radius = 8;
	cfg.gaps_in = 4;
	cfg.dynamic_opacity = 1;
	cfg.blur_passes = 2;
	cfg.vibrancy = 1;
	cfg.blur_xray = 0;
	cfg.anim_speed = 2;

	cfg.scheduler = 0;       /* LNN+EEVDF */
	cfg.preempt = 2;         /* Preempt */
	cfg.tickless_idle = 1;
	cfg.huge_pages = 0;
	cfg.cow_cache = 1;
	cfg.yafs_compress = 2;   /* M-Compress */
	cfg.block_size = 0;      /* 4K */
	cfg.log_level = 0;       /* INFO */
	cfg.kasan = 0;
	cfg.dirty_merge = 1;
	cfg.aa_engine = 0;       /* SIMD */
	cfg.aa_scale = 1;        /* 2x */
	cfg.lazy_render = 1;
	cfg.cap_audit = 1;
	cfg.update_branch = 1;   /* ahead */

	cfg.onion_routing = 0;
	cfg.dns_proto = 1;       /* DoH */
	cfg.dns_leak_prot = 1;
	cfg.kill_switch = 0;
	cfg.mac_random = 1;
	cfg.tcp_ts_obf = 1;
	cfg.anti_inject = 1;
	cfg.no_handle_scan = 1;
	cfg.strict_wx = 1;
	cfg.bypass_integrity = 1;
	cfg.syscall_ratelimit = 1;
	cfg.ipc_eavesdrop = 1;
	cfg.zero_telemetry = 1;
	cfg.port_lockdown = 0;
	cfg.cap_prompt = 1;
	cfg.invisible_mode = 0;

	cfg.compiler = 0;        /* CCF */
	cfg.debugger = 0;        /* MDB */
	cfg.opt_level = 2;       /* -O2 */
	cfg.target_arch = 4;     /* i386 */
	cfg.live_target = 1;     /* Ring 3 */
	cfg.live_strategy = 1;   /* Replace */
	cfg.auto_daemon = 0;     /* Always On */
	cfg.ssh_enabled = 0;
	cfg.net_mount_enabled = 1;
	cfg.net_mount_verify = 1;
	cfg.bt_enabled = 1;
	cfg.proxy_mode = 0;
	cfg.power_prof = 0;
}

static void kv_add(char *buf, int cap, const char *k, int v)
{
	char num[12];
	pf_append(buf, cap, k);
	pf_append(buf, cap, "=");
	ga_itoa(v, num);
	pf_append(buf, cap, num);
	pf_append(buf, cap, "\n");
}

static void pf_apply_sysctl(void)
{
	/* Push live Detail Preference & Privacy settings to kernel via M4K_SYS_SYSCTL */
	(void)m4k_sc3(0x4D00007Cu, 1u, 1u, (uint32_t)cfg.log_level);
	(void)m4k_sc3(0x4D00007Cu, 1u, 2u, (uint32_t)cfg.scheduler);
	(void)m4k_sc3(0x4D00007Cu, 1u, 3u, (uint32_t)cfg.preempt);
	(void)m4k_sc3(0x4D00007Cu, 1u, 4u, (uint32_t)cfg.yafs_compress);
	(void)m4k_sc3(0x4D00007Cu, 1u, 5u, (uint32_t)cfg.strict_wx);
	(void)m4k_sc3(0x4D00007Cu, 1u, 6u, (uint32_t)cfg.syscall_ratelimit);
	(void)m4k_sc3(0x4D00007Cu, 1u, 7u, (uint32_t)cfg.cap_audit);
	(void)m4k_sc3(0x4D00007Cu, 1u, 8u, (uint32_t)cfg.kasan);
	(void)m4k_sc3(0x4D00007Cu, 1u, 9u, (uint32_t)cfg.dirty_merge);
	(void)m4k_sc3(0x4D00007Cu, 1u, 10u, (uint32_t)cfg.update_branch);
	/* Notify Sprach compositor to hot-reload Appearance from /etc/m4kk1.conf */
	struct copland_shm *shm = copland_shm_get();
	if (shm && shm->magic == COPLAND_SHM_MAGIC)
		shm->dirty = 1;
}

void m4kk1_conf_save(void)
{
	/* Preserve form_factor line if already present in /etc/m4kk1.conf (R2-18) */
	char preserved_ff[48];
	preserved_ff[0] = '\0';
	{
		static char oldbuf[1536];
		int ofd = musr_sc_open(PF_M4KK1_CONF, O_RDONLY);
		if (ofd >= 0) {
			int on = musr_sc_read(ofd, oldbuf, (int)sizeof(oldbuf) - 1);
			musr_sc_close(ofd);
			if (on > 0) {
				oldbuf[on] = '\0';
				int p = 0;
				while (p < on) {
					int ls = p;
					while (p < on && oldbuf[p] != '\n' && oldbuf[p] != '\r') p++;
					int ll = p - ls;
					if (ll > 12 && oldbuf[ls] == 'f' && oldbuf[ls+1] == 'o' &&
					    oldbuf[ls+2] == 'r' && oldbuf[ls+3] == 'm' &&
					    oldbuf[ls+4] == '_' && oldbuf[ls+5] == 'f' &&
					    oldbuf[ls+11] == '=') {
						int cp = ll < (int)sizeof(preserved_ff) - 2 ? ll : (int)sizeof(preserved_ff) - 2;
						for (int i = 0; i < cp; i++) preserved_ff[i] = oldbuf[ls + i];
						preserved_ff[cp] = '\n';
						preserved_ff[cp + 1] = '\0';
						break;
					}
					while (p < on && (oldbuf[p] == '\n' || oldbuf[p] == '\r')) p++;
				}
			}
		}
	}

	static char buf[1536];
	buf[0] = '\0';
	pf_append(buf, sizeof(buf), "# M4KK1 System Configuration\n");
	if (preserved_ff[0])
		pf_append(buf, sizeof(buf), preserved_ff);
	kv_add(buf, sizeof(buf), "theme", ui_dark);
	kv_add(buf, sizeof(buf), "log_level", cfg.log_level);
	kv_add(buf, sizeof(buf), "sched_mode", cfg.scheduler);
	kv_add(buf, sizeof(buf), "preempt_mode", cfg.preempt);
	kv_add(buf, sizeof(buf), "yafs_compress", cfg.yafs_compress);
	kv_add(buf, sizeof(buf), "strict_wx", cfg.strict_wx);
	kv_add(buf, sizeof(buf), "syscall_ratelimit", cfg.syscall_ratelimit);
	kv_add(buf, sizeof(buf), "cap_audit_log", cfg.cap_audit);
	kv_add(buf, sizeof(buf), "kasan_detect", cfg.kasan);
	kv_add(buf, sizeof(buf), "dirty_rect_merge", cfg.dirty_merge);
	kv_add(buf, sizeof(buf), "onion_routing", cfg.onion_routing);
	kv_add(buf, sizeof(buf), "dns_proto", cfg.dns_proto);
	kv_add(buf, sizeof(buf), "zero_telemetry", cfg.zero_telemetry);
	kv_add(buf, sizeof(buf), "invisible_mode", cfg.invisible_mode);
	kv_add(buf, sizeof(buf), "compiler", cfg.compiler);
	kv_add(buf, sizeof(buf), "debugger", cfg.debugger);
	kv_add(buf, sizeof(buf), "opt_level", cfg.opt_level);
	kv_add(buf, sizeof(buf), "target_arch", cfg.target_arch);
	kv_add(buf, sizeof(buf), "live_target", cfg.live_target);
	kv_add(buf, sizeof(buf), "live_strategy", cfg.live_strategy);
	kv_add(buf, sizeof(buf), "auto_daemon", cfg.auto_daemon);
	kv_add(buf, sizeof(buf), "update_branch", cfg.update_branch);
	kv_add(buf, sizeof(buf), "aa_engine", cfg.aa_engine);
	kv_add(buf, sizeof(buf), "aa_scale", cfg.aa_scale);
	kv_add(buf, sizeof(buf), "round_radius", cfg.round_radius);
	kv_add(buf, sizeof(buf), "gaps_in", cfg.gaps_in);
	kv_add(buf, sizeof(buf), "gaps_out", cfg.gaps_in * 2);
	kv_add(buf, sizeof(buf), "blur_passes", cfg.blur_passes);
	kv_add(buf, sizeof(buf), "blur_size", cfg.blur_passes);
	kv_add(buf, sizeof(buf), "dynamic_opacity", cfg.dynamic_opacity);
	kv_add(buf, sizeof(buf), "ssh_enabled", cfg.ssh_enabled);
	kv_add(buf, sizeof(buf), "net_mount_enabled", cfg.net_mount_enabled);
	kv_add(buf, sizeof(buf), "net_mount_verify", cfg.net_mount_verify);
	kv_add(buf, sizeof(buf), "power_prof", cfg.power_prof);

	int fd = musr_sc_open(PF_M4KK1_CONF, 0x102);
	if (fd < 0) fd = musr_sc_open(PF_M4KK1_CONF, 0x01);
	if (fd >= 0) {
		musr_sc_write(fd, buf, ga_strlen(buf));
		musr_sc_close(fd);
		pf_apply_sysctl();
		(void)m4k_sc3(0x4D00007Cu, 2u, 0u, 0u);
		pf_copy_str(pf_status, sizeof(pf_status), "Saved & applied via sysctl");
	} else {
		pf_apply_sysctl();
		pf_copy_str(pf_status, sizeof(pf_status), "Applied live (conf write failed)");
	}
}

void m4kk1_conf_load(void)
{
	static char buf[1024];
	int fd = musr_sc_open(PF_M4KK1_CONF, 0);
	if (fd < 0) fd = musr_sc_open(PF_M4KK1_CONF, O_RDONLY);
	if (fd < 0) return;
	int n = musr_sc_read(fd, buf, (int)sizeof(buf) - 1);
	musr_sc_close(fd);
	if (n <= 0) return;
	buf[n] = '\0';

	int p = 0;
	while (p < n) {
		char k[32], vs[16];
		int ki = 0, vi = 0;
		while (p < n && buf[p] != '=' && buf[p] != '\n') {
			if (ki < 31) k[ki++] = buf[p];
			p++;
		}
		k[ki] = '\0';
		if (p < n && buf[p] == '=') {
			p++;
			while (p < n && buf[p] != '\n' && buf[p] != '\r') {
				if (vi < 15) vs[vi++] = buf[p];
				p++;
			}
		}
		vs[vi] = '\0';
		while (p < n && (buf[p] == '\n' || buf[p] == '\r')) p++;
		if (k[0] == '#' || k[0] == '\0' || vi == 0) continue;
		int v = musr_atoi(vs);
		if (musr_strcmp(k, "log_level") == 0) cfg.log_level = v;
		else if (musr_strcmp(k, "sched_mode") == 0 || musr_strcmp(k, "scheduler") == 0) cfg.scheduler = v;
		else if (musr_strcmp(k, "preempt_mode") == 0 || musr_strcmp(k, "preempt") == 0) cfg.preempt = v;
		else if (musr_strcmp(k, "yafs_compress") == 0) cfg.yafs_compress = v;
		else if (musr_strcmp(k, "strict_wx") == 0) cfg.strict_wx = v;
		else if (musr_strcmp(k, "syscall_ratelimit") == 0) cfg.syscall_ratelimit = v;
		else if (musr_strcmp(k, "cap_audit_log") == 0 || musr_strcmp(k, "cap_audit") == 0) cfg.cap_audit = v;
		else if (musr_strcmp(k, "kasan_detect") == 0 || musr_strcmp(k, "kasan") == 0) cfg.kasan = v;
		else if (musr_strcmp(k, "dirty_rect_merge") == 0 || musr_strcmp(k, "dirty_merge") == 0) cfg.dirty_merge = v;
		else if (musr_strcmp(k, "onion_routing") == 0) cfg.onion_routing = v;
		else if (musr_strcmp(k, "dns_proto") == 0) cfg.dns_proto = v;
		else if (musr_strcmp(k, "zero_telemetry") == 0) cfg.zero_telemetry = v;
		else if (musr_strcmp(k, "invisible_mode") == 0) cfg.invisible_mode = v;
		else if (musr_strcmp(k, "compiler") == 0) cfg.compiler = v;
		else if (musr_strcmp(k, "debugger") == 0) cfg.debugger = v;
		else if (musr_strcmp(k, "opt_level") == 0) cfg.opt_level = v;
		else if (musr_strcmp(k, "target_arch") == 0) cfg.target_arch = v;
		else if (musr_strcmp(k, "live_target") == 0) cfg.live_target = v;
		else if (musr_strcmp(k, "live_strategy") == 0) cfg.live_strategy = v;
		else if (musr_strcmp(k, "auto_daemon") == 0) cfg.auto_daemon = v;
		else if (musr_strcmp(k, "update_branch") == 0) cfg.update_branch = v;
		else if (musr_strcmp(k, "aa_engine") == 0) cfg.aa_engine = v;
		else if (musr_strcmp(k, "aa_scale") == 0) cfg.aa_scale = v;
		else if (musr_strcmp(k, "round_radius") == 0) cfg.round_radius = v;
		else if (musr_strcmp(k, "blur_passes") == 0) cfg.blur_passes = v;
		else if (musr_strcmp(k, "dynamic_opacity") == 0) cfg.dynamic_opacity = v;
		else if (musr_strcmp(k, "ssh_enabled") == 0) cfg.ssh_enabled = v;
		else if (musr_strcmp(k, "net_mount_enabled") == 0) cfg.net_mount_enabled = v;
		else if (musr_strcmp(k, "net_mount_verify") == 0) cfg.net_mount_verify = v;
		else if (musr_strcmp(k, "power_prof") == 0) cfg.power_prof = v;
	}
}

static int pf_ends_m4v(const char *s)
{
	int n = ga_strlen(s);
	if (n < 4) return 0;
	char a = s[n - 3], b = s[n - 2], c = s[n - 1];
	if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
	if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
	if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
	return s[n - 4] == '.' && a == 'm' && b == '4' && c == 'v';
}

void scan_wallpapers(void)
{
	m4v_count = 0;
	int fd = musr_sc_open("/export/wallpapers", O_RDONLY);
	if (fd < 0) return;
	static struct dirent dbuf[24];
	int n = musr_sc_getdents(fd, dbuf, 24);
	musr_sc_close(fd);
	if (n <= 0) return;
	if (n > 24) n = 24;
	for (int i = 0; i < n && m4v_count < PF_MAX_M4V; i++) {
		if (dbuf[i].type == 2) continue;
		if (pf_ends_m4v(dbuf[i].name)) {
			pf_copy_str(m4v_files[m4v_count], sizeof(m4v_files[0]), dbuf[i].name);
			m4v_count++;
		}
	}
}

static uint32_t dir_weight_kb(const char *path)
{
	int fd = musr_sc_open(path, O_RDONLY);
	if (fd < 0) return 0;
	static struct dirent dbuf[32];
	int n = musr_sc_getdents(fd, dbuf, 32);
	musr_sc_close(fd);
	if (n <= 0) return 0;
	if (n > 32) n = 32;
	uint32_t kb = 0;
	for (int i = 0; i < n; i++) {
		uint32_t sz = (uint32_t)dbuf[i].size;
		kb += (sz + 1023u) / 1024u;
		if (sz == 0) kb += 4u;
	}
	return kb;
}

static const char *pf_next_tok(const char *p, char *out, int cap)
{
	int i = 0;
	while (*p == ' ' || *p == '\t')
		p++;
	while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r') {
		if (i < cap - 1)
			out[i++] = *p;
		p++;
	}
	out[i] = '\0';
	return p;
}

static uint32_t pf_parse_u32(const char *s)
{
	uint32_t v = 0;
	while (*s >= '0' && *s <= '9') {
		uint32_t d = (uint32_t)(*s - '0');
		if (v > 429496729u)
			return 0xFFFFFFFFu;
		v = v * 10u + d;
		s++;
	}
	return v;
}

void poll_storage(void)
{
	int have_disk = 0;
	int yafs_valid = 0;
	int yafs_persist = 0;
	uint32_t yafs_tot_blk = 0;
	uint32_t yafs_used_blk = 0;
	char disk_name[16];
	char disk_mode[12];
	char disk_mb[16];
	disk_name[0] = '\0';
	disk_mode[0] = '\0';
	disk_mb[0] = '\0';

	/* Parse real drives & YAFS block stats from /proc/disks */
	{
		static char pbuf[2048];
		int pfd = musr_sc_open("/proc/disks", 0);
		if (pfd < 0) pfd = musr_sc_open("/proc/disks", O_RDONLY);
		if (pfd < 0) pfd = musr_sc_open("/sys/proc/disks", 0);
		if (pfd >= 0) {
			int pn = musr_sc_read(pfd, pbuf, (int)sizeof(pbuf) - 1);
			musr_sc_close(pfd);
			if (pn > 0) {
				pbuf[pn] = '\0';
				const char *p = pbuf;
				while (*p) {
					const char *line = p;
					while (*p && *p != '\n') p++;
					int llen = (int)(p - line);
					if (*p == '\n') p++;
					if (llen <= 0) continue;

					char lb[160];
					int cpy = llen < (int)sizeof(lb) - 1 ? llen : (int)sizeof(lb) - 1;
					for (int i = 0; i < cpy; i++) lb[i] = line[i];
					while (cpy > 0 && lb[cpy - 1] == '\r') cpy--;
					lb[cpy] = '\0';

					char tag[12];
					const char *q = pf_next_tok(lb, tag, (int)sizeof(tag));
					if (musr_strcmp(tag, "DISK") == 0 && !have_disk) {
						char ch[8], secs[16];
						q = pf_next_tok(q, disk_name, (int)sizeof(disk_name));
						q = pf_next_tok(q, ch, (int)sizeof(ch));
						q = pf_next_tok(q, disk_mode, (int)sizeof(disk_mode));
						q = pf_next_tok(q, secs, (int)sizeof(secs));
						q = pf_next_tok(q, disk_mb, (int)sizeof(disk_mb));
						(void)ch;
						(void)secs;
						have_disk = 1;
					} else if (musr_strcmp(tag, "YAFS") == 0) {
						char ps[8], tb[16], ub[16];
						q = pf_next_tok(q, ps, (int)sizeof(ps));
						q = pf_next_tok(q, tb, (int)sizeof(tb));
						q = pf_next_tok(q, ub, (int)sizeof(ub));
						yafs_persist = (ps[0] == '1') ? 1 : 0;
						yafs_tot_blk = pf_parse_u32(tb);
						yafs_used_blk = pf_parse_u32(ub);
						yafs_valid = 1;
					}
				}
			}
		}
	}

	struct statfs st;
	if (musr_sc_statfs(&st) == 0 && st.total_blocks > 0) {
		uint32_t blk_kb = st.block_size / 1024u;
		if (blk_kb == 0) blk_kb = 4u;
		st_total_kb = st.total_blocks * blk_kb;
		st_free_kb = st.free_blocks * blk_kb;
		st_used_kb = (st.total_blocks > st.free_blocks)
		             ? (st.total_blocks - st.free_blocks) * blk_kb : 0u;
	} else if (yafs_valid && yafs_tot_blk > 0) {
		st_total_kb = yafs_tot_blk * 4u;
		st_used_kb = yafs_used_blk * 4u;
		st_free_kb = (st_total_kb > st_used_kb) ? (st_total_kb - st_used_kb) : 0u;
	} else {
		st_total_kb = 0u;
		st_used_kb = 0u;
		st_free_kb = 0u;
	}

	if (have_disk && disk_name[0]) {
		mount_src[0] = '\0';
		pf_append(mount_src, sizeof(mount_src), disk_name);
		pf_append(mount_src, sizeof(mount_src), " ");
		pf_append(mount_src, sizeof(mount_src), disk_mb);
		pf_append(mount_src, sizeof(mount_src), "MB (");
		pf_append(mount_src, sizeof(mount_src), yafs_persist ? "YAFS" : disk_mode);
		pf_append(mount_src, sizeof(mount_src), ")");
	} else if (yafs_valid && !yafs_persist) {
		pf_copy_str(mount_src, sizeof(mount_src), "RAM0 (YAFS Live)");
	} else {
		static struct mount_entry mounts[MOUNT_MAX];
		int nm = musr_sc_mountinfo(mounts, MOUNT_MAX);
		pf_copy_str(mount_src, sizeof(mount_src), "YAFS (/)");
		if (nm > 0) {
			for (int i = 0; i < nm && i < MOUNT_MAX; i++) {
				if (mounts[i].mounted && mounts[i].target[0] == '/'
				    && mounts[i].target[1] == '\0' && mounts[i].source[0]) {
					mount_src[0] = '\0';
					pf_append(mount_src, sizeof(mount_src), mounts[i].source);
					pf_append(mount_src, sizeof(mount_src), " (");
					pf_append(mount_src, sizeof(mount_src), mounts[i].fstype);
					pf_append(mount_src, sizeof(mount_src), ")");
					break;
				}
			}
		}
	}

	uint32_t w_prog = dir_weight_kb("/bin") + 64u;
	uint32_t w_dl   = dir_weight_kb("/export/downloads") + dir_weight_kb("/tmp") + 16u;
	uint32_t w_file = dir_weight_kb("/export") + dir_weight_kb("/etc") + 32u;
	uint32_t w_sum  = w_prog + w_dl + w_file;
	if (w_sum == 0) w_sum = 1u;

	if (st_used_kb > 0) {
		st_prog_kb = (st_used_kb * w_prog) / w_sum;
		st_dl_kb   = (st_used_kb * w_dl) / w_sum;
		st_files_kb = (st_used_kb > st_prog_kb + st_dl_kb)
		              ? (st_used_kb - st_prog_kb - st_dl_kb) : 0u;
	} else {
		st_prog_kb = st_dl_kb = st_files_kb = 0u;
	}

	struct sysinfo si;
	if (musr_sc_sysinfo(&si) == 0 && si.total_ram > 0) {
		ram_total_kb = si.total_ram / 1024u;
		ram_used_kb  = si.used_ram / 1024u;
	} else {
		ram_total_kb = 0;
		ram_used_kb  = 0;
	}
}

void poll_network(void)
{
	net_ip = net_mask = net_gw = 0;
	net_up = musr_sc3(S_NETINFO, (uint32_t)&net_ip,
	                  (uint32_t)&net_mask, (uint32_t)&net_gw);
}

void load_all(void)
{
	char v[64];
	int n = conf_read("wallpaper", v, sizeof(v));
	if (n > 0) {
		if (musr_strpref(v, "dyn:")) {
			pf_copy_str(wp_dyn_name, sizeof(wp_dyn_name), v + 4);
			wp_theme = 6;
			for (int i = 0; i < PF_NDYN_BUILTIN; i++)
				if (musr_strcmp(wp_dyn_name, dyn_keys[i]) == 0)
					wp_theme = 6 + i;
			for (int i = 0; i < m4v_count; i++) {
				char full[48];
				full[0] = '\0';
				pf_append(full, sizeof(full), "/export/wallpapers/");
				pf_append(full, sizeof(full), m4v_files[i]);
				if (musr_strcmp(wp_dyn_name, full) == 0)
					wp_theme = 9 + i;
			}
		} else if (v[0] >= '0' && v[0] <= '9') {
			wp_theme = v[0] - '0';
			for (int i = 1; i < n; i++) {
				if (v[i] == '\n' && musr_strpref(v + i + 1, "dyn:")) {
					pf_copy_str(wp_dyn_name, sizeof(wp_dyn_name), v + i + 5);
					break;
				}
			}
		}
	}
	if (conf_read("theme", v, sizeof(v)) > 0 && (v[0] == '0' || v[0] == '1'))
		ui_dark = v[0] - '0';
	else
		ui_dark = (int)shm_ui_theme();
	if (conf_read("mouse", v, sizeof(v)) > 0 && v[0] >= '1' && v[0] <= '8')
		mouse_speed = v[0] - '0';
	if (conf_read("sound", v, sizeof(v)) > 0 && v[0] >= '0' && v[0] <= '8')
		sound_vol = v[0] - '0';
	char an[16];
	int an_n = conf_read("account", an, sizeof(an));
	if (an_n > 0 && an_n < 16)
		pf_copy_str(account_name, sizeof(account_name), an);
}

void apply_wallpaper(void)
{
	struct copland_shm *shm = copland_shm_get();
	if (shm && shm->magic == COPLAND_SHM_MAGIC) {
		shm->wallpaper_theme = (uint32_t)wp_theme;
		shm->dirty = 1;
	}
	char out[64];
	out[0] = '\0';
	if (wp_theme < PF_NSTATIC) {
		out[0] = (char)('0' + wp_theme);
		out[1] = '\0';
		wp_dyn_name[0] = '\0';
	} else if (wp_theme < PF_NSTATIC + PF_NDYN_BUILTIN) {
		int di = wp_theme - PF_NSTATIC;
		out[0] = (char)('0' + wp_theme);
		out[1] = '\n';
		out[2] = '\0';
		pf_append(out, sizeof(out), "dyn:");
		pf_append(out, sizeof(out), dyn_keys[di]);
		pf_copy_str(wp_dyn_name, sizeof(wp_dyn_name), dyn_keys[di]);
	} else {
		int mi = wp_theme - (PF_NSTATIC + PF_NDYN_BUILTIN);
		out[0] = '9';
		out[1] = '\n';
		out[2] = '\0';
		pf_append(out, sizeof(out), "dyn:/export/wallpapers/");
		if (mi >= 0 && mi < m4v_count) {
			pf_append(out, sizeof(out), m4v_files[mi]);
			wp_dyn_name[0] = '\0';
			pf_append(wp_dyn_name, sizeof(wp_dyn_name), "/export/wallpapers/");
			pf_append(wp_dyn_name, sizeof(wp_dyn_name), m4v_files[mi]);
		}
	}
	conf_write("wallpaper", out);
}

void apply_ui_theme(void)
{
	shm_set_ui_theme((uint32_t)ui_dark);
	char v[2] = { (char)('0' + (ui_dark ? 1 : 0)), '\0' };
	conf_write("theme", v);
}

void play_test_chime(void)
{
	static uint8_t chime[4096];
	if (sound_mute || sound_vol == 0) return;
	int scale = sound_vol * 28;
	for (int i = 0; i < 4096; i++) {
		int half = (i < 2048) ? 21 : 14;
		int ph = (i / half) % 2;
		int env = (4096 - i) * 16 / 4096;
		int v = ph ? 128 + (48 * scale * env) / (256 * 16)
		           : 128 - (48 * scale * env) / (256 * 16);
		if (v < 0) v = 0;
		if (v > 255) v = 255;
		chime[i] = (uint8_t)v;
	}
	m4k_play_pcm(chime, 4096);
}
