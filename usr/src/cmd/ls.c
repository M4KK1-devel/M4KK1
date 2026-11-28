/*
 * M4KK1 4P1 - ls.c
 * Description: ls command - list directory contents
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

#define LS_CHUNK    32      /* entries per getdents call */
#define LS_LINE_W   80      /* terminal width the grid is fitted to */
#define LS_MAX_ARGS 8

static int ls_show_all;     /* -a: include dot entries */
static int ls_long;         /* -l: long format */

/* One entry, coloured by type: directories cyan with a trailing '/',
 * links magenta, everything else default. */
static void ls_put_name(const struct dirent *e)
{
    if (e->type == 2) {
        c_cyn();
        out_puts(e->name);
        out_puts("/");
        c_wht();
    } else if (e->type == 3) {
        c_mag();
        out_puts(e->name);
        c_wht();
    } else {
        out_puts(e->name);
    }
}

static int ls_name_width(const struct dirent *e)
{
    int w = musr_strlen(e->name);
    return (e->type == 2) ? w + 1 : w;   /* trailing slash */
}

/* Dot entries are hidden unless -a.  "." and ".." are real entries in
 * this filesystem, so without this ls printed them first in every
 * directory and the listing never matched what users expect. */
static int ls_visible(const struct dirent *e)
{
    return (e->name[0] != '.') || ls_show_all;
}

/* Pass 1: count visible entries and find the widest name so the grid
 * can be aligned per directory rather than per 32-entry chunk. */
static int ls_measure(const char *path, int *maxw)
{
    struct dirent buf[LS_CHUNK];
    int fd, n, count = 0, mw = 0;

    fd = musr_sc_open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    while ((n = musr_sc_getdents(fd, buf, LS_CHUNK)) > 0) {
        for (int i = 0; i < n; i++) {
            int w;
            if (!ls_visible(&buf[i]))
                continue;
            count++;
            w = ls_name_width(&buf[i]);
            if (w > mw)
                mw = w;
        }
    }
    musr_sc_close(fd);
    *maxw = mw;
    return count;
}

static void ls_print_long(const struct dirent *e)
{
    if (e->type == 2) {
        c_cyn();
        out_puts("d");
        c_wht();
    } else if (e->type == 3) {
        c_mag();
        out_puts("l");
        c_wht();
    } else {
        out_puts("-");
    }
    out_puts("  ");
    print_u64(e->inode);
    out_puts("  ");

    /* Directories have no meaningful byte size in YAFS; a dash keeps
     * the column honest instead of printing a btree node id as bytes. */
    if (e->type == 2 || e->type == 3) {
        out_puts("      -");
    } else {
        uint32_t sz = (uint32_t)e->size;
        int pad = 7;
        uint32_t t = sz;
        do {
            pad--;
            t /= 10;
        } while (t > 0 && pad > 0);
        while (pad-- > 0)
            out_putc(' ');
        print_u32(sz);
    }
    out_puts("  ");
    ls_put_name(e);
    out_puts("\n");
}

/* Pass 2: short format, fitted into columns of width maxw + 2. */
static void ls_print_grid(const char *path, int maxw)
{
    struct dirent buf[LS_CHUNK];
    int fd, n, col = 0, cw, cols;

    cw = maxw + 2;
    cols = LS_LINE_W / cw;
    if (cols < 1)
        cols = 1;

    fd = musr_sc_open(path, O_RDONLY);
    if (fd < 0)
        return;
    while ((n = musr_sc_getdents(fd, buf, LS_CHUNK)) > 0) {
        for (int i = 0; i < n; i++) {
            int w, pad;
            if (!ls_visible(&buf[i]))
                continue;
            ls_put_name(&buf[i]);
            col++;
            if (col >= cols) {
                out_puts("\n");
                col = 0;
                continue;
            }
            w = ls_name_width(&buf[i]);
            pad = cw - w;
            while (pad-- > 0)
                out_putc(' ');
        }
    }
    musr_sc_close(fd);
    if (col > 0)
        out_puts("\n");
}

/* Directory probe: 1 = directory, 0 = exists but is not one, -1 = the
 * path cannot be opened at all.  There is no stat syscall, so the type
 * has to be inferred from getdents: it fails with ENOTDIR on a regular
 * file and succeeds (even with zero entries) on a directory.  Keeping
 * "cannot open" separate from "not a directory" is what lets "ls nope"
 * report a missing path instead of echoing the name back. */
static int ls_kind(const char *abs)
{
    struct dirent d;
    int fd = musr_sc_open(abs, O_RDONLY);
    int r;

    if (fd < 0)
        return -1;
    r = musr_sc_getdents(fd, &d, 1);
    musr_sc_close(fd);
    return (r >= 0) ? 1 : 0;
}

static void ls_path(const char *arg, const char *abs)
{
    int maxw = 0, count, kind;

    kind = ls_kind(abs);
    if (kind < 0) {
        c_red();
        out_puts("ls: ");
        out_puts(arg);
        out_puts(": no such file or directory\n");
        c_rst();
        return;
    }
    if (kind == 0) {
        /* "ls file" prints the name it was given, like POSIX ls.  There
         * is no stat syscall, so a non-directory has no metadata to
         * show even under -l. */
        out_puts(arg);
        out_puts("\n");
        return;
    }

    count = ls_measure(abs, &maxw);
    if (count < 0) {
        c_red();
        out_puts("ls: ");
        out_puts(arg);
        out_puts(": not found\n");
        c_rst();
        return;
    }
    if (count == 0)
        return;

    if (ls_long) {
        struct dirent buf[LS_CHUNK];
        int fd, n;
        out_puts("total ");
        print_u32(count);
        out_puts("\n");
        fd = musr_sc_open(abs, O_RDONLY);
        if (fd >= 0) {
            while ((n = musr_sc_getdents(fd, buf, LS_CHUNK)) > 0)
                for (int i = 0; i < n; i++)
                    if (ls_visible(&buf[i]))
                        ls_print_long(&buf[i]);
            musr_sc_close(fd);
        }
    } else {
        ls_print_grid(abs, maxw);
    }
}

/**
 * musr_cmd_ls - List directory contents
 * @ac: argument count
 * @av: argument vector
 *
 * Supports -a (include dot entries), -l (long format), and several
 * paths.  Previously it listed "." and "..", read at most 32 entries
 * of any directory, and treated "-l" as a path name.
 *
 * Return: void
 */
void musr_cmd_ls(int ac, char **av)
{
    const char *args[LS_MAX_ARGS];
    char abs[256];
    int nargs = 0;

    ls_show_all = 0;
    ls_long = 0;

    for (int i = 1; i < ac; i++) {
        const char *a = av[i];
        if (a[0] == '-' && a[1] != 0) {
            for (int k = 1; a[k]; k++) {
                if (a[k] == 'a')
                    ls_show_all = 1;
                else if (a[k] == 'l')
                    ls_long = 1;
                else {
                    c_red();
                    out_puts("ls: unknown option -");
                    out_putc(a[k]);
                    out_puts("\n");
                    c_rst();
                    out_puts("usage: ls [-al] [path...]\n");
                    return;
                }
            }
        } else if (nargs < LS_MAX_ARGS) {
            args[nargs++] = a;
        }
    }

    if (nargs == 0) {
        ls_path(".", cwd);
        return;
    }

    for (int i = 0; i < nargs; i++) {
        cwd_to_abs(args[i], abs, 256);
        if (nargs > 1) {
            if (i > 0)
                out_puts("\n");
            out_puts(args[i]);
            out_puts(":\n");
        }
        ls_path(args[i], abs);
    }
    c_rst();
}
