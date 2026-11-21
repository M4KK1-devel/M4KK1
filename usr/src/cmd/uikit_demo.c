/*
 * ==== UIKIT-DEMO — living style guide for the M4K UI Kit ====
 * M4KK1 4P1 - usr/src/cmd/uikit_demo.c
 * Description: One screen that renders every widget in libui, in every
 *              interaction state, with the current theme.  Its job is
 *              to make design regressions visible in a single
 *              screenshot and to give application authors a copy-paste
 *              reference.
 *
 * Keys: q / Esc close, t cycle theme (light -> dark -> high contrast).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "guiapp.h"
#include "../lib/libui.h"

int out_fd = 1;
char cwd[256] = "/";

/* Width must be unique among GUI apps: sprach dispatches keyboard by
 * matching the client surface width. */
#define UK_W 428
#define UK_H 320

#define UK_MB_ADDR   0x006E0000u
#define UK_MB_MAGIC  0x554B4954u   /* "UKIT" */

static uint32_t uk_buf[UK_W * UK_H];

static void uk_label(struct ui_surf *s, int x, int y, const char *t)
{
    const struct ui_theme *th = ui_theme(ui_theme_id());

    ui_text(s, x, y, t, th->text_dim);
}

static void uk_draw(struct ga_app *pApp)
{
    struct ui_surf s;
    const struct ui_theme *th = ui_theme(ui_theme_id());
    struct ui_button b;
    struct ui_field f;
    int i;

    s.px = pApp->buf;
    s.w = UK_W;
    s.h = UK_H;

    ui_rect(&s, 0, 0, UK_W, UK_H, th->bg);
    /* No ui_titlebar here: window chrome belongs to sprach (it paints
     * the frame, the traffic-light dots and the title).  An app that
     * draws its own title bar produces the double-chrome that made the
     * old FM and pref windows look like they had two headers. */
    ui_text_bold(&s, 10, 6, "M4K UI Kit", th->text);
    ui_separator(&s, 8, 18, UK_W - 16);

    /* ── buttons: all four states ── */
    uk_label(&s, 10, 32, "Buttons  (ring = keyboard focus)");
    {
        static const char *names[4] = {
            "Normal", "Hover", "Active", "Disabled"
        };
        for (i = 0; i < 4; i++) {
            b.x = 10 + i * 100;
            b.y = 44;
            b.w = 88;
            b.h = UI_CTRL_H;
            b.label = names[i];
            b.state = i;
            b.primary = 0;
            /* One button carries the keyboard-focus ring so the rule
             * stays visible in the regression screenshot. */
            b.focus = (i == 2);
            ui_button(&s, &b);
        }
    }
    /* Primary variants on a second row. */
    for (i = 0; i < 2; i++) {
        b.x = 10 + i * 100;
        b.y = 72;
        b.w = 88;
        b.h = UI_CTRL_H;
        b.label = (i == 0) ? "Primary" : "Pressed";
        b.state = (i == 0) ? UI_NORMAL : UI_ACTIVE;
        b.primary = 1;
        ui_button(&s, &b);
    }
    b.x = 210;
    b.y = 72;
    b.w = 88;
    b.h = UI_CTRL_H;
    b.label = "Disabled";
    b.state = UI_DISABLED;
    b.primary = 1;
    ui_button(&s, &b);

    /* ── text fields ── */
    uk_label(&s, 10, 102, "Text fields");
    f.x = 10;
    f.y = 114;
    f.w = 186;
    f.h = UI_CTRL_H;
    f.text = "unfocused";
    f.focused = 0;
    f.masked = 0;
    f.caret = -1;
    ui_textfield(&s, &f);

    f.x = 210;
    f.y = 114;
    f.text = "focused";
    f.focused = 1;
    f.caret = 7;
    ui_textfield(&s, &f);

    f.x = 10;
    f.y = 142;
    f.w = 386;
    f.text = "secret";
    f.focused = 0;
    f.masked = 1;
    f.caret = -1;
    ui_textfield(&s, &f);

    /* ── checkbox ── */
    uk_label(&s, 10, 172, "Checkbox");
    ui_checkbox(&s, 10, 184, 1, "Checked", UI_NORMAL, th->text);
    ui_checkbox(&s, 120, 184, 0, "Unchecked", UI_NORMAL, th->text);
    ui_checkbox(&s, 240, 184, 1, "Hover", UI_HOVER, th->text);

    /* ── list rows ── */
    uk_label(&s, 10, 204, "List rows");
    {
        static const char *rows[3] = { "normal", "hover", "selected" };
        for (i = 0; i < 3; i++)
            ui_list_row(&s, 10, 216 + i * 20, 300, 18, rows[i], "6.2 MB",
                        i == 2 ? UI_ACTIVE : (i == 1 ? UI_HOVER : UI_NORMAL));
    }

    /* ── scrollbar ── */
    {
        int th_h = 0;
        uk_label(&s, 322, 204, "Scroll");
        ui_scrollbar(&s, 328, 216, 60, 100, 30, 20, UI_NORMAL, &th_h);
        ui_scrollbar(&s, 340, 216, 60, 100, 30, 20, UI_ACTIVE, 0);
    }

    /* ── card ── */
    ui_card(&s, 10, 282, 150, 30);
    ui_text(&s, 18, 292, "ui_card()", th->text);

    ui_text(&s, 178, 292, "t: theme", th->text_dim);
    ui_text(&s, 254, 292, "q: close", th->text_dim);
    {
        static const char *tn[3] = { "light", "dark", "hicon" };
        ui_text(&s, 336, 292, tn[ui_theme_id()], th->accent);
    }

    ga_flip(pApp);
}

/* Entry point must be _start: the link script says ENTRY(_start) and
 * there is no C runtime, so a `main` would be dead code and the ELF
 * entry would fall back to whatever symbol happens to sit at the base
 * (it did: memcpy).  Booting that image executes memcpy with the
 * initial registers and jumps into nowhere. */
void _start(void)
{
    static struct ga_app app;
    int ch;

    app.w = UK_W;
    app.h = UK_H;
    app.mb_addr = UK_MB_ADDR;
    app.mb_magic = UK_MB_MAGIC;
    app.title = "UI Kit";
    app.buf = uk_buf;

    if (ga_init(&app) != 0) {
        ser_puts("[UKIT] surface claim failed\n");
        m4k_exit(1);
    }
    ser_puts("[UKIT] up\n");

    uk_draw(&app);

    for (;;) {
        while ((ch = ga_getkey(&app)) >= 0) {
            if (ch == 'q' || ch == 0x1B) {
                ser_puts("[UKIT] close\n");
                m4k_exit(0);
            }
            if (ch == 't') {
                ui_theme_set((ui_theme_id() + 1) % 3);
                ser_puts("[UKIT] theme -> ");
                print_u32((uint32_t)ui_theme_id());
                ser_puts("\n");
                uk_draw(&app);
            }
        }
        if (ga_dead(&app))
            m4k_exit(0);
        m4k_yield();
    }
}
