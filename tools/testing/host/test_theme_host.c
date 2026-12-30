/*
 * M4KK1 4P1 - test_theme_host.c
 * Description: Host white-box unit test for usr/src/lib/ui_apple.h
 *              Light / Dark runtime token table and contrast invariants.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include <stdio.h>
#include <stdint.h>

#define M4K_HOST_TEST 1
#include "ui_apple.h"

static int g_pass = 0;

#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "FAIL at line %d: %s\n", __LINE__, #cond); \
		return 1; \
	} \
	g_pass++; \
} while (0)

static int luma(uint32_t rgb)
{
	int r = (int)((rgb >> 16) & 0xFFu);
	int g = (int)((rgb >> 8) & 0xFFu);
	int b = (int)(rgb & 0xFFu);
	return (r * 299 + g * 587 + b * 114) / 1000;
}

int main(void)
{
	/* Light theme (0) */
	ua_host_theme_idx = 0;
	CHECK(ua_theme_id() == 0);
	CHECK(UA_BLUE == 0x000284C7u);
	CHECK(UA_LABEL == 0x00111827u);
	CHECK(UA_LABEL2 == 0x00526173u);
	CHECK(UA_WINDOW_BG == 0x00F8FAFCu);
	CHECK(luma(UA_WINDOW_BG) > 220);
	CHECK(luma(UA_LABEL) < 60);
	CHECK(luma(UA_WINDOW_BG) - luma(UA_LABEL) > 160);
	CHECK(luma(UA_MAT_BAR) > 220);
	CHECK(luma(UA_MAT_MENU) > 220);

	/* Dark theme (1) */
	ua_host_theme_idx = 1;
	CHECK(ua_theme_id() == 1);
	CHECK(luma(UA_WINDOW_BG) < 50);
	CHECK(luma(UA_LABEL) > 210);
	CHECK(luma(UA_LABEL) - luma(UA_WINDOW_BG) > 160);
	CHECK(luma(UA_MAT_BAR) < 60);
	CHECK(luma(UA_MAT_MENU) < 60);
	CHECK(UA_WINDOW_BG != ua_palettes[0].window_bg);
	CHECK(UA_LABEL != ua_palettes[0].label);

	CHECK(UA_BLUE == 0x0038BDF8u);
	CHECK(UA_LABEL == 0x00F3F4F6u);
	CHECK(UA_LABEL2 == 0x00A8B4C5u);
	CHECK(UA_WINDOW_BG == 0x001A1F2Au);
	CHECK(UA_R_WINDOW >= 12 && UA_R_WINDOW <= 15);

	printf("test_theme_host: %d assertions passed\n", g_pass);
	return 0;
}
