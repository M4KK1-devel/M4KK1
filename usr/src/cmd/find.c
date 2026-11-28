/*
 * M4KK1 4P1 - find.c
 * Description: find command - walk a directory tree
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

#define FIND_MAX_DEPTH 12

static char  fd_name[128];
static int   fd_have_name;
static char  fd_type;          /* 0 = any, 'f' = file, 'd' = dir */
static int   fd_maxdepth = FIND_MAX_DEPTH;
static int   fd_count;

static void find_path(char *out, int osize, const char *dir,
                      const char *name)
{
    if (musr_strcmp(dir, "/") == 0) {
        int n = 0;
        out[n++] = '/';
        for (int i = 0; name[i] && n < osize - 1; i++)
            out[n++] = name[i];
        out[n] = '\0';
        return;
    }
    musr_path_join(out, osize, dir, name);
}

static int find_match(const char *path, const char *base, int is_dir)
{
    if (fd_have_name) {
        /* "*.c" style patterns are matched against the basename, and
         * find(1) also lets a pattern match the whole path passed on
         * the command line, so try both before giving up. */
        if (!musr_glob_match(fd_name, base)
            && !musr_glob_match(fd_name, path))
            return 0;
    }
    if (fd_type == 'f' && is_dir)
        return 0;
    if (fd_type == 'd' && !is_dir)
        return 0;
    return 1;
}

/* @path is absolute (what the VFS opens), @disp is what the user sees
 * and what a pattern is matched against — `find . -name x` must print
 * "./x", not "/home/root/x". */
static void find_walk(const char *path, const char *disp, int depth)
{
    int is_dir;
    int fd;
    struct dirent de;
    char child[256];
    char child_disp[256];
    const char *base = musr_basename(disp);

    /* One open decides both questions: a directory yields entries, a
     * regular file returns -1 (there is no stat syscall to ask).
     *
     * The probe consumes the first entry, and a directory fd has no
     * rewind, so the directory is reopened before the walk.  Reusing
     * the descriptor cost us that entry: `find d1` listed d1 but never
     * its single child, and `find .` silently skipped whichever
     * subdirectory happened to sort first. */
    fd = musr_sc_open(path, O_RDONLY);
    if (fd < 0)
        return;
    is_dir = musr_sc_getdents(fd, &de, 1) >= 0;
    musr_sc_close(fd);

    if (find_match(disp, base, is_dir)) {
        out_puts(disp);
        out_putc('\n');
        fd_count++;
    }
    if (!is_dir || depth >= fd_maxdepth)
        return;

    fd = musr_sc_open(path, O_RDONLY);
    if (fd < 0)
        return;

    /* The cursor is per descriptor and we never modify the directory,
     * so walking it while the recursion opens deeper ones is safe. */
    for (;;) {
        if (musr_sc_getdents(fd, &de, 1) <= 0)
            break;
        if (de.name[0] == '.'
            && (de.name[1] == '\0'
                || (de.name[1] == '.' && de.name[2] == '\0')))
            continue;
        find_path(child, (int)sizeof(child), path, de.name);
        find_path(child_disp, (int)sizeof(child_disp), disp, de.name);
        find_walk(child, child_disp, depth + 1);
    }
    musr_sc_close(fd);
}

/**
 * musr_cmd_find - list files in a tree matching a name and type
 * @ac: argument count
 * @av: argument vector
 *
 * find [path...] [-name PATTERN] [-type f|d] [-maxdepth N]
 *
 * Prints every match, depth first, starting point included — the
 * behaviour every shell script relies on.  With no path operand the
 * current directory is used.
 */
void musr_cmd_find(int ac, char **av)
{
    char starts[8][256];
    int nstarts = 0;

    fd_have_name = 0;
    fd_type = 0;
    fd_maxdepth = FIND_MAX_DEPTH;
    fd_count = 0;

    for (int i = 1; i < ac; i++) {
        if (musr_strcmp(av[i], "-name") == 0 && i + 1 < ac) {
            musr_strncpy(fd_name, av[++i], sizeof(fd_name) - 1);
            fd_name[sizeof(fd_name) - 1] = '\0';
            fd_have_name = 1;
        } else if (musr_strcmp(av[i], "-type") == 0 && i + 1 < ac) {
            fd_type = av[++i][0];
        } else if (musr_strcmp(av[i], "-maxdepth") == 0 && i + 1 < ac) {
            int v = 0;
            const char *p = av[++i];
            while (*p >= '0' && *p <= '9')
                v = v * 10 + (*p++ - '0');
            fd_maxdepth = v;
        } else if (musr_strcmp(av[i], "-print") == 0) {
            /* the default action; accepted so the idiom parses */
        } else if (av[i][0] == '-') {
            c_red();
            out_puts("find: unknown predicate ");
            out_puts(av[i]);
            out_puts("\n");
            c_rst();
            musr_cmd_status = 1;
            return;
        } else if (nstarts < 8) {
            musr_strncpy(starts[nstarts], av[i],
                         sizeof(starts[0]) - 1);
            starts[nstarts][sizeof(starts[0]) - 1] = '\0';
            nstarts++;
        }
    }
    if (nstarts == 0) {
        musr_strncpy(starts[0], ".", sizeof(starts[0]));
        nstarts = 1;
    }

    for (int i = 0; i < nstarts; i++) {
        char abs[256];
        cwd_to_abs(starts[i], abs, sizeof(abs));
        find_walk(abs, starts[i], 0);
    }
}
