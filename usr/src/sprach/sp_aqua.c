/*
 * M4KK1 4P1 - usr/src/sprach/sp_aqua.c
 * Description: Cached Prism wallpaper and translucent shell materials.
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "sprach_int.h"
#include "../lib/sf_symbols.h"

#include "../lib/ui_prism.h"

#include "../../../include/m4k/pixel_span.h"

/* ── Offscreen RAM Caches (2GB–4GB RAM budget, zero per-frame stutter) ── */
static uint32_t *wp_wave_cache, *wp_other;
static int wp_wave_cache_valid = 0;

static uint32_t *lp_bg_cache;
static int lp_bg_valid = 0;
static int lp_bg_key_mode = -1;
static int lp_bg_key_theme = -1;
static uint32_t lp_bg_key_wp = 0xFFFFFFFFu;
static uint32_t lp_bg_key_tint = 0;
static int lp_bg_key_alpha = -1;
static int lp_bg_key_yoff = -1;
static int lp_bg_key_h = -1;

/** Keep full-frame caches outside the fixed-address WM image. */
int sp_aqua_alloc_cache(void) {
	wp_wave_cache = m4k_surface_pixels(SCREEN_W, SCREEN_H);
	lp_bg_cache = m4k_surface_pixels(SCREEN_W, SCREEN_H);
	return wp_wave_cache && lp_bg_cache;
}

static uint32_t mb_bg_cache[SCREEN_W * 32];
static int mb_bg_valid = 0;
static int mb_bg_key_dark = -1;
static uint32_t mb_bg_key_wp = 0xFFFFFFFFu;
static uint32_t mb_bg_key_phase = 0xFFFFFFFFu;
static int mb_bg_key_h = -1;

/* ── M4KK1 Prism wallpaper (theme 0, cached in RAM) ── */
void sp_prism_paint(uint32_t *buf, int w, int h, int y_off)
{
    int y;
    int lim_w = (w > SCREEN_W) ? SCREEN_W : w;

    int key = ua_theme_id() ? 2 : 1;
    if (wp_wave_cache_valid != key) {
        if (wp_wave_cache_valid) {
            /* Reuse both themes after the first switch. Cache allocation
             * is optional, so low-memory sessions can redraw in place. */
            uint32_t *previous = wp_wave_cache;
            if (wp_other) {
                wp_wave_cache = wp_other;
                wp_other = previous;
                wp_wave_cache_valid = key;
            } else {
                uint32_t va = m4k_surface_alloc(SCREEN_W*SCREEN_H*4);
                if (va) {
                    wp_wave_cache = (uint32_t *)(uintptr_t)va;
                    wp_other = previous;
                }
            }
        }
        if (wp_wave_cache_valid != key)
            musr_prism(wp_wave_cache, SCREEN_W, SCREEN_H, key == 2);
        wp_wave_cache_valid = key;
    }

    if (w == SCREEN_W && y_off >= 0 && y_off + h <= SCREEN_H) {
        m4k_copy_pixel_span(buf, &wp_wave_cache[y_off * SCREEN_W],
                    (size_t)w * (size_t)h);
        return;
    }
    for (y = 0; y < h; y++) {
        int sy = y + y_off;
        if (sy < 0) sy = 0;
        if (sy >= SCREEN_H) sy = SCREEN_H - 1;
        m4k_copy_pixel_span(&buf[y * w], &wp_wave_cache[sy * SCREEN_W],
                    (size_t)lim_w);
    }
}

/* Cached frosted-glass overlay backdrop: renders wallpaper + frosted wash ONCE
 * per (mode_key, theme, wallpaper, tint, alpha) so Launchpad typing, Lock clock
 * 1Hz ticks, and Bypass never recompute per-pixel blends. */
void sp_aqua_fill_frosted_overlay(uint32_t *buf, int w, int h, int y_off,
                                  int mode_key, uint32_t tint, int alpha)
{
    int dark = (int)ua_theme_id();
    uint32_t wp = shm_wallpaper_theme();
    if (w == SCREEN_W && h <= SCREEN_H &&
        lp_bg_valid &&
        lp_bg_key_mode == mode_key &&
        lp_bg_key_theme == dark &&
        lp_bg_key_wp == wp &&
        lp_bg_key_tint == tint &&
        lp_bg_key_alpha == alpha &&
        lp_bg_key_h == h && lp_bg_key_yoff == y_off) {
        m4k_copy_pixel_span(buf, lp_bg_cache, (size_t)w * (size_t)h);
        return;
    }

    sp_prism_paint(buf, w, h, y_off);
    if (alpha > 0) {
        for (int y = 0; y < h; y++) {
            int a = alpha;
            if (mode_key == 10) {
                /* Lock Stage 0: subtle top/bottom vignette */
                a = (y < 180) ? (60 - y / 4) : (y > h - 180 ? (y - (h - 180)) / 3 : 16);
                if (a < 16) a = 16;
                if (a > 110) a = 110;
            }
            ua_span(buf, w, h, 0, y, w, tint, a);
            if (mode_key == 11 && (y & 1) == 0)
                ua_span(buf, w, h, 0, y, w, 0x00DCE8F6u, 22);
        }
    }

    if (w == SCREEN_W && h <= SCREEN_H) {
        m4k_copy_pixel_span(lp_bg_cache, buf, (size_t)w * (size_t)h);
        lp_bg_valid = 1;
        lp_bg_key_mode = mode_key;
        lp_bg_key_theme = dark;
        lp_bg_key_wp = wp;
        lp_bg_key_tint = tint;
        lp_bg_key_alpha = alpha;
        lp_bg_key_yoff = y_off;
        lp_bg_key_h = h;
    }
}

/* ── HTML-Faithful Frosted-Glass Menubar Backdrop (cached in RAM) ──
 * Matches docs/zh_CN/design/m4kk1-system-demo.html:
 *   Light: rgba(251,252,255,.82) over wallpaper + bottom border rgba(15,23,42,.14)
 *   Dark : rgba(24,28,36,.82)    over wallpaper + bottom border rgba(255,255,255,.14) */
void sp_aqua_paint_menubar_bg(uint32_t *buf, int w, int h)
{
    int dark = (int)ua_theme_id();
    uint32_t wp = shm_wallpaper_theme();
    uint32_t ph = (wp >= 6) ? sp_dyn_phase : 0u;
    int y;

    if (w == SCREEN_W && h <= 32 &&
        mb_bg_valid &&
        mb_bg_key_dark == dark &&
        mb_bg_key_wp == wp &&
        mb_bg_key_phase == ph &&
        mb_bg_key_h == h) {
        m4k_copy_pixel_span(buf, mb_bg_cache, (size_t)w * (size_t)h);
        return;
    }

    for (y = 0; y < h; y++) {
        uint32_t glass = dark ? 0x00111629u : 0x00FAFCFFu;
        if (!wp && wp_wave_cache_valid == dark + 1) {
            for (int x = 0; x < w; x++) {
                uint32_t top = wp_wave_cache[y * SCREEN_W + x];
                buf[y*w+x] = ua_blend(top, glass, y == h-1 ? 115 : 182);
            }
            continue;
        }
        uint32_t base = ua_blend(sp_wall_at(y), glass, 225);
        if (y == 0)
            base = ua_blend(base, 0x00FFFFFFu, dark ? 18 : 110);
        else if (y == h - 1)
            base = ua_blend(base, dark ? 0x00FFFFFFu : 0x000F172Au, 36);
        musr_fill32(&buf[y * w], (size_t)w, base);
    }

    if (w == SCREEN_W && h <= 32) {
        m4k_copy_pixel_span(mb_bg_cache, buf, (size_t)w * (size_t)h);
        mb_bg_valid = 1;
        mb_bg_key_dark = dark;
        mb_bg_key_wp = wp;
        mb_bg_key_phase = ph;
        mb_bg_key_h = h;
    }
}

/* ── Nordic Frosted Dropdown Menu Plate & Glacial Selection Pill ── */
void sp_aqua_draw_menu_bg(uint32_t *buf, int w, int h)
{
    int dark = (int)ua_theme_id();
    ua_vgrad_rect(buf, w, h, 0, 0, w, h,
                  dark ? 0x00262E3Bu : 0x00FCFDFFu,
                  dark ? 0x001A202Bu : 0x00EEF2F8u);
    ua_span(buf, w, h, 1, 1, w - 2, 0x00FFFFFFu, dark ? 34 : 235);
    sp_frame(buf, w, h, 0, 0, w, h, dark ? 0x00414E62u : 0x00CBD5E1u);
}

void sp_aqua_draw_menu_sel(uint32_t *buf, int w, int h,
                           int x, int y, int rw, int rh)
{
    ua_fill_round_grad(buf, w, h, x, y, rw, rh, 5,
                       0x0038BDF8u, 0x000284C7u, 0x000369A1u, 108);
}

/* Helper: draw a crisp circular refresh / update arrow glyph (14x14). */
static void aq_draw_cycle_glyph(uint32_t *buf, int pw, int ph,
                                int x, int y, uint32_t col, int is_update)
{
    /* Circular arc */
    sp_rect(buf, pw, ph, x + 4, y + 2, 6, 1, col);
    sp_rect(buf, pw, ph, x + 2, y + 4, 1, 6, col);
    sp_rect(buf, pw, ph, x + 11, y + 4, 1, 6, col);
    sp_rect(buf, pw, ph, x + 4, y + 11, 6, 1, col);
    sp_rect(buf, pw, ph, x + 3, y + 3, 1, 1, col);
    sp_rect(buf, pw, ph, x + 10, y + 3, 1, 1, col);
    sp_rect(buf, pw, ph, x + 3, y + 10, 1, 1, col);
    sp_rect(buf, pw, ph, x + 10, y + 10, 1, 1, col);
    if (is_update) {
        /* Upward arrow inside circle for Update */
        sp_rect(buf, pw, ph, x + 6, y + 5, 2, 5, col);
        sp_rect(buf, pw, ph, x + 5, y + 6, 4, 1, col);
        sp_rect(buf, pw, ph, x + 6, y + 4, 2, 1, col);
    } else {
        /* Arrowhead at top-right for Reboot */
        sp_rect(buf, pw, ph, x + 9, y + 1, 3, 1, col);
        sp_rect(buf, pw, ph, x + 11, y + 2, 1, 3, col);
    }
}

/* Helper: draw tiny 42x42 Dark Side prism album art for mini Now Playing (8.jpg). */
static void aq_draw_prism_art(uint32_t *buf, int pw, int ph, int x, int y)
{
    ua_fill_round(buf, pw, ph, x, y, 42, 42, 6, 0x0014171Eu);
    ua_stroke_round(buf, pw, ph, x, y, 42, 42, 6, 0x003A404Cu);
    /* White light beam left -> prism */
    for (int i = 0; i < 16; i++)
        sp_rect(buf, pw, ph, x + 2 + i, y + 24 - i / 3, 2, 1, 0x00E8ECF4u);
    /* Rainbow dispersed beam prism -> right */
    static const uint32_t rb[5] = {
        0x00FF3B30u, 0x00FF9500u, 0x00FFCC00u, 0x0034C759u, 0x000A84FFu
    };
    for (int b = 0; b < 5; b++)
        for (int i = 0; i < 14; i++)
            sp_rect(buf, pw, ph, x + 26 + i, y + 17 + b * 2 + i / 4, 2, 2, rb[b]);
    /* Triangle prism outline */
    for (int r = 0; r < 20; r++) {
        int hw = (r * 10) / 19;
        sp_rect(buf, pw, ph, x + 21 - hw, y + 11 + r, 2, 1, 0x00F4F6FAu);
        sp_rect(buf, pw, ph, x + 20 + hw, y + 11 + r, 2, 1, 0x00F4F6FAu);
    }
    sp_rect(buf, pw, ph, x + 11, y + 30, 21, 2, 0x00F4F6FAu);
}

/* ── Week 2 Unified Top-Right Quick Control + Notification Panel (8.jpg) ──
 * Single cohesive frosted-glass column:
 *   Top    (y=0..176): Battery bar, Brightness 67%, Sound 50%,
 *                      WLAN + 3 quick action buttons, Bluetooth + DND,
 *                      User + 5 power buttons (Sleep/Lock/Update/Reboot/Power)
 *   Middle (y=184..372): Scrollable notification cards (Now Downloading: Demos,
 *                      Calendar: To commit, Autonomous: Executed, Saves: Saved in 10 min.)
 *   Bottom (y=380..462): Mini Now Playing card (On the Run - Pink Floyd) */
void sp_aqua_draw_control_center(struct sprach_ctx *ctx, uint32_t *buf,
                                 int pw, int ph)
{
    int dark = (int)ua_theme_id();
    uint32_t ip = 0, mask = 0, gw = 0;
    uint32_t net_up = musr_sc3(S_NETINFO, (uint32_t)&ip,
                               (uint32_t)&mask, (uint32_t)&gw);
    struct m4k_power_info pwr;
    struct m4k_audio_info ainfo;
    char pct[8];
    int p;
    int bat_pct = -1;

    if (m4k_power_get_info(&pwr) == 0) {
        ctx->brightness = (int)pwr.brightness_pct;
        ctx->bt_on = pwr.bt_enabled ? 1 : 0;
        if (pwr.battery_present && pwr.battery_pct <= 100)
            bat_pct = (int)pwr.battery_pct;
    }
    if (m4k_audio_get_info(&ainfo) == 0)
        ctx->vol_level = ainfo.muted ? 0 : (int)ainfo.vol_left;

    uint32_t bg_top  = dark ? 0x001C202Au : 0x00F6F8FCu;
    uint32_t bg_bot  = dark ? 0x00161922u : 0x00EDF1F7u;
    uint32_t card_bg = dark ? 0x00242936u : 0x00FFFFFFu;
    uint32_t card_bd = dark ? 0x00383F50u : 0x00CBD3DFu;
    uint32_t track   = dark ? 0x002D3342u : 0x00E4E9F2u;
    uint32_t sl_fill = dark ? 0x00464E62u : 0x00CDD6E4u;
    uint32_t ink     = dark ? 0x00F3F4F6u : 0x00111827u;
    uint32_t ink2    = dark ? 0x009CA3AFu : 0x004B5563u;
    uint32_t on_bg   = dark ? 0x00F3F4F6u : 0x00111827u;
    uint32_t on_fg   = dark ? 0x00111827u : 0x00FFFFFFu;

    /* Frosted HTML-faithful panel container */
    ua_vgrad_rect(buf, pw, ph, 0, 0, pw, ph, bg_top, bg_bot);
    sp_frame(buf, pw, ph, 0, 0, pw, ph, card_bd);

    /* 1. Battery bar (y=8..28, x=10..pw-10 — HTML-faithful monochrome glass, zero overlap) */
    {
        int bw = pw - 20;
        int fw = (bw * bat_pct) / 100;
        if (fw < 14) fw = 14;
        if (fw > bw) fw = bw;
        ua_fill_round(buf, pw, ph, 10, 8, bw, 20, 7, track);
        if (bat_pct > 0) ua_fill_round(buf, pw, ph, 10, 8, fw, 20, 7,
                      bat_pct <= 20 ? 0x00FCA5A5u : sl_fill);
        ua_stroke_round(buf, pw, ph, 10, 8, bw, 20, 7, card_bd);
        sp_draw_str_bold(buf, pw, ph, 20, 14, "Battery", ink);
        if (bat_pct < 0) {
            sp_draw_str(buf, pw, ph, pw - 92, 14, "Unavailable", ink2);
        } else {
        p = pop_dec(pct, 0, 3, (uint32_t)bat_pct);
        pct[p++] = '%'; pct[p] = '\0';
        sp_draw_str_bold(buf, pw, ph, pw - 64, 14, pct, ink);
        sf_draw(buf, pw, ph, pw - 28, 11, SF_BATTERY_100, ink);
        }
    }

    /* 2. Brightness horizontal slider (y=33..53) */
    {
        int bw = pw - 20;
        int fw = (bw * ctx->brightness) / 100;
        if (fw < 14) fw = 14;
        if (fw > bw) fw = bw;
        ua_fill_round(buf, pw, ph, 10, 33, bw, 20, 7, track);
        ua_fill_round(buf, pw, ph, 10, 33, fw, 20, 7, sl_fill);
        ua_stroke_round(buf, pw, ph, 10, 33, bw, 20, 7, card_bd);
        sp_draw_str_bold(buf, pw, ph, 20, 39, "Brightness", ink);
        p = pop_dec(pct, 0, 3, (uint32_t)ctx->brightness);
        pct[p++] = '%'; pct[p] = '\0';
        sp_draw_str_bold(buf, pw, ph, pw - 64, 39, pct, ink);
        sf_draw(buf, pw, ph, pw - 28, 36, SF_SUN, ink);
    }

    /* 3. Sound horizontal slider (y=58..78) */
    {
        int bw = pw - 20;
        int fw = (bw * ctx->vol_level) / 100;
        if (fw < 14) fw = 14;
        if (fw > bw) fw = bw;
        ua_fill_round(buf, pw, ph, 10, 58, bw, 20, 7, track);
        ua_fill_round(buf, pw, ph, 10, 58, fw, 20, 7, sl_fill);
        ua_stroke_round(buf, pw, ph, 10, 58, bw, 20, 7, card_bd);
        sp_draw_str_bold(buf, pw, ph, 20, 64, "Sound", ink);
        p = pop_dec(pct, 0, 3, (uint32_t)ctx->vol_level);
        pct[p++] = '%'; pct[p] = '\0';
        sp_draw_str_bold(buf, pw, ph, pw - 64, 64, pct, ink);
        sf_draw(buf, pw, ph, pw - 28, 61, SF_SPEAKER, ink);
    }

    /* 4. WLAN pill + 3 quick action buttons (y=84..108) */
    ua_fill_round(buf, pw, ph, 10, 84, 136, 24, 8, net_up ? on_bg : card_bg);
    ua_stroke_round(buf, pw, ph, 10, 84, 136, 24, 8, net_up ? on_bg : card_bd);
    sf_draw(buf, pw, ph, 17, 89, net_up ? SF_WIFI : SF_WIFI_SLASH,
            net_up ? on_fg : ink2);
    sp_draw_str_bold(buf, pw, ph, 36, 92, "WLAN", net_up ? on_fg : ink);
    sp_draw_str(buf, pw, ph, 82, 92, net_up ? "eth0" : "Off", net_up ? on_fg : ink2);

    /* Quick 1: Screenshot (152..180) */
    ua_fill_round(buf, pw, ph, 152, 84, 28, 24, 8, card_bg);
    ua_stroke_round(buf, pw, ph, 152, 84, 28, 24, 8, card_bd);
    sf_draw(buf, pw, ph, 159, 89, SF_CAMERA, ink);
    /* Quick 2: Bypass (185..213) */
    ua_fill_round(buf, pw, ph, 185, 84, 28, 24, 8, card_bg);
    ua_stroke_round(buf, pw, ph, 185, 84, 28, 24, 8, card_bd);
    sf_draw(buf, pw, ph, 192, 89, SF_SHARE, ink);
    /* Quick 3: Light/Dark Theme toggle (218..246) */
    ua_fill_round(buf, pw, ph, 218, 84, 28, 24, 8, dark ? on_bg : card_bg);
    ua_stroke_round(buf, pw, ph, 218, 84, 28, 24, 8, dark ? on_bg : card_bd);
    sf_draw(buf, pw, ph, 225, 89, dark ? SF_MOON : SF_SUN,
            dark ? on_fg : ink);

    /* 5. Bluetooth pill + DND pill (y=114..138) */
    ua_fill_round(buf, pw, ph, 10, 114, 168, 24, 8, ctx->bt_on ? on_bg : card_bg);
    ua_stroke_round(buf, pw, ph, 10, 114, 168, 24, 8, ctx->bt_on ? on_bg : card_bd);
    sf_draw(buf, pw, ph, 17, 119, SF_BLUETOOTH,
            ctx->bt_on ? on_fg : ink2);
    sp_draw_str_bold(buf, pw, ph, 36, 122, "Bluetooth", ctx->bt_on ? on_fg : ink);
    sp_draw_str(buf, pw, ph, 124, 122, ctx->bt_on ? "On" : "Off", ctx->bt_on ? on_fg : ink2);

    ua_fill_round(buf, pw, ph, 184, 114, 62, 24, 8,
                  ctx->dnd_on ? on_bg : card_bg);
    ua_stroke_round(buf, pw, ph, 184, 114, 62, 24, 8,
                    ctx->dnd_on ? on_bg : card_bd);
    sf_draw(buf, pw, ph, 190, 119, SF_MOON,
            ctx->dnd_on ? on_fg : ink);
    sp_draw_str(buf, pw, ph, 208, 122, "DND",
                ctx->dnd_on ? on_fg : ink);

    /* 6. User + 5 Power Icons row (y=144..170): Sleep / Lock / Update / Reboot / Power */
    ua_fill_round(buf, pw, ph, 10, 144, 80, 26, 8, card_bg);
    ua_stroke_round(buf, pw, ph, 10, 144, 80, 26, 8, card_bd);
    sf_draw(buf, pw, ph, 15, 150, SF_PERSON, ink);
    sp_draw_str_bold(buf, pw, ph, 34, 153, "User", ink);

    /* [1] Sleep (95..123) */
    ua_fill_round(buf, pw, ph, 95, 144, 28, 26, 8, card_bg);
    ua_stroke_round(buf, pw, ph, 95, 144, 28, 26, 8, card_bd);
    sf_draw(buf, pw, ph, 102, 150, SF_MOON, ink);
    /* [2] Lock (126..154) */
    ua_fill_round(buf, pw, ph, 126, 144, 28, 26, 8, card_bg);
    ua_stroke_round(buf, pw, ph, 126, 144, 28, 26, 8, card_bd);
    sf_draw(buf, pw, ph, 133, 150, SF_LOCK, ink);
    /* [3] Update (157..185) */
    ua_fill_round(buf, pw, ph, 157, 144, 28, 26, 8,
                  ctx->update_progress > 0 ? on_bg : card_bg);
    ua_stroke_round(buf, pw, ph, 157, 144, 28, 26, 8,
                    ctx->update_progress > 0 ? on_bg : card_bd);
    aq_draw_cycle_glyph(buf, pw, ph, 164, 150,
                        ink2, 1);
    /* [4] Reboot (188..216) */
    ua_fill_round(buf, pw, ph, 188, 144, 28, 26, 8, card_bg);
    ua_stroke_round(buf, pw, ph, 188, 144, 28, 26, 8, card_bd);
    aq_draw_cycle_glyph(buf, pw, ph, 195, 150, ink, 0);
    /* [5] Power / Shutdown (219..247) */
    ua_fill_round(buf, pw, ph, 219, 144, 28, 26, 8, card_bg);
    ua_stroke_round(buf, pw, ph, 219, 144, 28, 26, 8, card_bd);
    sf_draw(buf, pw, ph, 226, 150, SF_POWER, 0x00DC2626u);

    /* Divider between Quick Control and Notifications */
    ua_hline(buf, pw, ph, 10, 177, pw - 20, card_bd);

    /* 7. Scrollable Notification Cards (y=184..372, 4 visible slots) */
    {
        struct m4k_bus_notification bus_list[M4K_NOTIFY_MAX];
        int bus_n = m4k_notify_list(bus_list, M4K_NOTIFY_MAX);
        if (bus_n < 0) bus_n = 0;

        int total = bus_n;
        if (!total)
            sp_draw_str(buf, pw, ph, (pw-120)/2, 202, "No new notifications", ink2);
        if (ctx->notify_scroll < 0) ctx->notify_scroll = 0;
        if (total > 4 && ctx->notify_scroll > total - 4)
            ctx->notify_scroll = total - 4;
        if (total <= 4) ctx->notify_scroll = 0;

        for (int i = 0; i < 4; i++) {
            int cy = 184 + i * 47;
            int idx = ctx->notify_scroll + i;
            if (idx >= total || cy + 42 > ph) break;
            const char *nt = bus_list[idx].title;
            const char *nb = bus_list[idx].body;
            int sym = SF_BELL;
            int has_prog = (bus_list[idx].flags & M4K_NOTIFY_F_PROGRESS) != 0;
            uint32_t prog = bus_list[idx].progress;
            if (prog > 100) prog = 100;

            ua_fill_round(buf, pw, ph, 10, cy, pw - 20, 42, 8, card_bg);
            ua_stroke_round(buf, pw, ph, 10, cy, pw - 20, 42, 8, card_bd);
            sf_draw(buf, pw, ph, 17, cy + 13, sym, UA_BLUE);
            {
                char tclip[32], bclip[32];
                int k;
                for (k = 0; k < 30 && nt[k]; k++) tclip[k] = nt[k];
                tclip[k] = '\0';
                for (k = 0; k < 31 && nb[k]; k++) bclip[k] = nb[k];
                bclip[k] = '\0';
                sp_draw_str_bold(buf, pw, ph, 36, cy + 8, tclip, ink);
                sp_draw_str(buf, pw, ph, 36, cy + 21, bclip, ink2);
            }
            if (has_prog) {
                int pbw = pw - 56;
                int pfw = (int)((uint32_t)pbw * prog / 100u);
                ua_fill_round(buf, pw, ph, 36, cy + 33, pbw, 4, 2, track);
                if (pfw > 2)
                    ua_fill_round(buf, pw, ph, 36, cy + 33, pfw, 4, 2, UA_BLUE);
            }
        }
    }

    /* 8. Mini Now-Playing Card (y=380..462, 8.jpg: "On the Run - Pink Floyd") */
    {
        struct m4k_bus_media_state mst;
        memset(&mst, 0, sizeof(mst));
        int has_media = (m4k_media_get_state(&mst) == 0 && mst.active);
        if (!has_media || ph < 462) return;
        int is_playing = mst.playing != 0;
        const char *title = mst.title[0] ? mst.title : "Untitled";
        const char *artist = mst.artist;
        int cy = 380;

        ua_fill_round(buf, pw, ph, 10, cy, pw - 20, 82, 10, card_bg);
        ua_stroke_round(buf, pw, ph, 10, cy, pw - 20, 82, 10, card_bd);
        aq_draw_prism_art(buf, pw, ph, 18, cy + 8);

        {
            char tc[26], ac[26];
            int k;
            for (k = 0; k < 24 && title[k]; k++) tc[k] = title[k];
            tc[k] = '\0';
            for (k = 0; k < 24 && artist[k]; k++) ac[k] = artist[k];
            ac[k] = '\0';
            sp_draw_str_bold(buf, pw, ph, 68, cy + 12, tc, ink);
            sp_draw_str(buf, pw, ph, 68, cy + 26, ac, ink2);
        }
        /* Mini track progress */
        {
            int pbw = 166;
            int pfw = (has_media && mst.dur_ms > 0)
                      ? (int)((uint32_t)pbw * (mst.pos_ms / 100u) / (mst.dur_ms / 100u + 1u))
                      : 0;
            if (pfw > pbw) pfw = pbw;
            ua_fill_round(buf, pw, ph, 68, cy + 40, pbw, 3, 1, track);
            if (pfw > 2)
                ua_fill_round(buf, pw, ph, 68, cy + 40, pfw, 3, 1, UA_BLUE);
        }
        /* Transport row: [Playlist] [<<] [||/Play] [>>] [Vol] */
        sf_draw(buf, pw, ph, 26, cy + 59, SF_MUSIC, ink2);
        sf_draw(buf, pw, ph, 72, cy + 59, SF_BACKWARD, ink);
        ua_fill_round(buf, pw, ph, 114, cy + 55, 24, 22, 11, UA_BLUE);
        sf_draw(buf, pw, ph, 119, cy + 59, is_playing ? SF_PAUSE : SF_PLAY,
                0x00FFFFFFu);
        sf_draw(buf, pw, ph, 166, cy + 59, SF_FORWARD, ink);
        sf_draw(buf, pw, ph, 212, cy + 59, SF_SPEAKER, ink2);
    }
}

/* ── Mavericks Dark Linen Notification Center + Now Playing (matching p_nc.png) ── */
void sp_aqua_draw_notifications(struct sprach_ctx *ctx, uint32_t *buf,
                                int pw, int ph)
{
    struct m4k_bus_notification bus_list[M4K_NOTIFY_MAX];
    int bus_n = m4k_notify_list(bus_list, M4K_NOTIFY_MAX);
    if (bus_n < 0) bus_n = 0;
    int n = (bus_n > 0) ? bus_n : ctx->notify_n;
    if (ctx->notify_scroll < 0) ctx->notify_scroll = 0;
    if (n > NOTIFY_SHOWN && ctx->notify_scroll > n - NOTIFY_SHOWN)
        ctx->notify_scroll = n - NOTIFY_SHOWN;
    if (n <= NOTIFY_SHOWN) ctx->notify_scroll = 0;
    int shown = n - ctx->notify_scroll;
    if (shown > NOTIFY_SHOWN) shown = NOTIFY_SHOWN;

    /* OS X 10.9 Mavericks dark linen weave backdrop */
    ua_linen_fill(buf, pw, ph, 0, 0, pw, ph);
    ua_vline(buf, pw, ph, 0, 0, ph, 0x004A4E56u);
    sp_frame(buf, pw, ph, 0, 0, pw, ph, 0x00141618u);

    /* Merged Now Playing glass card (hit zone: y 6..64) */
    {
        struct m4k_bus_media_state mst;
        memset(&mst, 0, sizeof(mst));
        int has_media = (m4k_media_get_state(&mst) == 0 && mst.active);
        int is_playing = has_media ? (mst.playing != 0) : ctx->np_playing;

        ua_fill_round_grad(buf, pw, ph, 8, 6, pw - 16, 58, 7,
                           0x00464A52u, 0x002A2D32u, 0x00585D66u, 52);
        {
            static const int wave[24] = {
                4,8,14,10,18,12,20,16,8,14,22,12,
                16,20,10,14,18,8,12,16,10,6,12,6
            };
            int has_live_bands = 0;
            for (int b = 0; b < 16; b++)
                if (mst.bands[b] > 0) { has_live_bands = 1; break; }
            int phase = is_playing ? (int)((ctx->tick / 6) % 24) : 0;
            for (int w = 0; w < 24; w++) {
                int wh;
                if (has_live_bands && is_playing)
                    wh = 3 + ((int)mst.bands[(w * 16) / 24] * 18) / 100;
                else {
                    wh = wave[(w + phase) % 24];
                    if (!is_playing) wh = (wh / 3) + 2;
                }
                int wy = 21 - wh / 2;
                sp_rect(buf, pw, ph, 16 + w * 8, wy, 4, wh,
                        is_playing ? 0x0066B8F4u : 0x006A727Eu);
            }
        }
        {
            char np_line[36];
            if (has_media && mst.title[0]) {
                int k = 0;
                const char *s1 = mst.title;
                while (*s1 && k < 18) np_line[k++] = *s1++;
                if (mst.artist[0] && k < 31) {
                    np_line[k++] = ' '; np_line[k++] = '-'; np_line[k++] = ' ';
                    const char *s2 = mst.artist;
                    while (*s2 && k < 33) np_line[k++] = *s2++;
                }
                np_line[k] = '\0';
            } else {
                musr_strncpy(np_line, "Now Playing - Idle", 35);
                np_line[35] = '\0';
            }
            sf_draw(buf, pw, ph, 14, 32, SF_MUSIC, 0x008EC4F6u);
            sp_draw_str(buf, pw, ph, 32, 35, np_line, 0x00F2F4F8u);
        }
        /* Crisp SF Symbol transport controls (Prev: 10..42, Play: 42..78, Next: 78..112) */
        sf_draw(buf, pw, ph, 20, 47, SF_BACKWARD, 0x00E4E8EEu);
        sf_draw(buf, pw, ph, 53, 47, is_playing ? SF_PAUSE : SF_PLAY, 0x00FFFFFFu);
        sf_draw(buf, pw, ph, 86, 47, SF_FORWARD, 0x00E4E8EEu);
        {
            char tbuf[16];
            int p = 0;
            if (has_media && mst.dur_ms > 0) {
                uint32_t ps = mst.pos_ms / 1000u;
                uint32_t ds = mst.dur_ms / 1000u;
                tbuf[p++] = (char)('0' + (ps / 60u) % 10u);
                tbuf[p++] = ':';
                tbuf[p++] = (char)('0' + (ps % 60u) / 10u);
                tbuf[p++] = (char)('0' + (ps % 60u) % 10u);
                tbuf[p++] = '/';
                tbuf[p++] = (char)('0' + (ds / 60u) % 10u);
                tbuf[p++] = ':';
                tbuf[p++] = (char)('0' + (ds % 60u) / 10u);
                tbuf[p++] = (char)('0' + (ds % 60u) % 10u);
                tbuf[p] = '\0';
            } else {
                const char *st_s = is_playing ? "Playing" : "Paused";
                while (*st_s && p < 14) tbuf[p++] = *st_s++;
                tbuf[p] = '\0';
            }
            sp_draw_str(buf, pw, ph, 126, 51, tbuf, 0x00AEB4BEu);
        }
    }

    /* Section header */
    sp_draw_str(buf, pw, ph, 10, 73, "NOTIFICATIONS", 0x009FA4AAu);
    ua_hline(buf, pw, ph, 8, 85, pw - 16, 0x003E424Au);

    if (shown <= 0) {
        sp_draw_str(buf, pw, ph, 14, 98, "No new notifications", 0x008A909Au);
    }

    /* Mavericks glossy light notification cards on dark linen */
    for (int i = 0; i < shown; i++) {
        int y = 90 + i * NOTIFY_ROW_H;
        char body[34];
        int k;
        const char *ntitle;
        const char *nbody;
        int has_prog = 0;
        uint32_t prog = 0;

        if (bus_n > 0) {
            int idx = ctx->notify_scroll + i;
            ntitle = bus_list[idx].title;
            nbody = bus_list[idx].body;
            if (bus_list[idx].flags & M4K_NOTIFY_F_PROGRESS) {
                has_prog = 1;
                prog = bus_list[idx].progress;
            }
        } else {
            int idx = n - 1 - (ctx->notify_scroll + i);
            ntitle = ctx->notify_title[idx];
            nbody = ctx->notify_body[idx];
        }

        /* Subtle drop shadow + glossy light card (#fafafa -> #eaeaea) */
        ua_fill_round_a(buf, pw, ph, 9, y + 2, pw - 16, 26, 5, 0x00000000u, 110);
        ua_fill_round_grad(buf, pw, ph, 8, y, pw - 16, 26, 5,
                           0x00FAFAFCu, 0x00EAECEFu, 0x00383C42u, 220);
        sf_draw(buf, pw, ph, 12, y + 6, SF_BELL, 0x002F76CFu);
        sp_draw_str_bold(buf, pw, ph, 29, y + 3, ntitle, 0x001E2024u);
        for (k = 0; k < 31 && nbody[k]; k++)
            body[k] = nbody[k];
        body[k] = '\0';
        sp_draw_str(buf, pw, ph, 29, y + 14, body, 0x005A5E66u);
        if (has_prog) {
            int bw_max = pw - 42;
            int fw = (int)((uint32_t)bw_max * prog / 100u);
            sp_rect(buf, pw, ph, 29, y + 22, bw_max, 2, 0x00CFD2D8u);
            if (fw > 0)
                sp_rect(buf, pw, ph, 29, y + 22, fw, 2,
                        prog >= 100u ? 0x0028B446u : 0x003A7FD4u);
        }
    }

    /* Footer with Mavericks glossy Aqua Clear button (hit zone: pw-50..pw-8, ph-18..ph-4) */
    ua_hline(buf, pw, ph, 8, ph - 22, pw - 16, 0x003C4048u);
    sp_draw_str(buf, pw, ph, 10, ph - 15, "Wheel scroll  |  Esc", 0x008C929Cu);
    ua_fill_round_grad(buf, pw, ph, pw - 50, ph - 18, 42, 14, 4,
                       0x0052565Eu, 0x0034383Eu, 0x00666B74u, 60);
    sp_draw_str(buf, pw, ph, pw - 44, ph - 14, "Clear", 0x00F0F2F6u);
}

#include "../lib/ui_clock.h"

/** Render 40 px antialiased numerals without scaling the body font. */
static void aq_draw_big_clock(uint32_t *buf, int w, int h, int x, int y,
                              const char *s, uint32_t color) {
	for (; *s; s++) {
		int digit = *s == ':' ? 10 : *s-'0';
		if (digit < 0 || digit > 10) continue;
		int left = digit == 10 ? x-5 : x;
		for (int row = 0; row < 40; row++) {
			if ((unsigned)(y+row) >= (unsigned)h) continue;
			for (int j = 0; j < 24; j++) {
				if ((unsigned)(left+j) >= (unsigned)w) continue;
				int b = ui_digits[digit][row*12+j/2];
				int a = (j & 1 ? b & 15 : b >> 4) * 17;
				uint32_t *p = buf+(y+row)*w+left+j;
				if (a) *p = ua_blend(*p, color, a);
			}
		}
		x += digit == 10 ? 14 : 24;
	}
}

void sp_aqua_draw_lockscreen(struct sprach_ctx *ctx, uint32_t *buf, int w, int h)
{
    static const char *const mon_names[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    int epoch = musr_sc_time();
    if (epoch < 0) epoch = 0;
    int total_sec = epoch % 86400;
    char ds[11];
    clock_fmt_date(epoch, ds);
    int mon = (ds[5] - '0') * 10 + (ds[6] - '0');
    if (mon < 1 || mon > 12) mon = 7;
    char short_date[12];
    {
        const char *mn = mon_names[mon - 1];
        int k = 0;
        while (*mn && k < 3) short_date[k++] = *mn++;
        short_date[k++] = ' ';
        if (ds[8] != '0')
            short_date[k++] = ds[8];
        short_date[k++] = ds[9];
        short_date[k] = '\0';
    }
    char hm[6];
    hm[0] = '0' + (char)((total_sec / 3600) / 10);
    hm[1] = '0' + (char)((total_sec / 3600) % 10);
    hm[2] = ':';
    hm[3] = '0' + (char)(((total_sec % 3600) / 60) / 10);
    hm[4] = '0' + (char)(((total_sec % 3600) / 60) % 10);
    hm[5] = '\0';

    if (ctx->lock_stage == 0) {
        /* Stage 0: Clean Week 2 Lock Screen (5.jpg top, cached backdrop) */
        sp_aqua_fill_frosted_overlay(buf, w, h, MENUBAR_H, 10, 0x00081018u, 60);

        /* Top-center short date + huge HH:MM clock */
        {
            int sdl = 0;
            while (short_date[sdl]) sdl++;
            sp_draw_str_bold(buf, w, h, (w - sdl * 6) / 2, 62,
                             short_date, UA_LABEL);
        }
        aq_draw_big_clock(buf, w, h, (w - 110) / 2, 82, hm, UA_LABEL);

        /* Bottom-center User avatar square + active real account name */
        {
            int ax = (w - 42) / 2, ay = h - TASKBAR_H - 134;
            int u = (ctx->lock_user >= 0 && ctx->lock_user < ctx->lock_user_count)
                        ? ctx->lock_user : 0;
            const char *uname = (ctx->lock_user_count > 0 && ctx->lock_usernames[u][0])
                                    ? ctx->lock_usernames[u] : "User";
            int unl = 0;
            while (uname[unl]) unl++;
            ua_fill_round_a(buf, w, h, ax + 1, ay + 2, 42, 42, 10, 0x00000000u, 80);
            ua_fill_round_grad(buf, w, h, ax, ay, 42, 42, 10,
                               0x00EEF4FAu, 0x00CBD6E2u, 0x00FFFFFFu, 70);
            sf_draw(buf, w, h, ax + 15, ay + 15, SF_PERSON, 0x0024303Eu);
            sp_draw_str_bold(buf, w, h, (w - unl * 6) / 2, ay + 48,
                             uname, 0x00FFFFFFu);
        }

        /* Stacked rounded notification pill (5.jpg: Stack: Now Downloading - Demos) */
        {
            int pw = 280, ph = 30;
            int px = (w - pw) / 2, py = h - TASKBAR_H - 62;
            struct m4k_bus_notification recent[2];
            int count = m4k_notify_list(recent, 2);
            const char *stack_txt = count > 0 ? "Notifications available" : "No new notifications";
            if (count > 1)
            /* Peeking 2nd stacked card underneath */
            ua_fill_round_a(buf, w, h, px + 10, py + 6, pw - 20, ph - 2, 10,
                            0x00DCE4EEu, 115);
            ua_fill_round_a(buf, w, h, px + 1, py + 2, pw, ph, 11,
                            0x00000000u, 70);
            ua_fill_round_grad(buf, w, h, px, py, pw, ph, 11,
                               0x00F4F8FCu, 0x00DEE6F0u, 0x00FFFFFFu, 80);
            sf_draw(buf, w, h, px + 12, py + 9, SF_STACK, 0x0024303Eu);
            {
                char sbuf[40];
                int k = 0;
                while (stack_txt[k] && k < 38) { sbuf[k] = stack_txt[k]; k++; }
                sbuf[k] = '\0';
                sp_draw_str(buf, w, h, px + 30, py + 11, sbuf, 0x001E2630u);
            }
        }
    } else {
        /* Stage 1: Frosted-Glass Backdrop + 3D Card-Flip Login (5.jpg bottom, cached) */
        sp_aqua_fill_frosted_overlay(buf, w, h, MENUBAR_H, 11, 0x00121C28u, 152);

        /* Subtle 1:1.25:1 |V| brand emblem at top */
        sp_draw_brand_logo(buf, w, h, w / 2, 34, 20, 0x00E4EEF8u, 0x00E4EEF8u);
        sp_draw_str(buf, w, h, (w - 5 * 6) / 2, 60, hm, 0x00B8C8D8u);

        /* 3D Card-Flip User Switcher (real accounts from /etc/passwd.db) */
        {
            int cy = 148;
            int bx = w / 2 - 112, by = cy + 12, bw = 88, bh = 88;
            int rx = w / 2 + 24;
            int fx = (w - 116) / 2, fy = cy, fw = 116, fh = 112;
            int n = ctx->lock_user_count;
            int u = (ctx->lock_user >= 0 && ctx->lock_user < n) ? ctx->lock_user : 0;
            const char *front_name = (n > 0 && ctx->lock_usernames[u][0])
                                         ? ctx->lock_usernames[u] : "Session";
            const char *prev_name = (n >= 2) ? ctx->lock_usernames[(u + n - 1) % n] : 0;
            const char *next_name = (n >= 3) ? ctx->lock_usernames[(u + 1) % n] : 0;

            /* Peeking behind-left card (previous real account) */
            if (prev_name) {
                int pl = 0;
                while (prev_name[pl] && pl < 12) pl++;
                ua_fill_round_a(buf, w, h, bx + 2, by + 3, bw, bh, 14, 0x00000000u, 85);
                ua_fill_round_grad(buf, w, h, bx, by, bw, bh, 14,
                                   0x004A5A6Eu, 0x002C3848u, 0x007C90A6u, 55);
                sp_disc(buf, w, h, bx + bw / 2, by + 34, 16, 0x00344456u, 0x007E92A8u);
                sf_draw(buf, w, h, bx + bw / 2 - 6, by + 28, SF_PERSON, 0x00C0D0E0u);
                sp_draw_str(buf, w, h, bx + (bw - pl * 6) / 2, by + 64,
                            prev_name, 0x00B8C6D6u);
            }

            /* Peeking behind-right card (next real account when 3+ users exist) */
            if (next_name) {
                int nl = 0;
                while (next_name[nl] && nl < 12) nl++;
                ua_fill_round_a(buf, w, h, rx + 2, by + 3, bw, bh, 14, 0x00000000u, 85);
                ua_fill_round_grad(buf, w, h, rx, by, bw, bh, 14,
                                   0x004A5A6Eu, 0x002C3848u, 0x007C90A6u, 55);
                sp_disc(buf, w, h, rx + bw / 2, by + 34, 16, 0x00344456u, 0x007E92A8u);
                sf_draw(buf, w, h, rx + bw / 2 - 6, by + 28, SF_PERSON, 0x00C0D0E0u);
                sp_draw_str(buf, w, h, rx + (bw - nl * 6) / 2, by + 64,
                            next_name, 0x00B8C6D6u);
            }

            /* Active front frosted card */
            {
                int fl = 0;
                while (front_name[fl] && fl < 16) fl++;
                ua_fill_round_a(buf, w, h, fx + 3, fy + 5, fw, fh, 16, 0x00000000u, 110);
                ua_fill_round_grad(buf, w, h, fx, fy, fw, fh, 16,
                                   0x00F6FAFEu, 0x00DCE6F0u, 0x00FFFFFFu, 90);
                sp_disc(buf, w, h, fx + fw / 2, fy + 44, 22, 0x00E4ECF4u, 0x0096A8BCu);
                sf_draw(buf, w, h, fx + fw / 2 - 6, fy + 38, SF_PERSON, 0x0024303Eu);
                sp_draw_str_bold(buf, w, h, fx + (fw - fl * 6) / 2, fy + 82,
                                 front_name, 0x001A222Cu);
            }
        }

        /* Slim frosted password pill input + salted SHA-256 feedback */
        {
            int pw = 196, ph = 26;
            int px = (w - pw) / 2, py = 278;
            uint32_t pill_rim = ctx->lock_err_msg[0] ? 0x00DC2626u : 0x0094A4B8u;
            ua_fill_round_a(buf, w, h, px + 1, py + 2, pw, ph, 13, 0x00000000u, 75);
            ua_fill_round_grad(buf, w, h, px, py, pw, ph, 13,
                               0x00F6FAFEu, 0x00E2E8F0u, pill_rim, 70);
            if (ctx->lock_pw_len > 0) {
                int dots = ctx->lock_pw_len > 18 ? 18 : ctx->lock_pw_len;
                for (int d = 0; d < dots; d++)
                    sp_disc(buf, w, h, px + 14 + d * 8, py + 13, 2,
                            0x00202834u, 0x00202834u);
            } else {
                sp_draw_str(buf, w, h, px + 14, py + 9, "Password", 0x007C8896u);
            }
            sp_disc(buf, w, h, px + pw - 14, py + 13, 9, 0x00D2DCE8u, 0x008C9CB0u);
            sf_draw(buf, w, h, px + pw - 20, py + 7, SF_CHEVRON_RIGHT, 0x00202834u);
            if (ctx->lock_err_msg[0]) {
                int el = 0;
                while (ctx->lock_err_msg[el]) el++;
                sp_draw_str_bold(buf, w, h, (w - el * 6) / 2, py + 36,
                                 ctx->lock_err_msg, 0x00F87171u);
            } else {
                sp_draw_str(buf, w, h, (w - 30 * 6) / 2, py + 36,
                            "Enter to unlock  |  Esc back", 0x00B4C2D2u);
            }
        }
    }

    /* Bottom-right clean circular Power button (5.jpg) */
    {
        int pcx = w - 34, pcy = h - TASKBAR_H - 34;
        sp_disc(buf, w, h, pcx, pcy, 14, 0x001C2634u, 0x00C8D4E2u);
        sf_draw(buf, w, h, pcx - 6, pcy - 6, SF_POWER, 0x00FFFFFFu);
    }
}
