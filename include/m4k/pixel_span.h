/* M4KK1 4P1 lossless pixel transfers, 2026-12 */
#ifndef _M4KK1_PIXEL_SPAN_H_
#define _M4KK1_PIXEL_SPAN_H_
#include <stdint.h>
/** Copy non-overlapping pixel spans. TCG translates REP per iteration.
 * Group scalar transfers without requiring SIMD or aligned scanlines. */
static inline void m4k_copy_pixel_span(uint32_t *dst, const uint32_t *src, uint32_t n) {
	while (n >= 8) {
		dst[0] = src[0];
		dst[1] = src[1];
		dst[2] = src[2];
		dst[3] = src[3];
		dst[4] = src[4];
		dst[5] = src[5];
		dst[6] = src[6];
		dst[7] = src[7];
		dst += 8;
		src += 8;
		n -= 8;
	}
	while (n--)
		*dst++ = *src++;
}

#endif
