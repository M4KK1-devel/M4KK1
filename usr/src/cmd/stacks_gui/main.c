/*
 * M4KK1 4P1 - usr/src/cmd/stacks_gui/main.c
 * Description: Stacks state definitions, input dispatch & entry point.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "stacks.h"

int out_fd = 1;
char cwd[256] = "/";

struct ga_app app = {
    .w = ST_W, .h = ST_H,
    .mb_addr = ST_MB_ADDR, .mb_magic = ST_MB_MAGIC,
    .title = "Stacks",
};


const char *wiz_step_names[ST_WIZ_STEPS] = {
    "1. Language",
    "2. Location",
    "3. Keyboard",
    "4. Partition",
    "5. Net & Mirrors",
    "6. User",
    "7. Install",
    "8. Done"
};


const struct st_lang_def st_langs[ST_MAX_LANGS] = {
    { "English (United States)",  "en_US.UTF-8" },
    { "Chinese (Simplified)",     "zh_CN.UTF-8" },
    { "Japanese (Japan)",         "ja_JP.UTF-8" },
    { "German (Germany)",         "de_DE.UTF-8" },
    { "French (France)",          "fr_FR.UTF-8" }
};


const struct st_loc_def st_locs[ST_MAX_LOCS] = {
    { "Asia, Shanghai",      "Asia/Shanghai",      "+0800", 284, 52 },
    { "Asia, Tokyo",         "Asia/Tokyo",         "+0900", 306, 48 },
    { "Europe, London",      "Europe/London",      "+0000", 176, 36 },
    { "America, New York",   "America/New_York",   "-0500",  98, 46 },
    { "America, Los Angeles","America/Los_Angeles","-0800",  54, 50 },
    { "UTC (Universal)",     "UTC",                "+0000", 180, 64 }
};


const struct st_kbd_def st_keymaps[ST_MAX_KEYMAPS] = {
    { "US QWERTY (Standard)",      "us",      "QWERTYUIOP" },
    { "US International",          "us-intl", "QWERTYUIOP" },
    { "UK English (ISO)",          "uk",      "QWERTYUIOP" },
    { "German QWERTZ",             "de",      "QWERTZUIOP" },
    { "French AZERTY",             "fr",      "AZERTYUIOP" }
};

const char *st_mirrors[ST_MAX_MIRRORS] = {
    "https://mirror.m4kk1.org/4p1/stable",
    "https://cn-sh.mirror.m4kk1.org/4p1",
    "https://jp-tyo.mirror.m4kk1.org/4p1",
    "local://yafs/export/pkg"
};


struct st_prepkg st_prep[ST_MAX_PKGS] = {
    { "Core (Files/Pref/Term)",  "core-suite",   1 },
    { "Office (Write/Demos)",    "office-suite", 1 },
    { "Turing Web Browser",      "turing",       1 },
    { "Media & Papers",          "media-extras", 1 },
    { "Autonomous & Saves",      "auto-saves",   1 },
    { "QEMU-Forked & Init",      "qemu-init",    1 },
    { "M2 Suite (7 Creative)",   "m2-suite",     1 },
    { "Dev Suite (Vioxide/WT)",  "dev-suite",    1 }
};


char cur_app_name[24] = "Demos";
int cur_app_size_mb = 64;
int cur_app_pct = 67;       /* manuscript: "Now installing: Demos 67%" */
int cur_app_active = 1;     /* 1 = has active install item */
int queue_running = 0;      /* 1 = actively stepping install queue */

struct st_qitem sched_q[ST_MAX_QUEUE];
int sched_n = 0;
int sched_scroll = 0;

struct st_qitem done_q[ST_MAX_DONE];
int done_n = 0;
int done_scroll = 0;
int completed_total = 17;   /* manuscript: "Completed: (17)" */
char queue_status[64] = "Ready - click Install Queued or Run .prog";

/* ── Wizard & System State ── */

int mode_tab = 0;           /* 0 = OS Install Wizard, 1 = App Queue */
int wiz_step = 0;           /* 0..7 */

int sel_lang = 0;           /* default English */
int sel_loc = 0;            /* default Asia, Shanghai */
int sel_kbd = 0;            /* default US QWERTY */
char kbd_test[32] = "";

struct mount_entry mounts[MOUNT_MAX];
int n_mounts = 0;
struct statfs root_stat;
int have_statfs = 0;
int part_mode = 0;          /* 0 = preserve /export, 1 = clean re-init */
int encrypt_on = 0;
char crypt_key[32] = "";
int crypt_focus = 0;

uint32_t net_up = 0, net_ip = 0, net_mask = 0, net_gw = 0;
int sel_mirror = 0;
char hostname_str[28] = "m4kk1-pc";
int host_focus = 0;

/* Step 6: User account */
char usr_name[28] = "makk1";
char usr_gecos[32] = "M4KK1 User";
char usr_pass[34] = "";
char usr_conf[34] = "";
int usr_admin = 1;
int usr_focus = 2;          /* 0=user, 1=gecos, 2=pass, 3=confirm */
int usr_saved = 0;
char usr_msg[64] = "Enter password and click Create User (or Next)";
int usr_msg_err = 0;

/* Step 7: Install progress */
int install_pct = 0;
int install_done = 0;
int already_installed = 0;
char install_log[64] = "Ready to install M4KK1 onto ATA YAFS partition";
int verified_cfg = 0;
int verified_pwd = 0;


/* ── Click & Keyboard Dispatch ── */

static void wizard_advance(void)
{
    if (wiz_step == 5 && !usr_saved) {
        if (usr_pass[0]) {
            if (validate_and_save_user(0) != 0)
                return;
        }
    }
    if (wiz_step == 6) {
        if (!install_done) {
            run_real_install();
            return;
        }
        wiz_step = 7;
        return;
    }
    if (wiz_step == 7) {
        ser_puts("[STACKS] finish -> exit to desktop\n");
        m4k_exit(0);
    }
    if (wiz_step < ST_WIZ_STEPS - 1) {
        wiz_step++;
        if (wiz_step == 3)
            probe_storage();
        if (wiz_step == 4)
            probe_network();
    }
}

static void handle_click(int lx, int ly)
{
    /* Mode switcher tabs */
    if (ga_in(lx, ly, 10, ST_MODE_Y + 4, 152, 18)) {
        mode_tab = 0;
        return;
    }
    if (ga_in(lx, ly, 170, ST_MODE_Y + 4, 162, 18)) {
        mode_tab = 1;
        return;
    }

    if (mode_tab == 1) {
        int px = 16, py = ST_BODY_Y + 10;
        if (ga_in(lx, ly, px + 12, py + 64, 122, 20)) {
            if (cur_app_active) {
                queue_running = 1;
                musr_strncpy(queue_status, "Installing queued packages...",
                             sizeof(queue_status) - 1);
            }
            return;
        }
        if (ga_in(lx, ly, px + 144, py + 64, 96, 20)) {
            queue_run_prog();
            return;
        }
        if (ga_in(lx, ly, px + 250, py + 64, 104, 20)) {
            queue_add_extra();
            return;
        }
        return;
    }

    /* Sidebar step jump */
    if (lx < ST_SIDE_W && ly >= ST_BODY_Y + 8 && ly < ST_BODY_Y + 8 + ST_WIZ_STEPS * 28) {
        int idx = (ly - (ST_BODY_Y + 8)) / 28;
        if (idx >= 0 && idx < ST_WIZ_STEPS) {
            wiz_step = idx;
            if (wiz_step == 3) probe_storage();
            if (wiz_step == 4) probe_network();
        }
        return;
    }

    /* Footer Back / Next buttons */
    if (ga_in(lx, ly, ST_W - 196, ST_FOOT_Y + 10, 84, 22)) {
        if (wiz_step > 0)
            wiz_step--;
        return;
    }
    if (ga_in(lx, ly, ST_W - 102, ST_FOOT_Y + 10, 90, 22)) {
        wizard_advance();
        return;
    }

    int px = ST_PANE_X;
    int py = ST_BODY_Y + 10;
    int pw = ST_PANE_W;

    if (wiz_step == 0) {
        for (int i = 0; i < ST_MAX_LANGS; i++) {
            if (ga_in(lx, ly, px, py + 34 + i * 36, pw, 28)) {
                sel_lang = i;
                return;
            }
        }
    } else if (wiz_step == 1) {
        /* Map pin click (368x120 map) */
        if (ga_in(lx, ly, px, py + 26, 368, 120)) {
            int best = sel_loc;
            int best_d = 999999;
            for (int i = 0; i < ST_MAX_LOCS; i++) {
                int dx = (lx - px) - st_locs[i].map_x;
                int dy = (ly - (py + 26)) - st_locs[i].map_y;
                int d = dx * dx + dy * dy;
                if (d < best_d) {
                    best_d = d;
                    best = i;
                }
            }
            sel_loc = best;
            return;
        }
        /* Dropdown bar cycles region */
        if (ga_in(lx, ly, px, py + 152, 368, 22)) {
            sel_loc = (sel_loc + 1) % ST_MAX_LOCS;
            return;
        }
        /* 2-column x 3-row region buttons */
        for (int i = 0; i < ST_MAX_LOCS; i++) {
            int bx = px + (i % 2) * 188;
            int by = py + 182 + (i / 2) * 28;
            if (ga_in(lx, ly, bx, by, 180, 22)) {
                sel_loc = i;
                return;
            }
        }
    } else if (wiz_step == 2) {
        for (int i = 0; i < ST_MAX_KEYMAPS; i++) {
            if (ga_in(lx, ly, px, py + 28 + i * 26, pw, 21)) {
                sel_kbd = i;
                return;
            }
        }
    } else if (wiz_step == 3) {
        int rx = px + 190, rw = pw - 200;
        if (ga_in(lx, ly, rx + rw - 68, py + 118, 68, 20)) {
            probe_storage();
            return;
        }
        if (ga_in(lx, ly, px, py + 158, pw, 18)) {
            part_mode = 0;
            return;
        }
        if (ga_in(lx, ly, px, py + 178, pw, 18)) {
            part_mode = 1;
            return;
        }
        if (ga_in(lx, ly, px, py + 202, pw, 18)) {
            encrypt_on = !encrypt_on;
            crypt_focus = encrypt_on;
            return;
        }
        if (ga_in(lx, ly, px + 84, py + 226, pw - 84, 20) && encrypt_on) {
            crypt_focus = 1;
            return;
        }
    } else if (wiz_step == 4) {
        if (ga_in(lx, ly, px + pw - 70, py + 23, 62, 18)) {
            probe_network();
            return;
        }
        if (ga_in(lx, ly, px + 68, py + 84, pw - 68, 22)) {
            host_focus = 1;
            return;
        }
        host_focus = 0;
        for (int i = 0; i < ST_MAX_MIRRORS; i++) {
            if (ga_in(lx, ly, px, py + 132 + i * 26, pw, 22)) {
                sel_mirror = i;
                return;
            }
        }
    } else if (wiz_step == 5) {
        if (ga_in(lx, ly, px + 78, py + 34, pw - 78, 22)) { usr_focus = 0; return; }
        if (ga_in(lx, ly, px + 78, py + 64, pw - 78, 22)) { usr_focus = 1; return; }
        if (ga_in(lx, ly, px + 78, py + 94, pw - 78, 22)) { usr_focus = 2; return; }
        if (ga_in(lx, ly, px + 78, py + 124, pw - 78, 22)) { usr_focus = 3; return; }
        if (ga_in(lx, ly, px, py + 154, pw, 18)) { usr_admin = !usr_admin; return; }
        if (ga_in(lx, ly, px, py + 182, 124, 24)) {
            validate_and_save_user(0);
            return;
        }
    } else if (wiz_step == 6) {
        for (int i = 0; i < ST_MAX_PKGS; i++) {
            int cx = px + (i % 2) * 186;
            int cy = py + 26 + (i / 2) * 20;
            if (ga_in(lx, ly, cx, cy, 182, 18)) {
                st_prep[i].selected = !st_prep[i].selected;
                return;
            }
        }
        if (ga_in(lx, ly, px, py + 220, 136, 24)) {
            run_real_install();
            return;
        }
    } else if (wiz_step == 7) {
        if (ga_in(lx, ly, px, py + 176, 118, 26)) {
            ser_puts("[STACKS] Enter Desktop clicked\n");
            m4k_exit(0);
        }
        if (ga_in(lx, ly, px + 128, py + 176, 110, 26)) {
            ser_puts("[STACKS] Reboot requested\n");
            if (app.shm && app.shm->magic == COPLAND_SHM_MAGIC) {
                app.shm->reboot = 1;
                app.shm->shutdown = 1;
            }
            m4k_exit(0);
        }
        if (ga_in(lx, ly, px + 248, py + 176, 110, 26)) {
            mode_tab = 1;
            return;
        }
    }
}

static void text_edit_key(char *dst, int maxlen, int ch)
{
    int len = ga_strlen(dst);
    if (ch == '\b' || ch == 8 || ch == 127) {
        if (len > 0)
            dst[len - 1] = '\0';
    } else if (ch >= 32 && ch < 127 && len < maxlen - 1) {
        dst[len] = (char)ch;
        dst[len + 1] = '\0';
    }
}

static int handle_key(int ch)
{
    /* Global Escape closes window */
    if (ch == 27) {
        ser_puts("[STACKS] exit\n");
        m4k_exit(0);
    }

    /* Check if currently typing into a text input box */
    int typing_text = 0;
    if (mode_tab == 0) {
        if (wiz_step == 2) typing_text = 1;
        else if (wiz_step == 3 && encrypt_on && crypt_focus) typing_text = 1;
        else if (wiz_step == 4 && host_focus) typing_text = 1;
        else if (wiz_step == 5) typing_text = 1;
    }

    if (ch == '\t') {
        if (mode_tab == 0 && wiz_step == 5) {
            usr_focus = (usr_focus + 1) % 4;
            return 1;
        }
        mode_tab = !mode_tab;
        return 1;
    }

    if (ch == '\r' || ch == '\n') {
        if (mode_tab == 0) {
            wizard_advance();
            return 1;
        } else {
            if (cur_app_active)
                queue_running = 1;
            return 1;
        }
    }

    if (typing_text) {
        if (wiz_step == 2) {
            text_edit_key(kbd_test, sizeof(kbd_test), ch);
            return 1;
        }
        if (wiz_step == 3 && encrypt_on && crypt_focus) {
            text_edit_key(crypt_key, sizeof(crypt_key), ch);
            return 1;
        }
        if (wiz_step == 4 && host_focus) {
            text_edit_key(hostname_str, sizeof(hostname_str), ch);
            return 1;
        }
        if (wiz_step == 5) {
            usr_saved = 0;
            if (usr_focus == 0) text_edit_key(usr_name, sizeof(usr_name), ch);
            else if (usr_focus == 1) text_edit_key(usr_gecos, sizeof(usr_gecos), ch);
            else if (usr_focus == 2) text_edit_key(usr_pass, sizeof(usr_pass), ch);
            else text_edit_key(usr_conf, sizeof(usr_conf), ch);
            return 1;
        }
    }

    /* Non-typing shortcuts */
    if (ch == 'q') {
        ser_puts("[STACKS] exit\n");
        m4k_exit(0);
    }
    if (ch == '[' || ch == ']') {
        mode_tab = !mode_tab;
        return 1;
    }

    if (mode_tab == 1) {
        if (ch == 'i' || ch == 'I') {
            if (cur_app_active)
                queue_running = 1;
            return 1;
        }
        if (ch == 'r' || ch == 'R') {
            queue_run_prog();
            return 1;
        }
        if (ch == '+' || ch == 'a') {
            queue_add_extra();
            return 1;
        }
        return 0;
    }

    /* Wizard step navigation */
    if (ch == ',' && wiz_step > 0) {
        wiz_step--;
        return 1;
    }
    if (ch == '.' && wiz_step < ST_WIZ_STEPS - 1) {
        wiz_step++;
        if (wiz_step == 3) probe_storage();
        if (wiz_step == 4) probe_network();
        return 1;
    }

    if (wiz_step == 0 && ch >= '1' && ch <= '5') {
        sel_lang = ch - '1';
        return 1;
    }
    if (wiz_step == 1 && ch >= '1' && ch <= '6') {
        sel_loc = ch - '1';
        return 1;
    }
    if (wiz_step == 6 && ch >= '1' && ch <= '8') {
        st_prep[ch - '1'].selected = !st_prep[ch - '1'].selected;
        return 1;
    }
    return 0;
}

static int handle_wheel(int lx, int ly, int dz)
{
    if (dz == 0)
        return 0;
    int step = dz > 0 ? 1 : -1;

    if (mode_tab == 1) {
        /* App Installer Queue: scroll Scheduled or Completed list */
        if (ly < ST_BODY_Y + 205) {
            int max_s = sched_n > 3 ? (sched_n - 3) : 0;
            int ns = sched_scroll + step;
            if (ns < 0) ns = 0;
            if (ns > max_s) ns = max_s;
            if (ns != sched_scroll) {
                sched_scroll = ns;
                return 1;
            }
            return 0;
        }
        int max_d = done_n > 3 ? (done_n - 3) : 0;
        int nd = done_scroll + step;
        if (nd < 0) nd = 0;
        if (nd > max_d) nd = max_d;
        if (nd != done_scroll) {
            done_scroll = nd;
            return 1;
        }
        return 0;
    }

    /* Tab 0 (OS Install Wizard) */
    if (lx < ST_SIDE_W) {
        int nw = wiz_step + step;
        if (nw < 0) nw = 0;
        if (nw >= ST_WIZ_STEPS) nw = ST_WIZ_STEPS - 1;
        if (nw != wiz_step) {
            wiz_step = nw;
            if (wiz_step == 3) probe_storage();
            if (wiz_step == 4) probe_network();
            return 1;
        }
        return 0;
    }
    if (wiz_step == 0) {
        int nl = sel_lang + step;
        if (nl < 0) nl = 0;
        if (nl >= ST_MAX_LANGS) nl = ST_MAX_LANGS - 1;
        if (nl != sel_lang) { sel_lang = nl; return 1; }
    } else if (wiz_step == 1) {
        int nl = sel_loc + step;
        if (nl < 0) nl = 0;
        if (nl >= ST_MAX_LOCS) nl = ST_MAX_LOCS - 1;
        if (nl != sel_loc) { sel_loc = nl; return 1; }
    } else if (wiz_step == 2) {
        int nk = sel_kbd + step;
        if (nk < 0) nk = 0;
        if (nk >= ST_MAX_KEYMAPS) nk = ST_MAX_KEYMAPS - 1;
        if (nk != sel_kbd) { sel_kbd = nk; return 1; }
    } else if (wiz_step == 4) {
        int nm = sel_mirror + step;
        if (nm < 0) nm = 0;
        if (nm >= ST_MAX_MIRRORS) nm = ST_MAX_MIRRORS - 1;
        if (nm != sel_mirror) { sel_mirror = nm; return 1; }
    }
    return 0;
}

/* ── Entry Point ── */

void _start(void)
{
    ser_puts("[STACKS] starting (544x390)\n");
    app.buf = ga_surface_pixels(ST_W, ST_H);
    if (ga_init(&app) != 0) {
        ser_puts("[STACKS] copland not ready\n");
        m4k_exit(1);
    }

    ga_bind_source(app);
    already_installed = st_file_exists("/etc/installed.cfg");
    probe_storage();
    probe_network();
    init_app_queue();

    ser_puts("[STACKS] surface ready\n");
    render();
    ga_flip(&app);

    uint32_t prev_btn = 0;

    for (;;) {
        if (ga_dead(&app))
            break;

        int dirty = 0;
        if (ga_theme_changed(&app))
            dirty = 1;

        /* Full 32-bit window-local pointer clicks + wheel via GA_MOUSE_ADDR */
        int32_t mx = 0, my = 0, dz = 0;
        uint32_t mbtn = 0;
        if (ga_mouse_ex(&app, &mx, &my, &mbtn, &dz)) {
            if ((mbtn & 1u) && !(prev_btn & 1u)) {
                handle_click((int)mx, (int)my);
                dirty = 1;
            }
            if (dz != 0 && handle_wheel((int)mx, (int)my, (int)dz))
                dirty = 1;
            prev_btn = mbtn;
        }

        /* Keyboard & legacy mailbox click events */
        int ch;
        int pend = 0, cx = 0;
        while ((ch = ga_getkey(&app)) >= 0) {
            if (pend == 1) { cx = ch; pend = 2; continue; }
            if (pend == 2) {
                handle_click(cx, ch);
                dirty = 1;
                pend = 0;
                continue;
            }
            if (ch == 0xF1 || ch == 0xF2) { pend = 1; continue; }
            if (handle_key(ch))
                dirty = 1;
        }

        /* Live progress tick for App Installer Queue */
        if (queue_running && cur_app_active) {
            cur_app_pct += 11;
            if (cur_app_pct >= 100)
                queue_finish_current();
            dirty = 1;
        }

        if (dirty) {
            render();
            ga_flip(&app);
        }
        m4k_sleep(40);
    }

    m4k_exit(0);
}
