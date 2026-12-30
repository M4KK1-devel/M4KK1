/*
 * M4KK1 4P1 - libgui.c
 * Description: User-space graphics library for MDM
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"
#include "libcopland.h"
#include "ui_apple.h"

/* Color constants */
#define GUI_COLOR_BLACK   0x00000000
#define GUI_COLOR_WHITE   0x00FFFFFF
#define GUI_COLOR_GRAY    0x00808080
#define GUI_COLOR_DARK    0x00404040
#define GUI_COLOR_LIGHT   0x00C0C0C0
#define GUI_COLOR_BLUE    0x000000FF
#define GUI_COLOR_RED     0x00FF0000
#define GUI_COLOR_GREEN   0x0000FF00

/* Framebuffer info cache */
static struct m4k_framebuffer_info fb_cache;
static int fb_cached = 0;

/* Active wallpaper theme id (0 = classic blue).  Mirrored into
 * copland_shm->wallpaper_theme so Copland's compositor paths paint
 * the same theme even though it is a separate process. */
static int gui_wallpaper_theme = 0;

/* Get framebuffer info (cached) */
static int gui_get_fb_info(void) {
    if (!fb_cached) {
        if (m4k_get_framebuffer_info(&fb_cache) < 0)
            return -1;
        fb_cached = 1;
    }
    return 0;
}

/* Draw a filled rectangle */
int gui_draw_rect(int x, int y, int w, int h, uint32_t color) {
    return m4k_draw_rect(x, y, w, h, color);
}

/* Draw text string */
int gui_draw_text(int x, int y, const char *str, uint32_t fg, uint32_t bg) {
    return m4k_draw_text(x, y, str, fg, bg);
}

/* Rounded filled rectangle.
 *
 * libgui paints straight to the framebuffer, one syscall per
 * rectangle, so a rounded shape is a stack of scanline rects: the
 * corner rows are inset by the circle equation.  Cheap enough for a
 * login screen, and it is what lets the first thing a user sees use
 * the same geometry as the desktop behind it. */
int gui_fill_round(int x, int y, int w, int h, int r, uint32_t color) {
    if (w <= 0 || h <= 0)
        return -1;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    for (int row = 0; row < h; row++) {
        int ins;
        if (r <= 0 || (row >= r && row < h - r)) {
            ins = 0;
        } else {
            int dy = (row < r) ? (r - row) : (row - (h - r) + 1);
            int t = r * r - dy * dy;
            int s = (t > 0) ? t : 0, n;
            /* Integer square root by Newton iteration.  The t == 0 case
             * (the very first corner row, where dy == r) has to be
             * excluded: s would be 0 and the next step divides by it.
             * That is a #DE on the first scanline of the login card. */
            if (s > 0) {
                for (;;) { n = (s + t / s) / 2; if (n >= s) break; s = n; }
            }
            ins = r - s;
        }
        if (ins < 0) ins = 0;
        if (w - 2 * ins <= 0) continue;
        gui_draw_rect(x + ins, y + row, w - 2 * ins, 1, color);
    }
    return 0;
}

/* Input field: Mavericks recessed rounded well with Aqua focus ring. */
int gui_draw_input_box(int x, int y, int w, int h, const char *text, int focused) {
    gui_fill_round(x, y, w, h, UA_R_CONTROL, focused ? UA_AQUA_MID : 0x009E9EA4u);
    gui_fill_round(x + 1, y + 1, w - 2, h - 2, UA_R_CONTROL - 1, UA_WELL);
    gui_draw_rect(x + 4, y + 1, w - 8, 1, 0x00D8DCE2u);
    if (text && text[0])
        gui_draw_text(x + 8, y + (h - 16) / 2, text, UA_LABEL, UA_WELL);
    return 0;
}

/* Primary button: Mavericks glossy Aqua blue button. */
int gui_draw_button(int x, int y, int w, int h, const char *label, int pressed) {
    uint32_t top = pressed ? UA_AQUA_BOT : UA_AQUA_HI;
    uint32_t mid = pressed ? UA_AQUA_BOT : UA_AQUA_MID;
    uint32_t rim = 0x00245A9Cu;

    gui_fill_round(x, y, w, h, UA_R_CONTROL, rim);
    gui_fill_round(x + 1, y + 1, w - 2, h - 2, UA_R_CONTROL - 1, mid);
    if (!pressed && h > 10)
        gui_fill_round(x + 3, y + 2, w - 6, 5, 2, top);
    if (label) {
        int text_x = x + (w - (int)musr_strlen(label) * 9) / 2;
        int text_y = y + (h - 16) / 2;
        gui_draw_text(text_x, text_y, label, UA_LABEL_ON_BLUE, mid);
    }
    return 0;
}

/* Clear screen with color */
int gui_clear(uint32_t color) {
    if (gui_get_fb_info() < 0)
        return -1;
    return gui_draw_rect(0, 0, fb_cache.width, fb_cache.height, color);
}

/* Draw gradient background */
int gui_draw_gradient(uint32_t color_top, uint32_t color_bottom) {
    if (gui_get_fb_info() < 0)
        return -1;

    /* Kernel-side fill: one syscall for the whole gradient (the old
     * per-scanline loop paid a syscall + scheduler yield per row). */
    return m4k_fill_gradient(0, 0, fb_cache.width, fb_cache.height,
                             color_top, color_bottom);
}

/* Unified system wallpaper: theme-aware.  The active theme id lives
 * in copland_shm->wallpaper_theme (set by the WM Settings panel);
 * theme 0 is the historical blue gradient 0x000044 → 0x0066FF so the
 * boot chain never flashes a mismatched background.  Single kernel
 * fill_gradient syscall — no separate flip needed (next composite
 * presents it). */

#define GUI_WALLPAPER_THEMES 6
/* The one wallpaper table (ui_apple.h): the shell, this login-screen
 * gradient and the Preferences swatches all read the same rows. */
static const struct { uint32_t top, bottom; }
gui_wallpapers[GUI_WALLPAPER_THEMES] = {
    UA_WALLPAPER_TABLE
};

int gui_wallpaper_set_theme(int theme)
{
    if (theme < 0 || theme >= GUI_WALLPAPER_THEMES)
        return -1;
    struct copland_shm *shm = copland_shm_get();
    if (shm && shm->magic == COPLAND_SHM_MAGIC)
        shm->wallpaper_theme = (uint32_t)theme;
    gui_wallpaper_theme = theme;
    return 0;
}

int gui_wallpaper_get_theme(void)
{
    struct copland_shm *shm = copland_shm_get();
    if (shm && shm->magic == COPLAND_SHM_MAGIC)
        return (int)shm->wallpaper_theme;
    return gui_wallpaper_theme;
}

int gui_draw_wallpaper(void)
{
    /* Read the SHARED theme, not this process's idea of it.  The
     * login screen used to paint theme 0 forever: gui_wallpaper_set_theme
     * wrote shm->wallpaper_theme, but the painter never read it back,
     * so a user who picked "Forest" still logged in to classic blue. */
    int t = gui_wallpaper_get_theme();
    if (t < 0 || t >= GUI_WALLPAPER_THEMES)
        t = 0;
    return gui_draw_gradient(gui_wallpapers[t].top,
                             gui_wallpapers[t].bottom);
}

/* Present back buffer to screen */
int gui_flip(void) {
    return m4k_flip();
}

/* Get mouse event */
int gui_get_mouse_event(struct m4k_mouse_event *ev) {
    return m4k_get_mouse_event(ev);
}

/* Get keyboard event */
int gui_get_keyboard_event(struct m4k_keyboard_event *ev) {
    return m4k_get_keyboard_event(ev);
}

/* Check if point is inside rectangle */
int gui_point_in_rect(int px, int py, int x, int y, int w, int h) {
    return (px >= x && px < x + w && py >= y && py < y + h);
}

/* Copy a 32x32 ARGB icon into a caller-owned buffer with true 8-bit alpha. */
int gui_draw_icon(uint32_t *dst, int bw, int x, int y,
                  const uint32_t *icon) {
    if (!dst || !icon)
        return -1;
    for (int row = 0; row < 32; row++)
        for (int col = 0; col < 32; col++) {
            uint32_t c = icon[row * 32 + col];
            int a = (int)(c >> 24);
            if (a == 0)
                continue;
            uint32_t *p = &dst[(y + row) * bw + (x + col)];
            *p = (a >= 255) ? (c & 0x00FFFFFFu) : ua_blend(*p, c & 0x00FFFFFFu, a);
        }
    return 0;
}
