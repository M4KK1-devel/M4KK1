/*
 * gfx_blur_core.h — separable box blur, kernel/host shared
 *
 * M4KK1 4P1 - sys/src/include/gfx_blur_core.h
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * The frosted-glass backdrop pass.  Pure C, no globals, no allocation:
 * the kernel syscall supplies static scratch, host white-box tests
 * supply their own.  Both compile the SAME source, so what the tests
 * prove is what the compositor runs.
 *
 * Algorithm: horizontal box average into a scratch plane, then a
 * vertical sliding-window average back into the buffer.  Edges are
 * clamped, so a chrome plate at the screen border does not darken.
 * (2r+1) <= 17, each channel sum <= 4335, no 16-bit overflow.
 */
#ifndef _M4KK1_GFX_BLUR_CORE_H_
#define _M4KK1_GFX_BLUR_CORE_H_

#include <stdint.h>

/**
 * m4k_blur_core - in-place box blur of a packed xrgb8888 region.
 *
 * @buf:    pixels; row stride = @stride (in pixels)
 * @stride: source/destination row stride (>= w)
 * @w,@h:   region size (must fit the scratch buffers)
 * @r:      radius, 1..8; 0 is a no-op
 * @plane:  scratch >= w*h uint32 (horizontal results)
 * @mid:    scratch >= w uint32 (one horizontal row)
 * @sr,@sg,@sb: scratch >= w uint32 each (vertical running sums)
 */
static void
m4k_blur_core(uint32_t *buf, int stride, int w, int h, int r,
              uint32_t *plane, uint32_t *mid,
              uint32_t *sr, uint32_t *sg, uint32_t *sb)
{
    int row, col, k, lo, hi;

    if (!buf || w <= 0 || h <= 0 || r <= 0)
        return;

    /* Pass 1: horizontal average of each row into the plane. */
    for (row = 0; row < h; row++) {
        const uint32_t *src = buf + (uint32_t)row * (uint32_t)stride;
        for (col = 0; col < w; col++) {
            uint32_t rs = 0, gs = 0, bs = 0;
            for (k = -r; k <= r; k++) {
                int sx = col + k;
                uint32_t p;
                if (sx < 0) sx = 0;
                else if (sx >= w) sx = w - 1;
                p = src[sx];
                rs += (p >> 16) & 0xFFu;
                gs += (p >>  8) & 0xFFu;
                bs +=  p        & 0xFFu;
            }
            {
                uint32_t n = (uint32_t)(2 * r + 1);
                mid[col] = ((rs / n) << 16) | ((gs / n) << 8) | (bs / n);
            }
        }
        for (col = 0; col < w; col++)
            plane[(uint32_t)row * (uint32_t)w + (uint32_t)col] = mid[col];
    }

    /* Pass 2: vertical sliding-window average, plane -> framebuffer. */
    for (col = 0; col < w; col++) {
        sr[col] = 0;
        sg[col] = 0;
        sb[col] = 0;
    }
    hi = (r < h - 1) ? r : h - 1;
    for (k = 0; k <= hi; k++) {
        const uint32_t *rp = plane + (uint32_t)k * (uint32_t)w;
        for (col = 0; col < w; col++) {
            uint32_t p = rp[col];
            sr[col] += (p >> 16) & 0xFFu;
            sg[col] += (p >>  8) & 0xFFu;
            sb[col] +=  p        & 0xFFu;
        }
    }
    lo = 0;
    for (row = 0; row < h; row++) {
        uint32_t n = (uint32_t)(hi - lo + 1);
        uint32_t *dst = buf + (uint32_t)row * (uint32_t)stride;
        for (col = 0; col < w; col++)
            dst[col] = ((sr[col] / n) << 16)
                     | ((sg[col] / n) << 8)
                     |  (sb[col] / n);
        if (row == h - 1)
            break;
        {
            int new_lo = (row + 1 > r) ? (row + 1 - r) : 0;
            int new_hi = (row + 1 + r < h - 1) ? (row + 1 + r) : (h - 1);
            while (lo < new_lo) {
                const uint32_t *rp = plane + (uint32_t)lo * (uint32_t)w;
                for (col = 0; col < w; col++) {
                    uint32_t p = rp[col];
                    sr[col] -= (p >> 16) & 0xFFu;
                    sg[col] -= (p >>  8) & 0xFFu;
                    sb[col] -=  p        & 0xFFu;
                }
                lo++;
            }
            while (hi < new_hi) {
                hi++;
                {
                    const uint32_t *rp = plane + (uint32_t)hi * (uint32_t)w;
                    for (col = 0; col < w; col++) {
                        uint32_t p = rp[col];
                        sr[col] += (p >> 16) & 0xFFu;
                        sg[col] += (p >>  8) & 0xFFu;
                        sb[col] +=  p        & 0xFFu;
                    }
                }
            }
        }
    }
}

#endif /* _M4KK1_GFX_BLUR_CORE_H_ */
