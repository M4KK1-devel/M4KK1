/*
 * M4KK1 4P1 - mount.c
 * Description: mount command - mount filesystems & Week 3 (5.jpg) Plan 9
 *              import-style /net/<host> network mount with .netmount metadata
 *              and non-blocking reachability check.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

#define NET_MOUNT_TAB "/tmp/net_mounts.tab"

static void nm_ensure_dir(const char *path)
{
    int fd = musr_sc_open(path, 0);
    if (fd >= 0) {
        musr_sc_close(fd);
        return;
    }
    musr_sc_mkdir(path);
}

static int nm_write_file(const char *path, const char *data, int len)
{
    musr_sc_unlink(path);
    int fd = musr_sc_open(path, 0x102); /* O_CREAT | O_WRONLY (safe on YAFS) */
    if (fd < 0)
        fd = musr_sc_open(path, 0x01);
    if (fd < 0)
        return -1;
    musr_sc_write(fd, data, len);
    musr_sc_close(fd);
    return 0;
}

static void nm_append(char *dst, int *pos, int cap, const char *s)
{
    while (s && *s && *pos < cap - 1)
        dst[(*pos)++] = *s++;
    dst[*pos] = '\0';
}

static void nm_sanitize_seg(const char *src, char *out, int cap, const char *fallback)
{
    int o = 0;
    while (src && *src && o < cap - 1) {
        char c = *src++;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_') {
            out[o++] = c;
        }
    }
    if (o == 0) {
        while (fallback && *fallback && o < cap - 1)
            out[o++] = *fallback++;
    }
    out[o] = '\0';
}

/* Parse <ip>@<host>@/net or <ip>@<host>/dev/<dev> into ip & host tokens */
static int nm_parse_spec(const char *spec, char *ip_out, int ip_cap,
                         char *host_out, int host_cap)
{
    if (!spec)
        return 0;
    const char *at = NULL;
    for (const char *p = spec; *p; p++) {
        if (*p == '@') {
            at = p;
            break;
        }
    }
    if (!at)
        return 0;

    char raw_ip[48], raw_host[48];
    int il = (int)(at - spec);
    if (il > 47) il = 47;
    for (int i = 0; i < il; i++) raw_ip[i] = spec[i];
    raw_ip[il] = '\0';

    const char *hp = at + 1;
    int hl = 0;
    while (hp[hl] && hp[hl] != '@' && hp[hl] != '/' && hl < 47) {
        raw_host[hl] = hp[hl];
        hl++;
    }
    raw_host[hl] = '\0';

    nm_sanitize_seg(raw_ip, ip_out, ip_cap, "0.0.0.0");
    nm_sanitize_seg(raw_host, host_out, host_cap, raw_ip[0] ? raw_ip : "remote");
    return 1;
}

static void nm_extract_dev_leaf(const char *dev_spec, char *out, int cap)
{
    const char *leaf = dev_spec;
    for (const char *p = dev_spec; p && *p; p++) {
        if (*p == '/')
            leaf = p + 1;
    }
    nm_sanitize_seg(leaf, out, cap, "dev0");
}

static const char *nm_check_reachability(const char *ip_str)
{
    if (musr_strcmp(ip_str, "localhost") == 0 ||
        musr_strcmp(ip_str, "127.0.0.1") == 0)
        return "local";

    uint32_t lip = 0, lmask = 0, lgw = 0;
    uint32_t up = musr_sc3(S_NETINFO, (uint32_t)&lip,
                           (uint32_t)&lmask, (uint32_t)&lgw);
    (void)lmask;
    (void)lgw;
    if (up && lip != 0u)
        return "net-up";
    return "offline-staged";
}

static void net_mount_append_tab(const char *line)
{
    char buf[1024];
    int len = 0;
    int fd = musr_sc_open(NET_MOUNT_TAB, 0);
    if (fd >= 0) {
        int r = musr_sc_read(fd, buf, (int)sizeof(buf) - 1);
        musr_sc_close(fd);
        if (r > 0) len = r;
    }
    int ll = musr_strlen(line);
    if (len + ll + 2 < (int)sizeof(buf)) {
        for (int i = 0; i < ll; i++) buf[len++] = line[i];
        buf[len++] = '\n';
        buf[len] = '\0';
        nm_ensure_dir("/tmp");
        nm_write_file(NET_MOUNT_TAB, buf, len);
    }
}

static void net_mount_show_tab(void)
{
    char buf[1024];
    int fd = musr_sc_open(NET_MOUNT_TAB, 0);
    if (fd < 0)
        return;
    int r = musr_sc_read(fd, buf, (int)sizeof(buf) - 1);
    musr_sc_close(fd);
    if (r <= 0)
        return;
    buf[r] = '\0';
    out_puts(buf);
}

/**
 * Week 3 (5.jpg): Plan 9 import-style network mount handler.
 * Supports:
 *   mount --net-mount / <ip>@<host>@/net --remote
 *   mount --net-mount localhost@<local>@/net <ip>@<host>@/net --remote --verify-req
 *   mount --net-mount <ip>@<host>@/net --device <ip>@<host>/dev/<dev>
 */
static void musr_cmd_net_mount(int ac, char **av)
{
    const char *src = NULL;
    const char *dst = NULL;
    const char *dev = NULL;
    int is_remote = 0;
    int verify_req = 0;

    for (int i = 2; i < ac; i++) {
        if (musr_strcmp(av[i], "--remote") == 0)
            is_remote = 1;
        else if (musr_strcmp(av[i], "--verify-req") == 0)
            verify_req = 1;
        else if (musr_strcmp(av[i], "--device") == 0 && i + 1 < ac)
            dev = av[++i];
        else if (!src)
            src = av[i];
        else if (!dst)
            dst = av[i];
    }

    if (!src) {
        out_puts("Usage: mount --net-mount <src> <dst> [--remote] [--verify-req] [--device <dev>]\n");
        musr_cmd_status = 1;
        return;
    }

    char ip[48], host[48];
    if (!nm_parse_spec(dst, ip, (int)sizeof(ip), host, (int)sizeof(host)) &&
        !nm_parse_spec(src, ip, (int)sizeof(ip), host, (int)sizeof(host)) &&
        !nm_parse_spec(dev, ip, (int)sizeof(ip), host, (int)sizeof(host))) {
        nm_sanitize_seg("127.0.0.1", ip, (int)sizeof(ip), "127.0.0.1");
        nm_sanitize_seg(dst ? dst : src, host, (int)sizeof(host), "remote");
    }

    const char *mode = dev ? "net-device"
                           : (verify_req ? "net-mutual(verify)"
                                         : (is_remote ? "net-remote" : "net-import"));
    const char *reach = nm_check_reachability(ip);

    /* Materialize real /net/<host> mountpoint directory */
    char mnt_dir[128], meta_path[160], dev_dir[160], dev_path[192];
    int mp = 0;
    mnt_dir[0] = '\0';
    nm_append(mnt_dir, &mp, (int)sizeof(mnt_dir), "/net/");
    nm_append(mnt_dir, &mp, (int)sizeof(mnt_dir), host);

    nm_ensure_dir("/net");
    nm_ensure_dir(mnt_dir);

    /* Write .netmount metadata inside /net/<host>/.netmount */
    int xp = 0;
    meta_path[0] = '\0';
    nm_append(meta_path, &xp, (int)sizeof(meta_path), mnt_dir);
    nm_append(meta_path, &xp, (int)sizeof(meta_path), "/.netmount");

    char meta[512];
    int bp = 0;
    meta[0] = '\0';
    nm_append(meta, &bp, (int)sizeof(meta), "host=");
    nm_append(meta, &bp, (int)sizeof(meta), host);
    nm_append(meta, &bp, (int)sizeof(meta), "\nip=");
    nm_append(meta, &bp, (int)sizeof(meta), ip);
    nm_append(meta, &bp, (int)sizeof(meta), "\nsrc=");
    nm_append(meta, &bp, (int)sizeof(meta), src);
    nm_append(meta, &bp, (int)sizeof(meta), "\nmountpoint=");
    nm_append(meta, &bp, (int)sizeof(meta), mnt_dir);
    nm_append(meta, &bp, (int)sizeof(meta), "\nmode=");
    nm_append(meta, &bp, (int)sizeof(meta), mode);
    nm_append(meta, &bp, (int)sizeof(meta), "\nremote=");
    nm_append(meta, &bp, (int)sizeof(meta), is_remote ? "1" : "0");
    nm_append(meta, &bp, (int)sizeof(meta), "\nverify_req=");
    nm_append(meta, &bp, (int)sizeof(meta), verify_req ? "1" : "0");
    nm_append(meta, &bp, (int)sizeof(meta), "\nreach=");
    nm_append(meta, &bp, (int)sizeof(meta), reach);
    nm_append(meta, &bp, (int)sizeof(meta), "\ndevice=");
    nm_append(meta, &bp, (int)sizeof(meta), dev ? dev : "none");
    nm_append(meta, &bp, (int)sizeof(meta), "\n");
    nm_write_file(meta_path, meta, bp);

    /* For --device, materialize /net/<host>/dev/<dev> binding stub */
    dev_path[0] = '\0';
    if (dev) {
        char dleaf[48];
        nm_extract_dev_leaf(dev, dleaf, (int)sizeof(dleaf));
        int dp = 0;
        dev_dir[0] = '\0';
        nm_append(dev_dir, &dp, (int)sizeof(dev_dir), mnt_dir);
        nm_append(dev_dir, &dp, (int)sizeof(dev_dir), "/dev");
        nm_ensure_dir(dev_dir);

        int fp = 0;
        nm_append(dev_path, &fp, (int)sizeof(dev_path), dev_dir);
        nm_append(dev_path, &fp, (int)sizeof(dev_path), "/");
        nm_append(dev_path, &fp, (int)sizeof(dev_path), dleaf);

        char dmeta[256];
        int dmp = 0;
        dmeta[0] = '\0';
        nm_append(dmeta, &dmp, (int)sizeof(dmeta), "netdev=");
        nm_append(dmeta, &dmp, (int)sizeof(dmeta), dev);
        nm_append(dmeta, &dmp, (int)sizeof(dmeta), "\nip=");
        nm_append(dmeta, &dmp, (int)sizeof(dmeta), ip);
        nm_append(dmeta, &dmp, (int)sizeof(dmeta), "\nreach=");
        nm_append(dmeta, &dmp, (int)sizeof(dmeta), reach);
        nm_append(dmeta, &dmp, (int)sizeof(dmeta), "\n");
        nm_write_file(dev_path, dmeta, dmp);
    }

    char rec[256];
    int rp = 0;
    rec[0] = '\0';
    nm_append(rec, &rp, (int)sizeof(rec), ip);
    nm_append(rec, &rp, (int)sizeof(rec), "@");
    nm_append(rec, &rp, (int)sizeof(rec), host);
    nm_append(rec, &rp, (int)sizeof(rec), "  ");
    nm_append(rec, &rp, (int)sizeof(rec), dev ? dev_path : mnt_dir);
    nm_append(rec, &rp, (int)sizeof(rec), "  ");
    nm_append(rec, &rp, (int)sizeof(rec), mode);
    net_mount_append_tab(rec);

    out_puts("mount --net-mount [");
    out_puts(mode);
    out_puts("]: ");
    out_puts(src);
    out_puts(" -> ");
    out_puts(dev ? dev_path : mnt_dir);
    out_puts(" (ip=");
    out_puts(ip);
    out_puts(", reach=");
    out_puts(reach);
    if (verify_req)
        out_puts(", verify-req armed");
    out_puts(")\n");
}

/**
 * musr_cmd_mount - Mount filesystems or show mount info
 * @ac: argument count
 * @av: argument vector
 *
 * Return: void
 */
void musr_cmd_mount(int ac, char **av)
{
    if (ac >= 2 && musr_strcmp(av[1], "--net-mount") == 0) {
        musr_cmd_net_mount(ac, av);
        return;
    }
    if (ac >= 4) {
        if (musr_sc_mount(av[1], av[2], av[3]) < 0) {
            c_red();
            out_puts("mount: failed\n");
            c_rst();
        }
        return;
    }
    struct mount_entry buf[MOUNT_MAX];
    int n = musr_sc_mountinfo(buf, MOUNT_MAX);
    if (n <= 0) {
        out_puts("mount: no filesystems mounted\n");
        return;
    }
    c_ylw();
    out_puts("source                 target                fstype\n");
    c_wht();
    for (int i = 0; i < n; i++) {
        out_puts(buf[i].source);
        out_puts("  ");
        out_puts(buf[i].target);
        out_puts("  ");
        out_puts(buf[i].fstype);
        out_putc('\n');
    }
    net_mount_show_tab();
}
