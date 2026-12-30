/*
 * M4KK1 4P1 - sb16_mix_core.h
 * Description: Pure-C saturating stereo PCM mixing math shared between
 *              sys/src/kernel/drivers/sb16.c and host white-box tests.
 *              Guarantees overflow-free clamping (no wrap-around distortion).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_SB16_MIX_CORE_H_
#define _M4KK1_SB16_MIX_CORE_H_

#include <stdint.h>

static inline int16_t m4k_sb16_clamp_s16(int32_t v)
{
	if (v > 32767)
		return 32767;
	if (v < -32768)
		return -32768;
	return (int16_t)v;
}

static inline uint8_t m4k_sb16_clamp_u8(int32_t v)
{
	if (v > 255)
		return 255;
	if (v < 0)
		return 0;
	return (uint8_t)v;
}

/**
 * m4k_sb16_mix_s16_stereo - Mix interleaved 16-bit signed stereo PCM.
 * @dst_lr:     destination stereo buffer (2 * frames int16_t samples)
 * @src_lr:     source stereo buffer (2 * frames int16_t samples)
 * @frames:     number of stereo sample frames (L+R pairs)
 * @gain_l:     left channel gain (0..255, 255 = unity)
 * @gain_r:     right channel gain (0..255, 255 = unity)
 * @accumulate: 0 = overwrite dst_lr, non-zero = saturate-add into dst_lr
 */
static inline void m4k_sb16_mix_s16_stereo(int16_t *dst_lr,
                                           const int16_t *src_lr,
                                           uint32_t frames,
                                           uint8_t gain_l, uint8_t gain_r,
                                           int accumulate)
{
	for (uint32_t i = 0; i < frames; i++) {
		int32_t sl = ((int32_t)src_lr[i * 2] * (int32_t)gain_l) / 255;
		int32_t sr = ((int32_t)src_lr[i * 2 + 1] * (int32_t)gain_r) / 255;
		if (accumulate) {
			sl += (int32_t)dst_lr[i * 2];
			sr += (int32_t)dst_lr[i * 2 + 1];
		}
		dst_lr[i * 2]     = m4k_sb16_clamp_s16(sl);
		dst_lr[i * 2 + 1] = m4k_sb16_clamp_s16(sr);
	}
}

/**
 * m4k_sb16_mix_u8_stereo - Mix interleaved 8-bit unsigned stereo PCM.
 * Unsigned 8-bit PCM is centered at 128 (silence = 0x80).
 */
static inline void m4k_sb16_mix_u8_stereo(uint8_t *dst_lr,
                                          const uint8_t *src_lr,
                                          uint32_t frames,
                                          uint8_t gain_l, uint8_t gain_r,
                                          int accumulate)
{
	for (uint32_t i = 0; i < frames; i++) {
		int32_t sl = (((int32_t)src_lr[i * 2] - 128) * (int32_t)gain_l) / 255;
		int32_t sr = (((int32_t)src_lr[i * 2 + 1] - 128) * (int32_t)gain_r) / 255;
		if (accumulate) {
			sl += (int32_t)dst_lr[i * 2] - 128;
			sr += (int32_t)dst_lr[i * 2 + 1] - 128;
		}
		dst_lr[i * 2]     = m4k_sb16_clamp_u8(sl + 128);
		dst_lr[i * 2 + 1] = m4k_sb16_clamp_u8(sr + 128);
	}
}

/**
 * m4k_sb16_mono_to_stereo_s16 - Expand mono 16-bit samples into stereo with L/R pan gains.
 */
static inline void m4k_sb16_mono_to_stereo_s16(int16_t *dst_lr,
                                               const int16_t *src_mono,
                                               uint32_t frames,
                                               uint8_t gain_l, uint8_t gain_r,
                                               int accumulate)
{
	for (uint32_t i = 0; i < frames; i++) {
		int32_t s = (int32_t)src_mono[i];
		int32_t sl = (s * (int32_t)gain_l) / 255;
		int32_t sr = (s * (int32_t)gain_r) / 255;
		if (accumulate) {
			sl += (int32_t)dst_lr[i * 2];
			sr += (int32_t)dst_lr[i * 2 + 1];
		}
		dst_lr[i * 2]     = m4k_sb16_clamp_s16(sl);
		dst_lr[i * 2 + 1] = m4k_sb16_clamp_s16(sr);
	}
}

#endif /* _M4KK1_SB16_MIX_CORE_H_ */
