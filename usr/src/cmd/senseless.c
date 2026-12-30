/* M4KK1 4P1 · Senseless package installer and local tweak-chain, 2026-12-30. */
#include "m4sh.h"
#include "../lib/sl_catalog.h"

static struct sl_app apps[SL_LIMIT];

/** Report a failure to interactive and scripted callers. */
static void sl_error(const char *reason) {
	out_puts("Senseless: ");
	out_puts(reason);
	out_puts("\n");
	musr_cmd_status = 1;
}

/** Read a complete fixed-size record, tolerating short reads. */
static int sl_read(int fd, unsigned char *buf, int n) {
	while (n > 0) {
		int r = musr_sc_read(fd, buf, n);
		if (r <= 0 || r > n)
			return -1;
		buf += r;
		n -= r;
	}
	return 0;
}

/** Consume a container header, leaving the input at the ELF payload. */
static int sl_header(int fd, uint32_t *size) {
	unsigned char h[72];
	if (sl_read(fd, h, 16))
		return 0;
	int offset = sl_word(h + 4);
	if ((offset != 64 && offset != 72) || sl_read(fd, h + 16, offset - 16))
		return 0;
	*size = sl_word(h + 8);
	return sl_target(h, offset);
}

/** Copy or compare the complete payload. Reject trailing and truncated data. */
static int sl_transfer(int src, int dst, uint32_t size, int verify) {
	static unsigned char buf[4096], check[4096];
	uint32_t total = 0;
	for (;;) {
		int want = sizeof(buf);
		if (size && size - total < sizeof(buf))
			want = size - total;
		if (!want)
			break;
		int n = musr_sc_read(src, buf, want);
		if (n < 0 || n > want || total + n > SL_MAX_BYTES)
			return -1;
		if (!n)
			break;
		if (verify) {
			if (sl_read(dst, check, n))
				return -1;
			for (int i = 0; i < n; i++)
				if (check[i] != buf[i])
					return -1;
		} else if (musr_sc_write(dst, buf, n) != n) {
			return -1;
		}
		total += n;
	}
	if ((size && total != size) || musr_sc_read(src, buf, 1) != 0 ||
	    (verify && musr_sc_read(dst, buf, 1) != 0))
		return -1;
	return (int)total;
}

/** Never execute a package as part of installation. */
static int sl_install(const char *arg) {
	char path[256], file[SL_ID + 2], tmp[48] = SL_DIR "/.pending-";
	struct sl_app app;
	unsigned char head[52];
	uint32_t size = 0;
	if (musr_strlen(arg) + musr_strlen(cwd) + 2 >= sizeof(path))
		return -1;
	cwd_to_abs(arg, path, sizeof(path));
	const char *base = musr_basename(path);
	int n = (int)musr_strlen(base) - 5;
	if (!sl_id(base, n) || musr_strcmp(base + n, ".prog"))
		return -1;
	musr_sc_mkdir(SL_DIR);
	int count = sl_scan(apps, 0);
	if (count < 0 || count >= SL_LIMIT)
		return -1;
	musr_strncpy(file, base, n+1);
	for (int i = 0; i < count; i++)
		if (!musr_strcmp(file, apps[i].name))
			return -2;

	int src = musr_sc_open(path, O_RDONLY);
	if (src < 0)
		return -1;
	int ok = sl_read(src, head, 52) == 0;
	musr_sc_close(src);
	if (!ok)
		return -1;
	int raw = sl_word(head) == 0x464c457fu;
	src = musr_sc_open(path, O_RDONLY);
	if (src < 0)
		return -1;
	int target = raw ? SL_DESKTOP : sl_header(src, &size);
	if (!target) {
		musr_sc_close(src);
		return -1;
	}
	file[n] = '.';
	file[n+1] = target == SL_BOTH ? 'u' : 'd';
	file[n+2] = 0;
	if (!sl_app_entry(&app, file, 0)) {
		musr_sc_close(src);
		return -1;
	}
	int pos = musr_strlen(tmp);
	uint32_t pid = musr_sc_getpid();
	do {
		tmp[pos++] = '0' + pid % 10;
		pid /= 10;
	} while (pid);
	tmp[pos] = 0;
	int dst = musr_sc_open(tmp, O_RDONLY);
	if (dst >= 0) {
		musr_sc_close(dst);
		musr_sc_close(src);
		return -1;
	}
	dst = musr_sc_open(tmp, O_CREAT | O_WRONLY);
	if (dst < 0) {
		musr_sc_close(src);
		return -1;
	}
	int bytes = sl_transfer(src, dst, size, 0);
	musr_sc_close(src);
	musr_sc_close(dst);
	if (bytes < 52)
		goto fail;
	dst = musr_sc_open(tmp, O_RDONLY);
	if (dst < 0)
		goto fail;
	ok = !sl_read(dst, head, 52) && sl_elf(head, bytes);
	musr_sc_close(dst);
	if (!ok)
		goto fail;
	src = musr_sc_open(path, O_RDONLY);
	dst = musr_sc_open(tmp, O_RDONLY);
	ok = src >= 0 && dst >= 0 &&
		(raw || (sl_header(src, &size) == target && size == (uint32_t)bytes)) &&
		sl_transfer(src, dst, bytes, 1) == bytes;
	if (src >= 0)
		musr_sc_close(src);
	if (dst >= 0)
		musr_sc_close(dst);
	if (!ok || musr_sc_rename(tmp, app.path) != 0)
		goto fail;
	out_puts("Installed ");
	out_puts(app.name);
	out_puts(target == SL_BOTH ? " [desktop + phone]\n" : " [desktop]\n");
	return 0;
fail:
	musr_sc_unlink(tmp);
	return -1;
}

/** Match acknowledgments to the kernel-issued request sequence. */
static int sl_rpc(struct sl_packet *p) {
	struct m4k_bus_msg msg;
	p->time = musr_sc_uptime();
	int seq = m4k_bus_publish(M4K_BUS_TOPIC_SENSELESS, SL_REQUEST, p, sizeof(*p), 0);
	if (seq <= 0)
		return -1;
	uint32_t cursor = seq;
	while (musr_sc_uptime() - p->time < SL_TTL) {
		int r = m4k_bus_read(M4K_BUS_TOPIC_SENSELESS, &cursor, &msg);
		if (r < 0)
			break;
		if (!r) {
			m4k_sleep(10);
			continue;
		}
		if (msg.key == SL_REPLY && msg.len == sizeof(*p)) {
			struct sl_packet reply;
			memcpy(&reply, msg.data, sizeof(reply));
			if (reply.request == (uint32_t)seq && reply.op == p->op) {
				*p = reply;
				return p->result;
			}
		}
	}
	return -1;
}

/** Report resource counts only. Contents stay on the phone. */
static void sl_status(struct sl_packet *p) {
	struct utsname u;
	struct m4k_clip_info clip;
	static struct m4k_bus_bypass_item items[M4K_BYPASS_MAX];
	out_puts(musr_sc_uname(&u) == 0 && u.nodename[0] ? u.nodename : "M4KK1");
	out_puts(" Senseless   ");
	int route = m4k_display_route(M4K_DISPLAY_QUERY, 0);
	out_puts(route == 2 ? "external desktop" : p->mobile ? "phone" : "local desktop");
	out_puts("   ");
	print_u32(p->width);
	out_puts("x");
	print_u32(p->height);
	out_puts("   workspace ");
	print_u32(p->desktop+1);
	out_puts("   clients ");
	print_u32(p->windows);
	out_puts(p->debug ? "\ntweak-chain enabled\n" : "\ntweak-chain off (Sys+Shift+S)\n");
	out_puts(route == 2 ? "External display active, phone panel on\n" :
		 route == 1 ? "External display suspended\n" : "External display not connected\n");
	out_puts("Shared storage /export   Bluetooth unavailable\nClipboard bytes ");
	if (m4k_clipboard_info(&clip) < 0)
		out_puts("n/a");
	else
		print_u32(clip.length);
	int count = m4k_bypass_list(items, M4K_BYPASS_MAX);
	out_puts("   Bypass items ");
	if (count < 0)
		out_puts("n/a");
	else
		print_u32(count);
	out_puts("\n");
}

/** Reject signs, overflow, non-decimal coordinates and empty strings. */
static int sl_coord(const char *s, uint32_t *out) {
	uint32_t x = 0;
	if (!*s)
		return 0;
	while (*s) {
		if (*s < '0' || *s > '9' || x > 999)
			return 0;
		x = 10*x + (*s++ - '0');
	}
	*out = x;
	return 1;
}

/** Local client shared by both shell commands. */
static void sl_command(int ac, char **av, int debug) {
	struct sl_packet p;
	memset(&p, 0, sizeof(p));
	musr_cmd_status = 0;
	const char *a = ac > 1 ? av[1] : "status";
	if (ac <= 2 && (!musr_strcmp(a, "status") || !musr_strcmp(a, "devices")))
		p.op = SL_STATUS;
	else if (!debug && ac == 2 && !musr_strcmp(a, "desktop"))
		p.op = SL_DESK;
	else if (!debug && ac == 2 && !musr_strcmp(a, "phone"))
		p.op = SL_PHONE;
	else if (!debug && ac == 3 && !musr_strcmp(a, "install")) {
		if (m4k_getuid() != 0) {
			sl_error("installation needs device administrator");
			return;
		}
		int result = sl_install(av[2]);
		if (result) {
			sl_error(result == -2 ? "already installed" : "cannot install .prog (ID, format, architecture or storage)");
			return;
		}
		p.op = SL_REFRESH;
	} else if (!debug && !musr_strcmp(a, "apps") && (ac == 2 ||
		   (ac == 3 && !musr_strcmp(av[2], "phone")))) {
		int count = sl_scan(apps, ac == 3);
		if (count < 0) {
			sl_error("cannot read catalog");
			return;
		}
		for (int i = 0; i < count; i++) {
			out_puts(apps[i].name);
			out_puts(apps[i].target == SL_BOTH ? " [desktop + phone]\n" : " [desktop]\n");
		}
		if (!count)
			out_puts("No installed apps\n");
		return;
	} else if (ac == 3 && (!debug && !musr_strcmp(a, "launch")) && sl_id(av[2], musr_strlen(av[2]))) {
		p.op = SL_LAUNCH;
		musr_strncpy(p.name, av[2], sizeof(p.name));
	} else if (debug && ac == 2 && !musr_strcmp(a, "inspect"))
		p.op = SL_INSPECT;
	else if (debug && ac == 2 && !musr_strcmp(a, "disconnect"))
		p.op = SL_DETACH;
	else if (debug && ac == 3 && !musr_strcmp(a, "key") && musr_strlen(av[2]) < SL_ID) {
		p.op = SL_KEY;
		musr_strncpy(p.name, av[2], sizeof(p.name));
	} else if (debug && ac == 4 && !musr_strcmp(a, "tap") &&
		   sl_coord(av[2], &p.x) && sl_coord(av[3], &p.y))
		p.op = SL_TAP;
	else {
		sl_error(debug ? "tweak-chain devices|inspect|disconnect|key apps|back|next|control|bypass|tap X Y" :
			"senseless status|desktop|phone|install FILE.prog|apps [phone]|launch NAME");
		return;
	}
	int r = sl_rpc(&p);
	if (p.op == SL_REFRESH) {
		if (r)
			out_puts("Open the app grid again to refresh.\n");
		return;
	}
	if (r == -2)
		sl_error("locked or debugging disabled (Sys+Shift+S)");
	else if (r == -4)
		sl_error("external display required or unavailable");
	else if (r == -3)
		sl_error("invalid target or action");
	else if (r)
		sl_error("no response from local desktop or access denied");
	else if (p.op == SL_STATUS || p.op == SL_INSPECT)
		sl_status(&p);
	else
		out_puts(p.op == SL_LAUNCH ? "Launch requested\n" : "OK\n");
}

/** Manage mobile and desktop apps on one host. */
void musr_cmd_senseless(int ac, char **av) {
	sl_command(ac, av, 0);
}

/** Inspect and remotely drive an explicitly authorized local session. */
void musr_cmd_tweak_chain(int ac, char **av) {
	sl_command(ac, av, 1);
}
