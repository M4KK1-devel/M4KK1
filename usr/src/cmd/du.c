/*
 * M4KK1 4P1 - du.c
 * Description: du command - estimate file space usage
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

#define DU_MAX_DEPTH 12

static void du_show(int kb, const char *path)
{
    print_u32((uint32_t)kb);
    out_putc('\t');
    out_puts(path);
    out_putc('\n');
}

static int du_kb(uint64_t bytes)
{
    return (int)(bytes / 1024) + 1;
}

/* There is no stat, so the size of a single operand is recovered by
 * listing its parent and matching the basename. */
static int du_file_kb(const char *abs, const char *disp)
{
    char parent[256];
    const char *base = musr_basename(disp);
    int fd;
    struct dirent de;

    musr_strncpy(parent, abs, sizeof(parent));
    {
        int n = musr_strlen(parent);
        while (n > 1 && parent[n - 1] != '/')
            n--;
        if (n > 1)
            n--;
        parent[n ? n : 1] = '\0';
        if (!parent[0])
            musr_strncpy(parent, "/", sizeof(parent));
    }
    fd = musr_sc_open(parent, O_RDONLY);
    if (fd < 0)
        return 1;
    while (musr_sc_getdents(fd, &de, 1) > 0) {
        if (musr_strcmp(de.name, base) == 0) {
            musr_sc_close(fd);
            return du_kb(de.size);
        }
    }
    musr_sc_close(fd);
    return 1;
}

/* Returns the total KB of the subtree rooted at @abs.  Files are
 * counted by their exact inode length: YAFS has no block rounding, so
 * the sum is the honest answer and not an estimate. */
static int du_sum(const char *abs, const char *disp, int depth,
                  int list_children)
{
    int fd;
    struct dirent de;
    int total = 0;
    char child[256];
    char child_disp[256];

    fd = musr_sc_open(abs, O_RDONLY);
    if (fd < 0)
        return 0;

    for (;;) {
        if (musr_sc_getdents(fd, &de, 1) <= 0)
            break;
        if (de.name[0] == '.'
            && (de.name[1] == '\0'
                || (de.name[1] == '.' && de.name[2] == '\0')))
            continue;
        if (!de.name[0])
            continue;
        /* Do not follow links: du(1) counts a link as one entry, and
         * descending /bin -> /usr/bin would count that tree twice. */
        if (de.type == 3)
            continue;
        musr_path_join(child, (int)sizeof(child), abs, de.name);
        musr_path_join(child_disp, (int)sizeof(child_disp), disp, de.name);
        if (musr_is_dir(child)) {
            int sub = (depth < DU_MAX_DEPTH)
                          ? du_sum(child, child_disp, depth + 1,
                                   list_children)
                          : 0;
            if (list_children)
                du_show(sub, child_disp);
            total += sub;
        } else {
            int kb = du_kb(de.size);
            total += kb;
            if (list_children)
                du_show(kb, child_disp);
        }
    }
    musr_sc_close(fd);
    return total;
}

/**
 * musr_cmd_du - report the size of a directory tree
 * @ac: argument count
 * @av: argument vector
 *
 * du [-s] [-a] [path...]
 *
 *   -s  print only the total for each operand
 *   -a  also list every file, not just directories
 */
void musr_cmd_du(int ac, char **av)
{
    int summary = 0, all = 0;

    for (int i = 1; i < ac; i++) {
        if (musr_strcmp(av[i], "-s") == 0)
            summary = 1;
        else if (musr_strcmp(av[i], "-a") == 0)
            all = 1;
        else if (musr_strcmp(av[i], "-sh") == 0
                 || musr_strcmp(av[i], "-hs") == 0)
            summary = 1;
    }

    {
        /* No operand means "." (POSIX).  Collecting the operands first
         * keeps the "one pass per operand" shape; the earlier version
         * looped over argv and simply did nothing for a bare "du". */
        const char *ops[16];
        int nops = 0;

        for (int i = 1; i < ac && nops < 16; i++)
            if (!(av[i][0] == '-' && av[i][1]))
                ops[nops++] = av[i];
        if (nops == 0)
            ops[nops++] = ".";

        for (int i = 0; i < nops; i++) {
            char abs[256];

            cwd_to_abs(ops[i], abs, sizeof(abs));
            if (!musr_is_dir(abs)) {
                du_show(du_file_kb(abs, ops[i]), ops[i]);
                continue;
            }
            du_show(du_sum(abs, ops[i], 0, all && !summary), ops[i]);
        }
    }
}
