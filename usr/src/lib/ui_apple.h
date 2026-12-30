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

/* Accent — Apple system blue + OS X 10.9 Mavericks Aqua gradient pair. */
#define UA_BLUE          UA_ACCENT(ua_theme_id())
#define UA_BLUE_PRESSED  0x00006FDBu
#define UA_AQUA_TOP      0x00669FE0u
#define UA_AQUA_MID      0x003A7FD4u
#define UA_AQUA_BOT      0x002B64ADu
#define UA_AQUA_HI       0x008DBCF0u
#define UA_LABEL_ON_DARK 0x00F8FAFCu
#define UA_LABEL_ON_BLUE 0x00FFFFFFu
#define UA_MAT_HUD       0x002C2E32u   /* dark HUD (Control Center / Alt+Tab) */

/* Runtime Light / Dark palette table (M2).
 * Index 0 = Light (classic default), Index 1 = Dark. */
struct ua_palette {
    uint32_t blue_tint;
    uint32_t blue_tint2;
    uint32_t label;
    uint32_t label2;
    uint32_t label3;
    uint32_t label4;
    uint32_t window_bg;
    uint32_t window_title;
    uint32_t sidebar;
    uint32_t status_bar;
    uint32_t well;
    uint32_t fill4;
    uint32_t fill3;
    uint32_t fill2;
    uint32_t fill1;
    uint32_t sep;
    uint32_t sep_strong;
    uint32_t mat_bar;
    uint32_t mat_menu;
    uint32_t mat_popup;
};

#define UA_ACCENT(dark) ((dark) ? 0x0038BDF8u : 0x000284C7u)
static const struct ua_palette ua_palettes[2] = {
    { /* 0: Light (OS X 10.9 Mavericks Aqua) */
        0x00E4F0FCu, 0x00CBE1FAu,
        0x00111827u, 0x00526173u, 0x00848890u, 0x00BEBFC6u,
        0x00F8FAFCu, 0x00EAEAEFu, 0x00E4EBF2u, 0x00ECECEEu, 0x00FFFFFFu,
        0x00F2F2F5u, 0x00E6E6EAu, 0x00D2D2D8u, 0x00C2C2C8u,
        0x00DCE0E3u, 0x009B9B9Fu,
        0x00EAEAEFu, 0x00F8F8FAu, 0x00F4F4F6u
    },
    { /* 1: Dark (Mavericks Obsidian Graphite) */
        0x00163354u, 0x00204A76u,
        0x00F3F4F6u, 0x00A8B4C5u, 0x00888D96u, 0x005C6068u,
        0x001A1F2Au, 0x002D3036u, 0x0023272Eu, 0x00282B30u, 0x0026292Eu,
        0x002B2E34u, 0x00373B42u, 0x00464B54u, 0x005C626Cu,
        0x003A3E48u, 0x004E535Cu,
        0x0024262Au, 0x002A2C30u, 0x002C2E34u
    }
};

#ifdef M4K_HOST_TEST
static uint32_t ua_host_theme_idx = 0;
static inline uint32_t ua_theme_id(void)
{
    return ua_host_theme_idx ? 1u : 0u;
}
#elif defined(LIBCOPLAND_H)
static inline uint32_t ua_theme_id(void)
{
    return shm_ui_theme() ? 1u : 0u;
}
#else
static inline uint32_t ua_theme_id(void)
{
    return 0u;
}
#endif

static inline const struct ua_palette *ua_pal(void)
{
    return &ua_palettes[ua_theme_id()];
}

#define UA_BLUE_TINT     (ua_pal()->blue_tint)
#define UA_BLUE_TINT2    (ua_pal()->blue_tint2)
#define UA_LABEL         (ua_pal()->label)
#define UA_LABEL2        (ua_pal()->label2)
#define UA_LABEL3        (ua_pal()->label3)
#define UA_LABEL4        (ua_pal()->label4)
#define UA_WINDOW_BG     (ua_pal()->window_bg)
#define UA_WINDOW_TITLE  (ua_pal()->window_title)
#define UA_SIDEBAR       (ua_pal()->sidebar)
#define UA_STATUS_BAR    (ua_pal()->status_bar)
#define UA_WELL          (ua_pal()->well)
#define UA_FILL4         (ua_pal()->fill4)
#define UA_FILL3         (ua_pal()->fill3)
#define UA_FILL2         (ua_pal()->fill2)
#define UA_FILL1         (ua_pal()->fill1)
#define UA_SEP           (ua_pal()->sep)
#define UA_SEP_STRONG    (ua_pal()->sep_strong)
#define UA_MAT_BAR       (ua_pal()->mat_bar)
#define UA_MAT_MENU      (ua_pal()->mat_menu)
#define UA_MAT_POPUP     (ua_pal()->mat_popup)

/* Opacity is material weight, and weight has to follow the backdrop.
 *
 * Apple keeps menus at 60-80 % because `backdrop-filter: blur()`
 * destroys the detail underneath; only colour and light survive, so
 * nothing legible bleeds through.  M4KK1 now has the same primitive:
 * the compositor defocuses the real backdrop (M4K_SYS_GFX_BACKDROP_BLUR)
 * before blending a surface with `blur > 0`.  That lets chrome go
 * lighter again — a blurred 80 % menu over readable text is calmer
 * than the old opaque 98 % plate, and unlike the pre-blur 80 % it does
 * not leak ghost glyphs.  Materials that cannot blur stay heavy. */
#define UA_OP_BAR        200u          /* 78 % over a defocused wallpaper */
#define UA_OP_MENU       214u          /* 84 % with a 6-px backdrop blur */
#define UA_OP_POPUP      214u
#define UA_OP_HUD        214u

/* Frosted-glass radii, paired with the materials above.  blur == 0
 * for an opaque surface; increasing radius costs O(width*radius) in
 * the kernel, so chrome uses 3..6 rather than the maximum 8. */
#define UA_BLUR_NONE      0u
#define UA_BLUR_BAR       3u            /* menubar: wallpaper only */
#define UA_BLUR_DOCK      4u            /* dock: icons may be behind it */
#define UA_BLUR_MENU      6u            /* menus over window text */
#define UA_BLUR_POPUP     5u            /* tray popups / notifications */
#define UA_BLUR_HUD       4u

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
    { 0x000A1D2Bu, 0x0010485Fu },       \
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
#define UA_R_WINDOW      12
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

/** Horizontal inset in sixteenths of a pixel, sampled at row centre. */
static int ua_edge16(int r, int row, int h) {
	int d = row < h/2 ? row : h-1-row;
	if (d >= r) return 0;
	int off = (r-d)*16 - 8;
	return r*16 - ua_isqrt(r*r*256 - off*off);
}

/** Antialias only the ends, leaving the interior as a bulk fill. */
static void ua_round_row(uint32_t *buf, int bw, int bh, int x, int y,
			 int w, int edge, uint32_t c, int a) {
	int ins = edge >> 4, frac = edge & 15;
	x += ins;
	w -= 2*ins;
	if (!frac) {
		ua_span(buf,bw,bh,x,y,w,c,a);
		return;
	}
	int cover = (a*(16-frac)+8)>>4;
	ua_span(buf,bw,bh,x+1,y,w-2,c,a);
	ua_span(buf,bw,bh,x,y,1,c,cover);
	if (w > 1) ua_span(buf,bw,bh,x+w-1,y,1,c,cover);
}

static void ua_fill_round_a(uint32_t *buf, int bw, int bh, int x, int y,
			    int w, int h, int r, uint32_t c, int alpha) {
	if (w <= 0 || h <= 0 || alpha <= 0) return;
	if (r > w/2) r = w/2;
	if (r > h/2) r = h/2;
	for (int row = 0; row < h; row++)
		ua_round_row(buf,bw,bh,x,y+row,w,ua_edge16(r,row,h),c,alpha);
}

static void ua_fill_round(uint32_t *buf, int bw, int bh, int x, int y,
			  int w, int h, int r, uint32_t c) {
	ua_fill_round_a(buf,bw,bh,x,y,w,h,r,c,255);
}

/** ua_stroke_round - 1 px rounded outline. */
static void ua_stroke_round(uint32_t *buf, int bw, int bh, int x, int y,
                            int w, int h, int r, uint32_t c)
{
	if (w <= 0 || h <= 0) return;
	if (r > w/2) r = w/2;
	if (r > h/2) r = h/2;
	for (int row = 0; row < h; row++) {
		int outer = ua_edge16(r,row,h);
		if (row == 0 || row == h-1 || w <= 2) {
			ua_round_row(buf,bw,bh,x,y+row,w,outer,c,255);
			continue;
		}
		int inner = 16 + ua_edge16(r-1,row-1,h-2);
		for (int px = outer>>4; 16*px < inner; ++px) {
			int l = outer > px*16 ? outer : px*16;
			int u = inner < (px+1)*16 ? inner : (px+1)*16;
			int a = (255*(u-l)+8)>>4;
			ua_span(buf,bw,bh,x+px,y+row,1,c,a);
			ua_span(buf,bw,bh,x+w-1-px,y+row,1,c,a);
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
	if (r <= 0) return;
	for (int dy = -r; dy <= r; dy++) {
		int y = cy + dy;
		if ((unsigned)y >= (unsigned)bh) continue;
		for (int dx = -r; dx <= r; dx++) {
			int x = cx + dx;
			if ((unsigned)x >= (unsigned)bw) continue;
			int d = r*r - dx*dx - dy*dy;
			if (d < -r) continue;
			int edge = (d+r)*128/r;
			int inner = edge - 256;
			uint32_t col = inner <= 0 ? rim : inner >= 255 ? fill : ua_blend(rim, fill, inner);
			uint32_t *p = buf + y*bw + x;
			*p = edge >= 255 ? col : ua_blend(*p, col, edge);
		}
	}
}

/* ══════════════ OS X 10.9 Mavericks Aqua Primitives ══════════════ */

/** ua_vgrad_rect - smooth vertical gradient fill. */
static void ua_vgrad_rect(uint32_t *buf, int bw, int bh, int x, int y,
                          int w, int h, uint32_t top, uint32_t bot)
{
    int row;
    if (w <= 0 || h <= 0)
        return;
    for (row = 0; row < h; row++) {
        int f = (h > 1) ? (row * 255) / (h - 1) : 0;
        ua_span(buf, bw, bh, x, y + row, w, ua_lerp(top, bot, f), 255);
    }
}

/** Use a single fine separator across all native window headers. */
static void ua_aqua_titlebar(uint32_t *buf, int bw, int bh, int x, int y, int w, int h) {
	int dark = ua_theme_id();
	ua_vgrad_rect(buf, bw, bh, x, y, w, h, dark ? 0x293140 : 0xffffff,
		      dark ? 0x232b39 : 0xf5f8fd);
	ua_span(buf, bw, bh, x, y+h-1, w, dark ? 0xffffff : 0x1c2a48, dark ? 23 : 26);
}

static void ua_aqua_toolbar(uint32_t *buf, int bw, int bh, int x, int y, int w, int h) {
	ua_vgrad_rect(buf, bw, bh, x, y, w, h, UA_WINDOW_BG, UA_WINDOW_BG);
	ua_span(buf, bw, bh, x, y+h-1, w, UA_SEP, 255);
}

static void ua_fill_round_grad(uint32_t *buf, int bw, int bh, int x, int y,
                               int w, int h, int r, uint32_t top, uint32_t bot,
                               uint32_t border, int top_spec_alpha)
{
    int row;
    if (w <= 0 || h <= 0)
        return;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    for (row = 0; row < h; row++) {
        int edge = ua_edge16(r, row, h);
        int f = (h > 1) ? (row * 255) / (h - 1) : 0;
        uint32_t col = ua_lerp(top, bot, f);
        ua_round_row(buf, bw, bh, x, y + row, w, edge, col, 255);
    }
    if (top_spec_alpha > 0 && h > 3) {
        int ins1 = (ua_edge16(r, 1, h)+15)>>4;
        int sw = w - 2 * ins1 - 2;
        if (sw > 0)
            ua_span(buf, bw, bh, x + ins1 + 1, y + 1, sw, 0x00FFFFFFu,
                    top_spec_alpha);
    }
    if (border != 0xFFFFFFFFu)
        ua_stroke_round(buf, bw, bh, x, y, w, h, r, border);
}

/** ua_traffic_light - OS X 10.9 glossy 3D traffic light orb (0=close,1=min,2=max). */
static void ua_traffic_light(uint32_t *buf, int bw, int bh, int cx, int cy,
                             int r, int kind) {
	int dark = ua_theme_id();
	uint32_t edge = dark ? 0x9aaac0 : 0x7689a2;
	uint32_t face = dark ? 0x39485d : 0xe2eaf5;
	ua_disc(buf, bw, bh, cx, cy, r, face, edge);
	uint32_t ink = dark ? 0xd9e4f3 : 0x46566f;
	if (kind == 0) {
		for (int i = -2; i <= 2; i++) {
			ua_span(buf, bw, bh, cx+i, cy+i, 1, ink, 230);
			ua_span(buf, bw, bh, cx-i, cy+i, 1, ink, 230);
		}
	} else {
		ua_span(buf, bw, bh, cx-2, cy, 5, ink, 255);
		if (kind == 2) ua_vline(buf, bw, bh, cx, cy-2, 5, ink);
	}
}

/** ua_aqua_slider - Mavericks recessed track + glossy fill + 3D metallic knob. */
static void ua_aqua_slider(uint32_t *buf, int bw, int bh, int x, int y,
                           int w, int h, int pct, uint32_t fill_top,
                           uint32_t fill_bot, int dark_hud)
{
    int th = 8;
    int ty = y + (h - th) / 2;
    int kr = 6;
    int kx;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    /* Recessed trough */
    ua_fill_round_grad(buf, bw, bh, x, ty, w, th, 4,
                       dark_hud ? 0x0014161Au : 0x00BDBFC6u,
                       dark_hud ? 0x002E3138u : 0x00E0E2E8u,
                       dark_hud ? 0x00101216u : 0x0096989Eu, 0);
    /* Glossy fill */
    {
        int fw = ((w - 2) * pct) / 100;
        if (fw > 4)
            ua_fill_round_grad(buf, bw, bh, x + 1, ty + 1, fw, th - 2, 3,
                               fill_top, fill_bot, 0xFFFFFFFFu, 130);
    }
    /* 3D spherical metallic knob */
    kx = x + kr + ((w - 2 * kr) * pct) / 100;
    {
        int ky = y + h / 2;
        int dy, dx;
        for (dy = -kr; dy <= kr; dy++) {
            int py = ky + dy;
            if (py < 0 || py >= bh) continue;
            int lim = ua_isqrt(kr * kr - dy * dy);
            for (dx = -lim; dx <= lim; dx++) {
                int px = kx + dx;
                if (px < 0 || px >= bw) continue;
                int d2 = dx * dx + dy * dy;
                uint32_t col;
                if (d2 >= (kr - 1) * (kr - 1) + 2)
                    col = 0x006A6E76u;
                else
                    col = ua_lerp(0x00FFFFFFu, 0x00C2C5CCu,
                                  ((dy + kr) * 255) / (2 * kr));
                buf[py * bw + px] = col;
            }
        }
        ua_span(buf, bw, bh, kx - 2, ky - kr + 2, 3, 0x00FFFFFFu, 220);
    }
}

/** ua_aqua_switch - Mavericks glossy pill toggle switch (34x18). */
static void ua_aqua_switch(uint32_t *buf, int bw, int bh, int x, int y, int on)
{
    uint32_t top = on ? 0x008FC0EEu : 0x00E0E2E6u;
    uint32_t bot = on ? 0x002F74C8u : 0x00C4C7CEu;
    uint32_t rim = on ? 0x002A63A8u : 0x008D9098u;
    int kx = on ? (x + 25) : (x + 9);
    ua_fill_round_grad(buf, bw, bh, x, y, 34, 18, 9, top, bot, rim, 95);
    ua_disc(buf, bw, bh, kx, y + 9, 7, 0x00F4F5F8u, 0x008C9098u);
    ua_span(buf, bw, bh, kx - 2, y + 4, 4, 0x00FFFFFFu, 200);
}

/** ua_linen_fill - OS X 10.9 Notification Center subtle dark linen weave. */
static void ua_linen_fill(uint32_t *buf, int bw, int bh, int x, int y,
                          int w, int h)
{
    int row, col;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > bw) w = bw - x;
    if (y + h > bh) h = bh - y;
    for (row = 0; row < h; row++) {
        int f = (h > 1) ? (row * 255) / (h - 1) : 0;
        uint32_t base = ua_lerp(0x0033363Au, 0x00181A1Du, f);
        int h_lit = ((row % 3) == 0);
        uint32_t *dst = &buf[(y + row) * bw + x];
        for (col = 0; col < w; col++) {
            uint32_t c = base;
            if (h_lit)
                c = ua_blend(c, 0x00FFFFFFu, 11);
            if ((col % 3) == 0)
                c = ua_blend(c, 0x00000000u, 22);
            dst[col] = c;
        }
    }
}

/** ua_blit_argb32 - true 8-bit per-pixel alpha-blended 32x32 ARGB blit. */
static void ua_blit_argb32(uint32_t *buf, int bw, int bh, int x, int y,
                           const uint32_t *ic)
{
    int yy, xx;
    if (!buf || !ic)
        return;
    for (yy = 0; yy < 32; yy++) {
        int dy = y + yy;
        if (dy < 0 || dy >= bh)
            continue;
        for (xx = 0; xx < 32; xx++) {
            int dx = x + xx;
            uint32_t px;
            int a;
            if (dx < 0 || dx >= bw)
                continue;
            px = ic[yy * 32 + xx];
            a = (int)(px >> 24);
            if (a == 0)
                continue;
            if (a >= 255)
                buf[dy * bw + dx] = px & 0x00FFFFFFu;
            else
                buf[dy * bw + dx] = ua_blend(buf[dy * bw + dx],
                                             px & 0x00FFFFFFu, a);
        }
    }
}

#endif /* _M4KK1_UI_APPLE_H_ */
