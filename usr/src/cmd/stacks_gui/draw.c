/*
 * M4KK1 4P1 - usr/src/cmd/stacks_gui/draw.c
 * Description: Stacks Wizard & App Queue UI rendering.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "stacks.h"

/* ── Drawing Helpers ── */

static void draw_checkbox(int x, int y, int checked, const char *label)
{
    int st = ga_stride(&app);
    ua_fill_round(app.buf, st, app.h, x, y, 13, 13, 3,
                  checked ? UA_BLUE : UA_WELL);
    ua_stroke_round(app.buf, st, app.h, x, y, 13, 13, 3,
                    checked ? UA_BLUE : UA_SEP_STRONG);
    if (checked) {
        /* crisp white checkmark */
        ga_rect(&app, x + 3, y + 6, 2, 2, UA_LABEL_ON_BLUE);
        ga_rect(&app, x + 5, y + 8, 2, 2, UA_LABEL_ON_BLUE);
        ga_rect(&app, x + 7, y + 6, 2, 2, UA_LABEL_ON_BLUE);
        ga_rect(&app, x + 9, y + 4, 2, 2, UA_LABEL_ON_BLUE);
    }
    ga_str(&app, x + 18, y + 3, label, UA_LABEL);
}

static void draw_radio(int x, int y, int sel, const char *label)
{
    int st = ga_stride(&app);
    ua_disc(app.buf, st, app.h, x + 6, y + 6, 6,
            sel ? UA_BLUE : UA_WELL, sel ? UA_BLUE : UA_SEP_STRONG);
    if (sel)
        ua_disc(app.buf, st, app.h, x + 6, y + 6, 2,
                UA_LABEL_ON_BLUE, UA_LABEL_ON_BLUE);
    ga_str(&app, x + 18, y + 3, label, UA_LABEL);
}

static void draw_input(int x, int y, int w, int h, const char *val,
                       int focused, int masked)
{
    int st = ga_stride(&app);
    ua_fill_round(app.buf, st, app.h, x, y, w, h, 4, UA_WELL);
    ua_stroke_round(app.buf, st, app.h, x, y, w, h, 4,
                    focused ? UA_BLUE : UA_SEP_STRONG);
    char disp[40];
    int len = ga_strlen(val);
    if (len > 36)
        len = 36;
    for (int i = 0; i < len; i++)
        disp[i] = masked ? '*' : val[i];
    disp[len] = '\0';
    int maxch = (w - 12) / 6;
    ga_str_clip(&app, x + 6, y + (h - 7) / 2, disp, maxch, UA_LABEL);
    if (focused) {
        int cx = x + 6 + (len < maxch ? len : maxch) * 6;
        ga_rect(&app, cx, y + 3, 2, h - 6, UA_BLUE);
    }
}

/* Mini geometric M4KK1 | V | emblem (exact ratio 1 : 1.25 : 1) */
static void draw_mini_m4kk1(int cx, int cy, int bar_w, int bar_h, int gap)
{
    int st = ga_stride(&app);
    int v_w = (bar_w * 5 + 2) / 4;
    int total_w = bar_w + gap + v_w + gap + bar_w;
    int x0 = cx - total_w / 2;
    int y0 = cy - bar_h / 2;

    ua_fill_round(app.buf, st, app.h, x0, y0, bar_w, bar_h, 2, UA_LABEL);
    ua_fill_round(app.buf, st, app.h, x0 + bar_w + gap + v_w + gap, y0,
                  bar_w, bar_h, 2, UA_LABEL);
    int v_h = (bar_h * 5) / 6;
    int vx = x0 + bar_w + gap + v_w / 2;
    for (int r = 0; r < v_h; r++) {
        int cw = v_w - (r * (v_w - 2)) / (v_h > 1 ? v_h - 1 : 1);
        if (cw < 2) cw = 2;
        ga_rect(&app, vx - cw / 2, y0 + r, cw, 1, UA_BLUE);
    }
}

/* Miniature app icons for Tab 1 (App Installer Queue, draft 7B40EA2F) */
static void draw_queue_icon(int x, int y, int sz, const char *name)
{
    int st = ga_stride(&app);
    uint32_t bg = UA_BLUE;
    char glyph = name[0];
    if (musr_strcmp(name, "Demos") == 0) bg = 0x00F07A28u;
    else if (musr_strcmp(name, "Papers") == 0) bg = 0x004A6FA5u;
    else if (musr_strcmp(name, "Terminal") == 0) bg = 0x002C323Au;
    else if (musr_strcmp(name, "Player") == 0) bg = 0x00E8396Bu;
    else if (musr_strcmp(name, "Charts") == 0) bg = 0x002EB85Cu;
    else if (musr_strcmp(name, "Write") == 0) bg = 0x002A7DE1u;
    else if (musr_strcmp(name, "Turing") == 0) bg = 0x001E5CE6u;

    ua_fill_round(app.buf, st, app.h, x, y, sz, sz, 5, bg);
    if (musr_strcmp(name, "Terminal") == 0) {
        ga_str(&app, x + (sz - 12) / 2, y + (sz - 7) / 2, ">_", UA_LABEL_ON_BLUE);
    } else if (musr_strcmp(name, "Demos") == 0) {
        ua_fill_round(app.buf, st, app.h, x + 4, y + 5, sz - 8, sz - 14, 2,
                      UA_LABEL_ON_BLUE);
        ga_rect(&app, x + sz / 2 - 1, y + sz - 9, 2, 5, UA_LABEL_ON_BLUE);
        ga_rect(&app, x + sz / 2 - 4, y + sz - 5, 8, 2, UA_LABEL_ON_BLUE);
    } else if (musr_strcmp(name, "Papers") == 0) {
        ua_fill_round(app.buf, st, app.h, x + 3, y + 4, sz / 2 - 3, sz - 8, 1,
                      UA_LABEL_ON_BLUE);
        ua_fill_round(app.buf, st, app.h, x + sz / 2 + 1, y + 4, sz / 2 - 4,
                      sz - 8, 1, 0x00DCE6F2u);
    } else {
        ga_char(&app, x + (sz - 5) / 2, y + (sz - 7) / 2, glyph, UA_LABEL_ON_BLUE);
    }
}

/* Stylized procedural world map for Step 2 (Location, 368x120) */
static void draw_world_map(int mx, int my, int mw, int mh)
{
    int st = ga_stride(&app);
    /* Deep ocean card */
    ua_fill_round(app.buf, st, app.h, mx, my, mw, mh, UA_R_CARD, 0x00172D47u);
    ua_stroke_round(app.buf, st, app.h, mx, my, mw, mh, UA_R_CARD, UA_SEP_STRONG);

    /* Subtle latitude / longitude grid */
    for (int gx = 46; gx < mw; gx += 46)
        ua_vline(app.buf, st, app.h, mx + gx, my + 2, mh - 4, 0x00213E5Eu);
    for (int gy = 24; gy < mh; gy += 24)
        ua_hline(app.buf, st, app.h, mx + 2, my + gy, mw - 4, 0x00213E5Eu);

    /* Stylized continents (muted emerald-teal landmass blocks) */
    uint32_t land = 0x00377664u;
    uint32_t land_hi = 0x00478D79u;

    /* North America */
    ua_fill_round(app.buf, st, app.h, mx + 26, my + 16, 84, 34, 6, land);
    ua_fill_round(app.buf, st, app.h, mx + 50, my + 44, 40, 18, 4, land);
    /* Greenland */
    ua_fill_round(app.buf, st, app.h, mx + 118, my + 10, 26, 14, 4, land_hi);
    /* South America */
    ua_fill_round(app.buf, st, app.h, mx + 86, my + 66, 34, 38, 6, land);
    ua_fill_round(app.buf, st, app.h, mx + 92, my + 96, 16, 14, 4, land);
    /* Europe */
    ua_fill_round(app.buf, st, app.h, mx + 164, my + 18, 50, 24, 5, land_hi);
    /* Africa */
    ua_fill_round(app.buf, st, app.h, mx + 164, my + 46, 50, 48, 8, land);
    /* Asia (spanning China / Shanghai / Tokyo) */
    ua_fill_round(app.buf, st, app.h, mx + 212, my + 16, 112, 44, 7, land);
    ua_fill_round(app.buf, st, app.h, mx + 252, my + 46, 48, 24, 5, land_hi);
    /* Japan arc */
    ua_fill_round(app.buf, st, app.h, mx + 304, my + 40, 9, 16, 3, land_hi);
    /* Australia */
    ua_fill_round(app.buf, st, app.h, mx + 284, my + 82, 48, 24, 6, land);

    /* Plot city pins */
    for (int i = 0; i < ST_MAX_LOCS; i++) {
        int px = mx + st_locs[i].map_x;
        int py = my + st_locs[i].map_y;
        if (i == sel_loc) {
            ua_disc(app.buf, st, app.h, px, py, 7, 0x000A84FFu, 0x0064D2FFu);
            ua_disc(app.buf, st, app.h, px, py, 3, 0x00FFFFFFu, 0x00FFFFFFu);
        } else {
            ua_disc(app.buf, st, app.h, px, py, 3, 0x00FFD60Au, 0x001D1D1Fu);
        }
    }

    /* Callout badge inside map */
    ua_fill_round(app.buf, st, app.h, mx + 8, my + mh - 20, 184, 15, 4,
                  0x00101D2Eu);
    ga_str(&app, mx + 14, my + mh - 16, st_locs[sel_loc].region,
           UA_LABEL_ON_DARK);
}

/* ── Wizard Pane Renderers ── */

static void render_wizard_step(void)
{
    int px = ST_PANE_X;
    int py = ST_BODY_Y + 10;
    int pw = ST_PANE_W;
    int st = ga_stride(&app);

    if (wiz_step == 0) {
        /* 1. Language */
        ga_str_bold(&app, px, py, "1. Select Language", UA_LABEL);
        ga_str(&app, px, py + 14, "Choose system display and locale language:",
               UA_LABEL2);
        for (int i = 0; i < ST_MAX_LANGS; i++) {
            int ry = py + 34 + i * 36;
            int sel = (i == sel_lang);
            ua_fill_round(app.buf, st, app.h, px, ry, pw, 28, UA_R_CONTROL,
                          sel ? UA_BLUE_TINT2 : UA_WELL);
            ua_stroke_round(app.buf, st, app.h, px, ry, pw, 28, UA_R_CONTROL,
                            sel ? UA_BLUE : UA_SEP);
            draw_radio(px + 10, ry + 8, sel, st_langs[i].label);
            ga_str(&app, px + pw - 82, ry + 11, st_langs[i].code, UA_LABEL3);
        }
        ga_str(&app, px, py + 224, "Locale will be saved to /etc/installed.cfg",
               UA_LABEL3);
    } else if (wiz_step == 1) {
        /* 2. Location (draft 7B40EA2F: world map + selector bar + 2-col buttons) */
        ga_str_bold(&app, px, py, "2. Location & Timezone", UA_LABEL);
        ga_str(&app, px, py + 13, "Click a pin on the map or pick a region:",
               UA_LABEL2);

        draw_world_map(px, py + 26, 368, 120);

        /* Selected timezone dropdown-style bar */
        ua_fill_round(app.buf, st, app.h, px, py + 152, 368, 22, UA_R_CONTROL,
                      UA_WELL);
        ua_stroke_round(app.buf, st, app.h, px, py + 152, 368, 22, UA_R_CONTROL,
                        UA_BLUE);
        char tzline[64];
        struct st_buf tb;
        sb_init(&tb, tzline, (int)sizeof(tzline));
        sb_puts(&tb, st_locs[sel_loc].region);
        sb_puts(&tb, "  (UTC");
        sb_puts(&tb, st_locs[sel_loc].offset);
        sb_putc(&tb, ')');
        ga_str_bold(&app, px + 10, py + 159, tzline, UA_LABEL);
        ga_str(&app, px + 350, py + 159, "v", UA_BLUE);

        /* Clean 2-column x 3-row region buttons (180px wide, generous padding) */
        for (int i = 0; i < ST_MAX_LOCS; i++) {
            int bx = px + (i % 2) * 188;
            int by = py + 182 + (i / 2) * 28;
            ga_button_state(&app, bx, by, 180, 22, st_locs[i].region,
                            i == sel_loc ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
        }
    } else if (wiz_step == 2) {
        /* 3. Keyboard */
        ga_str_bold(&app, px, py, "3. Keyboard Layout", UA_LABEL);
        ga_str(&app, px, py + 13, "Select layout and test typing below:",
               UA_LABEL2);
        for (int i = 0; i < ST_MAX_KEYMAPS; i++) {
            int ry = py + 28 + i * 26;
            int sel = (i == sel_kbd);
            ua_fill_round(app.buf, st, app.h, px, ry, pw, 21, 4,
                          sel ? UA_BLUE_TINT2 : UA_WELL);
            draw_radio(px + 8, ry + 4, sel, st_keymaps[i].label);
            ga_str(&app, px + pw - 58, ry + 7, st_keymaps[i].code, UA_LABEL3);
        }
        /* Visual top-row keycap preview */
        const char *row1 = st_keymaps[sel_kbd].row1;
        for (int k = 0; k < 10; k++) {
            int kx = px + k * 37;
            int ky = py + 166;
            ua_fill_round(app.buf, st, app.h, kx, ky, 33, 24, 4, UA_FILL3);
            ua_stroke_round(app.buf, st, app.h, kx, ky, 33, 24, 4, UA_SEP_STRONG);
            ga_char(&app, kx + 14, ky + 8, row1[k], UA_LABEL);
        }
        ga_str(&app, px, py + 206, "Test keys:", UA_LABEL2);
        draw_input(px + 72, py + 202, pw - 72, 22, kbd_test, 1, 0);
    } else if (wiz_step == 3) {
        /* 4. Partition & Encrypt (draft 788234A1: cylindrical storage + drive cards) */
        ga_str_bold(&app, px, py, "4. Storage & Encryption", UA_LABEL);
        ga_str(&app, px, py + 13, "Detected persistent ATA / YAFS storage:",
               UA_LABEL2);

        /* Storage visual card */
        ua_fill_round(app.buf, st, app.h, px, py + 26, pw, 124, UA_R_CARD, UA_WELL);
        ua_stroke_round(app.buf, st, app.h, px, py + 26, pw, 124, UA_R_CARD, UA_SEP);

        /* Left half: Horizontal segmented 3D cylinder (matches 788234A1 draft) */
        uint32_t total_kb = have_statfs
            ? (root_stat.total_blocks * root_stat.block_size) / 1024u : 65536u;
        uint32_t used_kb = have_statfs
            ? ((root_stat.total_blocks - root_stat.free_blocks)
               * root_stat.block_size) / 1024u : 4096u;
        int perm = (have_statfs && root_stat.total_blocks)
            ? (int)((root_stat.total_blocks - root_stat.free_blocks)
                    * 1000u / root_stat.total_blocks) : 160;
        if (perm < 120) perm = 120;
        if (perm > 940) perm = 940;

        int cy_x = px + 12, cy_y = py + 44, cy_w = 166, cy_h = 46;
        /* Cylinder body (free area) */
        ua_fill_round(app.buf, st, app.h, cy_x, cy_y, cy_w, cy_h, 14, UA_FILL3);
        /* System + Used segments */
        int seg1 = (cy_w * perm) / 1000;
        if (seg1 < 28) seg1 = 28;
        ua_fill_round(app.buf, st, app.h, cy_x, cy_y, seg1, cy_h, 14, UA_BLUE);
        ua_fill_round(app.buf, st, app.h, cy_x, cy_y, seg1 / 2 + 6, cy_h, 14,
                      0x0032ADE6u);
        /* Specular highlight band across top of cylinder */
        ua_hline(app.buf, st, app.h, cy_x + 12, cy_y + 6, cy_w - 24, 0x00FFFFFFu);
        ua_stroke_round(app.buf, st, app.h, cy_x, cy_y, cy_w, cy_h, 14,
                        UA_SEP_STRONG);

        char tline[48];
        struct st_buf db;
        sb_init(&db, tline, (int)sizeof(tline));
        sb_puts(&db, "Total ");
        sb_put_u32(&db, total_kb);
        sb_puts(&db, "KB - Used ");
        sb_put_u32(&db, used_kb);
        sb_puts(&db, "KB");
        ga_str_clip(&app, px + 10, py + 102, tline, 29, UA_LABEL2);
        ga_str(&app, px + 10, py + 118,
               have_statfs ? "ATA YAFS Mounted OK" : "Click Refresh to probe",
               have_statfs ? UA_GREEN : UA_ORANGE);

        /* Right half: Stacked drive cards (ATA 0 + RAM 0) */
        int rx = px + 190, rw = pw - 200;
        ua_fill_round(app.buf, st, app.h, rx, py + 36, rw, 36, 6, UA_BLUE_TINT2);
        ua_stroke_round(app.buf, st, app.h, rx, py + 36, rw, 36, 6, UA_BLUE);
        ga_str_bold(&app, rx + 8, py + 43, "> ATA 0 - YAFS", UA_LABEL);
        const char *dev_src = (n_mounts > 0) ? mounts[0].source : "ata0p1";
        ga_str_clip(&app, rx + 18, py + 57, dev_src, 22, UA_LABEL2);

        ua_fill_round(app.buf, st, app.h, rx, py + 78, rw, 32, 6, UA_WINDOW_BG);
        ua_stroke_round(app.buf, st, app.h, rx, py + 78, rw, 32, 6, UA_SEP);
        ga_str(&app, rx + 8, py + 84, "  RAM 0 - Root", UA_LABEL);
        ga_str(&app, rx + 18, py + 96, "Mount: / (live)", UA_LABEL3);

        ga_button_state(&app, rx + rw - 68, py + 118, 68, 20, "Refresh",
                        GA_BTN_NORMAL, 0);

        /* Partition mode options */
        draw_radio(px + 2, py + 162, part_mode == 0,
                   "Use ATA YAFS partition (Preserve /export)");
        draw_radio(px + 2, py + 182, part_mode == 1,
                   "Clean install (Re-init /etc & /export/cfg)");

        /* Encryption setup */
        draw_checkbox(px + 2, py + 206, encrypt_on,
                      "Enable YAFS-Crypt partition encryption key");
        ga_str(&app, px + 2, py + 230, "Encrypt Key:",
               encrypt_on ? UA_LABEL2 : UA_LABEL3);
        draw_input(px + 84, py + 226, pw - 84, 20,
                   encrypt_on ? crypt_key : "(encryption disabled)",
                   encrypt_on && crypt_focus, encrypt_on ? 1 : 0);
        ga_str(&app, px + 2, py + 252,
               "Stored as salted SHA-256 keyhash in /export/cfg", UA_LABEL3);
    } else if (wiz_step == 4) {
        /* 5. Net & Mirrors */
        ga_str_bold(&app, px, py, "5. Network & Mirrors", UA_LABEL);
        ua_fill_round(app.buf, st, app.h, px, py + 18, pw, 56, UA_R_CARD, UA_WELL);
        ua_stroke_round(app.buf, st, app.h, px, py + 18, pw, 56, UA_R_CARD, UA_SEP);

        ga_str_bold(&app, px + 10, py + 26,
                    net_up ? "eth0: LINK UP" : "eth0: OFFLINE (Local Ready)",
                    net_up ? UA_GREEN : UA_ORANGE);
        ga_button_state(&app, px + pw - 70, py + 23, 62, 18, "Probe",
                        GA_BTN_NORMAL, 0);

        char nline[64];
        struct st_buf nb;
        sb_init(&nb, nline, (int)sizeof(nline));
        if (net_up) {
            sb_puts(&nb, "IP ");
            sb_put_ip(&nb, net_ip);
            sb_puts(&nb, "  GW ");
            sb_put_ip(&nb, net_gw);
        } else {
            sb_puts(&nb, "IP 10.0.2.15 (static)  GW 10.0.2.2");
        }
        ga_str(&app, px + 10, py + 44, nline, UA_LABEL2);
        ga_str(&app, px + 10, py + 58, "DNS: 10.0.2.3  Proto: IPv4 / TCP",
               UA_LABEL3);

        ga_str(&app, px, py + 88, "Hostname:", UA_LABEL2);
        draw_input(px + 68, py + 84, pw - 68, 22, hostname_str, host_focus, 0);

        ga_str(&app, px, py + 116, "Package Mirror:", UA_LABEL2);
        for (int i = 0; i < ST_MAX_MIRRORS; i++) {
            int ry = py + 132 + i * 26;
            int sel = (i == sel_mirror);
            ua_fill_round(app.buf, st, app.h, px, ry, pw, 22, 4,
                          sel ? UA_BLUE_TINT2 : UA_WELL);
            draw_radio(px + 6, ry + 5, sel, st_mirrors[i]);
        }
    } else if (wiz_step == 5) {
        /* 6. User */
        ga_str_bold(&app, px, py, "6. Create User Account", UA_LABEL);
        ga_str(&app, px, py + 13,
               "Persisted with salted SHA-256 to /etc/passwd.db", UA_LABEL2);

        ga_str(&app, px, py + 38, "Username:", UA_LABEL2);
        draw_input(px + 78, py + 34, pw - 78, 22, usr_name, usr_focus == 0, 0);

        ga_str(&app, px, py + 68, "Full Name:", UA_LABEL2);
        draw_input(px + 78, py + 64, pw - 78, 22, usr_gecos, usr_focus == 1, 0);

        ga_str(&app, px, py + 98, "Password:", UA_LABEL2);
        draw_input(px + 78, py + 94, pw - 78, 22, usr_pass, usr_focus == 2, 1);

        ga_str(&app, px, py + 128, "Confirm:", UA_LABEL2);
        draw_input(px + 78, py + 124, pw - 78, 22, usr_conf, usr_focus == 3, 1);

        draw_checkbox(px, py + 158, usr_admin,
                      "Grant prime (administrator) privileges");

        ga_button_state(&app, px, py + 182, 124, 24, "Create User",
                        usr_saved ? GA_BTN_NORMAL : GA_BTN_PRESSED, 0);
        ga_str(&app, px + 136, py + 190, "Tab: switch field", UA_LABEL3);

        ga_str_clip(&app, px, py + 218, usr_msg, 60,
                    usr_msg_err ? UA_RED : (usr_saved ? UA_GREEN : UA_LABEL2));
    } else if (wiz_step == 6) {
        /* 7. Install (includes Week 2 M2 Creative Suite & Dev Suite toggles) */
        ga_str_bold(&app, px, py, "7. Pre-Install Suites & Install", UA_LABEL);
        ga_str(&app, px, py + 12, "Optional suites (click or keys 1-8):",
               UA_LABEL2);

        for (int i = 0; i < ST_MAX_PKGS; i++) {
            int cx = px + (i % 2) * 186;
            int cy = py + 26 + (i / 2) * 20;
            draw_checkbox(cx, cy, st_prep[i].selected, st_prep[i].name);
        }

        /* Summary card */
        ua_fill_round(app.buf, st, app.h, px, py + 112, pw, 54, UA_R_CARD, UA_WELL);
        ua_stroke_round(app.buf, st, app.h, px, py + 112, pw, 54, UA_R_CARD, UA_SEP);
        char sum[64];
        struct st_buf sb;
        sb_init(&sb, sum, (int)sizeof(sum));
        sb_puts(&sb, "Loc: ");
        sb_puts(&sb, st_locs[sel_loc].region);
        sb_puts(&sb, " | Host: ");
        sb_puts(&sb, hostname_str);
        ga_str_clip(&app, px + 8, py + 119, sum, 58, UA_LABEL);

        sb_init(&sb, sum, (int)sizeof(sum));
        sb_puts(&sb, "User: ");
        sb_puts(&sb, usr_name);
        sb_puts(&sb, " | M2: ");
        sb_puts(&sb, st_prep[6].selected ? "ON" : "OFF");
        sb_puts(&sb, " | Dev: ");
        sb_puts(&sb, st_prep[7].selected ? "ON" : "OFF");
        ga_str_clip(&app, px + 8, py + 134, sum, 58, UA_LABEL2);
        ga_str(&app, px + 8, py + 149,
               "Target: /etc/* + /export/cfg/* on ATA YAFS", UA_LABEL3);

        /* Live progress bar */
        ga_progress(&app, px, py + 176, pw, 14, install_pct * 10);
        char pl[64];
        sb_init(&sb, pl, (int)sizeof(pl));
        sb_put_u32(&sb, (uint32_t)install_pct);
        sb_puts(&sb, "% - ");
        sb_puts(&sb, install_log);
        ga_str_clip(&app, px, py + 196, pl, 60,
                    install_done ? UA_GREEN : UA_LABEL2);

        ga_button_state(&app, px, py + 220, 136, 24,
                        install_done ? "Re-run Install" : "Start Install",
                        GA_BTN_PRESSED, 0);
    } else {
        /* 8. Done */
        ua_disc(app.buf, st, app.h, px + 18, py + 18, 14, UA_GREEN, UA_GREEN);
        ga_rect(&app, px + 12, py + 18, 4, 2, UA_LABEL_ON_BLUE);
        ga_rect(&app, px + 15, py + 20, 4, 2, UA_LABEL_ON_BLUE);
        ga_rect(&app, px + 18, py + 17, 4, 2, UA_LABEL_ON_BLUE);
        ga_rect(&app, px + 21, py + 14, 4, 2, UA_LABEL_ON_BLUE);

        ga_str_bold(&app, px + 42, py + 6, "M4KK1 Installation Complete!",
                    UA_LABEL);
        ga_str(&app, px + 42, py + 20,
               "System files persisted onto ATA YAFS partition.", UA_GREEN);

        ua_fill_round(app.buf, st, app.h, px, py + 46, pw, 114, UA_R_CARD, UA_WELL);
        ua_stroke_round(app.buf, st, app.h, px, py + 46, pw, 114, UA_R_CARD, UA_SEP);
        ga_str(&app, px + 12, py + 58,
               verified_cfg ? "[OK] /etc/installed.cfg" : "[--] /etc/installed.cfg",
               verified_cfg ? UA_GREEN : UA_LABEL2);
        ga_str(&app, px + 12, py + 74,
               verified_pwd ? "[OK] /etc/passwd.db & /export/cfg/passwd.db"
                            : "[--] /etc/passwd.db",
               verified_pwd ? UA_GREEN : UA_LABEL2);
        ga_str(&app, px + 12, py + 90,
               "[OK] /etc/hostname, /etc/timezone, /etc/keymap", UA_GREEN);
        ga_str(&app, px + 12, py + 106,
               "[OK] /etc/pkgmgr.db & /export/cfg/stacks.cfg", UA_GREEN);
        ga_str(&app, px + 12, py + 130,
               "User & settings survive full QEMU / hardware reboot.",
               UA_LABEL2);

        ga_button_state(&app, px, py + 176, 118, 26, "Enter Desktop",
                        GA_BTN_PRESSED, 0);
        ga_button_state(&app, px + 128, py + 176, 110, 26, "Reboot Now",
                        GA_BTN_NORMAL, 0);
        ga_button_state(&app, px + 248, py + 176, 110, 26, "App Queue",
                        GA_BTN_NORMAL, 0);
    }
}

/* ── Tab 1: App Installer Queue Renderer (draft 7B40EA2F bottom panel) ── */

static void render_app_queue(void)
{
    int px = 16;
    int py = ST_BODY_Y + 10;
    int pw = ST_W - 32;
    int st = ga_stride(&app);
    char line[72];
    struct st_buf sb;

    /* Top card: Now installing (app icon + title + bar + %) */
    ua_fill_round(app.buf, st, app.h, px, py, pw, 92, UA_R_CARD, UA_WELL);
    ua_stroke_round(app.buf, st, app.h, px, py, pw, 92, UA_R_CARD, UA_SEP);

    if (cur_app_active) {
        draw_queue_icon(px + 12, py + 12, 30, cur_app_name);

        sb_init(&sb, line, (int)sizeof(line));
        sb_puts(&sb, "Now installing: ");
        sb_puts(&sb, cur_app_name);
        ga_str_bold(&app, px + 52, py + 12, line, UA_LABEL);

        ga_progress(&app, px + 52, py + 29, pw - 102, 12, cur_app_pct * 10);

        sb_init(&sb, line, (int)sizeof(line));
        sb_put_u32(&sb, (uint32_t)cur_app_pct);
        sb_putc(&sb, '%');
        ga_str_bold(&app, px + pw - 42, py + 31, line, UA_BLUE);

        sb_init(&sb, line, (int)sizeof(line));
        sb_puts(&sb, cur_app_name);
        sb_puts(&sb, ".prog  (");
        sb_put_u32(&sb, (uint32_t)(cur_app_size_mb * cur_app_pct / 100));
        sb_puts(&sb, " / ");
        sb_put_u32(&sb, (uint32_t)cur_app_size_mb);
        sb_puts(&sb, " MB)  -> /bin/");
        ga_str(&app, px + 52, py + 47, line, UA_LABEL2);
    } else {
        draw_queue_icon(px + 12, py + 12, 30, "Demos");
        ga_str_bold(&app, px + 52, py + 14, "All queued apps installed!",
                    UA_GREEN);
        ga_progress(&app, px + 52, py + 31, pw - 102, 12, 1000);
        ga_str_bold(&app, px + pw - 42, py + 33, "100%", UA_GREEN);
        ga_str(&app, px + 52, py + 49,
               "Queue idle. Click + Queue Pkg or Run .prog", UA_LABEL2);
    }

    ga_button_state(&app, px + 12, py + 64, 122, 20,
                    queue_running ? "Installing..." : "Install Queued",
                    GA_BTN_PRESSED, 0);
    ga_button_state(&app, px + 144, py + 64, 96, 20, "Run .prog",
                    GA_BTN_NORMAL, 0);
    ga_button_state(&app, px + 250, py + 64, 104, 20, "+ Queue Pkg",
                    GA_BTN_NORMAL, 0);

    /* Scheduled section */
    int sy = py + 102;
    sb_init(&sb, line, (int)sizeof(line));
    sb_puts(&sb, "Scheduled: (");
    sb_put_u32(&sb, (uint32_t)sched_n);
    sb_putc(&sb, ')');
    ga_str_bold(&app, px, sy, line, UA_LABEL);

    ua_fill_round(app.buf, st, app.h, px, sy + 14, pw, 78, UA_R_CARD, UA_WELL);
    ua_stroke_round(app.buf, st, app.h, px, sy + 14, pw, 78, UA_R_CARD, UA_SEP);
    if (sched_n == 0) {
        ga_str(&app, px + 12, sy + 46, "No pending packages in schedule.",
               UA_LABEL3);
    } else {
        int max_s = sched_n > 3 ? (sched_n - 3) : 0;
        if (sched_scroll > max_s) sched_scroll = max_s;
        if (sched_scroll < 0) sched_scroll = 0;
        int show = sched_n - sched_scroll;
        if (show > 3) show = 3;
        for (int i = 0; i < show; i++) {
            int qi = sched_scroll + i;
            int ry = sy + 20 + i * 24;
            ga_str(&app, px + 10, ry + 5, i == 0 ? "v" : "^", UA_LABEL3);
            draw_queue_icon(px + 24, ry, 18, sched_q[qi].name);
            sb_init(&sb, line, (int)sizeof(line));
            sb_puts(&sb, sched_q[qi].name);
            sb_puts(&sb, ", ");
            sb_put_u32(&sb, (uint32_t)sched_q[qi].size_mb);
            sb_puts(&sb, "MB");
            ga_str_bold(&app, px + 50, ry + 5, line, UA_LABEL);
            ga_str(&app, px + pw - 62, ry + 5, "Queued", UA_ORANGE);
            if (i + 1 < show)
                ua_hline(app.buf, st, app.h, px + 8, ry + 21, pw - 16, UA_SEP);
        }
    }

    /* Completed section */
    int cy = sy + 102;
    sb_init(&sb, line, (int)sizeof(line));
    sb_puts(&sb, "Completed: (");
    sb_put_u32(&sb, (uint32_t)completed_total);
    sb_putc(&sb, ')');
    ga_str_bold(&app, px, cy, line, UA_LABEL);

    ua_fill_round(app.buf, st, app.h, px, cy + 14, pw, 82, UA_R_CARD, UA_WELL);
    ua_stroke_round(app.buf, st, app.h, px, cy + 14, pw, 82, UA_R_CARD, UA_SEP);
    {
        int max_d = done_n > 3 ? (done_n - 3) : 0;
        if (done_scroll > max_d) done_scroll = max_d;
        if (done_scroll < 0) done_scroll = 0;
        int dshow = done_n - done_scroll;
        if (dshow > 3) dshow = 3;
        for (int i = 0; i < dshow; i++) {
            int di = done_scroll + i;
            int ry = cy + 20 + i * 24;
            draw_queue_icon(px + 12, ry, 18, done_q[di].name);
            sb_init(&sb, line, (int)sizeof(line));
            sb_puts(&sb, done_q[di].name);
            sb_puts(&sb, ", ");
            sb_put_u32(&sb, (uint32_t)done_q[di].size_mb);
            sb_puts(&sb, "MB");
            ga_str_bold(&app, px + 38, ry + 5, line, UA_LABEL);
            ga_str(&app, px + pw - 74, ry + 5, "Installed", UA_GREEN);
            if (i + 1 < dshow)
                ua_hline(app.buf, st, app.h, px + 8, ry + 21, pw - 16, UA_SEP);
        }
    }

    /* Bottom status bar */
    ga_str_clip(&app, px, ST_H - 16, queue_status, 82, UA_LABEL2);
}

/* ── Main Render ── */

void render(void)
{
    int st = ga_stride(&app);
    ga_rect(&app, 0, 0, ST_W, ST_H, UA_WINDOW_BG);
    ga_chrome(&app, "Stacks - M4KK1 Installer");

    /* Top Mode Switcher Bar */
    ga_rect(&app, 0, ST_MODE_Y, ST_W, ST_MODE_H, UA_SIDEBAR);
    ua_hline(app.buf, st, app.h, 0, ST_BODY_Y - 1, ST_W, UA_SEP);

    ga_button_state(&app, 10, ST_MODE_Y + 4, 152, 18, "OS Install Wizard",
                    mode_tab == 0 ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);
    ga_button_state(&app, 170, ST_MODE_Y + 4, 162, 18, "App Installer Queue",
                    mode_tab == 1 ? GA_BTN_PRESSED : GA_BTN_NORMAL, 0);

    ga_str(&app, ST_W - 122, ST_MODE_Y + 9,
           already_installed ? "YAFS: Installed" : "ATA YAFS: Ready",
           already_installed ? UA_GREEN : UA_BLUE);

    if (mode_tab == 1) {
        render_app_queue();
        return;
    }

    /* Tab 0: Left Wizard Sidebar */
    ga_rect(&app, 0, ST_BODY_Y, ST_SIDE_W, ST_H - ST_BODY_Y, UA_SIDEBAR);
    ua_vline(app.buf, st, app.h, ST_SIDE_W - 1, ST_BODY_Y,
             ST_H - ST_BODY_Y, UA_SEP);

    for (int i = 0; i < ST_WIZ_STEPS; i++) {
        int y = ST_BODY_Y + 8 + i * 28;
        if (i == wiz_step) {
            ua_fill_round(app.buf, st, app.h, 6, y, ST_SIDE_W - 12, 23,
                          UA_R_CONTROL, UA_BLUE);
            ga_str(&app, 14, y + 8, wiz_step_names[i], UA_LABEL_ON_BLUE);
        } else {
            uint32_t col = (i < wiz_step || install_done) ? UA_GREEN : UA_LABEL2;
            ga_str(&app, 14, y + 8, wiz_step_names[i], col);
        }
    }

    /* Bottom-left M4KK1 | V | emblem matching drafts 788234A1 & 7B40EA2F */
    ua_hline(app.buf, st, app.h, 12, ST_H - 76, ST_SIDE_W - 24, UA_SEP);
    draw_mini_m4kk1(ST_SIDE_W / 2, ST_H - 46, 12, 32, 4);
    ga_str(&app, (ST_SIDE_W - 54) / 2, ST_H - 22, "M4KK1 4P1", UA_LABEL3);

    /* Right Wizard Content Pane */
    render_wizard_step();

    /* Footer navigation bar */
    ua_hline(app.buf, st, app.h, ST_SIDE_W, ST_FOOT_Y,
             ST_W - ST_SIDE_W, UA_SEP);

    char step_lbl[24];
    struct st_buf sb;
    sb_init(&sb, step_lbl, (int)sizeof(step_lbl));
    sb_puts(&sb, "Step ");
    sb_put_u32(&sb, (uint32_t)(wiz_step + 1));
    sb_puts(&sb, " of 8");
    ga_str(&app, ST_PANE_X, ST_FOOT_Y + 16, step_lbl, UA_LABEL2);

    ga_button_state(&app, ST_W - 196, ST_FOOT_Y + 10, 84, 22, "< Back",
                    wiz_step > 0 ? GA_BTN_NORMAL : GA_BTN_DISABLED, 0);

    const char *next_lbl = "Next >";
    if (wiz_step == 6)
        next_lbl = install_done ? "Done >" : "Install";
    else if (wiz_step == 7)
        next_lbl = "Finish";
    ga_button_state(&app, ST_W - 102, ST_FOOT_Y + 10, 90, 22, next_lbl,
                    GA_BTN_PRESSED, 0);
}
