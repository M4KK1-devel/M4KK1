/*
 * M4KK1 4P1 - test_sb16_mix_host.c
 * Description: Host white-box unit tests for SB16 stereo saturating mixer
 *              (sys/src/include/sb16_mix_core.h).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "sb16_mix_core.h"

static int g_pass = 0;

#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "FAIL at line %d: %s\n", __LINE__, #cond); \
		return 1; \
	} \
	g_pass++; \
} while (0)

int main(void)
{
	/* 1. Clamp boundaries */
	CHECK(m4k_sb16_clamp_s16(40000) == 32767);
	CHECK(m4k_sb16_clamp_s16(-40000) == -32768);
	CHECK(m4k_sb16_clamp_s16(1234) == 1234);
	CHECK(m4k_sb16_clamp_u8(300) == 255);
	CHECK(m4k_sb16_clamp_u8(-5) == 0);
	CHECK(m4k_sb16_clamp_u8(128) == 128);

	/* 2. 16-bit stereo saturation (no wrap-around distortion) */
	int16_t dst[4] = { 25000, -25000, 1000, -1000 };
	const int16_t src[4] = { 20000, -20000, 500, -500 };
	m4k_sb16_mix_s16_stereo(dst, src, 2, 255, 255, 1);
	CHECK(dst[0] == 32767);
	CHECK(dst[1] == -32768);
	CHECK(dst[2] == 1500);
	CHECK(dst[3] == -1500);

	/* 3. Independent L/R gain panning */
	int16_t pan_dst[4] = { 0, 0, 0, 0 };
	const int16_t mono[2] = { 10000, -10000 };
	m4k_sb16_mono_to_stereo_s16(pan_dst, mono, 2, 255, 0, 0);
	CHECK(pan_dst[0] == 10000 && pan_dst[1] == 0);
	CHECK(pan_dst[2] == -10000 && pan_dst[3] == 0);

	/* 4. 8-bit unsigned stereo mix preserves silence (128) and clamps */
	uint8_t u8_dst[4] = { 128, 128, 220, 30 };
	const uint8_t u8_src[4] = { 128, 128, 220, 30 };
	m4k_sb16_mix_u8_stereo(u8_dst, u8_src, 2, 255, 255, 1);
	CHECK(u8_dst[0] == 128 && u8_dst[1] == 128);
	CHECK(u8_dst[2] == 255 && u8_dst[3] == 0);

	printf("test_sb16_mix_host: %d assertions passed\n", g_pass);
	return 0;
}
