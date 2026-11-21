/*
 * M4KK1 4P1 - libui.h
 * Description: Shared UI kit — theme tokens, pixel primitives, widgets.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * Why this exists
 * ---------------
 * The tree used to carry two unrelated drawing layers:
 *
 *   sprach_theme.h  rounded, blended, macOS-grey chrome -- but `static`
 *                   helpers included mid-file by sprach.c only,
 *   libgui.c        flat 1px-border rectangles painted straight to the
 *                   framebuffer.
 *
 * Every application picked one (or neither) and the desktop ended up
 * with two corner radii and two greys on the same screen.  libui is the
 * single layer both sides can use:
 *
 *   L0 core     blend / lerp / span / round / gradient / 5x7 text
 *   L1 theme    three token sets (light, dark, high-contrast)
 *   L2 widgets  button, field, checkbox, list row, scrollbar, titlebar
 *
 * Everything draws into a caller-owned pixel buffer (struct ui_surf),
 * so the same widget code serves a Copland surface, an MDM full-screen
 * form, or a headless unit test.
 *
 * Sizing contract (see docs/zh_CN/design/ui-guidelines.md):
 *   spacing  4 8 12 16 24 32      radius 4 / 8
 *   text     5x7 glyph, 6px advance, 8px line
 *   control  height 22, hit box >= 14
 */

#ifndef LIBUI_H
#define LIBUI_H

#include "m4sh.h"

/* ── Theme ───────────────────────────────────────────────────────── */

#define UI_THEME_LIGHT 0
#define UI_THEME_DARK  1
#define UI_THEME_HICON 2

struct ui_theme {
    uint32_t bg;          /* window / dialog body           */
    uint32_t bg_alt;      /* secondary surface (bars, dock) */
    uint32_t card;        /* raised card                    */
    uint32_t card_alt;    /* card gradient bottom           */
    uint32_t text;        /* primary text                   */
    uint32_t text_dim;    /* secondary text                 */
    uint32_t accent;      /* focus / selection              */
    uint32_t accent_dim;  /* accent border                  */
    uint32_t border;      /* hairlines                      */
    uint32_t danger;      /* error text / close dot         */
    uint32_t ok;          /* success                        */
    uint32_t warn;        /* warning                        */
    int radius;           /* small radius (4)               */
    int radius_lg;        /* large radius (8)               */
};

const struct ui_theme *ui_theme(int id);
void ui_theme_set(int id);
int  ui_theme_id(void);

/* ── Surface ─────────────────────────────────────────────────────── */

struct ui_surf {
    uint32_t *px;
    int w;
    int h;
};

/* ── L0: pixel primitives ────────────────────────────────────────── */

uint32_t ui_blend(uint32_t dst, uint32_t src, int a);
uint32_t ui_lerp(uint32_t a, uint32_t b, int f);

void ui_px(struct ui_surf *s, int x, int y, uint32_t c);
void ui_span(struct ui_surf *s, int x, int y, int w, uint32_t c, int a);
void ui_rect(struct ui_surf *s, int x, int y, int w, int h, uint32_t c);
void ui_rect_a(struct ui_surf *s, int x, int y, int w, int h,
               uint32_t c, int a);
void ui_round(struct ui_surf *s, int x, int y, int w, int h, int r,
              uint32_t c);
void ui_round_a(struct ui_surf *s, int x, int y, int w, int h, int r,
                uint32_t c, int a);
void ui_stroke_round(struct ui_surf *s, int x, int y, int w, int h, int r,
                     uint32_t c);
void ui_grad(struct ui_surf *s, int x, int y, int w, int h, int r,
             uint32_t top, uint32_t bot);

/* ── L0: text (5x7 glyphs, 6px advance) ──────────────────────────── */

void ui_char(struct ui_surf *s, int x, int y, char ch, uint32_t fg);
void ui_text(struct ui_surf *s, int x, int y, const char *str, uint32_t fg);
void ui_text_bold(struct ui_surf *s, int x, int y, const char *str,
                  uint32_t fg);
int  ui_text_w(const char *str);

/* ── L2: widgets ─────────────────────────────────────────────────── */

/* Shared interaction states.  Every widget takes one so hover, press
 * and disabled are always available -- the missing piece that made the
 * old libgui buttons feel dead. */
#define UI_NORMAL   0
#define UI_HOVER    1
#define UI_ACTIVE   2
#define UI_DISABLED 3

#define UI_CTRL_H   22   /* standard control height */
#define UI_HIT_MIN  14   /* minimum clickable box    */

struct ui_button {
    int x, y, w, h;
    const char *label;
    int state;      /* UI_* */
    int primary;    /* 1 = filled accent */
    int focus;      /* 1 = keyboard focus ring (2px accent, 2px out) */
};

void ui_button(struct ui_surf *s, const struct ui_button *b);

struct ui_field {
    int x, y, w, h;
    const char *text;
    int focused;
    int masked;     /* 1 = render '*' instead of the text */
    int caret;      /* caret column, -1 = hide */
};

/* Keyboard focus ring: 2px accent, drawn 2px outside the control box so
 * it never covers the control's own border.  Every focusable widget
 * calls this when its focus flag is set — one visual language for
 * "keyboard is here", app-wide. */
void ui_focus_ring(struct ui_surf *s, int x, int y, int w, int h, int r);

void ui_textfield(struct ui_surf *s, const struct ui_field *f);

void ui_checkbox(struct ui_surf *s, int x, int y, int checked,
                 const char *label, int state, uint32_t fg);

/* Title bar with the three macOS dots.  Painted size is 10px, the hit
 * box callers should use is UI_HIT_MIN. */
void ui_titlebar(struct ui_surf *s, int w, const char *title, int focused);

void ui_separator(struct ui_surf *s, int x, int y, int w);

void ui_list_row(struct ui_surf *s, int x, int y, int w, int h,
                 const char *left, const char *right, int state);

/* Vertical scrollbar.  total/visible/offset are in the caller's units
 * (rows or pixels).  Returns the thumb rect height for drag hit-tests
 * via *thumb_h when non-NULL. */
void ui_scrollbar(struct ui_surf *s, int x, int y, int h, int total,
                  int visible, int offset, int state, int *thumb_h);

/* Convenience: standard dialog body with a title line and a footer row
 * of up to two buttons.  Returns nothing -- callers own the action. */
void ui_card(struct ui_surf *s, int x, int y, int w, int h);

#endif /* LIBUI_H */
