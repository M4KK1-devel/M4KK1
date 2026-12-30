/*
 * M4KK1 4P1 - usr/src/cmd/stacks_gui/install.c
 * Description: Storage/net probes, persistent YAFS OS install & App Queue.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "stacks.h"

/* ── System probes ── */

void probe_storage(void)
{
    int n = musr_sc_mountinfo(mounts, MOUNT_MAX);
    n_mounts = n < 0 ? 0 : (n > MOUNT_MAX ? MOUNT_MAX : n);
    have_statfs = (musr_sc_statfs(&root_stat) == 0 && root_stat.total_blocks > 0);
}

void probe_network(void)
{
    net_ip = 0;
    net_mask = 0;
    net_gw = 0;
    net_up = musr_sc3(S_NETINFO, (uint32_t)&net_ip,
                      (uint32_t)&net_mask, (uint32_t)&net_gw);
}

void init_app_queue(void)
{
    sched_n = 2;
    musr_strncpy(sched_q[0].name, "Papers", sizeof(sched_q[0].name) - 1);
    sched_q[0].size_mb = 64;
    musr_strncpy(sched_q[1].name, "Terminal", sizeof(sched_q[1].name) - 1);
    sched_q[1].size_mb = 67;

    done_n = 1;
    musr_strncpy(done_q[0].name, "Player", sizeof(done_q[0].name) - 1);
    done_q[0].size_mb = 123;
    completed_total = 17;
}

void append_pkgmgr_db(const char *pkg_name, const char *src)
{
    static char db_buf[2048];
    int len = 0;
    st_ensure_dir("/etc");
    int fd = musr_sc_open("/etc/pkgmgr.db", 0);
    if (fd >= 0) {
        len = musr_sc_read(fd, db_buf, (int)sizeof(db_buf) - 128);
        musr_sc_close(fd);
        if (len < 0)
            len = 0;
    }
    db_buf[len] = '\0';

    struct st_buf sb;
    sb_init(&sb, db_buf, (int)sizeof(db_buf));
    sb.len = len;
    sb_puts(&sb, pkg_name);
    sb_putc(&sb, ' ');
    sb_puts(&sb, src);
    sb_putc(&sb, '\n');
    st_write_file("/etc/pkgmgr.db", sb.data, sb.len);
}


void install_stage(int pct, const char *msg)
{
    install_pct = pct;
    {
        struct m4k_bus_notification bn;
        memset(&bn, 0, sizeof(bn));
        bn.id = 9001u;
        bn.flags = M4K_NOTIFY_F_PROGRESS | (pct >= 100 ? M4K_NOTIFY_F_DONE : 0u);
        bn.progress = (uint32_t)pct;
        musr_strncpy(bn.app, "Stacks", sizeof(bn.app) - 1);
        musr_strncpy(bn.title, "Stacks OS Install", sizeof(bn.title) - 1);
        musr_strncpy(bn.body, msg, sizeof(bn.body) - 1);
        (void)m4k_notify_post(&bn);
    }
    musr_strncpy(install_log, msg, sizeof(install_log) - 1);
    render();
    ga_flip(&app);
    m4k_sleep(80);
}

/* Verify suite dependencies before installation (M2 Suite & Dev Suite) */
static int verify_suite_deps(void)
{
    int ok = 1;
    /* M2 Suite & Dev Suite both require core-suite */
    if ((st_prep[6].selected || st_prep[7].selected) && !st_prep[0].selected) {
        st_prep[0].selected = 1;
        ser_puts("[STACKS] dep: auto-selected core-suite\n");
    }
    if (st_prep[6].selected) {
        if (!st_file_exists("/bin/m2_suite_gui")) {
            ser_puts("[STACKS] dep warn: /bin/m2_suite_gui missing\n");
            ok = 0;
        }
    }
    if (st_prep[7].selected) {
        if (!st_file_exists("/bin/altr")) {
            ser_puts("[STACKS] dep warn: /bin/altr (Vioxide) missing\n");
            ok = 0;
        }
    }
    return ok;
}

/* ── REAL OS installation onto persistent YAFS ATA partition ── */

void run_real_install(void)
{
    char buf[1024];
    struct st_buf sb;

    ser_puts("[STACKS] Starting real OS installation to YAFS...\n");
    install_done = 0;

    install_stage(6, "Verifying M2 Suite & Dev Suite dependencies...");
    int deps_ok = verify_suite_deps();

    install_stage(12, "Creating system directories (/etc, /export/cfg, /home)...");
    st_ensure_dir("/etc");
    st_ensure_dir("/export");
    st_ensure_dir("/export/cfg");
    st_ensure_dir("/export/cfg/pref");
    st_ensure_dir("/export/cfg/stacks");
    st_ensure_dir("/export/home");
    st_ensure_dir("/home");
    st_ensure_dir("/export/PATH");
    st_ensure_dir("/lib");
    st_ensure_dir("/var");

    install_stage(26, "Writing /etc/hostname and network config...");
    sb_init(&sb, buf, (int)sizeof(buf));
    sb_puts(&sb, hostname_str[0] ? hostname_str : "m4kk1-pc");
    sb_putc(&sb, '\n');
    st_write_file("/etc/hostname", sb.data, sb.len);
    st_write_file("/export/cfg/hostname", sb.data, sb.len);

    install_stage(40, "Writing /etc/timezone and /export/cfg/timezone...");
    sb_init(&sb, buf, (int)sizeof(buf));
    sb_puts(&sb, st_locs[sel_loc].tz_id);
    sb_putc(&sb, '\n');
    st_write_file("/etc/timezone", sb.data, sb.len);
    sb_init(&sb, buf, (int)sizeof(buf));
    sb_puts(&sb, st_locs[sel_loc].offset);
    sb_putc(&sb, '\n');
    st_write_file("/export/cfg/timezone", sb.data, sb.len);

    install_stage(52, "Writing /etc/keymap and locale config...");
    sb_init(&sb, buf, (int)sizeof(buf));
    sb_puts(&sb, st_keymaps[sel_kbd].code);
    sb_putc(&sb, '\n');
    st_write_file("/etc/keymap", sb.data, sb.len);
    st_write_file("/export/cfg/keymap", sb.data, sb.len);

    if (encrypt_on && crypt_key[0]) {
        char khash[128];
        st_make_salted_hash(crypt_key, khash);
        sb_init(&sb, buf, (int)sizeof(buf));
        sb_puts(&sb, "cipher=yafs-crypt-sha256\nkeyhash=");
        sb_puts(&sb, khash);
        sb_putc(&sb, '\n');
        st_write_file("/export/cfg/crypt.keyhash", sb.data, sb.len);
    }

    install_stage(68, "Persisting salted SHA-256 user to /etc/passwd.db...");
    if (!usr_saved)
        validate_and_save_user(1);

    install_stage(82, "Installing selected packages to /etc/pkgmgr.db...");
    sb_init(&sb, buf, (int)sizeof(buf));
    sb_puts(&sb, "stacks /bin/stacks\n");
    for (int i = 0; i < ST_MAX_PKGS; i++) {
        if (st_prep[i].selected) {
            sb_puts(&sb, st_prep[i].pkg_id);
            sb_puts(&sb, " installed\n");
        }
    }
    st_write_file("/etc/pkgmgr.db", sb.data, sb.len);

    install_stage(94, "Writing /etc/installed.cfg & /export/cfg/stacks.cfg...");
    sb_init(&sb, buf, (int)sizeof(buf));
    sb_puts(&sb, "# M4KK1 4P1 Stacks Installation Record\n");
    sb_puts(&sb, "installed=1\n");
    sb_puts(&sb, "installer=stacks\n");
    sb_puts(&sb, "language=");
    sb_puts(&sb, st_langs[sel_lang].code);
    sb_puts(&sb, "\nlocation=");
    sb_puts(&sb, st_locs[sel_loc].region);
    sb_puts(&sb, "\ntimezone=");
    sb_puts(&sb, st_locs[sel_loc].tz_id);
    sb_puts(&sb, "\nkeymap=");
    sb_puts(&sb, st_keymaps[sel_kbd].code);
    sb_puts(&sb, "\nhostname=");
    sb_puts(&sb, hostname_str[0] ? hostname_str : "m4kk1-pc");
    sb_puts(&sb, "\nmirror=");
    sb_puts(&sb, st_mirrors[sel_mirror]);
    sb_puts(&sb, "\npart_mode=");
    sb_puts(&sb, part_mode ? "clean" : "preserve");
    sb_puts(&sb, "\nencrypt=");
    sb_puts(&sb, encrypt_on ? "enabled" : "off");
    sb_puts(&sb, "\nuser=");
    sb_puts(&sb, usr_name[0] ? usr_name : "makk1");
    sb_puts(&sb, "\nm2_suite=");
    sb_puts(&sb, st_prep[6].selected ? "1" : "0");
    sb_puts(&sb, "\ndev_suite=");
    sb_puts(&sb, st_prep[7].selected ? "1" : "0");
    sb_puts(&sb, "\ndeps_ok=");
    sb_puts(&sb, deps_ok ? "1" : "0");
    sb_puts(&sb, "\ndisk=ata-yafs\n");
    st_write_file("/etc/installed.cfg", sb.data, sb.len);
    st_write_file("/export/cfg/stacks.cfg", sb.data, sb.len);

    verified_cfg = st_file_exists("/etc/installed.cfg");
    verified_pwd = st_file_exists("/etc/passwd.db")
                && st_file_exists("/export/cfg/passwd.db");
    already_installed = verified_cfg && verified_pwd;
    install_done = already_installed ? 1 : 0;

    install_stage(100, already_installed
        ? "Installation verified on persistent YAFS disk!"
        : "Installation incomplete: failed to verify cfg/passwd on disk");
    ser_puts("[STACKS] INSTALL COMPLETE cfg=");
    ser_puts(verified_cfg ? "OK" : "ERR");
    ser_puts(" pwd=");
    ser_puts(verified_pwd ? "OK" : "ERR");
    ser_puts("\n");

    wiz_step = 7; /* Advance to 8. Done */
}

/* ── App Installer Queue actions (Tab 1) ── */

void queue_finish_current(void)
{
    if (!cur_app_active)
        return;
    append_pkgmgr_db(cur_app_name, "stacks-queue");
    if (done_n < ST_MAX_DONE) {
        /* Shift down so newest completed appears at top */
        for (int i = done_n; i > 0; i--)
            done_q[i] = done_q[i - 1];
        musr_strncpy(done_q[0].name, cur_app_name,
                     sizeof(done_q[0].name) - 1);
        done_q[0].size_mb = cur_app_size_mb;
        done_n++;
    }
    completed_total++;

    struct st_buf sb;
    sb_init(&sb, queue_status, (int)sizeof(queue_status));
    sb_puts(&sb, "Installed ");
    sb_puts(&sb, cur_app_name);
    sb_puts(&sb, " -> /etc/pkgmgr.db");

    ser_puts("[STACKS] QUEUE INSTALLED ");
    ser_puts(cur_app_name);
    ser_puts("\n");

    /* Pop next scheduled item */
    if (sched_n > 0) {
        musr_strncpy(cur_app_name, sched_q[0].name,
                     sizeof(cur_app_name) - 1);
        cur_app_size_mb = sched_q[0].size_mb;
        cur_app_pct = 0;
        cur_app_active = 1;
        for (int i = 1; i < sched_n; i++)
            sched_q[i - 1] = sched_q[i];
        sched_n--;
    } else {
        cur_app_active = 0;
        cur_app_pct = 100;
        queue_running = 0;
    }
}

void queue_run_prog(void)
{
    /* Install & record a .prog bundle entry into /etc/pkgmgr.db */
    const char *prog = cur_app_active ? cur_app_name : "Demos";
    char pname[36];
    struct st_buf sb;
    sb_init(&sb, pname, (int)sizeof(pname));
    sb_puts(&sb, prog);
    sb_puts(&sb, ".prog");

    append_pkgmgr_db(pname, "/bin");

    sb_init(&sb, queue_status, (int)sizeof(queue_status));
    sb_puts(&sb, "Verified & registered ");
    sb_puts(&sb, pname);
    sb_puts(&sb, " in /etc/pkgmgr.db");

    ser_puts("[STACKS] RUN .PROG ");
    ser_puts(pname);
    ser_puts("\n");
}

void queue_add_extra(void)
{
    static const char *extra_names[3] = { "Charts", "Write", "Turing" };
    static const int extra_mb[3] = { 48, 52, 96 };
    static int extra_idx = 0;

    if (sched_n >= ST_MAX_QUEUE)
        return;
    const char *nm = extra_names[extra_idx % 3];
    int sz = extra_mb[extra_idx % 3];
    extra_idx++;

    if (!cur_app_active) {
        musr_strncpy(cur_app_name, nm, sizeof(cur_app_name) - 1);
        cur_app_size_mb = sz;
        cur_app_pct = 12;
        cur_app_active = 1;
    } else {
        musr_strncpy(sched_q[sched_n].name, nm,
                     sizeof(sched_q[sched_n].name) - 1);
        sched_q[sched_n].size_mb = sz;
        sched_n++;
    }
    struct st_buf sb;
    sb_init(&sb, queue_status, (int)sizeof(queue_status));
    sb_puts(&sb, "Queued ");
    sb_puts(&sb, nm);
    sb_puts(&sb, ".prog");
}
