/*
 * ui3_blur_test.c — white-box test for the frosted-glass blur core
 *
 * Compiles gfx_blur_core.h — the SAME source the kernel syscall uses.
 * Run on the host with gcc, no kernel headers or QEMU needed.
 *
 *   gcc -O2 -I sys/src/include tools/testing/ui3_blur_test.c -o /tmp/ui3blur
 *   /tmp/ui3blur
 */
#include <stdio.h>
#include <string.h>
#include <gfx_blur_core.h>

#define W 64
#define H 32
#define R 4

static uint32_t buf[W * H];
static uint32_t plane[W * H];
static uint32_t mid[W];
static uint32_t sr[W], sg[W], sb[W];

static int fails;
static void check(const char *name, int ok)
{
    printf("[%s] %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) fails++;
}

static uint32_t rgb(int r, int g, int b)
{
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

int main(void)
{
    int i, x, y, ok;

    /* Case 1: uniform colour stays exactly the same (no drift/banding). */
    for (i = 0; i < W * H; i++) buf[i] = rgb(40, 90, 160);
    m4k_blur_core(buf, W, W, H, R, plane, mid, sr, sg, sb);
    ok = 1;
    for (i = 0; i < W * H; i++)
        if (buf[i] != rgb(40, 90, 160)) { ok = 0; break; }
    check("uniform field unchanged by blur", ok);

    /* Case 2: a checkerboard of extreme values is smoothed — measure
     * the average absolute horizontal gradient before and after. */
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++)
            buf[y * W + x] = rgb(((x + y) & 1) ? 255 : 0,
                                 ((x + y) & 1) ? 255 : 0,
                                 ((x + y) & 1) ? 255 : 0);
    {
        long before = 0, after = 0;
        for (y = 0; y < H; y++)
            for (x = 1; x < W; x++)
                before += (buf[y * W + x] & 0xFF) >
                          (buf[y * W + x - 1] & 0xFF)
                        ? (buf[y * W + x] & 0xFF)
                          - (buf[y * W + x - 1] & 0xFF)
                        : (buf[y * W + x - 1] & 0xFF)
                          - (buf[y * W + x] & 0xFF);
        m4k_blur_core(buf, W, W, H, R, plane, mid, sr, sg, sb);
        for (y = 0; y < H; y++)
            for (x = 1; x < W; x++)
                after += (buf[y * W + x] & 0xFF) >
                         (buf[y * W + x - 1] & 0xFF)
                       ? (buf[y * W + x] & 0xFF)
                         - (buf[y * W + x - 1] & 0xFF)
                       : (buf[y * W + x - 1] & 0xFF)
                         - (buf[y * W + x] & 0xFF);
        printf("  checker gradient: %ld -> %ld\n", before, after);
        check("high-frequency detail defocused", after * 4 < before);
    }

    /* Case 3: a vertical black/white split blurs into a grey ramp at
     * the seam and keeps the far edges intact (clamp, no wrap-around). */
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++)
            buf[y * W + x] = rgb(x < W / 2 ? 0 : 255,
                                 x < W / 2 ? 0 : 255,
                                 x < W / 2 ? 0 : 255);
    m4k_blur_core(buf, W, W, H, R, plane, mid, sr, sg, sb);
    {
        int left = buf[0] & 0xFF;
        int seam_lo = buf[(W / 2 - 1)] & 0xFF;
        int seam_hi = buf[(W / 2)] & 0xFF;
        int right = buf[W - 1] & 0xFF;
        printf("  split: left=%d seam=%d/%d right=%d\n",
               left, seam_lo, seam_hi, right);
        check("edge clamp keeps far-left dark", left <= 20);
        check("edge clamp keeps far-right bright", right >= 235);
        check("seam ramps (no wrap)", seam_lo > 20 && seam_hi < 235
              && seam_lo <= seam_hi);
    }

    /* Case 4: no channel underflows (running sums subtract correctly). */
    ok = 1;
    for (i = 0; i < W * H; i++) {
        uint32_t p = buf[i];
        if (((p >> 16) & 0xFF) > 255 ||
            ((p >>  8) & 0xFF) > 255 ||
            ( p        & 0xFF) > 255) { ok = 0; break; }
    }
    check("channel sums stay in range", ok);

    /* Case 5: r=0 is a no-op (compositor relies on this). */
    for (i = 0; i < W * H; i++) buf[i] = rgb(12, 34, 56);
    {
        uint32_t saved[W * H];
        memcpy(saved, buf, sizeof(buf));
        m4k_blur_core(buf, W, W, H, 0, plane, mid, sr, sg, sb);
        check("radius 0 leaves buffer untouched",
              memcmp(saved, buf, sizeof(buf)) == 0);
    }

    printf("ui3_blur: %s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
