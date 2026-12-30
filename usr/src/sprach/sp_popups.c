/*
 * M4KK1 4P1 - usr/src/sprach/sp_popups.c
 * Description: Sprach window manager module (sp_popups.c).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "sprach_int.h"
#include <m4k_version.h>

/* ── Clock / Control Center / Notification popup surface ── */

#define CLOCK_POP_H     64
uint32_t *clock_popup_buf;

/* Epoch → YYYY-MM-DD (proleptic Gregorian, good to 9999). */
void clock_fmt_date(int epoch, char out[11])
{
    int days = epoch / 86400;
    int year = 1970, month = 1;
    static const int dim[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    for (;;) {
        int leap = (year % 4 == 0 && year % 100 != 0)
                   || year % 400 == 0;
        int ylen = leap ? 366 : 365;
        if (days >= ylen) {
            days -= ylen;
            year++;
            continue;
        }
        int md = dim[month - 1];
        if (month == 2 && leap)
            md = 29;
        if (days >= md) {
            days -= md;
            month++;
            continue;
        }
        break;
    }
    int day = days + 1;
    out[0] = '0' + (year / 1000) % 10;
    out[1] = '0' + (year / 100) % 10;
    out[2] = '0' + (year / 10) % 10;
    out[3] = '0' + year % 10;
    out[4] = '-';
    out[5] = '0' + month / 10;
    out[6] = '0' + month % 10;
    out[7] = '-';
    out[8] = '0' + day / 10;
    out[9] = '0' + day % 10;
    out[10] = '\0';
}

/* Create the popup surface hidden; shown on clock-area click. */
int sprach_create_clock_popup(struct sprach_ctx *ctx)
{
    if (ctx->clock_slot >= 0)
        return 0;
    int before = 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
        if (ctx->shm->surfaces[i].in_use)
            before++;
    /* Create hidden (no COPLAND_SURF_VISIBLE) */
    if (copland_cmd_push(ctx->shm, COPLAND_CMD_CREATE_SURFACE,
                         SCREEN_W - CLOCK_POP_W - 8, MENUBAR_H,
                         CLOCK_POP_W, CLOCK_POP_H,
                         (int32_t)0x00E8E8E8,
                         COPLAND_SURF_CHROME) != 0)
        return -1;
    if (sprach_wait_slot(ctx, before) != 0)
        return -1;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (ctx->shm->surfaces[i].in_use &&
            !ctx->shm->surfaces[i].buffer_ptr) {
            ctx->clock_slot = i;
            ctx->shm->surfaces[i].buffer_ptr =
                (uint32_t)(uintptr_t)clock_popup_buf;
            ctx->shm->surfaces[i].radius = UA_R_POPUP;
            ctx->shm->surfaces[i].opacity = UA_OP_POPUP;
            ctx->shm->surfaces[i].blur = UA_BLUR_POPUP;
            ctx->shm->surfaces[i].shadow = 8;
            return 0;
        }
    }
    return -1;
}

/* ── Notification centre ──
 *
 * A desktop that can only fail silently is worse than one that is slow:
 * an app that refuses to launch, or a client that dies mid-edit, used to
 * leave the screen exactly as it was.  This is the channel for that —
 * a toast in the top-right corner for four seconds, plus a short
 * history reachable by clicking it, so a notice glimpsed out of the
 * corner of the eye can still be read.
 *
 * Deliberately NOT a general "anything happened" log: window opens,
 * workspace switches and focus changes are already visible on screen,
 * and toasting them would make the corner the loudest thing on the
 * desktop.  Three sources qualify: the system finishing boot, a spawn
 * failure, and a client that vanished without being closed. */
#define TOAST_MS     4000
#define TOAST_BODY_CH 41          /* (TOAST_W - 14) / 6 */

uint32_t *toast_buf;

int sprach_create_toast(struct sprach_ctx *ctx)
{
    int before = 0;

    if (ctx->toast_slot >= 0)
        return 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
        if (ctx->shm->surfaces[i].in_use)
            before++;
    if (copland_cmd_push(ctx->shm, COPLAND_CMD_CREATE_SURFACE,
                         SCREEN_W - TOAST_W - 12,
                         WORK_AREA_Y + WORK_AREA_H - TOAST_H - 10,
                         TOAST_W, TOAST_H, (int32_t)0x00F4F4F6,
                         COPLAND_SURF_CHROME) != 0)
        return -1;
    if (sprach_wait_slot(ctx, before) != 0)
        return -1;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (ctx->shm->surfaces[i].in_use &&
            !ctx->shm->surfaces[i].buffer_ptr) {
            ctx->toast_slot = i;
            ctx->shm->surfaces[i].buffer_ptr =
                (uint32_t)(uintptr_t)toast_buf;
            ctx->shm->surfaces[i].radius = UA_R_POPUP;
            ctx->shm->surfaces[i].opacity = UA_OP_POPUP;
            ctx->shm->surfaces[i].blur = UA_BLUR_POPUP;
            ctx->shm->surfaces[i].shadow = 6;
            return 0;
        }
    }
    return -1;
}

void sprach_toast_hide(struct sprach_ctx *ctx)
{
    if (!ctx->toast_open || ctx->toast_slot < 0)
        return;
    ctx->toast_open = 0;
    ctx->shm->surfaces[ctx->toast_slot].flags &= ~COPLAND_SURF_VISIBLE;
    ctx->shm->dirty = 1;
}

static void sprach_draw_toast(struct sprach_ctx *ctx, int idx)
{
    uint32_t *b = toast_buf;
    char body[TOAST_BODY_CH + 1];
    int i;

    /* Mavericks frosted dark HUD toast with SF bell icon */
    ua_vgrad_rect(b, TOAST_W, TOAST_H, 0, 0, TOAST_W, TOAST_H,
                  0x0046494Eu, 0x0024262Au);
    ua_span(b, TOAST_W, TOAST_H, 1, 1, TOAST_W - 2, 0x00FFFFFFu, 64);
    sp_frame(b, TOAST_W, TOAST_H, 0, 0, TOAST_W, TOAST_H, 0x00666A74u);
    ua_fill_round_grad(b, TOAST_W, TOAST_H, 8, 12, 24, 24, 12,
                       0x007CB2EAu, 0x002F74C8u, 0x0080B8F0u, 90);
    sf_draw(b, TOAST_W, TOAST_H, 13, 17, SF_BELL, 0x00FFFFFFu);
    sp_draw_str_bold(b, TOAST_W, TOAST_H, 40, 10, ctx->notify_title[idx],
                     0x00F4F6FAu);
    for (i = 0; i < TOAST_BODY_CH - 6 && ctx->notify_body[idx][i]; i++)
        body[i] = ctx->notify_body[idx][i];
    body[i] = '\0';
    sp_draw_str(b, TOAST_W, TOAST_H, 40, 26, body, 0x00C4C8D0u);
    sp_draw_str(b, TOAST_W, TOAST_H, 40, 40, "Click for notifications",
                0x008A909Cu);
}

void sprach_notify(struct sprach_ctx *ctx, const char *title, const char *body)
{
    int n = ctx->notify_n;
    int i = 0, k;

    /* Ring buffer with shift: depth 8, so the copy is trivial and the
     * popup can draw the list in chronological order without wrapping. */
    if (n < SPRACH_NOTIFY_MAX) {
        i = n;                 /* append at the tail, NOT index 0 */
        ctx->notify_n = n + 1;
    } else {
        for (i = 1; i < SPRACH_NOTIFY_MAX; i++) {
            for (k = 0; k < 24; k++)
                ctx->notify_title[i - 1][k] = ctx->notify_title[i][k];
            for (k = 0; k < 44; k++)
                ctx->notify_body[i - 1][k] = ctx->notify_body[i][k];
        }
        i = SPRACH_NOTIFY_MAX - 1;
    }
    for (k = 0; k < 23 && title[k]; k++)
        ctx->notify_title[i][k] = title[k];
    ctx->notify_title[i][k] = '\0';
    for (k = 0; k < 43 && body[k]; k++)
        ctx->notify_body[i][k] = body[k];
    ctx->notify_body[i][k] = '\0';

    /* Mirror into kernel sysbus notification store (#3) */
    {
        struct m4k_bus_notification bn;
        memset(&bn, 0, sizeof(bn));
        musr_strncpy(bn.app, "Sprach", sizeof(bn.app) - 1);
        musr_strncpy(bn.title, title, sizeof(bn.title) - 1);
        musr_strncpy(bn.body, body, sizeof(bn.body) - 1);
        (void)m4k_notify_post(&bn);
    }

    if (ctx->toast_slot < 0)
        sprach_create_toast(ctx);
    if (ctx->toast_slot < 0)
        return;                    /* no slot: history still recorded */
    sprach_draw_toast(ctx, i);
    ctx->shm->surfaces[ctx->toast_slot].x = SCREEN_W - TOAST_W - 12;
    ctx->shm->surfaces[ctx->toast_slot].y = WORK_AREA_Y + WORK_AREA_H - TOAST_H - 10;
    ctx->shm->surfaces[ctx->toast_slot].w = TOAST_W;
    ctx->shm->surfaces[ctx->toast_slot].h = TOAST_H;
    ctx->shm->surfaces[ctx->toast_slot].flags |= COPLAND_SURF_VISIBLE;
    sprach_raise_surface(ctx, ctx->toast_slot);
    sprach_draw_toast(ctx, i);     /* raise migrates: repaint at the new slot */
    ctx->toast_open = 1;
    ctx->toast_until_ms = musr_sc_uptime() + TOAST_MS;
    ctx->shm->dirty = 1;

    ser_puts("[SPRACH] notify: ");
    ser_puts(title);
    ser_puts("\n");
}

/* Called from the WM loop: a toast that never goes away is a bug, and
 * one that only goes away on the next input event is worse (it would
 * sit on top of the window the user just opened). */
void sprach_toast_poll(struct sprach_ctx *ctx)
{
    if (ctx->toast_open && musr_sc_uptime() >= ctx->toast_until_ms)
        sprach_toast_hide(ctx);
}

/* ── Desktop settings persistence (/etc/desktop.cfg) ──
 *
 * Plain-text key=value store, one line each:
 *   theme=N vol=N bt=N
 * Read once at boot; rewritten on every change (small file, VFS
 * truncates on O_TRUNC reopen).  Missing file = defaults.
 */
#define SPRACH_CFG_PATH "/etc/desktop.cfg"

void sprach_cfg_save(struct sprach_ctx *ctx)
{
    char b[48];
    int k = 0;
    const char *s;

    s = "theme="; while (*s) b[k++] = *s++;
    {
        int wpt = gui_wallpaper_get_theme();
        if (wpt < 0 || wpt > 9) wpt = 0;
        b[k++] = (char)('0' + wpt);
    }
    b[k++] = '\n';
    s = "vol=";   while (*s) b[k++] = *s++;
    b[k++] = (char)('0' + ctx->vol_level / 100);
    b[k++] = (char)('0' + (ctx->vol_level / 10) % 10);
    b[k++] = (char)('0' + ctx->vol_level % 10);
    b[k++] = '\n';
    s = "bt=";    while (*s) b[k++] = *s++;
    b[k++] = ctx->bt_on ? '1' : '0';
    b[k++] = '\n';

    int fd = musr_sc_open(SPRACH_CFG_PATH, O_CREAT | O_WRONLY | O_TRUNC);
    if (fd < 0) {
        ser_puts("[SPRACH] cfg save: open failed\n");
        return;
    }
    musr_sc_write(fd, b, k);
    musr_sc_close(fd);
}

/* ── Wallpaper theme persistence (/etc/wallpaper) ──
 *
 * Single-digit theme id (0..5), one line.  Written on every theme
 * change (rmenu submenu, settings swatches); read at boot AFTER the
 * legacy desktop.cfg / pref wallpaper.conf so it wins. */
#define SPRACH_WP_PATH "/etc/wallpaper"

void sprach_wallpaper_save(void)
{
    char b[2];
    int t = gui_wallpaper_get_theme();
    if (t < 0 || t > 9) t = 0;
    b[0] = (char)('0' + t);
    b[1] = '\n';
    int fd = musr_sc_open(SPRACH_WP_PATH, O_CREAT | O_WRONLY | O_TRUNC);
    if (fd < 0) {
        ser_puts("[SPRACH] wallpaper save: open failed\n");
        return;
    }
    musr_sc_write(fd, b, 2);
    musr_sc_close(fd);
    ser_puts("[SPRACH] wallpaper saved: theme ");
    print_u32((uint32_t)(b[0] - '0'));
    ser_puts("\n");
}

static void sprach_wallpaper_load(void)
{
    char b[4];
    int fd = musr_sc_open(SPRACH_WP_PATH, O_RDONLY);
    if (fd < 0)
        return;
    int n = musr_sc_read(fd, b, sizeof(b));
    musr_sc_close(fd);
    if (n <= 0)
        return;
    int t = b[0] - '0';
    if (t >= 0 && t < 6) {
        gui_wallpaper_set_theme(t);
    } else if (t >= 6 && t <= 9) {
        struct copland_shm *s = copland_shm_get();
        if (s && s->magic == COPLAND_SHM_MAGIC)
            s->wallpaper_theme = (uint32_t)t;
    }
}

void sprach_pref_wallpaper_read(void)
{
    char v[96];
    int fd2 = musr_sc_open("/export/cfg/pref/wallpaper.conf", O_RDONLY);
    if (fd2 < 0)
        return;
    int m = musr_sc_read(fd2, v, (int)sizeof(v) - 1);
    musr_sc_close(fd2);
    if (m <= 0)
        return;
    v[m] = '\0';
    int t = v[0] - '0';
    if (t >= 0 && t < 6) {
        gui_wallpaper_set_theme(t);
    } else if (t >= 6 && t <= 9) {
        struct copland_shm *s = copland_shm_get();
        if (s && s->magic == COPLAND_SHM_MAGIC)
            s->wallpaper_theme = (uint32_t)t;
    }
    /* Optional line 2: dyn:aurora / dyn:wave / dyn:solar / dyn:/export/wallpapers/*.m4v */
    for (int i = 0; i + 4 < m; i++) {
        if (v[i] == 'd' && v[i+1] == 'y' && v[i+2] == 'n' && v[i+3] == ':') {
            const char *arg = &v[i + 4];
            int k = 0;
            if (arg[0] == '/') {
                while (arg[k] && arg[k] != '\n' && arg[k] != '\r' &&
                       k < (int)sizeof(sp_dyn_m4v_path) - 1) {
                    sp_dyn_m4v_path[k] = arg[k];
                    k++;
                }
                sp_dyn_m4v_path[k] = '\0';
                sp_m4v_load(sp_dyn_m4v_path);
            }
            break;
        }
    }
    if (t >= 9 && !sp_m4v_loaded)
        sp_m4v_load(sp_dyn_m4v_path);
}

void sprach_cfg_load(struct sprach_ctx *ctx)
{
    char b[64];
    int fd = musr_sc_open(SPRACH_CFG_PATH, O_RDONLY);
    if (fd < 0)
        goto pref;
    int n = musr_sc_read(fd, b, sizeof(b) - 1);
    musr_sc_close(fd);
    if (n <= 0)
        goto pref;
    b[n] = '\0';

    /* Minimal key=value scan (no sscanf in this environment). */
    for (int i = 0; i + 6 < n; i++) {
        if (b[i] == 't' && b[i+1] == 'h' && b[i+2] == 'e' &&
            b[i+3] == 'm' && b[i+4] == 'e' && b[i+5] == '=') {
            int v = b[i+6] - '0';
            if (v >= 0 && v < 6)
                gui_wallpaper_set_theme(v);
        } else if (b[i] == 'v' && b[i+1] == 'o' && b[i+2] == 'l' &&
                   b[i+3] == '=') {
            int v = 0;
            int j = i + 4;
            while (j < n && b[j] >= '0' && b[j] <= '9' && v < 1000)
                v = v * 10 + (b[j++] - '0');
            if (v > 100) v = 100;
            ctx->vol_level = v;
        } else if (b[i] == 'b' && b[i+1] == 't' && b[i+2] == '=') {
            ctx->bt_on = (b[i+3] == '1');
        }
    }

pref:
    /* pref app persistence: reads /export/cfg/pref/wallpaper.conf
     * (static 0..5 or dynamic 6..9 + optional dyn:<path>.m4v line). */
    sprach_pref_wallpaper_read();

    /* /etc/wallpaper (rmenu theme submenu) overrides only if present. */
    sprach_wallpaper_load();
}

/* ── Appearance Hot-Link (/etc/m4kk1.conf, 15.jpg) ──
 * Polled at 1 Hz from sprach.c; uses a fast FNV-1a hash so unchanged
 * files cost zero repaints and preserve 60+ FPS. */
static int ap_parse_int(const char *s, int def_val)
{
    int sign = 1, v = 0, any = 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { sign = -1; s++; }
    while (*s >= '0' && *s <= '9') {
        v = v * 10 + (*s - '0');
        s++;
        any = 1;
    }
    return any ? (sign * v) : def_val;
}

static uint32_t ap_parse_color(const char *s, uint32_t def_val)
{
    while (*s == ' ' || *s == '\t') s++;
    if (s[0] == '#')
        s++;
    else if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        s += 2;
    else
        return (uint32_t)ap_parse_int(s, (int)def_val);

    uint32_t v = 0;
    int any = 0;
    while (*s) {
        uint32_t d;
        if (*s >= '0' && *s <= '9') d = (uint32_t)(*s - '0');
        else if (*s >= 'a' && *s <= 'f') d = (uint32_t)(*s - 'a' + 10);
        else if (*s >= 'A' && *s <= 'F') d = (uint32_t)(*s - 'A' + 10);
        else break;
        v = (v << 4) | d;
        any = 1;
        s++;
    }
    return any ? (v & 0x00FFFFFFu) : def_val;
}

static int ap_key_eq(const char *line, const char *key, const char **val_out)
{
    while (*key) {
        if (*line != *key)
            return 0;
        line++;
        key++;
    }
    if (*line != '=')
        return 0;
    *val_out = line + 1;
    return 1;
}

void sprach_appearance_sync(struct sprach_ctx *ctx)
{
    char buf[1024];
    /* Polled every 5 s (or on theme change) from sprach.c; single-path lookup
     * avoids double YAFS btree misses when /etc/m4kk1.conf is absent. */
    static int ap_tried_legacy = 0;
    int fd = musr_sc_open("/etc/m4kk1.conf", O_RDONLY);
    if (fd < 0 && !ctx->ap_conf_loaded && !ap_tried_legacy) {
        ap_tried_legacy = 1;
        fd = musr_sc_open("/export/cfg/m4kk1.conf", O_RDONLY);
    }
    if (fd < 0)
        return;
    int n = musr_sc_read(fd, buf, (int)sizeof(buf) - 1);
    musr_sc_close(fd);
    if (n <= 0)
        return;
    buf[n] = '\0';

    /* FNV-1a change check so steady-state 5 s polls do zero repaints */
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) {
        h ^= (uint8_t)buf[i];
        h *= 16777619u;
    }
    if (ctx->ap_conf_loaded && h == ctx->ap_conf_hash)
        return;

    int rad = ctx->ap_radius;
    int gin = ctx->ap_gaps_in;
    int gout = ctx->ap_gaps_out;
    int dyn_op = ctx->ap_dyn_opacity;
    int bpass = ctx->ap_blur_passes;
    int bsize = ctx->ap_blur_size;
    uint32_t act_b = ctx->ap_active_border;
    uint32_t inact_b = ctx->ap_inactive_border;
    int has_theme = 0;
    int theme_val = 0;
    int has_form_factor = 0;
    int want_mobile = ctx->mobile_mode;

    int pos = 0;
    while (pos < n) {
        int start = pos;
        while (pos < n && buf[pos] != '\n' && buf[pos] != '\r')
            pos++;
        char saved = buf[pos];
        buf[pos] = '\0';
        const char *line = &buf[start];
        while (*line == ' ' || *line == '\t') line++;
        const char *val = 0;
        if (*line && *line != '#') {
            if (ap_key_eq(line, "round_radius", &val)) {
                rad = ap_parse_int(val, rad);
                if (rad < 0) rad = 0;
                if (rad > 16) rad = 16;
            } else if (ap_key_eq(line, "gaps_in", &val)) {
                gin = ap_parse_int(val, gin);
                if (gin < 0) gin = 0;
                if (gin > 16) gin = 16;
            } else if (ap_key_eq(line, "gaps_out", &val)) {
                gout = ap_parse_int(val, gout);
                if (gout < 0) gout = 0;
                if (gout > 24) gout = 24;
            } else if (ap_key_eq(line, "dynamic_opacity", &val)) {
                dyn_op = ap_parse_int(val, dyn_op) ? 1 : 0;
            } else if (ap_key_eq(line, "blur_passes", &val)) {
                bpass = ap_parse_int(val, bpass);
                if (bpass < 0) bpass = 0;
                if (bpass > 4) bpass = 4;
            } else if (ap_key_eq(line, "blur_size", &val)) {
                bsize = ap_parse_int(val, bsize);
                if (bsize < 0) bsize = 0;
                if (bsize > 16) bsize = 16;
            } else if (ap_key_eq(line, "active_border", &val)) {
                act_b = ap_parse_color(val, act_b);
            } else if (ap_key_eq(line, "inactive_border", &val)) {
                inact_b = ap_parse_color(val, inact_b);
            } else if (ap_key_eq(line, "theme", &val)) {
                has_theme = 1;
                theme_val = ap_parse_int(val, 0) ? 1 : 0;
            } else if (ap_key_eq(line, "form_factor", &val)) {
                while (*val == ' ' || *val == '\t') val++;
                if (val[0] == 'm' && val[1] == 'o' && val[2] == 'b' &&
                    val[3] == 'i' && val[4] == 'l' && val[5] == 'e') {
                    has_form_factor = 1;
                    want_mobile = 1;
                } else if (val[0] == 'd' && val[1] == 'e' && val[2] == 's' &&
                           val[3] == 'k') {
                    has_form_factor = 1;
                    want_mobile = 0;
                }
            }
        }
        buf[pos] = saved;
        while (pos < n && (buf[pos] == '\n' || buf[pos] == '\r'))
            pos++;
    }

    int changed = !ctx->ap_conf_loaded ||
                  rad != ctx->ap_radius ||
                  gin != ctx->ap_gaps_in ||
                  gout != ctx->ap_gaps_out ||
                  dyn_op != ctx->ap_dyn_opacity ||
                  bpass != ctx->ap_blur_passes ||
                  bsize != ctx->ap_blur_size ||
                  act_b != ctx->ap_active_border ||
                  inact_b != ctx->ap_inactive_border;

    ctx->ap_radius = rad;
    ctx->ap_gaps_in = gin;
    ctx->ap_gaps_out = gout;
    ctx->ap_dyn_opacity = dyn_op;
    ctx->ap_blur_passes = bpass;
    ctx->ap_blur_size = bsize;
    ctx->ap_active_border = act_b;
    ctx->ap_inactive_border = inact_b;
    ctx->ap_conf_hash = h;
    ctx->ap_conf_loaded = 1;

    if (has_theme) {
        uint32_t want = theme_val ? COPLAND_THEME_DARK : COPLAND_THEME_LIGHT;
        if (shm_ui_theme() != want) {
            shm_set_ui_theme(want);
            changed = 1;
        }
    }

    /* Apply live corner radius, blur, and translucency to active surfaces */
    {
        uint32_t surf_rad = (uint32_t)rad;
        uint32_t surf_blur = (uint32_t)(bpass * 2 + (bsize > 8 ? 2 : 0));
        uint32_t pop_op = dyn_op ? (uint32_t)UA_OP_POPUP : 255u;
        int pops[6];
        pops[0] = ctx->clock_slot;
        pops[1] = ctx->menu_slot;
        pops[2] = ctx->mbmenu_slot;
        pops[3] = ctx->panel_slot;
        pops[4] = ctx->wmenu_slot;
        pops[5] = ctx->toast_slot;
        for (int i = 0; i < 6; i++) {
            int sidx = pops[i];
            if (sidx >= 0 && sidx < COPLAND_MAX_SURFACES &&
                ctx->shm->surfaces[sidx].in_use) {
                ctx->shm->surfaces[sidx].radius = surf_rad;
                ctx->shm->surfaces[sidx].blur = surf_blur;
                ctx->shm->surfaces[sidx].opacity = pop_op;
            }
        }
        if (ctx->lp_slot >= 0 && ctx->lp_slot < COPLAND_MAX_SURFACES &&
            ctx->shm->surfaces[ctx->lp_slot].in_use) {
            ctx->shm->surfaces[ctx->lp_slot].radius = surf_rad;
            ctx->shm->surfaces[ctx->lp_slot].blur = surf_blur;
            ctx->shm->surfaces[ctx->lp_slot].opacity = dyn_op ? 246u : 255u;
        }
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
            struct copland_surface *sf = &ctx->shm->surfaces[i];
            if (!sf->in_use || (sf->flags & COPLAND_SURF_CHROME))
                continue;
            sf->radius = surf_rad;
        }
    }

    if (changed) {
        for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
            if (ctx->wins[i].slot >= 0 && !ctx->wins[i].hidden)
                sprach_paint_window(ctx, &ctx->wins[i]);
        }
        if (ctx->menubar_slot >= 0 || ctx->menubar_slot == -2)
            sprach_draw_menubar(ctx);
        if (ctx->taskbar_slot >= 0 || ctx->taskbar_slot == -2)
            sprach_draw_taskbar(ctx);
        if (ctx->clock_open)
            sprach_draw_clock_popup(ctx);
        if (ctx->lp_open)
            sprach_draw_launchpad(ctx);
        ctx->shm->dirty = 1;
        ser_puts("[SPRACH] appearance hot-sync: radius=");
        print_u32((uint32_t)rad);
        ser_puts(" gaps=");
        print_u32((uint32_t)gin);
        ser_puts("/");
        print_u32((uint32_t)gout);
        ser_puts(" blur=");
        print_u32((uint32_t)bpass);
        ser_puts(" dyn_op=");
        print_u32((uint32_t)dyn_op);
        ser_puts("\n");
    }

    if (has_form_factor && want_mobile != ctx->mobile_mode)
        sprach_set_mobile_mode(ctx, want_mobile);
}

/* Switch live between Desktop Shell (0) and Mobile Shell (1).
 * Invoked by form_factor=mobile in /etc/m4kk1.conf or Sys+M hotkey. */
void sprach_set_mobile_mode(struct sprach_ctx *ctx, int enabled)
{
    int target = enabled ? 1 : 0;
    if (ctx->lp_open && ctx->overlay_mode == OVERLAY_LOCK)
        return;
    if (!target && !sp_sl_external() && m4k_display_route(M4K_DISPLAY_QUERY, 0) > 0) {
        sp_sl_dock(ctx);
        return;
    }
    if (ctx->mobile_mode == target)
        return;
    ctx->mobile_mode = target;
    ctx->lp_page = 0;
    ctx->mb_hover_zone = -1;
    sprach_dismiss_popups(ctx, POP_KEEP_NONE);

	if (ctx->lp_open)
		sprach_overlay_close(ctx);
	sprach_alt_close(ctx);
	sp_sl_mode(ctx, target);

    if (ctx->menubar_slot >= 0 || ctx->menubar_slot == -2)
        sprach_draw_menubar(ctx);
    if (ctx->taskbar_slot >= 0 || ctx->taskbar_slot == -2)
        sprach_draw_taskbar(ctx);
    sprach_desktop_paint(ctx);
    if (ctx->lp_open)
        sprach_draw_launchpad(ctx);
    ctx->shm->dirty = 1;

    ser_puts(target ? "[SPRACH] form_factor: mobile (390x548 shell)\n"
                    : "[SPRACH] form_factor: desktop\n");
    sprach_notify(ctx, sp_sl_external() ? "Senseless" : "M4KK1",
                  target ? "Phone (Sys+M desktop)" :
                  sp_sl_external() ? "Desktop on external display" : "Desktop (Sys+M phone)");
}

/* ── Popup geometry ────────────────────────────────────────────────
 *
 * One surface serves five views: the clock face, the volume / network /
 * bluetooth tray panels and "About This PC".  Each view has its own
 * height and the surface is resized to it on every open.
 *
 * Drawing has to follow that rule strictly.  The old painter fell
 * through from the About block into the tray block and finally always
 * painted the clock face at the bottom, so opening a tray panel put
 * three strings on top of each other ("About This PC" over
 * "Bluetooth") and the rows below the first 64 kept whatever the
 * previous view had left there.
 */
#define POP_VIEW_CLOCK   0
#define POP_VIEW_VOLUME  2
#define POP_VIEW_NETWORK 3
#define POP_VIEW_BT      4
#define POP_VIEW_NOTIFY  5

static int popup_view(const struct sprach_ctx *ctx)
{
    if (ctx->tray_mode == 1)
        return POP_VIEW_VOLUME;
    if (ctx->tray_mode == 2)
        return POP_VIEW_NETWORK;
    if (ctx->tray_mode == 3)
        return POP_VIEW_BT;
    if (ctx->tray_mode == 4)
        return POP_VIEW_NOTIFY;
    return POP_VIEW_CLOCK;
}

/* Notifications shown at once: four entries, newest first.  The popup
 * is a glance, not a log viewer — anything older is still in the ring
 * until it is pushed out. */
/* NOTIFY_ROW_H is defined in sprach_int.h. */

static int popup_height(const struct sprach_ctx *ctx, int view)
{
    (void)ctx;
    switch (view) {
    case POP_VIEW_NETWORK: return 76;
    case POP_VIEW_BT:      return 74;
    case POP_VIEW_VOLUME:
    case POP_VIEW_NOTIFY: {
        struct m4k_bus_media_state media;
        if (!m4k_media_get_state(&media) && media.active)
            return ABOUT_POP_H;
        struct m4k_bus_notification list[4];
        int n = m4k_notify_list(list, 4);
        if (n < 1) n = 1;
        if (n > 4) n = 4;
        return 190 + n * 47;
    }
    default:               return CLOCK_POP_H;
    }
}

/* Small decimal writer (PCC has no sprintf in this build). */
int pop_dec(char *out, int pos, int max, uint32_t v)
{
    char dg[12];
    int n = 0;
    do {
        dg[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v && n < 11);
    while (n && pos < max)
        out[pos++] = dg[--n];
    return pos;
}

/* Filled disc with a 1 px rim.  The shared icon painters only know
 * rectangles (sp_icon_clock draws a square, which is fine for the 32 px
 * dock tile but reads as a dark box in a 216x64 panel). */
void sp_disc(uint32_t *buf, int bw, int bh, int cx, int cy, int r,
                    uint32_t fill, uint32_t rim)
{
    ua_disc(buf, bw, bh, cx, cy, r, fill, rim);
}

void sprach_draw_clock_popup(struct sprach_ctx *ctx)
{
    if (ctx->clock_slot < 0 || !ctx->clock_open)
        return;

    int view = popup_view(ctx);
    int pw = CLOCK_POP_W;
    int ph = popup_height(ctx, view);

    /* Geometry is owned here (single source of truth): callers set
     * clock_x / clock_y plus the view, then ask for a repaint. */
    if (ctx->clock_x + pw > SCREEN_W)
        ctx->clock_x = SCREEN_W - pw;
    if (ctx->clock_x < 0)
        ctx->clock_x = 0;
    if (ctx->clock_y < MENUBAR_H)
        ctx->clock_y = MENUBAR_H;
    if (ctx->clock_y + ph > SCREEN_H - TASKBAR_H)
        ctx->clock_y = SCREEN_H - TASKBAR_H - ph;

    sp_fill(clock_popup_buf, pw * ph, 0x00E8E8E8);
    sp_frame(clock_popup_buf, pw, ph, 0, 0, pw, ph, SPRACH_COL_BORDER);

    if (view == POP_VIEW_CLOCK) {
        /* Round face, minute hand up, hour hand right. */
        sp_disc(clock_popup_buf, pw, ph, 28, 32, 11,
                0x00FFFFFF, 0x00505070);
        sp_rect(clock_popup_buf, pw, ph, 27, 24, 2, 8, 0x00303060);
        sp_rect(clock_popup_buf, pw, ph, 28, 31, 7, 2, 0x00303060);
        sp_rect(clock_popup_buf, pw, ph, 26, 30, 4, 4, 0x00303060);

        int epoch = musr_sc_time();
        if (epoch < 0)
            epoch = 0;
        int total_sec = epoch % 86400;

        char ds[11];
        clock_fmt_date(epoch, ds);
        sp_draw_str(clock_popup_buf, pw, ph, 48, 10, ds,
                    SPRACH_COL_MENUBAR_FG);

        char ts[9];
        ts[0] = '0' + (char)((total_sec / 3600) / 10);
        ts[1] = '0' + (char)((total_sec / 3600) % 10);
        ts[2] = ':';
        ts[3] = '0' + (char)(((total_sec % 3600) / 60) / 10);
        ts[4] = '0' + (char)(((total_sec % 3600) / 60) % 10);
        ts[5] = ':';
        ts[6] = '0' + (char)((total_sec % 60) / 10);
        ts[7] = '0' + (char)((total_sec % 60) % 10);
        ts[8] = '\0';
        sp_draw_str_bold(clock_popup_buf, pw, ph, 48, 26, ts,
                         SPRACH_COL_MENUBAR_FG);

        sp_draw_str(clock_popup_buf, pw, ph, 48, 44, "M4KK1 4P1",
                    SPRACH_COL_MENUBAR_DIM);
    } else if (view == POP_VIEW_VOLUME) {
        sp_aqua_draw_control_center(ctx, clock_popup_buf, pw, ph);
    } else if (view == POP_VIEW_NETWORK) {
        uint32_t ip = 0, mask = 0, gw = 0;
        uint32_t up = musr_sc3(S_NETINFO, (uint32_t)&ip,
                               (uint32_t)&mask, (uint32_t)&gw);
        sp_draw_str(clock_popup_buf, pw, ph, 10, 8, "Network",
                    SPRACH_COL_MENUBAR_FG);
        sp_rect(clock_popup_buf, pw, ph, 8, 20, pw - 16, 1,
                SPRACH_COL_BORDER);
        sp_draw_str(clock_popup_buf, pw, ph, 10, 28,
                    up ? "eth0: connected" : "eth0: disconnected",
                    up ? 0x00107010 : SPRACH_COL_MENUBAR_DIM);
        if (up) {
            char b[24];
            int k = 0;
            b[k++] = 'I'; b[k++] = 'P'; b[k++] = ':'; b[k++] = ' ';
            for (int i = 0; i < 4; i++) {
                uint8_t o = (uint8_t)(ip >> (24 - 8 * i));
                k = pop_dec(b, k, 18, o);
                if (i < 3)
                    b[k++] = '.';
            }
            b[k] = '\0';
            sp_draw_str(clock_popup_buf, pw, ph, 10, 44, b,
                        SPRACH_COL_MENUBAR_FG);

            k = 0;
            b[k++] = 'G'; b[k++] = 'W'; b[k++] = ':'; b[k++] = ' ';
            for (int i = 0; i < 4; i++) {
                uint8_t o = (uint8_t)(gw >> (24 - 8 * i));
                k = pop_dec(b, k, 18, o);
                if (i < 3)
                    b[k++] = '.';
            }
            b[k] = '\0';
            sp_draw_str(clock_popup_buf, pw, ph, 10, 58, b,
                        SPRACH_COL_MENUBAR_DIM);
        }
    } else if (view == POP_VIEW_BT) {
        sp_draw_str(clock_popup_buf, pw, ph, 10, 8, "Bluetooth",
                    SPRACH_COL_MENUBAR_FG);
        sp_rect(clock_popup_buf, pw, ph, 8, 20, pw - 16, 1,
                SPRACH_COL_BORDER);
        sp_draw_str(clock_popup_buf, pw, ph, 10, 28,
                    ctx->bt_on ? "Radio: ON" : "Radio: OFF",
                    ctx->bt_on ? 0x00107010 : SPRACH_COL_MENUBAR_DIM);
        sp_draw_str(clock_popup_buf, pw, ph, 10, 44,
                    "Adapter: none detected",
                    SPRACH_COL_MENUBAR_DIM);
        sp_draw_str(clock_popup_buf, pw, ph, 10, 58,
                    "click the radio line to toggle",
                    SPRACH_COL_MENUBAR_DIM);
    } else if (view == POP_VIEW_NOTIFY) {
        sp_aqua_draw_control_center(ctx, clock_popup_buf, pw, ph);
    }

    {
        struct copland_surface *sf = &ctx->shm->surfaces[ctx->clock_slot];
        sf->x = ctx->clock_x;
        sf->y = ctx->clock_y;
        sf->w = pw;
        sf->h = ph;
        sf->dmg_x = sf->x;
        sf->dmg_y = sf->y;
        sf->dmg_w = pw;
        sf->dmg_h = ph;
        sf->flags |= COPLAND_SURF_VISIBLE;
    }
    ctx->shm->dirty = 1;
}

/* Show / hide.  Every open path goes through sprach_clock_popup_open():
 * it sets the view, parks the surface under the menubar and paints it,
 * so no caller has to remember the geometry rules. */
void sprach_clock_popup_close(struct sprach_ctx *ctx)
{
    if (ctx->clock_slot >= 0)
        ctx->shm->surfaces[ctx->clock_slot].flags &=
            ~COPLAND_SURF_VISIBLE;
    ctx->clock_open = 0;
    ctx->tray_mode = 0;
    ctx->clock_about = 0;
    sprach_draw_menubar(ctx);
    ctx->shm->dirty = 1;
}

void sprach_clock_popup_open(struct sprach_ctx *ctx, int tray_mode,
                             int anchor_x)
{
    sprach_dismiss_popups(ctx, POP_KEEP_CLOCK);
    ctx->clock_open = 1;
    ctx->tray_mode = tray_mode;
    ctx->clock_about = 0;      /* the app menu owns "About This PC" */
    ctx->clock_x = anchor_x;
    ctx->clock_y = MENUBAR_H + 4;
    ctx->clock_last_sec = -1;
    if (ctx->clock_slot >= 0) {
        /* Publish the new dimensions before raising a reused surface. */
        sprach_draw_clock_popup(ctx);
        sprach_raise_surface(ctx, ctx->clock_slot);
    }
    sprach_draw_menubar(ctx);
}

/* ==== APP MENU (brand dropdown) =======================================
 * Clicking the bold "M4KK1" brand in the menubar opens a dropdown with
 * four entries.  It is drawn on its own surface below the brand. */

uint32_t *app_menu_buf;

static const char *app_menu_items[APP_MENU_ITEMS] = {
    "About This PC",
    "Shortcuts",
    "Preferences",
    "Sessions...",
    "Force Quit",
    "Lock Screen",
    "Shut Down",
    "Restart",
    "Headless Term",
};

/* App-menu popup panel (About / Preferences / Sessions): app-menu-owned
 * replacement for the old clock-popup reuse.  Own buffer + own open state;
 * one panel at a time, APP_PANEL_MODE decides the content. */
#define APP_PANEL_SHORTCUTS 2
uint32_t *app_panel_buf;

int sprach_create_app_menu(struct sprach_ctx *ctx)
{
    if (ctx->menu_slot >= 0)
        return 0;
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (!ctx->shm->surfaces[i].in_use) {
            struct copland_surface *s =
                &ctx->shm->surfaces[i];
            s->x = 6;
            s->y = MENUBAR_H;
            s->w = APP_MENU_W;
            s->h = APP_MENU_H;
            s->color = 0x00E8E8E8;
            s->flags = COPLAND_SURF_CHROME /* hidden at first */;
            s->dmg_w = 0;
            s->buffer_ptr =
                (uint32_t)(uintptr_t)app_menu_buf;
            /* Apple menu material: 10-px radius, 95 % opacity,
             * a short shadow so the panel floats over the window. */
            s->radius = UA_R_MENU;
            s->opacity = UA_OP_MENU;
            s->blur = UA_BLUR_MENU;
            s->shadow = 4;
            s->in_use = 1;      /* publish LAST: the compositor
                                 * must never see in_use=1 with
                                 * half-filled geometry */
            ctx->menu_slot = i;
            break;
        }
    }
    /* About/Preferences panel surface: also menu-owned, hidden. */
    if (ctx->panel_slot < 0) {
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
            if (!ctx->shm->surfaces[i].in_use) {
                struct copland_surface *s =
                    &ctx->shm->surfaces[i];
                s->x = (SCREEN_W - APP_PANEL_W) / 2;
                s->y = 180;
                s->w = APP_PANEL_W;
                s->h = APP_PANEL_H;
                s->color = 0x00E8E8E8;
                s->flags = COPLAND_SURF_CHROME /* hidden at first */;
                s->dmg_w = 0;
                s->buffer_ptr =
                    (uint32_t)(uintptr_t)app_panel_buf;
                s->radius = UA_R_POPUP;
                s->opacity = UA_OP_POPUP;
                s->blur = UA_BLUR_POPUP;
                s->shadow = 8;
                s->in_use = 1;
                ctx->panel_slot = i;
                break;
            }
        }
    }
    /* Menubar dropdown surface: hidden until a menu opens. */
    if (ctx->mbmenu_slot < 0) {
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
            if (!ctx->shm->surfaces[i].in_use) {
                struct copland_surface *s =
                    &ctx->shm->surfaces[i];
                s->x = 0;
                s->y = MENUBAR_H;
                s->w = MBMENU_W;
                s->h = MBMENU_PAD * 2 + MBMENU_ITEM_H * MBMENU_MAX_ITEMS;
                s->color = 0x00F4F4F4;
                s->flags = COPLAND_SURF_CHROME /* hidden until opened */;
                s->dmg_w = 0;
                s->buffer_ptr =
                    (uint32_t)(uintptr_t)mbmenu_buf;
                s->radius = UA_R_MENU;
                s->opacity = UA_OP_MENU;
            s->blur = UA_BLUR_MENU;
                s->shadow = 4;
                s->in_use = 1;
                ctx->mbmenu_slot = i;
                break;
            }
        }
    }
    if (ctx->menu_slot < 0 || ctx->panel_slot < 0 ||
        ctx->mbmenu_slot < 0)
        return -1;
    return 0;
}

/* Draw the About / Preferences panel (content by ctx->panel_mode). */
void sprach_draw_app_panel(struct sprach_ctx *ctx)
{
    if (ctx->panel_slot < 0 || !ctx->panel_open)
        return;

    sp_fill(app_panel_buf, APP_PANEL_W * APP_PANEL_H, UA_MAT_POPUP);
    sp_frame(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 0, 0,
             APP_PANEL_W, APP_PANEL_H, UA_SEP_STRONG);

    if (ctx->panel_mode == APP_PANEL_ABOUT) {
        /* Week 2 About M4KK1 vertical card (8.jpg / HTML demo):
         * centered |V| (1:1.25:1) logo, M4KK1, 1.1.2 build 2017,
         * 3 stacked pill buttons (Copy version / Update / More info),
         * footer (c)2027 ... Terms. */
        int dark = (int)ua_theme_id();
        uint32_t ink = dark ? 0x00F3F4F6u : 0x00111827u;
        uint32_t inv = dark ? 0x00111827u : 0x00FFFFFFu;
        sp_draw_brand_logo(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                           APP_PANEL_W / 2, 14, 42, ink, ink);
        sp_draw_str_bold(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                         (APP_PANEL_W - 5 * 7) / 2, 64, "M4KK1", ink);
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                    (APP_PANEL_W - 14 * 6) / 2, 78, M4K_VERSION_LABEL,
                    UA_LABEL2);

        /* Button 1: Copy version (y=98..118) */
        ua_fill_round(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                      52, 98, 136, 20, 9, UA_FILL3);
        ua_stroke_round(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                        52, 98, 136, 20, 9, UA_SEP_STRONG);
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                    (APP_PANEL_W - 12 * 6) / 2, 104, "Copy version", ink);

        /* Button 2: Update (y=124..144) */
        ua_fill_round(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                      52, 124, 136, 20, 9, ink);
        sp_draw_str_bold(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                         (APP_PANEL_W - 6 * 7) / 2, 130, "Update", inv);

        /* Button 3: More info (y=150..170) */
        ua_fill_round(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                      52, 150, 136, 20, 9, UA_FILL3);
        ua_stroke_round(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                        52, 150, 136, 20, 9, UA_SEP_STRONG);
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                    (APP_PANEL_W - 9 * 6) / 2, 156, "More info", ink);

        /* Footer: (c)2027 left, Terms right (y=192) */
        ua_hline(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 16, 184,
                 APP_PANEL_W - 32, UA_SEP);
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 18, 194,
                    "(c)2027", UA_LABEL3);
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                    APP_PANEL_W - 48, 194, "Terms", UA_LABEL3);
    } else if (ctx->panel_mode == APP_PANEL_SHORTCUTS) {
        /* Full 2026-12 Manuscript Sys-key shortcut table */
        static const char *sc_keys[8] = {
            "Sys+D / Sh+D", "Sys+Tab", "Alt+Tab", "Sys+Space",
            "Sys+L", "Sys+N", "Sys+R", "Sys+Z / C+Whl"
        };
        static const char *sc_desc[8] = {
            "desktop / peek", "Coverflow", "bottom switcher",
            "overview / vdesks", "lock screen", "notifications",
            "launchpad 7x4", "Bypass / vdesk"
        };
        int r;

        sp_draw_str_bold(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 8,
                         "Sys Shortcuts (4P1)", UA_LABEL);
        sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 8, 22,
                APP_PANEL_W - 16, 1, UA_SEP);
        for (r = 0; r < 8; r++) {
            sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10,
                        28 + r * 16, sc_keys[r], UA_LABEL);
            sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 112,
                        28 + r * 16, sc_desc[r], UA_LABEL2);
        }
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 164,
                    "click outside to close", UA_LABEL3);
    } else if (ctx->panel_mode == APP_PANEL_PREFS) {
        /* Preferences: real actionable rows.  Row 0 theme picker
         * (6 swatches), row 1 volume +/-, row 2 bluetooth toggle. */
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 8,
                    "Preferences", SPRACH_COL_MENUBAR_FG);
        sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 8, 24,
                APP_PANEL_W - 16, 1, SPRACH_COL_BORDER);

        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 34,
                    "Theme:", SPRACH_COL_MENUBAR_FG);
        static const uint32_t pref_swatches[6] = {
            0x00306090u, 0x00308040u, 0x00804030u,
            0x00505070u, 0x00705850u, 0x00405060u,
        };
        int cur = gui_wallpaper_get_theme();
        for (int t = 0; t < 6; t++) {
            int sx = 70 + t * 26;
            /* Selected swatch: a 2 px ring, not a filled plate behind
             * it.  The plate was painted first, so the swatch covered
             * its middle and only a fat border showed through, which
             * read as "this swatch is turquoise". */
            if (t == cur)
                sp_frame(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                         sx - 3, 29, 24, 20, SPRACH_COL_ACCENT);
            sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, sx, 32,
                    18, 14, pref_swatches[t]);
            sp_frame(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                     sx, 32, 18, 14, 0x00808088);
        }

        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 64,
                    "Volume:", SPRACH_COL_MENUBAR_FG);
        /* Buttons are light chips with a dark glyph.  Drawn as solid
         * SPRACH_COL_BORDER slabs the "-" and "+" used the same colour
         * as the fill and vanished. */
        sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 70, 62, 18, 14,
                0x00F0F0F0);
        sp_frame(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 70, 62, 18, 14,
                 0x00808088);
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 75, 66, "-",
                    0x00202020);
        sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 92, 62, 18, 14,
                0x00F0F0F0);
        sp_frame(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 92, 62, 18, 14,
                 0x00808088);
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 97, 66, "+",
                    0x00202020);
        {
            char vb[5];

            /* No leading zero: the old formatter always printed three
             * digits, so 70 % showed as "070%". */
            if (ctx->vol_level >= 100) {
                vb[0] = '1';
                vb[1] = '0';
                vb[2] = '0';
                vb[3] = '%';
                vb[4] = '\0';
            } else if (ctx->vol_level >= 10) {
                vb[0] = (char)('0' + ctx->vol_level / 10);
                vb[1] = (char)('0' + ctx->vol_level % 10);
                vb[2] = '%';
                vb[3] = '\0';
            } else {
                vb[0] = (char)('0' + ctx->vol_level);
                vb[1] = '%';
                vb[2] = '\0';
            }
            sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 120, 66,
                        vb, SPRACH_COL_MENUBAR_FG);
        }

        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 96,
                    "Bluetooth:", UA_LABEL);
        sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 78, 94, 30, 14,
                ctx->bt_on ? SPRACH_COL_ACCENT : UA_FILL2);
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 84, 98,
                    ctx->bt_on ? "ON" : "OFF",
                    ctx->bt_on ? 0x00101010 : UA_LABEL);

        /* M2: Light / Dark appearance toggle */
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 126,
                    "Appearance:", UA_LABEL);
        {
            int dark = (int)shm_ui_theme();
            sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 84, 123, 52, 16,
                    !dark ? UA_BLUE : UA_FILL3);
            sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 94, 127,
                        "Light", !dark ? UA_LABEL_ON_BLUE : UA_LABEL);
            sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 142, 123, 52, 16,
                    dark ? UA_BLUE : UA_FILL3);
            sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 155, 127,
                        "Dark", dark ? UA_LABEL_ON_BLUE : UA_LABEL);
        }

        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 164,
                    "click outside to close", UA_LABEL3);
    } else if (ctx->panel_mode == APP_PANEL_SESSIONS) {
        /* M2: Live Multi-User Session Switcher UI */
        struct m4k_session_info sess[8];
        int n = m4k_get_session_list(sess, 8);
        if (n < 0) n = 0;

        sp_fill(app_panel_buf, APP_PANEL_W * APP_PANEL_H, UA_MAT_POPUP);
        sp_frame(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 0, 0,
                 APP_PANEL_W, APP_PANEL_H, UA_SEP_STRONG);
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 8,
                    "Sessions", UA_LABEL);
        sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 8, 24,
                APP_PANEL_W - 16, 1, UA_SEP);

        if (n == 0) {
            sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 12, 34,
                        "No active sessions", UA_LABEL2);
        } else {
            int max_rows = n > 5 ? 5 : n;
            for (int i = 0; i < max_rows; i++) {
                int ry = 30 + i * 20;
                int sel = (i == ctx->active_session_idx);
                if (sel)
                    sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                            8, ry, APP_PANEL_W - 16, 18, UA_BLUE);
                else
                    sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                            8, ry, APP_PANEL_W - 16, 18, UA_FILL4);
                sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                            14, ry + 5, sess[i].tty,
                            sel ? UA_LABEL_ON_BLUE : UA_LABEL);
                sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H,
                            72, ry + 5, sess[i].username,
                            sel ? UA_LABEL_ON_BLUE : UA_LABEL2);
            }
        }

        /* Action buttons at bottom: + New TTY / Switch User */
        sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 138, 96, 18,
                UA_FILL3);
        sp_frame(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 138, 96, 18,
                 UA_SEP_STRONG);
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 20, 143,
                    "+ New TTY", UA_LABEL);

        sp_rect(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 118, 138, 112, 18,
                UA_BLUE);
        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 132, 143,
                    "Switch User", UA_LABEL_ON_BLUE);

        sp_draw_str(app_panel_buf, APP_PANEL_W, APP_PANEL_H, 10, 164,
                    "click row to switch", UA_LABEL3);
    }

    /* Own the geometry here, like the clock popup does: a raise can
     * swap this surface with another one, and the paint must always
     * end with the panel mapped at its canonical rectangle. */
    {
        struct copland_surface *sf = &ctx->shm->surfaces[ctx->panel_slot];

        sf->x = (SCREEN_W - APP_PANEL_W) / 2;
        sf->y = MENUBAR_H + 40;
        sf->w = APP_PANEL_W;
        sf->h = APP_PANEL_H;
        sf->flags |= COPLAND_SURF_VISIBLE;
    }
    ctx->shm->dirty = 1;
}

/* Open/close the About/Preferences panel.  First open lazily creates
 * the popup surface (after Copland has fully booted); ser banner lines
 * are emitted for probe verification. */
void sprach_app_panel_toggle(struct sprach_ctx *ctx, int open,
                                    int mode)
{
    if (open && ctx->panel_slot < 0) {
        int before = 0;
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++)
            if (ctx->shm->surfaces[i].in_use)
                before++;
        if (copland_cmd_push(ctx->shm, COPLAND_CMD_CREATE_SURFACE,
                             (SCREEN_W - APP_PANEL_W) / 2,
                             MENUBAR_H + 40, APP_PANEL_W, APP_PANEL_H,
                             (int32_t)0x00E8E8E8,
                             COPLAND_SURF_CHROME) != 0)
            return;
        if (sprach_wait_slot(ctx, before) != 0)
            return;
        for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
            if (ctx->shm->surfaces[i].in_use &&
                !ctx->shm->surfaces[i].buffer_ptr) {
                ctx->panel_slot = i;
                ctx->shm->surfaces[i].buffer_ptr =
                    (uint32_t)(uintptr_t)app_panel_buf;
                break;
            }
        }
        if (ctx->panel_slot < 0)
            return;
    }
    if (ctx->panel_slot < 0)
        return;
    if (open) {
        sprach_dismiss_popups(ctx, POP_KEEP_PANEL);
        ctx->panel_mode = mode;
        ctx->panel_open = 1;
        ctx->shm->surfaces[ctx->panel_slot].flags |=
            COPLAND_SURF_VISIBLE;
        sprach_raise_surface(ctx, ctx->panel_slot);
        sprach_draw_app_panel(ctx);
        ser_puts(mode == APP_PANEL_PREFS
                     ? "[SPRACH] preferences panel open\n"
                     : "[SPRACH] about panel open\n");
    } else {
        ctx->panel_open = 0;
        ctx->shm->surfaces[ctx->panel_slot].flags &=
            ~COPLAND_SURF_VISIBLE;
        ser_puts("[SPRACH] app panel closed\n");
        ctx->shm->dirty = 1;
    }
}

/* Handle a click inside the open Preferences panel (panel-local
 * coordinates).  Returns 1 if the click hit a control. */
int sprach_prefs_click(struct sprach_ctx *ctx, int lx, int ly)
{
    /* Theme swatches: y 30..48, 6 boxes of 26 px from x 68. */
    if (ly >= 30 && ly < 48 && lx >= 68 && lx < 68 + 6 * 26) {
        int t = (lx - 68) / 26;
        if (t >= 0 && t < 6 && t != gui_wallpaper_get_theme()) {
            gui_wallpaper_set_theme(t);
            sprach_cfg_save(ctx);
            ctx->shm->dirty = 1;
            sprach_desktop_paint(ctx);
            sprach_draw_app_panel(ctx);
            ser_puts("[SPRACH] prefs: wallpaper theme -> ");
            print_u32((uint32_t)t);
            ser_puts("\n");
        }
        return 1;
    }
    /* Volume -/+ buttons: y 62..76 (see the paint code — the hit boxes
     * must follow the chips, not the old 180/200 pair). */
    if (ly >= 62 && ly < 76) {
        if (lx >= 70 && lx < 88) {
            ctx->vol_level -= 10;
            if (ctx->vol_level < 0)
                ctx->vol_level = 0;
        } else if (lx >= 92 && lx < 110) {
            ctx->vol_level += 10;
            if (ctx->vol_level > 100)
                ctx->vol_level = 100;
        } else {
            return 0;
        }
        sprach_cfg_save(ctx);
        sprach_draw_app_panel(ctx);
        ser_puts("[SPRACH] prefs: volume -> ");
        print_u32((uint32_t)ctx->vol_level);
        ser_puts("\n");
        return 1;
    }
    /* Bluetooth toggle box: y 92..110. */
    if (ly >= 92 && ly < 110 && lx >= 76 && lx < 110) {
        ctx->bt_on = !ctx->bt_on;
        sprach_cfg_save(ctx);
        sprach_draw_app_panel(ctx);
        ser_puts(ctx->bt_on
            ? "[SPRACH] prefs: bluetooth ON\n"
            : "[SPRACH] prefs: bluetooth OFF\n");
        return 1;
    }
    /* M2: Appearance Light/Dark buttons: y 123..139. */
    if (ly >= 123 && ly < 140) {
        if (lx >= 84 && lx < 136) {
            shm_set_ui_theme(COPLAND_THEME_LIGHT);
            sprach_draw_menubar(ctx);
            sprach_draw_taskbar(ctx);
            sprach_draw_app_panel(ctx);
            ser_puts("[SPRACH] prefs: ui_theme -> Light\n");
            return 1;
        }
        if (lx >= 142 && lx < 194) {
            shm_set_ui_theme(COPLAND_THEME_DARK);
            sprach_draw_menubar(ctx);
            sprach_draw_taskbar(ctx);
            sprach_draw_app_panel(ctx);
            ser_puts("[SPRACH] prefs: ui_theme -> Dark\n");
            return 1;
        }
    }
    return 0;
}

int sprach_sessions_click(struct sprach_ctx *ctx, int lx, int ly)
{
    struct m4k_session_info sess[8];
    int n = m4k_get_session_list(sess, 8);
    if (n < 0) n = 0;

    /* Session row click: y 30..130 */
    if (ly >= 30 && ly < 130 && lx >= 8 && lx < APP_PANEL_W - 8) {
        int idx = (ly - 30) / 20;
        if (idx >= 0 && idx < n) {
            ctx->active_session_idx = idx;
            sprach_draw_app_panel(ctx);
            sprach_draw_menubar(ctx);
            ser_puts("[SPRACH] session switched -> ");
            ser_puts(sess[idx].tty);
            ser_puts("\n");
            return 1;
        }
    }
    /* + New TTY button: x 10..106, y 138..156 */
    if (ly >= 138 && ly < 156 && lx >= 10 && lx < 106) {
        char tty[12];
        tty[0] = 't'; tty[1] = 't'; tty[2] = 'y';
        tty[3] = (char)('0' + (n % 10));
        tty[4] = '\0';
        m4k_register_session(tty, (uint32_t)musr_sc_getpid(), "makk1");
        ctx->active_session_idx = n;
        sprach_draw_app_panel(ctx);
        ser_puts("[SPRACH] session created -> ");
        ser_puts(tty);
        ser_puts("\n");
        return 1;
    }
    /* Switch User button: x 118..230, y 138..156 -> return to MDM */
    if (ly >= 138 && ly < 156 && lx >= 118 && lx < 230) {
        ser_puts("[SPRACH] switching user session (MDM)...\n");
        ctx->shm->shutdown = 1;
        return 1;
    }
    return 0;
}

/* Draw the app-menu dropdown (Mavericks Aqua glossy plate). */
void sprach_draw_app_menu(struct sprach_ctx *ctx)
{
    if (ctx->menu_slot < 0 || !ctx->menu_open)
        return;
    sp_aqua_draw_menu_bg(app_menu_buf, APP_MENU_W, APP_MENU_H);
    for (int i = 0; i < APP_MENU_ITEMS; i++) {
        int iy = 4 + i * APP_MENU_ITEM_H;
        int sel = (ctx->mouse_x >= 6 && ctx->mouse_x < 6 + APP_MENU_W &&
                   ctx->mouse_y >= MENUBAR_H + iy &&
                   ctx->mouse_y < MENUBAR_H + iy + APP_MENU_ITEM_H - 4);
        if (sel)
            sp_aqua_draw_menu_sel(app_menu_buf, APP_MENU_W, APP_MENU_H,
                                  4, iy - 2, APP_MENU_W - 8, APP_MENU_ITEM_H - 4);
        sp_draw_str(app_menu_buf, APP_MENU_W, APP_MENU_H, 12, iy + 5,
                    app_menu_items[i],
                    sel ? UA_LABEL_ON_BLUE : UA_LABEL);
        if (i == 3 || i == 7)
            ua_hline(app_menu_buf, APP_MENU_W, APP_MENU_H, 8,
                     iy + APP_MENU_ITEM_H - 2, APP_MENU_W - 16, UA_SEP);
    }
    ctx->shm->dirty = 1;
}

/* Force Quit: list every open window on the serial log and destroy it
 * via each surface class's proper teardown path:
 *   - Sprach demo windows (wins[]): surface down + table entry freed;
 *   - terminal: surface down + SIGKILL its pid (if known);
 *   - standalone GUI clients + FM (guiapp.h model): clear VISIBLE so
 *     the client's own main loop sees the close and exits (the
 *     surface is then freed by its owner — the protocol has no
 *     WM-kills-client channel for width-identified clients).
 * Chrome surfaces (menubar/taskbar/desktop/dock, our popups) are not
 * windows and are left alone.  The serial log enumerates every window
 * that was open ("FQ-WIN:" lines) — that is the Force Quit list. */
static void sprach_app_menu_force_quit(struct sprach_ctx *ctx)
{
    int n = 0;

    /* Sprach-owned demo windows. */
    for (int i = 0; i < SPRACH_WINDOW_COUNT; i++) {
        if (ctx->wins[i].slot < 0)
            continue;
        ser_puts("[SPRACH] FQ-WIN: ");
        ser_puts(ctx->wins[i].title_str);
        ser_puts(" (demo window)\n");
        ctx->shm->surfaces[ctx->wins[i].slot].in_use = 0;
        if (ctx->shm->surface_count > 0)
            ctx->shm->surface_count--;
        ctx->wins[i].slot = -1;
        n++;
    }

    /* Terminal window + its process. */
    if (ctx->term_slot >= 0) {
        ser_puts("[SPRACH] FQ-WIN: terminal\n");
        ctx->shm->surfaces[ctx->term_slot].in_use = 0;
        if (ctx->shm->surface_count > 0)
            ctx->shm->surface_count--;
        if (ctx->term_pid > 0)
            m4k_kill(ctx->term_pid, 2 /* SIGKILL */);
        ctx->term_slot = -1;
        ctx->term_buf = 0;
        ctx->term_pid = -1;
        ctx->term_hidden = 0;
        ctx->term_maximized = 0;
        n++;
    }

    /* The Super+E file manager is its own process, and the loop below
     * only hides its surface.  Left alone it keeps running with no
     * window and fm_pid stays armed, so the next Super+E is answered
     * by "already running" for a window the user cannot see. */
    if (ctx->fm_pid > 0) {
        ser_puts("[SPRACH] FQ-WIN: /bin/fm (pid ");
        print_u32((uint32_t)ctx->fm_pid);
        ser_puts(")\n");
        m4k_kill(ctx->fm_pid, 2 /* SIGKILL */);
        ctx->fm_pid = -1;
        n++;
    }

    /* Standalone GUI clients (guiapp.h) and the file manager:
     * hide their surface; the client exits on its own. */
    for (int i = 0; i < COPLAND_MAX_SURFACES; i++) {
        if (!ctx->shm->surfaces[i].in_use)
            continue;
        if (i == ctx->taskbar_slot || i == ctx->menubar_slot ||
            i == desk_slot || i == ctx->clock_slot ||
            i == ctx->menu_slot || i == ctx->lp_slot ||
            i == ctx->panel_slot)
            continue;
        if (ctx->term_slot == i)
            continue;
        int ours = 0;
        for (int j = 0; j < SPRACH_WINDOW_COUNT; j++)
            if (ctx->wins[j].slot == i)
                ours = 1;
        if (ours)
            continue;
        if (ctx->shm->surfaces[i].w < 50 || ctx->shm->surfaces[i].h < 50)
            continue;   /* transient half-created surface */
        ser_puts("[SPRACH] FQ-WIN: app window ");
        print_u32((uint32_t)ctx->shm->surfaces[i].w);
        ser_puts("x");
        print_u32((uint32_t)ctx->shm->surfaces[i].h);
        ser_puts("\n");
        ctx->shm->surfaces[i].flags &= ~COPLAND_SURF_VISIBLE;
        n++;
    }

    ser_puts("[SPRACH] force quit: closed ");
    print_u32((uint32_t)n);
    ser_puts(" window(s)\n");

    /* Nothing owns the keyboard now.  The focused client was only
     * hidden, so the evaporation check in sprach_poll_new_clients
     * (which watches in_use) never fires for it, and keystrokes
     * would keep going to a window that is no longer on screen. */
    focus_fg_slot = -1;

    ctx->active = -1;
    ctx->last_tbar_active = -999;
    ctx->shm->dirty = 1;
}

/* Execute the clicked app-menu item (mi = 0..APP_MENU_ITEMS-1). */
void sprach_app_menu_activate(struct sprach_ctx *ctx, int mi)
{
    ser_puts("[SPRACH] app menu: ");
    ser_puts(app_menu_items[mi]);
    ser_puts("\n");
    switch (mi) {
    case 0:   /* About This PC → app-menu-owned info panel */
        sprach_app_panel_toggle(ctx, 1, APP_PANEL_ABOUT);
        break;
    case 1:   /* Shortcuts → Sys-key shortcut table */
        sprach_app_panel_toggle(ctx, 1, APP_PANEL_SHORTCUTS);
        break;
    case 2:   /* Preferences → actionable settings panel */
        sprach_app_panel_toggle(ctx, 1, APP_PANEL_PREFS);
        break;
    case 3:   /* Sessions... → multi-user session switcher UI (M2) */
        sprach_app_panel_toggle(ctx, 1, APP_PANEL_SESSIONS);
        break;
    case 4:   /* Force Quit → close every open window */
        sprach_app_menu_force_quit(ctx);
        break;
    case 5:   /* Lock Screen → end the session, MDM regains the screen */
        ser_puts("[SPRACH] locking screen...\n");
        ctx->shm->shutdown = 1;
        break;
    case 6:   /* Shut Down → reboot syscall (magic-gated 0x6D). */
        ser_puts("[SPRACH] shutting down (reboot syscall)...\n");
        ctx->shm->shutdown = 1;
        ctx->shm->reboot = 1;
        break;
    case 7:   /* Restart → same reboot path, distinct log line */
        ser_puts("[SPRACH] restarting (reboot syscall)...\n");
        ctx->shm->shutdown = 1;
        ctx->shm->reboot = 1;
        break;
    case 8:   /* Headless Term → one-key isolated duress terminal (1.jpg) */
        sprach_app_menu_toggle(ctx, 0);
        sprach_headless_duress_terminal(ctx);
        return;
    }
    /* Dropdown discipline: activating any item closes the menu (a
     * click meant for the popup panel / desktop must never fall
     * through onto a still-open menu item). */
    sprach_app_menu_toggle(ctx, 0);
    ctx->shm->dirty = 1;
}
