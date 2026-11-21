/*
 * ui_apple.h — M4KK1 design language: tokens
 *
 * M4KK1 4P1 - usr/src/lib/ui_apple.h
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * This is the single source of truth for the desktop's visual
 * language.  The language is derived from Apple's interface design
 * principles (see docs/zh_CN/design/ui-apple-design.md for the full
 * mapping and for what we deliberately do differently):
 *
 *   - Clarity comes from hierarchy, not decoration.  One accent
 *     colour, three label weights, one hairline.  No bevels.
 *   - Structure is carried by materials: chrome (menubar, dock,
 *     menus, popups) is a translucent layer over content, windows are
 *     opaque cards with a soft shadow.  Depth means "this floats
 *     above that", never "this is shiny".
 *   - Geometry is round and consistent: 6 px for controls, 10 px for
 *     menus, 12 px for popups, 18 px for the dock, 8 px for windows.
 *     Radii are never mixed arbitrarily inside one component.
 *   - Text is set, not painted: one size (the 5x7 bitmap face), so
 *     hierarchy is built from WEIGHT and COLOUR, and every label is
 *     left-aligned to the same 8/12/16 px rhythm.
 *   - Motion is short and physical.  We have no spring engine, so
 *     motion is either absent (things that appear instantly, like
 *     menus) or a 4-frame colour interpolation (hover, selection).
 *     Nothing is animated that the user did not just touch.
 *
 * Colours are 0x00RRGGBB.  Transparency is a per-SURFACE property in
 * Copland (opacity/radius/shadow in struct copland_surface), not an
 * alpha channel in the pixels: the buffer holds the material's colour
 * as if it were opaque, and the compositor blends the whole surface
 * over the real backdrop.  That is why the tokens below pair a colour
 * with an opacity constant instead of carrying an alpha byte.
 */
#ifndef _M4KK1_UI_APPLE_H_
#define _M4KK1_UI_APPLE_H_

/* ══════════════ Colour ══════════════ */

/* Accent — Apple system blue.  Used for selection, focus rings, the
 * active menu, primary buttons and the running-app indicator.  One
 * accent, used sparingly: if two things on screen are blue, exactly
 * one of them is the thing the user is acting on. */
#define UA_BLUE          0x000A84FFu
#define UA_BLUE_PRESSED  0x00006FDBu
#define UA_BLUE_TINT     0x00E5F1FFu   /* 12 % accent on white */
#define UA_BLUE_TINT2    0x00CFE5FFu   /* selected row in a list */

/* Labels — four steps, and nothing else.  Primary for content,
 * secondary for metadata, tertiary for placeholders and disabled,
 * quaternary for chrome glyphs. */
#define UA_LABEL         0x001D1D1Fu
#define UA_LABEL2        0x006E6E73u
#define UA_LABEL3        0x008E8E93u
#define UA_LABEL4        0x00C7C7CCu
#define UA_LABEL_ON_DARK 0x00F5F5F7u
#define UA_LABEL_ON_BLUE 0x00FFFFFFu

/* Surfaces.  Window body is pure white (content legibility first);
 * the titlebar is a fill step, separated by a hairline rather than a
 * gradient — gradients on chrome are what made the old UI look like
 * 1995, and a flat fill plus one hairline reads calmer. */
#define UA_WINDOW_BG     0x00FFFFFFu
#define UA_WINDOW_TITLE  0x00F6F6F8u
#define UA_SIDEBAR       0x00F0F0F3u
#define UA_STATUS_BAR    0x00F6F6F8u
#define UA_WELL          0x00F2F2F7u   /* input fields, list wells */

/* Fills for controls, in ascending prominence. */
#define UA_FILL4         0x00F2F2F7u
#define UA_FILL3         0x00E5E5EAu
#define UA_FILL2         0x00D1D1D6u
#define UA_FILL1         0x00C7C7CCu

/* Hairline separators.  A separator is never black: at 1 px it reads
 * as a scratch.  These are the two steps macOS uses — one for inside
 * a surface, one for where a surface meets content. */
#define UA_SEP           0x00D8D8DDu
#define UA_SEP_STRONG    0x00C4C4C9u

/* Materials: colour + opacity, consumed by the compositor. */
#define UA_MAT_BAR       0x00FAFAFCu   /* menubar, dock base */
#define UA_MAT_MENU      0x00FBFBFDu   /* dropdown menus */
#define UA_MAT_POPUP     0x00FCFCFEu   /* tray popups, notification */
#define UA_MAT_HUD       0x002C2C2Eu   /* dark HUD (Alt+Tab plate) */

/* Opacity is material weight, and weight has to follow the backdrop.
 *
 * Apple can keep menus at 60-80 % because `backdrop-filter: blur()`
 * destroys the detail underneath; only colour and light survive, so
 * nothing legible bleeds through.  This compositor has no blur, so
 * every bit of translucency is a blend with *readable* content: at
 * 95 % the menu still showed ghost glyphs ("terminal", "calc9") from
 * the desktop icons behind it, which is worse than an opaque panel.
 * The rule this encodes is the skill's own: a material over busy
 * content must be heavier than one over a plain backdrop.  The bar
 * (82 %) sits over a smooth wallpaper gradient and can stay light;
 * anything that can land on top of text goes to 98 %. */
#define UA_OP_BAR        210u          /* 82 %: wallpaper tint shows */
#define UA_OP_MENU       250u          /* 98 %: no ghost glyphs */
#define UA_OP_POPUP      250u
#define UA_OP_HUD        214u

/* ── Wallpaper themes ──
 * ONE table for everyone that paints or previews a wallpaper: Sprach
 * (the desktop itself), libgui (the login screen gradient) and the
 * Preferences swatches.  There used to be three hand-kept copies and
 * they drifted -- the shell painted soft, low-saturation tones while
 * the login screen and the colour picker still showed the old
 * saturated blues, so the picker advertised a colour the system never
 * drew.  Soft and low-contrast on purpose: the menubar (82 % opacity)
 * and the dock sample this gradient, and a saturated backdrop makes
 * every translucent layer on top of it look dirty.
 *
 * Rows are { top, bottom }; each file wraps the list in its own
 * struct so nobody pays for an unused static array. */
#define UA_WALLPAPER_TABLE              \
    { 0x00152233u, 0x00395C7Au },       \
    { 0x00222C3Eu, 0x00596884u },       \
    { 0x00291F36u, 0x0058446Bu },       \
    { 0x00202022u, 0x00434549u },       \
    { 0x00302619u, 0x0070603Fu },       \
    { 0x001A2A20u, 0x003C5F48u }

/* Semantic.  Red is reserved for destructive actions and errors;
 * green for success; orange for warnings.  Nothing decorative is
 * ever red. */
#define UA_RED           0x00FF3B30u
#define UA_GREEN         0x0034C759u
#define UA_ORANGE        0x00FF9500u
#define UA_YELLOW        0x00FFCC00u

/* Traffic lights.  The rim is what makes them read as controls on a
 * light titlebar — Apple's dots have a darker edge of the same hue,
 * not a black outline. */
#define UA_TL_CLOSE      0x00FF5F57u
#define UA_TL_CLOSE_RIM  0x00E0443Eu
#define UA_TL_MIN        0x00FEBC2Eu
#define UA_TL_MIN_RIM    0x00DE9F21u
#define UA_TL_MAX        0x0028C840u
#define UA_TL_MAX_RIM    0x0012A62Eu

/* ══════════════ Geometry ══════════════ */

#define UA_R_CONTROL     6
#define UA_R_CARD        8
#define UA_R_WINDOW      8
#define UA_R_MENU        10
#define UA_R_POPUP       12
#define UA_R_DOCK        18

/* Spacing scale.  Every gap in the system is 2/4/8/12/16/20; if a
 * layout needs something else, the layout is wrong. */
#define UA_S1            2
#define UA_S2            4
#define UA_S3            8
#define UA_S4            12
#define UA_S5            16
#define UA_S6            20

/* Chrome metrics, shared by the WM and the apps so the menubar, the
 * window titlebar and the dock all line up on the same grid. */
#define UA_TITLE_H       20
#define UA_TRAFFIC_R      5            /* radius of a traffic light */
#define UA_TRAFFIC_Y      10           /* centre y inside the titlebar */
#define UA_TRAFFIC_X0     14           /* centre x of the close light */
#define UA_TRAFFIC_GAP    16           /* centre-to-centre */

/* Type.  One bitmap face at 5x7 (pitch 6x10), so size cannot carry
 * hierarchy — weight and colour do.  These are the two tracking
 * values the system uses, applied by the drawing helpers. */
#define UA_TRACK_BODY     0
#define UA_TRACK_CAPS     1            /* small caps labels get +1 px */

/* ══════════════ Material helpers ══════════════
 *
 * Software compositing inside a surface: these blend into a pixel
 * buffer, used for the parts of a material that sit ON the surface
 * (hover pills, selection, hairlines) rather than the surface itself
 * (which the compositor blends).
 */

/** ua_blend - src over dst at 0..255 coverage. */
static uint32_t ua_blend(uint32_t d, uint32_t s, int a)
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

/** ua_lerp - colour a → b at 0..255. */
static uint32_t ua_lerp(uint32_t a, uint32_t b, int f)
{
    return ua_blend(a, b, f);
}

/** ua_span - clipped horizontal run, optionally blended. */
static void ua_span(uint32_t *buf, int bw, int bh, int x, int y, int w,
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
        *p = (a >= 255) ? c : ua_blend(*p, c, a);
    }
}

/** ua_isqrt - integer square root (no libm in this userland). */
static int ua_isqrt(int v)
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

/** ua_inset - left inset of a rounded-rect row (corner curvature). */
static int ua_inset(int r, int row, int h)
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
    return r - ua_isqrt(r * r - dy * dy);
}

/** ua_fill_round - filled rounded rectangle, opaque. */
static void ua_fill_round(uint32_t *buf, int bw, int bh, int x, int y,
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
        int ins = ua_inset(r, row, h);
        ua_span(buf, bw, bh, x + ins, y + row, w - 2 * ins, c, 255);
    }
}

/** ua_fill_round_a - filled rounded rectangle at coverage alpha. */
static void ua_fill_round_a(uint32_t *buf, int bw, int bh, int x, int y,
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
        int ins = ua_inset(r, row, h);
        ua_span(buf, bw, bh, x + ins, y + row, w - 2 * ins, c, alpha);
    }
}

/** ua_stroke_round - 1 px rounded outline. */
static void ua_stroke_round(uint32_t *buf, int bw, int bh, int x, int y,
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
        int ins = ua_inset(r, row, h);
        if (row == 0 || row == h - 1)
            ua_span(buf, bw, bh, x + ins, y + row, w - 2 * ins, c, 255);
        else {
            ua_span(buf, bw, bh, x + ins, y + row, 1, c, 255);
            ua_span(buf, bw, bh, x + w - 1 - ins, y + row, 1, c, 255);
        }
    }
}

/** ua_hline - 1 px horizontal separator. */
static void ua_hline(uint32_t *buf, int bw, int bh, int x, int y, int w,
                     uint32_t c)
{
    ua_span(buf, bw, bh, x, y, w, c, 255);
}

/** ua_vline - 1 px vertical separator. */
static void ua_vline(uint32_t *buf, int bw, int bh, int x, int y, int h,
                     uint32_t c)
{
    int i;

    for (i = 0; i < h; i++)
        ua_span(buf, bw, bh, x, y + i, 1, c, 255);
}

/** ua_disc - filled circle with a 1 px rim (traffic lights, dots). */
static void ua_disc(uint32_t *buf, int bw, int bh, int cx, int cy, int r,
                    uint32_t fill, uint32_t rim)
{
    int dy;

    for (dy = -r; dy <= r; dy++) {
        int dx = ua_isqrt(r * r - dy * dy);
        ua_span(buf, bw, bh, cx - dx, cy + dy, 2 * dx + 1, rim, 255);
        if (dx > 1)
            ua_span(buf, bw, bh, cx - dx + 1, cy + dy, 2 * dx - 1,
                    fill, 255);
    }
}

#endif /* _M4KK1_UI_APPLE_H_ */
