/* M4KK1 4P1 · Senseless application and local control contract, 2026-12-30. */
#ifndef _M4KK1_SENSELESS_H_
#define _M4KK1_SENSELESS_H_
#include <stdint.h>

#define SL_DIR "/export/apps"
#define SL_LIMIT 24
#define SL_ID 13
#define SL_MAX_BYTES (512u * 1024u)
#define SL_DESKTOP 1
#define SL_BOTH 3
#define SL_REQUEST 1u
#define SL_REPLY 2u
#define SL_TTL 3000u
#define SL_DEBUG_MS 300000u

enum sl_op {
	SL_STATUS = 1, SL_PHONE, SL_DESK, SL_LAUNCH, SL_REFRESH,
	SL_INSPECT, SL_KEY, SL_TAP, SL_DETACH
};

struct sl_packet {
	uint32_t time, request, op, x, y;
	char name[SL_ID];
	int result, mobile, debug, desktop, windows, width, height;
};

struct sl_app {
	char name[SL_ID], path[40];
	int target;
};

/** Restrict IDs to one displayable path component. */
static int sl_id(const char *s, int n) {
	if (n <= 0 || n >= SL_ID)
		return 0;
	for (int i = 0; i < n; i++) {
		char c = s[i];
		if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') &&
		    !(c >= '0' && c <= '9') && c != '_' && c != '-')
			return 0;
	}
	return 1;
}

/** Decode the filename of a published application. Ignore partial files. */
static int sl_app_entry(struct sl_app *app, const char *file, int phone) {
	int n = 0;
	while (n < SL_ID + 2 && file[n])
		n++;
	if (n < 3 || n >= SL_ID + 2 || file[n-2] != '.' ||
	    (file[n-1] != 'u' && file[n-1] != 'd') || !sl_id(file, n-2))
		return 0;
	app->target = file[n-1] == 'u' ? SL_BOTH : SL_DESKTOP;
	if (phone && app->target != SL_BOTH)
		return 0;
	int k = 0;
	const char *prefix = SL_DIR "/";
	while (*prefix)
		app->path[k++] = *prefix++;
	for (int i = 0; i <= n; i++) {
		app->path[k++] = file[i];
		if (i < n-2)
			app->name[i] = file[i];
	}
	app->name[n-2] = 0;
	return 1;
}

/** Read a little-endian field without an unaligned load. */
static uint32_t sl_word(const unsigned char *p) {
	return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
		((uint32_t)p[3] << 24);
}

/** M4PG v1. Only explicit SL01 capability declarations enable phone launch. */
static int sl_target(const unsigned char *h, int size) {
	if (size < 16 || sl_word(h) != 0x4750344du || sl_word(h + 12) != 1 ||
	    sl_word(h + 8) < 52 || sl_word(h + 8) > SL_MAX_BYTES)
		return 0;
	uint32_t off = sl_word(h + 4);
	if (off == 64 && size >= 64)
		return SL_DESKTOP;
	if (off != 72 || size < 72 || sl_word(h + 64) != 0x31304c53u)
		return 0;
	uint32_t flags = sl_word(h + 68);
	return flags == SL_DESKTOP || flags == SL_BOTH ? (int)flags : 0;
}

/** Validate the i386 executable header and program table bounds. */
static int sl_elf(const unsigned char *e, uint32_t len) {
	if (len < 52 || len > SL_MAX_BYTES || sl_word(e) != 0x464c457fu ||
	    e[4] != 1 || e[5] != 1 || e[6] != 1 || sl_word(e+16) != 0x00030002u ||
	    sl_word(e+20) != 1 || sl_word(e+40) != 0x00200034u)
		return 0;
	uint32_t ph = sl_word(e+28);
	uint32_t count = e[44] | (e[45] << 8);
	return ph >= 52 && ph <= len && count && count <= (len - ph) / 32u;
}
#endif
