/*
 * M4KK1 4P1 - libui.c
 * Description: Shared UI kit implementation (theme, primitives, widgets).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * No libc, no allocation, no globals beyond the theme selector: the
 * whole file works on a caller-owned pixel buffer.  That constraint is
 * what lets the same code run inside a Copland surface client, in MDM's
 * full-screen form, and in a host-side unit test.
 */

#include "libui.h"

#include "ui_text.h"

/* ── Theme tables ────────────────────────────────────────────────── */

static const struct ui_theme ui_themes[3] = {
    /* Light: M4KK1 Nordic/Swiss paper-slate palette with glacial cyan accent. */
    {
        0x00F5F7FAu, 0x00E9EEF5u, 0x00FFFFFFu, 0x00F1F5F9u,
        0x00141923u, 0x00526072u, 0x000EA5E9u, 0x0038BDF8u,
        0x00CBD5E1u, 0x00E05050u, 0x0014B8A6u, 0x00F59E0Bu,
        5, 9
    },
    /* Dark: deep Nordic ink slate with glacial cyan & teal highlights. */
    {
        0x00181D27u, 0x0012161Fu, 0x00222936u, 0x001B212Du,
        0x00F1F5F9u, 0x0094A3B8u, 0x0038BDF8u, 0x000284C7u,
        0x00364152u, 0x00FF6B6Bu, 0x002DD4BFu, 0x00FBBF24u,
        5, 9
    },
    /* High contrast: near-black on near-white, thick borders. */
    {
        0x00FFFFFFu, 0x00F0F0F0u, 0x00FFFFFFu, 0x00FFFFFFu,
        0x00000000u, 0x00404040u, 0x000000C0u, 0x00000080u,
        0x00000000u, 0x00C00000u, 0x00008000u, 0x00806000u,
        2, 2
    }
};

static int ui_cur_theme = UI_THEME_LIGHT;

const struct ui_theme *ui_theme(int id)
{
    if (id < 0 || id > 2)
        id = UI_THEME_LIGHT;
    return &ui_themes[id];
}

void ui_theme_set(int id)
{
    if (id < 0 || id > 2)
        id = UI_THEME_LIGHT;
    ui_cur_theme = id;
}

int ui_theme_id(void)
{
    return ui_cur_theme;
}

/* ── Colour maths ────────────────────────────────────────────────── */

uint32_t ui_blend(uint32_t dst, uint32_t src, int a)
{
    uint32_t dr, dg, db, sr, sg, sb;
    int ia;

    if (a <= 0)
        return dst;
    if (a >= 255)
        return src;
    ia = 255 - a;
    dr = (dst >> 16) & 255u;
    dg = (dst >> 8) & 255u;
    db = dst & 255u;
    sr = (src >> 16) & 255u;
    sg = (src >> 8) & 255u;
    sb = src & 255u;
    dr = (dr * (uint32_t)ia + sr * (uint32_t)a) / 255u;
    dg = (dg * (uint32_t)ia + sg * (uint32_t)a) / 255u;
    db = (db * (uint32_t)ia + sb * (uint32_t)a) / 255u;
    return (dr << 16) | (dg << 8) | db;
}

uint32_t ui_lerp(uint32_t a, uint32_t b, int f)
{
    return ui_blend(a, b, f);
}

/* ── Surface primitives ──────────────────────────────────────────── */

void ui_px(struct ui_surf *s, int x, int y, uint32_t c)
{
    if (!s || !s->px)
        return;
    if (x < 0 || y < 0 || x >= s->w || y >= s->h)
        return;
    s->px[(size_t)y * s->w + x] = c;
}

void ui_span(struct ui_surf *s, int x, int y, int w, uint32_t c, int a)
{
    int i;

    if (!s || !s->px || w <= 0)
        return;
    if (y < 0 || y >= s->h)
        return;
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (x + w > s->w)
        w = s->w - x;
    if (w <= 0)
        return;

    if (a >= 255) {
        uint32_t *p = &s->px[(size_t)y * s->w + x];
        for (i = 0; i < w; i++)
            p[i] = c;
        return;
    }
    for (i = 0; i < w; i++) {
        uint32_t *p = &s->px[(size_t)y * s->w + x + i];
        *p = ui_blend(*p, c, a);
    }
}

void ui_rect(struct ui_surf *s, int x, int y, int w, int h, uint32_t c)
{
    int row;

    for (row = 0; row < h; row++)
        ui_span(s, x, y + row, w, c, 255);
}

void ui_rect_a(struct ui_surf *s, int x, int y, int w, int h,
               uint32_t c, int a)
{
    int row;

    for (row = 0; row < h; row++)
        ui_span(s, x, y + row, w, c, a);
}

static int ui_isqrt(int v)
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

static int ui_inset(int r, int row, int h)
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
    return r - ui_isqrt(r * r - dy * dy);
}

/* Sub-pixel (4x) rounded corner inset + outer edge coverage alpha (0..255)
 * for smooth anti-aliased window & card corners without floating point. */
static int ui_inset_aa(int r, int row, int h, int *edge_a)
{
    int dy4, r4, root, ins;

    *edge_a = 0;
    if (r <= 0)
        return 0;
    if (row < r)
        dy4 = (r - row) * 4 - 2;
    else if (row >= h - r)
        dy4 = (row - (h - r) + 1) * 4 - 2;
    else
        return 0;
    if (dy4 <= 0)
        return 0;
    r4 = r * 4;
    if (dy4 >= r4)
        return r;
    root = ui_isqrt(r4 * r4 - dy4 * dy4);
    ins = (r4 - root) >> 2;
    *edge_a = ((root & 3) * 63);
    return ins;
}

void ui_round(struct ui_surf *s, int x, int y, int w, int h, int r,
              uint32_t c)
{
    ui_round_a(s, x, y, w, h, r, c, 255);
}

void ui_round_a(struct ui_surf *s, int x, int y, int w, int h, int r,
                uint32_t c, int a)
{
    int row;

    if (w <= 0 || h <= 0)
        return;
    if (r > w / 2)
        r = w / 2;
    if (r > h / 2)
        r = h / 2;
    for (row = 0; row < h; row++) {
        int ea = 0;
        int ins = ui_inset_aa(r, row, h, &ea);
        int span = w - 2 * ins;
        if (span > 0)
            ui_span(s, x + ins, y + row, span, c, a);
        if (ea > 0 && ins > 0) {
            int aa = (ea * a) / 255;
            if (aa > 0) {
                ui_span(s, x + ins - 1, y + row, 1, c, aa);
                ui_span(s, x + w - ins, y + row, 1, c, aa);
            }
        }
    }
}

void ui_stroke_round(struct ui_surf *s, int x, int y, int w, int h, int r,
                     uint32_t c)
{
    int row;

    if (w <= 0 || h <= 0)
        return;
    if (r > w / 2)
        r = w / 2;
    if (r > h / 2)
        r = h / 2;
    for (row = 0; row < h; row++) {
        int ea = 0;
        int ins = ui_inset_aa(r, row, h, &ea);
        if (row == 0 || row == h - 1) {
            ui_span(s, x + ins, y + row, w - 2 * ins, c, 255);
        } else {
            ui_span(s, x + ins, y + row, 1, c, 255);
            ui_span(s, x + w - 1 - ins, y + row, 1, c, 255);
            if (ea > 0 && ins > 0) {
                ui_span(s, x + ins - 1, y + row, 1, c, ea / 2);
                ui_span(s, x + w - ins, y + row, 1, c, ea / 2);
            }
        }
    }
}

void ui_grad(struct ui_surf *s, int x, int y, int w, int h, int r,
             uint32_t top, uint32_t bot)
{
    int row;

    if (w <= 0 || h <= 0)
        return;
    if (r > w / 2)
        r = w / 2;
    if (r > h / 2)
        r = h / 2;
    for (row = 0; row < h; row++) {
        int ins = ui_inset(r, row, h);
        uint32_t c = (h > 1) ? ui_lerp(top, bot, (row * 255) / (h - 1))
                             : top;
        ui_span(s, x + ins, y + row, w - 2 * ins, c, 255);
    }
}

/* ── Text ────────────────────────────────────────────────────────── */

void ui_char(struct ui_surf *s, int x, int y, char ch, uint32_t fg) {
	char str[2] = {ch, 0};
	musr_ui_text(s->px, s->w, s->w, s->h, x, y, str, -1, fg, 0);
}

void ui_text(struct ui_surf *s, int x, int y, const char *str, uint32_t fg) {
	musr_ui_text(s->px, s->w, s->w, s->h, x, y, str, -1, fg, 0);
}

void ui_text_bold(struct ui_surf *s, int x, int y, const char *str, uint32_t fg) {
	musr_ui_text(s->px, s->w, s->w, s->h, x, y, str, -1, fg, 1);
}

int ui_text_w(const char *str) {
	return musr_ui_measure(str);
}

/* ── Widgets ─────────────────────────────────────────────────────── */

void ui_focus_ring(struct ui_surf *s, int x, int y, int w, int h, int r)
{
    const struct ui_theme *t = ui_theme(ui_cur_theme);

    if (!s || w <= 0 || h <= 0)
        return;
    if (r < 0)
        r = 0;
    /* Two 1px strokes make the 2px ring; both sit outside the control
     * box so the widget's own border stays visible. */
    ui_stroke_round(s, x - 2, y - 2, w + 4, h + 4, r + 2, t->accent);
    ui_stroke_round(s, x - 3, y - 3, w + 6, h + 6, r + 3, t->accent);
}

void ui_button(struct ui_surf *s, const struct ui_button *b)
{
    const struct ui_theme *t = ui_theme(ui_cur_theme);
    uint32_t face, fg, edge;
    int tx, ty, tw;

    if (!b || b->w <= 0 || b->h <= 0)
        return;

    if (b->state == UI_DISABLED) {
        face = t->bg_alt;
        fg = t->text_dim;
        edge = t->border;
    } else if (b->primary) {
        face = (b->state == UI_ACTIVE) ? t->accent_dim : t->accent;
        fg = 0x00FFFFFFu;
        edge = t->accent_dim;
    } else {
        face = (b->state == UI_ACTIVE) ? t->bg_alt
             : (b->state == UI_HOVER) ? t->card : t->bg;
        fg = t->text;
        edge = t->border;
    }

    ui_round(s, b->x, b->y, b->w, b->h, t->radius, face);
    ui_stroke_round(s, b->x, b->y, b->w, b->h, t->radius, edge);

    tw = ui_text_w(b->label);
    tx = b->x + (b->w - tw) / 2;
    if (tx < b->x + 2)
        tx = b->x + 2;
    ty = b->y + (b->h - 7) / 2;
    ui_text(s, tx, ty, b->label, fg);
    if (b->focus)
        ui_focus_ring(s, b->x, b->y, b->w, b->h, t->radius);
}

void ui_textfield(struct ui_surf *s, const struct ui_field *f)
{
    const struct ui_theme *t = ui_theme(ui_cur_theme);
    if (!f || f->w <= 0 || f->h <= 0)
        return;
    uint32_t bg = f->focused ? t->card : t->bg_alt;
    ui_round(s, f->x, f->y, f->w, f->h, t->radius, bg);
    ui_stroke_round(s, f->x, f->y, f->w, f->h, t->radius,
                    f->focused ? t->accent : t->border);

    /* Keep the caret visible with the same advances as the label. */
    if (f->w > 12) {
        const char *text = f->text ? f->text : "";
        const char *first = text, *p = text;
        int room = f->w - 12, pen = 8;
        int y = f->y + (f->h - 8) / 2;
        while (*p && (!f->focused || f->caret < 0 || p-text < f->caret)) {
            uint32_t ch = musr_ui_next(&p);
            pen += musr_ui_step(f->masked ? '*' : ch, 0);
        }
        while (first < p && (pen>>4) >= room) {
            uint32_t ch = musr_ui_next(&first);
            pen -= musr_ui_step(f->masked ? '*' : ch, 0);
        }
        if (f->masked) {
            int left = 8;
            while (*first && ((left+musr_ui_step('*',0))>>4) <= room) {
                musr_ui_next(&first);
                ui_char(s, f->x + 6 + (left>>4), y, '*', t->text);
                left += musr_ui_step('*',0);
            }
        } else {
            int right = f->x + f->w - 6;
            musr_ui_label(s->px, s->w, right < s->w ? right : s->w, s->h,
                          f->x + 6, y, first, -1, t->text, 0);
        }
        if (f->focused && f->caret >= 0)
            ui_rect(s, f->x + 6 + (pen>>4), f->y + 5, 1, f->h - 10, t->accent);
        ui_focus_ring(s, f->x, f->y, f->w, f->h, t->radius);
    }
}

void ui_checkbox(struct ui_surf *s, int x, int y, int checked,
                 const char *label, int state, uint32_t fg)
{
    const struct ui_theme *t = ui_theme(ui_cur_theme);
    uint32_t edge = (state == UI_HOVER) ? t->accent_dim : t->border;

    ui_round(s, x, y, 12, 12, 3, checked ? t->accent : t->card);
    ui_stroke_round(s, x, y, 12, 12, 3, edge);
    if (checked) {
        /* Tick as two strokes; no font glyph exists for it. */
        ui_span(s, x + 3, y + 5, 2, 0x00FFFFFFu, 255);
        ui_span(s, x + 4, y + 6, 2, 0x00FFFFFFu, 255);
        ui_span(s, x + 5, y + 5, 2, 0x00FFFFFFu, 255);
        ui_span(s, x + 6, y + 4, 2, 0x00FFFFFFu, 255);
        ui_span(s, x + 7, y + 3, 2, 0x00FFFFFFu, 255);
        ui_span(s, x + 8, y + 2, 2, 0x00FFFFFFu, 255);
    }
    if (label)
        ui_text(s, x + 18, y + 3, label, fg);
}

void ui_titlebar(struct ui_surf *s, int w, const char *title, int focused)
{
    const struct ui_theme *t = ui_theme(ui_cur_theme);
    int i;
    int tx;

    ui_grad(s, 0, 0, w, 18, 0,
            focused ? t->card : t->bg_alt,
            focused ? t->card_alt : t->bg_alt);
    /* Crisp 1px top specular highlight + bottom hairline divider */
    ui_span(s, 0, 0, w, 0x00FFFFFFu, ui_cur_theme == UI_THEME_DARK ? 28 : 160);
    ui_span(s, 0, 17, w, t->border, 190);

    /* Week 2 minimal monochrome three-dot window controls (o o o, 3.jpg/4.jpg).
     * 10px painted, 14px hit (callers use ui_titlebar_hit). */
    {
        uint32_t fill = focused ? t->card : t->bg_alt;
        uint32_t rim  = focused ? t->text_dim : t->border;
        for (i = 0; i < 3; i++) {
            ui_round(s, 8 + i * 14, 4, 10, 10, 5, fill);
            ui_stroke_round(s, 8 + i * 14, 4, 10, 10, 5, rim);
        }
    }

    tx = (w - ui_text_w(title)) / 2;
    if (tx < 52)
        tx = 52;
    ui_text(s, tx, 5, title, focused ? t->text : t->text_dim);
}

void ui_separator(struct ui_surf *s, int x, int y, int w)
{
    const struct ui_theme *t = ui_theme(ui_cur_theme);

    ui_span(s, x, y, w, t->border, 255);
}

void ui_list_row(struct ui_surf *s, int x, int y, int w, int h,
                 const char *left, const char *right, int state)
{
    const struct ui_theme *t = ui_theme(ui_cur_theme);

    if (state == UI_ACTIVE) {
        ui_rect(s, x, y, w, h, t->accent);
    } else if (state == UI_HOVER) {
        ui_rect_a(s, x, y, w, h, t->accent, 40);
    }
    if (left)
        ui_text(s, x + 6, y + (h - 7) / 2, left,
                state == UI_ACTIVE ? 0x00FFFFFFu : t->text);
    if (right)
        ui_text(s, x + w - 6 - ui_text_w(right), y + (h - 7) / 2, right,
                state == UI_ACTIVE ? 0x00FFFFFFu : t->text_dim);
}

void ui_scrollbar(struct ui_surf *s, int x, int y, int h, int total,
                  int visible, int offset, int state, int *thumb_h)
{
    const struct ui_theme *t = ui_theme(ui_cur_theme);
    int th, ty;

    if (thumb_h)
        *thumb_h = 0;
    if (h <= 0 || total <= 0 || visible >= total)
        return;

    ui_round(s, x, y, 6, h, 3, t->bg_alt);

    th = (h * visible) / total;
    if (th < 12)
        th = 12;
    if (offset < 0)
        offset = 0;
    if (offset > total - visible)
        offset = total - visible;
    ty = y + ((h - th) * offset) / (total - visible);

    ui_round(s, x, ty, 6, th, 3,
             state == UI_ACTIVE ? t->accent : t->text_dim);
    if (thumb_h)
        *thumb_h = th;
}

void ui_card(struct ui_surf *s, int x, int y, int w, int h)
{
    const struct ui_theme *t = ui_theme(ui_cur_theme);

    /* Soft layered ambient drop shadow */
    ui_round_a(s, x + 1, y + 3, w, h, t->radius_lg, 0x000F172Au, 18);
    ui_round_a(s, x, y + 1, w, h, t->radius_lg, 0x000F172Au, 24);
    ui_round(s, x, y, w, h, t->radius_lg, t->card);
    ui_span(s, x + t->radius_lg, y + 1, w - 2 * t->radius_lg, 0x00FFFFFFu,
            ui_cur_theme == UI_THEME_DARK ? 26 : 190);
    ui_stroke_round(s, x, y, w, h, t->radius_lg, t->border);
}
