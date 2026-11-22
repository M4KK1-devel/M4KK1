/*
 * ==== ICON LIBRARY ====
 * M4KK1 4P1 - icons.c
 * Description: 32x32 ARGB icon set drawn in the system design language
 * (ui_apple.h): a superellipse "squircle" plate with a vertical
 * gradient, a white glyph on top, one hue per app.
 *
 * Why procedural, why squircle: the previous set was square bitmaps
 * with hard 90s palettes, and the PNG asset set (icons_data.c) predates
 * the design language entirely.  A squircle -- |2dx|^5 + |2dy|^5 <= e^5
 * in doubled pixel coordinates, so the centre can sit on a half-pixel --
 * is the shape every other surface in the system now uses (windows,
 * menus, buttons all draw rounded via ua_fill_round), and drawing them
 * here means one source of art for dock, launchpad, desktop and the
 * file manager.  Integer math only: the standalone GUI ELFs link
 * without libm.
 *
 * Alpha convention: 0xFFRRGGBB = opaque, 0x00000000 = transparent.
 * The blitters (zsp_icon_blit and the C loops) skip alpha-0 pixels, so
 * glyphs that should show the wallpaper are simply left unpainted.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"
#include "icons.h"

uint32_t icon_folder[ICON_SIZE * ICON_SIZE];
uint32_t icon_file[ICON_SIZE * ICON_SIZE];
uint32_t icon_text[ICON_SIZE * ICON_SIZE];
uint32_t icon_code[ICON_SIZE * ICON_SIZE];
uint32_t icon_terminal[ICON_SIZE * ICON_SIZE];
uint32_t icon_gear[ICON_SIZE * ICON_SIZE];
uint32_t icon_launchpad[ICON_SIZE * ICON_SIZE];
uint32_t icon_window[ICON_SIZE * ICON_SIZE];
uint32_t icon_error[ICON_SIZE * ICON_SIZE];
uint32_t icon_cal[ICON_SIZE * ICON_SIZE];
uint32_t icon_calc[ICON_SIZE * ICON_SIZE];
uint32_t icon_disk[ICON_SIZE * ICON_SIZE];
uint32_t icon_media[ICON_SIZE * ICON_SIZE];
uint32_t icon_sysmon[ICON_SIZE * ICON_SIZE];
uint32_t icon_clock[ICON_SIZE * ICON_SIZE];
uint32_t icon_info[ICON_SIZE * ICON_SIZE];
uint32_t icon_list[ICON_SIZE * ICON_SIZE];
uint32_t icon_editor[ICON_SIZE * ICON_SIZE];
uint32_t icon_net[ICON_SIZE * ICON_SIZE];

static uint32_t ipx_tbl5[32];   /* n^5, n = 0..31 */
static uint32_t ipx_tbl3[33];   /* n^3, n = 0..32 */

static void ipx(uint32_t *ic, int x, int y, uint32_t c)
{
    if (x < 0 || x >= ICON_SIZE || y < 0 || y >= ICON_SIZE)
        return;
    ic[y * ICON_SIZE + x] = c;
}

static void irect(uint32_t *ic, int x0, int y0, int x1, int y1, uint32_t c)
{
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            ipx(ic, x, y, c);
}

/* Rounded rectangle: corner pixels outside the corner-circle radius
 * are skipped.  This is what the glyph boxes use; the plates use the
 * squircle below (radius alone reads as a soft blob at 32 px). */
static void irrect(uint32_t *ic, int x0, int y0, int x1, int y1, int r,
                   uint32_t c)
{
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            if (r > 0) {
                int dx = 0, dy = 0;
                if (x < x0 + r)          dx = x0 + r - x;
                else if (x > x1 - r)     dx = x - (x1 - r);
                if (y < y0 + r)          dy = y0 + r - y;
                else if (y > y1 - r)     dy = y - (y1 - r);
                if (dx * dx + dy * dy > r * r)
                    continue;
            }
            ipx(ic, x, y, c);
        }
}

/* Bresenham-ish line for icon art */
static void iline(uint32_t *ic, int x0, int y0, int x1, int y1, uint32_t c)
{
    int dx = x1 - x0, dy = y1 - y0;
    int sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
    dx = dx < 0 ? -dx : dx;
    dy = dy < 0 ? -dy : dy;
    int err = dx - dy;
    for (;;) {
        ipx(ic, x0, y0, c);
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = err * 2;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 <  dx) { err += dx; y0 += sy; }
    }
}

/* 2 px thick line: glyphs drawn from 1 px lines vanish against the
 * plate gradient at arm's length. */
static void iline2(uint32_t *ic, int x0, int y0, int x1, int y1, uint32_t c)
{
    iline(ic, x0, y0, x1, y1, c);
    iline(ic, x0, y0 + 1, x1, y1 + 1, c);
}

static void icircle_fill(uint32_t *ic, int cx, int cy, int r, uint32_t c)
{
    for (int y = -r; y <= r; y++)
        for (int x = -r; x <= r; x++)
            if (x * x + y * y <= r * r)
                ipx(ic, cx + x, cy + y, c);
}

static void icircle_ring(uint32_t *ic, int cx, int cy, int r, uint32_t c)
{
    for (int y = -r; y <= r; y++)
        for (int x = -r; x <= r; x++) {
            int d = x * x + y * y;
            if (d <= r * r && d >= (r - 1) * (r - 1))
                ipx(ic, cx + x, cy + y, c);
        }
}

/* Vertical gradient between two RGB values, t = 0..255. */
static uint32_t ilerp(uint32_t a, uint32_t b, int t)
{
    int ar = (int)((a >> 16) & 0xFF), ag = (int)((a >> 8) & 0xFF);
    int ab = (int)(a & 0xFF);
    int br = (int)((b >> 16) & 0xFF), bg = (int)((b >> 8) & 0xFF);
    int bb = (int)(b & 0xFF);
    int rr = ar + ((br - ar) * t) / 255;
    int rg = ag + ((bg - ag) * t) / 255;
    int rb = ab + ((bb - ab) * t) / 255;
    return 0xFF000000u | ((uint32_t)rr << 16) | ((uint32_t)rg << 8) |
           (uint32_t)rb;
}

/* Squircle plate: |2dx|^5 + |2dy|^5 <= e^5 over the full 32 px canvas
 * (centre at 15.5,15.5), filled top-to-bottom with the gradient.
 * e = 29 leaves a 1 px transparent margin; rows [by0, by1] get a flat
 * band colour instead of the gradient (calendar header). */
static void iplate_band(uint32_t *ic, int e, uint32_t top, uint32_t bot,
                        int by0, int by1, uint32_t band)
{
    for (int y = 0; y < ICON_SIZE; y++) {
        int b = 2 * y - 31;
        if (b < 0)
            b = -b;
        uint32_t row = (y >= by0 && y <= by1)
                           ? band
                           : ilerp(top, bot, y * 255 / (ICON_SIZE - 1));
        for (int x = 0; x < ICON_SIZE; x++) {
            int a = 2 * x - 31;
            if (a < 0)
                a = -a;
            if (ipx_tbl5[a] + ipx_tbl5[b] <= ipx_tbl5[e])
                ipx(ic, x, y, row);
        }
    }
}

static void iplate(uint32_t *ic, int e, uint32_t top, uint32_t bot)
{
    iplate_band(ic, e, top, bot, -1, -1, 0);
}

void icons_init(void)
{
    static int done = 0;
    if (done)
        return;
    done = 1;

    for (int n = 0; n < 32; n++)
        ipx_tbl5[n] = (uint32_t)n * n * n * n * n;
    for (int n = 0; n <= 32; n++)
        ipx_tbl3[n] = (uint32_t)n * n * n;

    /* ── folder ── the one glyph without a plate: a folder IS the icon.
     * Back panel darker, front face lighter, 1 px highlight on the lip. */
    irrect(&icon_folder[0], 3, 7, 28, 25, 3, 0xFF2B84F0);
    irrect(&icon_folder[0], 3, 5, 12, 9, 2, 0xFF2B84F0);
    irrect(&icon_folder[0], 3, 11, 28, 25, 3, 0xFF58A9F8);
    irect(&icon_folder[0], 5, 11, 26, 11, 0xFF8FC8FF);

    /* ── document ── white page, hairline edge (it sits on wallpaper),
     * grey text lines. */
    irrect(&icon_file[0], 7, 3, 24, 28, 2, 0xFFD8DBE2);
    irrect(&icon_file[0], 8, 4, 23, 27, 2, 0xFFF4F5F9);
    for (int i = 0; i < 5; i++)
        irect(&icon_file[0], 11, 9 + i * 4, 20, 10 + i * 4, 0xFFC2C8D2);

    /* ── text ── page + blue T */
    irrect(&icon_text[0], 7, 3, 24, 28, 2, 0xFFD8DBE2);
    irrect(&icon_text[0], 8, 4, 23, 27, 2, 0xFFF4F5F9);
    irect(&icon_text[0], 11, 9, 20, 11, 0xFF0A84FF);
    irect(&icon_text[0], 14, 9, 16, 21, 0xFF0A84FF);
    for (int i = 0; i < 3; i++)
        irect(&icon_text[0], 11, 16 + i * 3, 20, 17 + i * 3, 0xFFC2C8D2);

    /* ── code ── page + green brackets */
    irrect(&icon_code[0], 7, 3, 24, 28, 2, 0xFFD8DBE2);
    irrect(&icon_code[0], 8, 4, 23, 27, 2, 0xFFF4F5F9);
    iline2(&icon_code[0], 13, 11, 9, 16, 0xFF30D158);
    iline2(&icon_code[0], 9, 16, 13, 21, 0xFF30D158);
    iline2(&icon_code[0], 18, 11, 22, 16, 0xFF30D158);
    iline2(&icon_code[0], 22, 16, 18, 21, 0xFF30D158);
    irect(&icon_code[0], 14, 15, 17, 17, 0xFF30D158);

    /* ── terminal ── dark plate, white ">_" prompt (was green-on-black;
     * white reads on the graphite gradient and matches every glyph). */
    iplate(&icon_terminal[0], 29, 0xFF4A525C, 0xFF232830);
    iline2(&icon_terminal[0], 7, 11, 12, 15, 0xFFF4F5F9);
    iline2(&icon_terminal[0], 12, 15, 7, 19, 0xFFF4F5F9);
    irect(&icon_terminal[0], 15, 19, 22, 20, 0xFFF4F5F9);

    /* ── settings ── grey plate, white gear (ring + teeth + hub ring,
     * hole shows the plate through). */
    iplate(&icon_gear[0], 29, 0xFFB7BDC5, 0xFF8A919B);
    icircle_ring(&icon_gear[0], 15, 15, 9, 0xFFF4F5F9);
    icircle_ring(&icon_gear[0], 15, 15, 8, 0xFFF4F5F9);
    static const int gt8[8][2] = {
        { 11, 0 }, { 8, 8 }, { 0, 11 }, { -8, 8 },
        { -11, 0 }, { -8, -8 }, { 0, -11 }, { 8, -8 },
    };
    for (int a = 0; a < 8; a++) {
        int bx = 15 + gt8[a][0];
        int by = 15 + gt8[a][1];
        irrect(&icon_gear[0], bx - 2, by - 2, bx + 1, by + 1, 1, 0xFFF4F5F9);
    }
    icircle_ring(&icon_gear[0], 15, 15, 4, 0xFFF4F5F9);
    icircle_ring(&icon_gear[0], 15, 15, 3, 0xFFF4F5F9);

    /* ── launchpad ── light glass plate + the 3x3 colour grid.  The
     * nine hues are the system accents (ui_apple.h), not a rainbow. */
    iplate(&icon_launchpad[0], 29, 0xFFF5F6FA, 0xFFDCE1E9);
    {
        static const uint32_t lpcols[9] = {
            0xFFFF453A, 0xFFFF9F0A, 0xFF30D158,
            0xFF0A84FF, 0xFFBF5AF2, 0xFF64D2FF,
            0xFFFF375F, 0xFF5E5CE6, 0xFFFFD60A,
        };
        for (int gy = 0; gy < 3; gy++)
            for (int gx = 0; gx < 3; gx++)
                irrect(&icon_launchpad[0], 7 + gx * 7, 7 + gy * 7,
                       11 + gx * 7, 11 + gy * 7, 2, lpcols[gy * 3 + gx]);
    }

    /* ── generic window ── white plate + blue window, three light dots */
    iplate(&icon_window[0], 29, 0xFFF5F6FA, 0xFFDCE1E9);
    irrect(&icon_window[0], 5, 7, 26, 24, 2, 0xFF0A84FF);
    icircle_fill(&icon_window[0], 9, 10, 1, 0xFFFFFFFF);
    icircle_fill(&icon_window[0], 13, 10, 1, 0xFFFFFFFF);
    icircle_fill(&icon_window[0], 17, 10, 1, 0xFFFFFFFF);
    irect(&icon_window[0], 7, 13, 24, 22, 0xFFEAF3FF);

    /* ── error ── red plate, white exclamation */
    iplate(&icon_error[0], 29, 0xFFFF6961, 0xFFD70015);
    irect(&icon_error[0], 14, 8, 17, 18, 0xFFF4F5F9);
    irect(&icon_error[0], 14, 21, 17, 23, 0xFFF4F5F9);

    /* ── calendar ── white plate, red header band (clipped to the
     * squircle by iplate_band), date grid, blue today marker. */
    iplate_band(&icon_cal[0], 29, 0xFFF5F6FA, 0xFFDCE1E9, 3, 10, 0xFFFF453A);
    for (int gy = 0; gy < 3; gy++)
        for (int gx = 0; gx < 4; gx++)
            irect(&icon_cal[0], 8 + gx * 5, 14 + gy * 4,
                  10 + gx * 5, 15 + gy * 4, 0xFFC2C8D2);
    irrect(&icon_cal[0], 13, 14, 15, 15, 1, 0xFF0A84FF);

    /* ── calculator ── dark plate, light display, keypad with one
     * orange operator column (the accent, not a rainbow). */
    iplate(&icon_calc[0], 29, 0xFF454B54, 0xFF20242B);
    irrect(&icon_calc[0], 6, 5, 25, 11, 2, 0xFFE9EFE2);
    for (int ky = 0; ky < 4; ky++)
        for (int kx = 0; kx < 3; kx++)
            irrect(&icon_calc[0], 7 + kx * 6, 14 + ky * 4,
                   11 + kx * 6, 16 + ky * 4, 1,
                   kx == 2 ? 0xFFFF9F0A : 0xFF5E6672);

    /* ── disk ── grey plate, white drive, slot, green activity LED */
    iplate(&icon_disk[0], 29, 0xFFB4BAC2, 0xFF848B94);
    irrect(&icon_disk[0], 5, 11, 26, 20, 2, 0xFFF4F5F9);
    irect(&icon_disk[0], 8, 14, 17, 15, 0xFF848B94);
    icircle_fill(&icon_disk[0], 23, 17, 2, 0xFF30D158);

    /* ── media ── pink plate, white play triangle */
    iplate(&icon_media[0], 29, 0xFFFF7A9C, 0xFFE8396B);
    for (int i = 0; i < 15; i++) {
        int w = (i < 7) ? i * 2 : (14 - i) * 2;
        irect(&icon_media[0], 11, 9 + i, 11 + w, 9 + i, 0xFFF4F5F9);
    }

    /* ── system monitor ── green plate, white rising bars */
    iplate(&icon_sysmon[0], 29, 0xFF53D769, 0xFF1FA344);
    for (int b = 0; b < 4; b++) {
        int h = 6 + b * 4;
        irect(&icon_sysmon[0], 6 + b * 6, 25 - h, 9 + b * 6, 25, 0xFFF4F5F9);
    }

    /* ── clock ── white plate, dark ticks and hands, one red second
     * hand so it reads as a clock and not a gauge. */
    iplate(&icon_clock[0], 29, 0xFFF5F6FA, 0xFFDCE1E9);
    irect(&icon_clock[0], 15, 6, 16, 8, 0xFF1C1C1E);
    irect(&icon_clock[0], 23, 15, 25, 16, 0xFF1C1C1E);
    irect(&icon_clock[0], 15, 23, 16, 25, 0xFF1C1C1E);
    irect(&icon_clock[0], 6, 15, 8, 16, 0xFF1C1C1E);
    irect(&icon_clock[0], 15, 11, 16, 16, 0xFF1C1C1E);
    iline2(&icon_clock[0], 16, 16, 21, 12, 0xFF1C1C1E);
    iline2(&icon_clock[0], 16, 16, 20, 20, 0xFFFF453A);

    /* ── info ── blue plate, white i */
    iplate(&icon_info[0], 29, 0xFF3E9BFF, 0xFF0A6CE8);
    icircle_fill(&icon_info[0], 15, 9, 2, 0xFFF4F5F9);
    irect(&icon_info[0], 14, 13, 17, 23, 0xFFF4F5F9);

    /* ── logs ── teal plate, white list: dot + bar rows */
    iplate(&icon_list[0], 29, 0xFF5AC8FA, 0xFF1E9CD8);
    for (int i = 0; i < 4; i++) {
        int y = 8 + i * 5;
        irrect(&icon_list[0], 7, y, 9, y + 2, 1, 0xFFF4F5F9);
        irect(&icon_list[0], 12, y, 24, y + 1, 0xFFF4F5F9);
    }

    /* ── editor ── dark plate, green angle brackets (the terminal gets
     * the ">_" prompt; the editor gets code punctuation -- same plate
     * family, different voice). */
    iplate(&icon_editor[0], 29, 0xFF3A414B, 0xFF1A1E24);
    iline2(&icon_editor[0], 12, 11, 8, 16, 0xFF30D158);
    iline2(&icon_editor[0], 8, 16, 12, 21, 0xFF30D158);
    iline2(&icon_editor[0], 19, 11, 23, 16, 0xFF30D158);
    iline2(&icon_editor[0], 23, 16, 19, 21, 0xFF30D158);
    irect(&icon_editor[0], 14, 15, 17, 17, 0xFF30D158);

    /* ── network ── blue plate, white globe */
    iplate(&icon_net[0], 29, 0xFF3E9BFF, 0xFF0A6CE8);
    icircle_ring(&icon_net[0], 15, 15, 9, 0xFFF4F5F9);
    icircle_ring(&icon_net[0], 15, 15, 8, 0xFFF4F5F9);
    irect(&icon_net[0], 14, 7, 15, 23, 0xFFF4F5F9);
    irect(&icon_net[0], 7, 14, 23, 15, 0xFFF4F5F9);
}
