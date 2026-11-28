/*
 * M4KK1 4P1 - rm.c
 * Description: rm command - remove files and directory trees
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

#define RM_CHUNK     32
#define RM_MAX_DEPTH 24     /* guards against a corrupted directory cycle */

static int rm_force;        /* -f: keep going, say nothing */
static int rm_recursive;    /* -r/-R: descend into directories */

static int rm_one(const char *path, int depth);

/* Delete the children of @dir, then the directory itself.
 *
 * The scan deliberately reopens the directory for every entry instead
 * of holding a getdents cursor across deletions: YAFS is a btree, and
 * modifying it while a directory cursor is open makes "which entry
 * comes next" undefined.  Directories here are small, so the O(n^2)
 * restart is the cheap correct answer. */
static int rm_children(const char *dir, int depth)
{
    struct dirent buf[RM_CHUNK];
    char child[256];
    int fd, n, victim;

    if (depth > RM_MAX_DEPTH) {
        c_red();
        out_puts("rm: ");
        out_puts(dir);
        out_puts(": tree too deep\n");
        c_rst();
        return -1;
    }

    for (;;) {
        victim = -1;
        fd = musr_sc_open(dir, O_RDONLY);
        if (fd < 0)
            return -1;
        n = musr_sc_getdents(fd, buf, RM_CHUNK);
        for (int i = 0; i < n; i++) {
            if (buf[i].name[0] == '.' &&
                (buf[i].name[1] == 0 ||
                 (buf[i].name[1] == '.' && buf[i].name[2] == 0)))
                continue;
            victim = i;
            break;
        }
        if (victim < 0) {
            musr_sc_close(fd);
            break;
        }
        if (musr_path_join(child, 256, dir, buf[victim].name) < 0) {
            musr_sc_close(fd);
            c_red();
            out_puts("rm: path too long under ");
            out_puts(dir);
            out_puts("\n");
            c_rst();
            return -1;
        }
        musr_sc_close(fd);
        if (rm_one(child, depth + 1) < 0 && !rm_force)
            return -1;
    }
    return musr_sc_rmdir(dir);
}

/* Remove one path.  A directory requires -r; without it the attempt is
 * refused rather than silently doing nothing (unlink on a directory
 * fails in the kernel, and the old command reported that as a bare
 * "failed"). */
static int rm_one(const char *path, int depth)
{
    if (musr_is_dir(path)) {
        if (!rm_recursive) {
            c_red();
            out_puts("rm: ");
            out_puts(path);
            out_puts(": is a directory (use -r)\n");
            c_rst();
            return -1;
        }
        if (rm_children(path, depth) < 0) {
            if (rm_force)
                return 0;
            return -1;
        }
        return 0;
    }
    if (musr_sc_unlink(path) < 0) {
        if (rm_force)
            return 0;
        c_red();
        out_puts("rm: ");
        out_puts(path);
        out_puts(": cannot remove\n");
        c_rst();
        return -1;
    }
    return 0;
}

/**
 * musr_cmd_rm - Remove files or directory trees
 * @ac: argument count
 * @av: argument vector
 *
 * Options: -r/-R (recursive), -f (ignore missing, no messages).
 * Multiple operands are accepted; one failure does not stop the rest
 * unless it is a failed tree descent.
 *
 * Return: void
 */
void musr_cmd_rm(int ac, char **av)
{
    const char *op[64];
    char abs[256];
    int nop = 0;

    rm_force = 0;
    rm_recursive = 0;

    for (int i = 1; i < ac; i++) {
        const char *a = av[i];
        if (a[0] == '-' && a[1] != 0) {
            for (int k = 1; a[k]; k++) {
                if (a[k] == 'r' || a[k] == 'R')
                    rm_recursive = 1;
                else if (a[k] == 'f')
                    rm_force = 1;
                else {
                    c_red();
                    out_puts("rm: unknown option -");
                    out_putc(a[k]);
                    out_puts("\n");
                    c_rst();
                    out_puts("usage: rm [-rf] path...\n");
                    return;
                }
            }
        } else if (nop < 64) {
            op[nop++] = a;
        }
    }

    if (nop == 0) {
        if (!rm_force)
            out_puts("usage: rm [-rf] path...\n");
        return;
    }

    for (int i = 0; i < nop; i++) {
        cwd_to_abs(op[i], abs, 256);
        /* Never walk into the root: "rm -r /" would spend the rest of
         * the session deleting the system one btree node at a time. */
        if (rm_recursive && abs[0] == '/' && abs[1] == 0) {
            c_red();
            out_puts("rm: refusing to remove /\n");
            c_rst();
            continue;
        }
        rm_one(abs, 0);
    }
}
