/*
 * M4KK1 4P1 - usr/src/sprach/sp_diag.c
 * Description: Optional loop telemetry (2026-12-29).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "sprach_int.h"


#ifdef SPRACH_FPS_DIAG
static uint32_t stage_ms[SP_STAGES];

/** Accumulate elapsed guest time by loop stage. */
void sp_diag_record(enum sp_stage stage, uint32_t started) {
	stage_ms[stage] += musr_sc_uptime() - started;
}

/** Keep scene markers and WM loop timings independent of Copland presents. */
void sp_diag_end(struct sprach_ctx *ctx) {
	static int last_scene = -1;
	static uint32_t previous, start, frames, samples[64];
	int scene = ctx->mobile_mode ? 9 : ctx->clock_open ? 8 :
		ctx->lp_open ? ctx->overlay_mode : ctx->alt_open ? 7 : 0;
	scene += ctx->last_ui_theme ? 10 : 0;
	if (scene != last_scene) {
		ser_puts("[SCENE] ");
		print_u32((uint32_t)scene);
		ser_puts("\n");
		last_scene = scene;
	}

	uint32_t now = musr_sc_uptime();
	if (!previous) {
		start = previous = now;
		return;
	}
	samples[frames++ % 64] = now - previous;
	previous = now;
	uint32_t elapsed = now - start;
	if (elapsed < 1000)
		return;

	uint32_t count = frames < 64 ? frames : 64;
	for (uint32_t i = 1; i < count; i++) {
		uint32_t value = samples[i], j = i;
		while (j && samples[j - 1] > value) {
			samples[j] = samples[j - 1];
			j--;
		}
		samples[j] = value;
	}

	ser_puts("[FPS] ");
	print_u32(frames * 1000u / elapsed);
	static const char *labels[SP_STAGES] = {
		" FPS  mouse=", "ms paint=", "ms tb=", "ms mb=", "ms kbd="
	};
	for (int i = 0; i < SP_STAGES; i++) {
		ser_puts(labels[i]);
		print_u32(stage_ms[i] / frames);
		stage_ms[i] = 0;
	}
	ser_puts("ms loop=");
	print_u32(elapsed / frames);
	ser_puts("ms p95=");
	print_u32(samples[(count * 95u - 1u) / 100u]);
	ser_puts("ms (avg over frame)\n");
	start = now;
	frames = 0;
}
#endif
