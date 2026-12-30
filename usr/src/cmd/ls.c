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
static int ls_dir_itself;   /* -d: name the directory, do not list it */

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

#define LS_MAX_ENTRIES 128

/* Entries are collected first, then sorted, then printed.  YAFS returns
 * them in btree order, which is a 16-bit name hash — a listing looked
 * shuffled, and `ls *` gave commands a different order on every run
 * (same hash, but users and diff(1) expect alphabetical). */

static void ls_sort(struct dirent *v, int n)
{
    for (int i = 1; i < n; i++) {
        struct dirent key = v[i];
        int j = i - 1;
        while (j >= 0 && musr_strcmp(v[j].name, key.name) > 0) {
            v[j + 1] = v[j];
            j--;
        }
        v[j + 1] = key;
    }
}

/* Collect the visible entries of @path.  Returns the count, or -1 when
 * the path is not a readable directory. */
static int ls_collect(const char *path, struct dirent *out, int max)
{
    static struct dirent buf[LS_CHUNK];
    int fd, n, count = 0;

    fd = musr_sc_open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    while (count < max && (n = musr_sc_getdents(fd, buf, LS_CHUNK)) > 0) {
        for (int i = 0; i < n && count < max; i++) {
            if (!ls_visible(&buf[i]))
                continue;
            out[count++] = buf[i];
        }
    }
    musr_sc_close(fd);
    return count;
}

static void ls_print_long(const struct dirent *e, const char *dir)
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

    /* "name -> target", the whole point of the long format for a link.
     * The name comes from the directory entry, the target from
     * readlink — two different fields now. */
    if (e->type == 3 && dir) {
        char path[256];
        char tgt[256];
        musr_path_join(path, (int)sizeof(path), dir, e->name);
        if (musr_readlink(path, tgt, (int)sizeof(tgt)) > 0) {
            c_wht();
            out_puts(" -> ");
            c_mag();
            out_puts(tgt);
            c_wht();
        }
    }
    out_puts("\n");
}

static void ls_print_grid(struct dirent *ents, int count, int maxw)
{
    int col = 0, cw, cols;

    cw = maxw + 2;
    cols = LS_LINE_W / cw;
    if (cols < 1)
        cols = 1;

    for (int i = 0; i < count; i++) {
        int w, pad;
        ls_put_name(&ents[i]);
        col++;
        if (col >= cols) {
            out_puts("\n");
            col = 0;
            continue;
        }
        w = ls_name_width(&ents[i]);
        pad = cw - w;
        while (pad-- > 0)
            out_putc(' ');
    }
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

static void ls_path(const char *arg, const char *abs, int kind)
{
    /* Per-process scratch. With private address spaces this 35 KiB
     * listing no longer needs to share the shell's call stack. */
    static struct dirent ents[LS_MAX_ENTRIES];
    int maxw = 0, count;

    if (ls_dir_itself) {
        /* -d reports the operand itself, so a glob of directories
         * lists the names instead of their contents. */
        out_puts(arg);
        out_putc('\n');
        return;
    }
    if (kind < 0) {
        c_red();
        out_puts("ls: ");
        out_puts(arg);
        out_puts(": no such file or directory\n");
        c_rst();
        musr_cmd_status = 1;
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

    count = ls_collect(abs, ents, LS_MAX_ENTRIES);
    if (count < 0) {
        c_red();
        out_puts("ls: ");
        out_puts(arg);
        out_puts(": not found\n");
        c_rst();
        musr_cmd_status = 1;
        return;
    }
    if (count == 0)
        return;

    ls_sort(ents, count);
    for (int i = 0; i < count; i++) {
        int w = ls_name_width(&ents[i]);
        if (w > maxw)
            maxw = w;
    }

    if (ls_long) {
        /* "total" is the sum of the file sizes in 1 KB units, the same
         * accounting du(1) uses.  Counting entries (the old behaviour)
         * told the reader nothing. */
        uint32_t total = 0;
        for (int i = 0; i < count; i++)
            if (ents[i].type != 2)
                total += (uint32_t)(ents[i].size / 1024) + 1;
        out_puts("total ");
        print_u32(total);
        out_puts("\n");
        for (int i = 0; i < count; i++)
            ls_print_long(&ents[i], abs);
    } else {
        ls_print_grid(ents, count, maxw);
    }
}

/**
 * musr_cmd_ls - List directory contents
 * @ac: argument count
 * @av: argument vector
 *
 * Supports -a (include dot entries), -l (long format), -d (name the
 * operand instead of listing it) and several paths.
 *
 * Operands are classified first, exactly as POSIX ls does: plain files
 * are printed together in one block with no header, and a header is
 * only emitted when a directory has to be told apart from another
 * section.  Without that split, `ls *.txt` printed "a.txt:" above a
 * single line saying "a.txt" for every match.
 */
void musr_cmd_ls(int ac, char **av)
{
    const char *args[LS_MAX_ARGS];
    int kinds[LS_MAX_ARGS];
    struct dirent files[LS_MAX_ARGS];
    char abs[256];
    int nargs = 0, nfiles = 0, ndirs = 0;
    int maxw = 0, first_section = 1;

    ls_show_all = 0;
    ls_long = 0;
    ls_dir_itself = 0;

    for (int i = 1; i < ac; i++) {
        const char *a = av[i];
        if (a[0] == '-' && a[1] != 0) {
            for (int k = 1; a[k]; k++) {
                if (a[k] == 'a')
                    ls_show_all = 1;
                else if (a[k] == 'l')
                    ls_long = 1;
                else if (a[k] == 'd')
                    ls_dir_itself = 1;
                else {
                    c_red();
                    out_puts("ls: unknown option -");
                    out_putc(a[k]);
                    out_puts("\n");
                    c_rst();
                    out_puts("usage: ls [-ald] [path...]\n");
                    return;
                }
            }
        } else if (nargs < LS_MAX_ARGS) {
            args[nargs++] = a;
        }
    }

    if (nargs == 0) {
        ls_path(".", cwd, 1);
        return;
    }

    if (ls_dir_itself) {
        for (int i = 0; i < nargs; i++)
            ls_path(args[i], args[i], 0);
        return;
    }

    /* Classify: 1 = directory, 0 = other, -1 = unreadable. */
    for (int i = 0; i < nargs; i++) {
        cwd_to_abs(args[i], abs, 256);
        kinds[i] = ls_kind(abs);
        if (kinds[i] < 0) {
            c_red();
            out_puts("ls: ");
            out_puts(args[i]);
            out_puts(": no such file or directory\n");
            c_rst();
            musr_cmd_status = 1;
            kinds[i] = -1;
            continue;
        }
        if (kinds[i] == 0) {
            musr_strncpy(files[nfiles].name, args[i],
                         sizeof(files[nfiles].name) - 1);
            files[nfiles].name[sizeof(files[nfiles].name) - 1] = '\0';
            files[nfiles].type = 0;
            files[nfiles].size = 0;
            files[nfiles].inode = 0;
            nfiles++;
        } else {
            ndirs++;
        }
    }

    /* Files first, together, no header. */
    if (nfiles > 0) {
        for (int i = 0; i < nfiles; i++) {
            int w = musr_strlen(files[i].name);
            if (w > maxw)
                maxw = w;
        }
        if (ls_long) {
            for (int i = 0; i < nfiles; i++) {
                out_puts(files[i].name);
                out_puts("\n");
            }
        } else {
            ls_print_grid(files, nfiles, maxw);
        }
        first_section = 0;
    }

    for (int i = 0; i < nargs; i++) {
        if (kinds[i] != 1)
            continue;
        if (ndirs > 1 || nfiles > 0) {
            if (!first_section)
                out_puts("\n");
            out_puts(args[i]);
            out_puts(":\n");
            first_section = 0;
        }
        cwd_to_abs(args[i], abs, 256);
        ls_path(args[i], abs, 1);
    }
    c_rst();
}
