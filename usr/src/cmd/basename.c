/*
 * M4KK1 4P1 - basename.c
 * Description: basename command - strip directory and suffix
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

/* POSIX basename: drop trailing slashes, then return everything after
 * the last slash.  "/" is its own basename, and an all-slash operand
 * yields "/" rather than an empty string. */
static void basename_one(const char *path, const char *suffix)
{
    int n = musr_strlen(path);
    int start;
    int len;

    while (n > 1 && path[n - 1] == '/')
        n--;
    if (n == 0) {
        out_puts(".\n");
        return;
    }
    if (n == 1 && path[0] == '/') {
        out_puts("/\n");
        return;
    }
    start = n;
    while (start > 0 && path[start - 1] != '/')
        start--;
    len = n - start;
    if (suffix && *suffix) {
        int sl = musr_strlen(suffix);
        if (sl < len
            && musr_strcmp(path + start + len - sl, suffix) == 0)
            len -= sl;
    }
    for (int i = 0; i < len; i++)
        out_putc(path[start + i]);
    out_putc('\n');
}

/**
 * musr_cmd_basename - print the last component of each path
 * @ac: argument count
 * @av: argument vector
 *
 * basename path [suffix]
 * basename -s suffix path...   (GNU extension, kept for scripts)
 */
void musr_cmd_basename(int ac, char **av)
{
    const char *suffix = 0;
    int i = 1;

    if (i < ac && musr_strcmp(av[i], "-s") == 0) {
        if (i + 1 >= ac) {
            out_puts("usage: basename -s SUFFIX NAME...\n");
            musr_cmd_status = 1;
            return;
        }
        suffix = av[i + 1];
        i += 2;
        if (i >= ac) {
            out_puts("usage: basename -s SUFFIX NAME...\n");
            musr_cmd_status = 1;
            return;
        }
        for (; i < ac; i++)
            basename_one(av[i], suffix);
        return;
    }

    if (ac < 2) {
        out_puts("usage: basename path [suffix]\n");
        musr_cmd_status = 1;
        return;
    }
    /* The two-operand form takes the second operand as a suffix. */
    if (ac == 3)
        suffix = av[2];
    basename_one(av[1], suffix);
}
