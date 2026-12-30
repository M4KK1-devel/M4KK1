/* M4KK1 desktop file transfers, 2026-12-29 */
#ifndef _M4KK1_UI_COPY_H_
#define _M4KK1_UI_COPY_H_

/** Compare both streams through EOF, accepting short reads. */
static int musr_copy_equal(const char *a, const char *b, int size) {
	char x[512], y[512];
	int f = musr_sc_open(a, O_RDONLY);
	int g = musr_sc_open(b, O_RDONLY);
	int ok = f >= 0 && g >= 0;
	while (ok) {
		int n = musr_sc_read(f, x, sizeof(x));
		if (n < 0 || n > size) { ok = 0; break; }
		if (!n) {
			ok = size == 0 && musr_sc_read(g, y, 1) == 0;
			break;
		}
		for (int i = 0; i < n;) {
			int k = musr_sc_read(g, y+i, n-i);
			if (k <= 0) { ok = 0; break; }
			i += k;
		}
		for (int i = 0; ok && i < n; i++)
			if (x[i] != y[i]) ok = 0;
		size -= n;
	}
	if (f >= 0) musr_sc_close(f);
	if (g >= 0) musr_sc_close(g);
	return ok;
}

/** YAFS rename refuses existing targets. Keep the old file until promotion. */
static int musr_copy_verified(const char *src, const char *dst, int replace) {
	char tmp[256], old[256], buf[2048];
	int len = musr_strlen(dst);
	if (len + 15 >= 256 || !musr_strcmp(src, dst)) return -1;
	int base = len;
	while (base && dst[base-1] != '/') base--;
	for (int i = 0; i < base; i++) old[i] = tmp[i] = dst[i];
	uint32_t pid = musr_sc_getpid();
	for (int i = 0; i < 13; i++) {
		tmp[base+i] = i < 5 ? ".m4k-"[i] : "0123456789abcdef"[pid & 15];
		old[base+i] = tmp[base+i];
		if (i >= 5) pid >>= 4;
	}
	old[base+1] = 'b';
	tmp[base+13] = old[base+13] = 0;
	if (!musr_strcmp(dst, tmp) || !musr_strcmp(dst, old)) return -1;
	int fd = musr_sc_open(tmp, O_RDONLY);
	if (fd >= 0) { musr_sc_close(fd); return -1; }
	fd = musr_sc_open(dst, O_RDONLY);
	int exists = fd >= 0;
	if (exists) {
		musr_sc_close(fd);
		if (!replace) return -1;
		fd = musr_sc_open(old, O_RDONLY);
		if (fd >= 0) { musr_sc_close(fd); return -1; }
	}
	int in = musr_sc_open(src, O_RDONLY);
	if (in < 0) return -1;
	int out = musr_sc_open(tmp, O_CREAT | O_WRONLY);
	if (out < 0) { musr_sc_close(in); return -1; }
	int total = 0;
	while (total >= 0) {
		int n = musr_sc_read(in, buf, sizeof(buf));
		if (n == 0) break;
		if (n < 0 || n > 2147483647-total) { total = -1; break; }
		total += n;
		for (int i = 0; i < n;) {
			int k = musr_sc_write(out, buf+i, n-i);
			if (k <= 0) { total = -1; break; }
			i += k;
		}
	}
	musr_sc_close(in);
	if (musr_sc_close(out) || total < 0 || !musr_copy_equal(src, tmp, total)
	    || (exists && musr_sc_rename(dst, old))) {
		musr_sc_unlink(tmp);
		return -1;
	}
	if (musr_sc_rename(tmp, dst)) {
		if (exists) musr_sc_rename(old, dst);
		musr_sc_unlink(tmp);
		return -1;
	}
	if (exists) musr_sc_unlink(old);
	return total;
}
#endif
