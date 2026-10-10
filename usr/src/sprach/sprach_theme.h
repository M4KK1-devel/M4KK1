/* sprach_theme.h -- macOS-flavoured chrome compositing helpers for sprach.
 *
 * Copland has no per-pixel alpha and no scaler, so every gradient,
 * rounded corner and translucent plate in the macOS-styled chrome is
 * composited here, in software, straight into the caller's surface.
 * Colours are 0x00RRGGBB; coverage is passed separately because the
 * alpha byte of a chrome literal is not meaningful to the compositor.
 *
 * This header is included mid-file by sprach.c, just before
 * sprach_draw_taskbar(), so the helpers may be static.
 */
#ifndef _SPRACH_THEME_H_
#define _SPRACH_THEME_H_

#define MAC_DOCK_BG       0x00E8E8ECu
#define MAC_DOCK_BG2      0x00D8D8DEu
#define MAC_DOCK_EDGE     0x00B8B8C0u
#define MAC_DOCK_EDGE_HI  0x00FFFFFFu
#define MAC_ACCENT        0x000A84FFu
#define MAC_ACCENT_DIM    0x005A9BD8u

/* Blend src over dst with 0..255 coverage. */
static uint32_t mac_blend(uint32_t d, uint32_t s, int a)
{
    uint32_t dr, dg, db, sr, sg, sb;
    int ia;

    if (a <= 0)
        return d;
    if (a >= 255)
        return s;
    ia = 255 - a;
    dr = (d >> 16) & 255u;
    dg = (d >> 8) & 255u;
    db = d & 255u;
    sr = (s >> 16) & 255u;
    sg = (s >> 8) & 255u;
    sb = s & 255u;
    dr = (dr * (uint32_t)ia + sr * (uint32_t)a) / 255u;
    dg = (dg * (uint32_t)ia + sg * (uint32_t)a) / 255u;
    db = (db * (uint32_t)ia + sb * (uint32_t)a) / 255u;
    return (dr << 16) | (dg << 8) | db;
}

/* Interpolate a -> b, f in 0..255. */
static uint32_t mac_lerp(uint32_t a, uint32_t b, int f)
{
    return mac_blend(a, b, f);
}

/* Clipped horizontal run, optionally blended. */
static void mac_span(uint32_t *buf, int bw, int bh, int x, int y, int w,
                     uint32_t c, int a)
{
    int i;

    if (y < 0 || y >= bh || w <= 0)
        return;
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (x + w > bw)
        w = bw - x;
    for (i = 0; i < w; i++) {
        uint32_t *p = &buf[y * bw + x + i];
        *p = (a >= 255) ? c : mac_blend(*p, c, a);
    }
}

/* Integer square root of a non-negative value. */
static int mac_isqrt(int v)
{
    int s = v;
    int n;

    if (s <= 0)
        return 0;
    for (;;) {
        n = (s + v / s) / 2;
        if (n >= s)
            break;
        s = n;
    }
    return s;
}

/* Left inset of a rounded-rectangle row. */
static int mac_inset(int r, int row, int h)
{
    int dy;

    if (r <= 0)
        return 0;
    if (row < r)
        dy = r - row;
    else if (row >= h - r)
        dy = row - (h - r) + 1;
    else
        dy = 0;
    if (dy > r)
        dy = r;
    if (dy <= 0)
        return 0;
    return r - mac_isqrt(r * r - dy * dy);
}

/* Filled rounded rectangle, opaque. */
static void mac_fill_round(uint32_t *buf, int bw, int bh, int x, int y,
                           int w, int h, int r, uint32_t c)
{
    int row;

    if (w <= 0 || h <= 0)
        return;
    if (r > w / 2)
        r = w / 2;
    if (r > h / 2)
        r = h / 2;
    for (row = 0; row < h; row++) {
        int ins = mac_inset(r, row, h);
        mac_span(buf, bw, bh, x + ins, y + row, w - 2 * ins, c, 255);
    }
}

/* Filled rounded rectangle, blended at the given coverage. */
static void mac_fill_round_a(uint32_t *buf, int bw, int bh, int x, int y,
                             int w, int h, int r, uint32_t c, int alpha)
{
    int row;

    if (w <= 0 || h <= 0)
        return;
    if (r > w / 2)
        r = w / 2;
    if (r > h / 2)
        r = h / 2;
    for (row = 0; row < h; row++) {
        int ins = mac_inset(r, row, h);
        mac_span(buf, bw, bh, x + ins, y + row, w - 2 * ins, c, alpha);
    }
}

/* One-pixel rounded outline. */
static void mac_stroke_round(uint32_t *buf, int bw, int bh, int x, int y,
                             int w, int h, int r, uint32_t c)
{
    int row;

    if (w <= 0 || h <= 0)
        return;
    if (r > w / 2)
        r = w / 2;
    if (r > h / 2)
        r = h / 2;
    for (row = 0; row < h; row++) {
        int ins = mac_inset(r, row, h);
        if (row == 0 || row == h - 1) {
            mac_span(buf, bw, bh, x + ins, y + row, w - 2 * ins, c, 255);
        } else {
            mac_span(buf, bw, bh, x + ins, y + row, 1, c, 255);
            mac_span(buf, bw, bh, x + w - 1 - ins, y + row, 1, c, 255);
        }
    }
}

/* Vertical gradient with rounded corners. */
static void mac_grad_v(uint32_t *buf, int bw, int bh, int x, int y,
                       int w, int h, int r, uint32_t top, uint32_t bot)
{
    int row;

    if (w <= 0 || h <= 0)
        return;
    if (r > w / 2)
        r = w / 2;
    if (r > h / 2)
        r = h / 2;
    for (row = 0; row < h; row++) {
        int ins = mac_inset(r, row, h);
        uint32_t c = (h > 1) ? mac_lerp(top, bot, (row * 255) / (h - 1))
                             : top;
        mac_span(buf, bw, bh, x + ins, y + row, w - 2 * ins, c, 255);
    }
}

/* Horizontal hairline. */
static void mac_hline(uint32_t *buf, int bw, int bh, int x, int y, int w,
                      uint32_t c)
{
    mac_span(buf, bw, bh, x, y, w, c, 255);
}


/* -- menubar palette (macOS system greys) -- */
#define MAC_BAR_BG        0x00F6F6F6u
#define MAC_BAR_BG2       0x00E8E8E8u
#define MAC_BAR_EDGE      0x00C8C8C8u
#define MAC_BAR_TEXT      0x00202020u
#define MAC_BAR_TEXT_DIM  0x00606060u

/* Apple-style mark, 12 rows x 11 columns. */
static void sprach_apple_mark(uint32_t *buf, int bw, int bh, int x0, int y0,
                              uint32_t c)
{
    static const unsigned short rows[12] = {
        0x060, 0x0E0, 0x0C0, 0x1F8, 0x3FC, 0x7FE,
        0x7FE, 0x7FE, 0x7FE, 0x3FC, 0x1F8, 0x0F0
    };
    int r, col;

    for (r = 0; r < 12; r++) {
        for (col = 0; col < 11; col++) {
            if (rows[r] & (1u << (10 - col)))
                mac_span(buf, bw, bh, x0 + col, y0 + r, 1, c, 255);
        }
    }
}


/* -- window chrome (macOS) -- */
#define MAC_WIN_BG        0x00FFFFFFu
#define MAC_WIN_TITLE     0x00ECECECu
#define MAC_WIN_TITLE2    0x00DCDCDCu
#define MAC_WIN_EDGE      0x00B0B0B0u
#define MAC_CLOSE         0x00FF5F57u
#define MAC_MIN           0x00FEBC2Eu
#define MAC_MAX           0x0028C840u
#define MAC_DOT           0x00D0D0D0u
#define MAC_RADIUS        8
#define MAC_TL_R          5
#define MAC_TL_Y          9
#define MAC_TL_X0         12
#define MAC_TL_GAP        16

#endif /* _SPRACH_THEME_H_ */

