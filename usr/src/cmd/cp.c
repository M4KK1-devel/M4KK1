/*
 * M4KK1 4P1 - cp.c
 * Description: cp command - copy files and directory trees
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

#define CP_CHUNK     32
#define CP_MAX_DEPTH 24

static int cp_recursive;    /* -r/-R: copy directories */

static int cp_file(const char *src, const char *dst)
{
    char buf[512];
    int sfd, dfd, n;

    sfd = musr_sc_open(src, O_RDONLY);
    if (sfd < 0) {
        c_red();
        out_puts("cp: ");
        out_puts(src);
        out_puts(": not found\n");
        c_rst();
        return -1;
    }
    dfd = musr_sc_open(dst, O_CREAT | O_WRONLY | O_TRUNC);
    if (dfd < 0) {
        c_red();
        out_puts("cp: ");
        out_puts(dst);
        out_puts(": cannot create\n");
        c_rst();
        musr_sc_close(sfd);
        return -1;
    }
    while ((n = musr_sc_read(sfd, buf, 512)) > 0) {
        if (musr_sc_write(dfd, buf, n) < 0) {
            c_red();
            out_puts("cp: ");
            out_puts(dst);
            out_puts(": write failed\n");
            c_rst();
            musr_sc_close(sfd);
            musr_sc_close(dfd);
            return -1;
        }
    }
    musr_sc_close(sfd);
    musr_sc_close(dfd);
    return 0;
}

/* Copy a directory tree.  The source cursor stays open for the whole
 * walk -- copying never mutates the source, so unlike rm there is no
 * reason to restart the scan and every entry is visited once. */
static int cp_tree(const char *src, const char *dst, int depth)
{
    struct dirent buf[CP_CHUNK];
    char cs[256], cd[256];
    int fd, n;

    if (depth > CP_MAX_DEPTH) {
        c_red();
        out_puts("cp: ");
        out_puts(src);
        out_puts(": tree too deep\n");
        c_rst();
        return -1;
    }
    if (musr_sc_mkdir(dst) < 0 && !musr_is_dir(dst)) {
        c_red();
        out_puts("cp: ");
        out_puts(dst);
        out_puts(": cannot create directory\n");
        c_rst();
        return -1;
    }

    fd = musr_sc_open(src, O_RDONLY);
    if (fd < 0) {
        c_red();
        out_puts("cp: ");
        out_puts(src);
        out_puts(": not found\n");
        c_rst();
        return -1;
    }
    while ((n = musr_sc_getdents(fd, buf, CP_CHUNK)) > 0) {
        for (int i = 0; i < n; i++) {
            if (buf[i].name[0] == '.' &&
                (buf[i].name[1] == 0 ||
                 (buf[i].name[1] == '.' && buf[i].name[2] == 0)))
                continue;
            if (musr_path_join(cs, 256, src, buf[i].name) < 0 ||
                musr_path_join(cd, 256, dst, buf[i].name) < 0) {
                c_red();
                out_puts("cp: path too long under ");
                out_puts(src);
                out_puts("\n");
                c_rst();
                musr_sc_close(fd);
                return -1;
            }
            if (musr_is_dir(cs)) {
                if (cp_tree(cs, cd, depth + 1) < 0) {
                    musr_sc_close(fd);
                    return -1;
                }
            } else if (cp_file(cs, cd) < 0) {
                musr_sc_close(fd);
                return -1;
            }
        }
    }
    musr_sc_close(fd);
    return 0;
}

/**
 * musr_cmd_cp - Copy files or directory trees
 * @ac: argument count
 * @av: argument vector
 *
 * cp [-r] src... dst
 * Several sources are allowed when dst is a directory.  A directory
 * source needs -r and is recreated recursively, file by file.
 *
 * Return: void
 */
void musr_cmd_cp(int ac, char **av)
{
    const char *src[32];
    const char *dstarg;
    char sabs[256], dabs[256], target[256];
    int nsrc = 0, dest_is_dir;

    cp_recursive = 0;

    for (int i = 1; i < ac; i++) {
        const char *a = av[i];
        if (a[0] == '-' && a[1] != 0) {
            for (int k = 1; a[k]; k++) {
                if (a[k] == 'r' || a[k] == 'R') {
                    cp_recursive = 1;
                } else {
                    c_red();
                    out_puts("cp: unknown option -");
                    out_putc(a[k]);
                    out_puts("\n");
                    c_rst();
                    out_puts("usage: cp [-r] src... dst\n");
                    return;
                }
            }
        } else if (nsrc < 32) {
            src[nsrc++] = a;
        }
    }

    if (nsrc < 2) {
        out_puts("usage: cp [-r] src... dst\n");
        return;
    }
    dstarg = src[--nsrc];

    cwd_to_abs(dstarg, dabs, 256);
    dest_is_dir = musr_is_dir(dabs);
    if (nsrc > 1 && !dest_is_dir) {
        c_red();
        out_puts("cp: ");
        out_puts(dstarg);
        out_puts(": not a directory\n");
        c_rst();
        return;
    }

    for (int i = 0; i < nsrc; i++) {
        cwd_to_abs(src[i], sabs, 256);
        if (dest_is_dir) {
            if (musr_path_join(target, 256, dabs,
                               musr_basename(src[i])) < 0) {
                c_red();
                out_puts("cp: path too long\n");
                c_rst();
                return;
            }
        } else {
            musr_strncpy(target, dabs, sizeof(target));
        }

        if (musr_is_dir(sabs)) {
            if (!cp_recursive) {
                c_red();
                out_puts("cp: ");
                out_puts(src[i]);
                out_puts(": is a directory (use -r)\n");
                c_rst();
                continue;
            }
            cp_tree(sabs, target, 0);
        } else {
            cp_file(sabs, target);
        }
    }
}
