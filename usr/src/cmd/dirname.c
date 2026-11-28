/*
 * M4KK1 4P1 - dirname.c
 * Description: dirname command - strip the last path component
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

/* POSIX dirname: remove trailing slashes, drop the last component,
 * then remove the slashes that preceded it.  A path with no slash has
 * "." as its directory, and "/a" has "/" — not the empty string. */
static void dirname_one(const char *path)
{
    int n = musr_strlen(path);
    int end;

    if (n == 0) {
        out_puts(".\n");
        return;
    }
    while (n > 1 && path[n - 1] == '/')
        n--;
    /* Drop the final component. */
    while (n > 0 && path[n - 1] != '/')
        n--;
    if (n == 0) {
        out_puts(".\n");
        return;
    }
    /* Drop the slashes that separated it. */
    while (n > 1 && path[n - 1] == '/')
        n--;
    end = n;
    for (int i = 0; i < end; i++)
        out_putc(path[i]);
    out_putc('\n');
}

/**
 * musr_cmd_dirname - print the directory part of each path
 * @ac: argument count
 * @av: argument vector
 */
void musr_cmd_dirname(int ac, char **av)
{
    if (ac < 2) {
        out_puts("usage: dirname path...\n");
        musr_cmd_status = 1;
        return;
    }
    for (int i = 1; i < ac; i++)
        dirname_one(av[i]);
}
