/* M4KK1 desktop text. Fractional advances are in sixteenths of a pixel. */
#ifndef _M4KK1_UI_TEXT_H_
#define _M4KK1_UI_TEXT_H_
#if defined(M4K_FULL) && defined(M4K_UI_CLIENT)
#define M4K_UI_SHARED
#include "ui_cache.h"
#endif
#include "ui_atlas.h"
#include "ui_adwaita.h"

/** Consume a scalar or one malformed byte without crossing the terminator. */
static inline uint32_t musr_ui_next(const char **cursor) {
	const unsigned char *s = (const unsigned char *)*cursor;
	unsigned c = *s++;
	if (!c) return 0;
	(*cursor)++;
	if (c < 128) return c;
	if (c < 194 || c > 244) return '?';
	int n = c < 224 ? 1 : c < 240 ? 2 : 3;
	c &= 63 >> n;
	for (int i = 0; i < n; i++) {
		if ((s[i] & 192) != 128) return '?';
		c = (c << 6) | (s[i] & 63);
	}
	if ((n == 2 && c < 2048) || (n == 3 && c < 65536) ||
	    (c >= 0xd800 && c <= 0xdfff) || c > 0x10ffff) return '?';
	*cursor += n;
	return c;
}

static inline const uint8_t *musr_ui_glyph(uint32_t c) {
	if (c >= 32 && c <= 126) return ui_body[c-32];
	int l = 0, r = sizeof(ui_han)/sizeof(ui_han[0]);
	while (l < r) {
		int i = (l+r)/2;
		if (ui_han[i] == c) return ui_wide[i];
		if (ui_han[i] < c) l = i+1;
		else r = i;
	}
	return 0;
}


/** Return an advance without rounding each glyph to a whole pixel. */
static inline int musr_ui_step(uint32_t c, int weight) {
	if (c >= 0x2e80) return 12 * 16;
	if (c < 32 || c > 126) c = '?';
#ifdef M4K_UI_HEADING
	if (weight == 2) return ui_heading_steps[c-32];
#endif
	return weight ? ui_strong_steps[c-32] : ui_body_steps[c-32];
}

static inline int musr_ui_size(const char *s, int weight) {
	int pixels = 8;
	while (s && *s) pixels += musr_ui_step(musr_ui_next(&s), weight);
	return pixels >> 4;
}

static inline int musr_ui_measure(const char *s) {
	return musr_ui_size(s, 0);
}

/** Composite a packed coverage mask, retaining the surface row pitch. */
static inline void musr_ui_mask(uint32_t *buf, int stride, int w, int h,
		int x, int y, const uint8_t *mask, int gw, int gh, uint32_t ink) {
	int x0 = x < 0 ? -x : 0, x1 = x + gw > w ? w - x : gw;
	for (int j = 0; j < gh; j++) {
		if ((unsigned)(y+j) >= (unsigned)h) continue;
		const uint8_t *row = mask + j * (gw/2);
		for (int i = x0; i < x1; i++) {
			unsigned a = i&1 ? row[i/2]&15 : row[i/2]>>4;
			if (!a) continue;
			uint32_t *p = buf + (y+j)*stride + (x+i);
			if (a == 15) { *p = ink; continue; }
			a += a >> 3;
			unsigned u = 16 - a;
			uint32_t rb = ((ink & 0xff00ff)*a + (*p & 0xff00ff)*u) >> 4;
			uint32_t gr = ((ink & 0xff00)*a + (*p & 0xff00)*u) >> 4;
			*p = (rb & 0xff00ff) | (gr & 0xff00);
		}
	}
}

/** y anchors the cap height, compatible with the original control geometry. */
static inline void musr_ui_label(uint32_t *buf, int stride, int w, int h,
		int x, int y, const char *s, int limit, uint32_t ink, int weight) {
	if (!s || !*s || !buf || w <= 0 || stride < w || h <= 0) return;
	int end = limit < 0 || limit > w-x ? w : x + limit;
	int omit = limit >= 0 && musr_ui_size(s, weight) > limit;
	int dots = omit ? musr_ui_size("...", weight) : 0;
	int pen = 8;
	while (*s && x+(pen>>4) < end) {
		uint32_t c = musr_ui_next(&s);
		int step = musr_ui_step(c, weight);
		if (omit && x+((pen+step)>>4) > end-dots) {
			s = "...";
			omit = 0;
			continue;
		}
		int px = x + (pen >> 4);
		pen += step;
		if (c == ' ') continue;
		if (c >= 0x2e80) {
			const uint8_t *han = musr_ui_glyph(c);
			if (han) {
				musr_ui_mask(buf,stride,end,h,px,y-2,han,12,12,ink);
				continue;
			}
		}
		if (c < 32 || c > 126) c = '?';
#ifdef M4K_UI_HEADING
		if (weight == 2) {
			musr_ui_mask(buf,stride,end,h,px-1,y-6,ui_heading[c-32],22,24,ink);
			continue;
		}
#endif
		musr_ui_mask(buf,stride,end,h,px-1,y-4,
			weight ? ui_strong[c-32] : ui_body[c-32],16,16,ink);
	}
}

/** Legacy callers give a six-pixel slot count, never a byte limit. */
static inline void musr_ui_text(uint32_t *buf, int stride, int w, int h,
		int x, int y, const char *s, int cells, uint32_t ink, int bold) {
	musr_ui_label(buf,stride,w,h,x,y,s,cells < 0 || (cells == 1 && s && *s && !s[1]) ? -1 : cells*6,ink,bold);
}
#endif
