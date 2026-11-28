/*
 * M4KK1 4P1 - wc.c
 * Description: wc command - count lines, words, and bytes
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

struct wc_count {
    int lines;
    int words;
    int bytes;
};

/* Count one stream to EOF. */
static void wc_stream(int fd, struct wc_count *c)
{
    char buf[1024];
    int n, inword = 0;

    c->lines = c->words = c->bytes = 0;
    while ((n = musr_sc_read(fd, buf, sizeof(buf))) > 0) {
        for (int i = 0; i < n; i++) {
            c->bytes++;
            if (buf[i] == '\n')
                c->lines++;
            if (buf[i] == ' ' || buf[i] == '\n' || buf[i] == '\t')
                inword = 0;
            else if (!inword) {
                inword = 1;
                c->words++;
            }
        }
    }
}

static void wc_print(const struct wc_count *c, const char *name)
{
    out_puts(" ");
    print_u32((uint32_t)c->lines);
    out_puts("  ");
    print_u32((uint32_t)c->words);
    out_puts("  ");
    print_u32((uint32_t)c->bytes);
    if (name) {
        out_puts("  ");
        out_puts(name);
    }
    out_puts("\n");
}

/**
 * musr_cmd_wc - Count lines, words, and bytes
 * @ac: argument count
 * @av: argument vector
 *
 * wc [file...]   With no operand it counts standard input.  It used to
 * copy stdin to stdout instead of counting, so "grep x f | wc" printed
 * the matches a second time and no totals at all.  Several operands
 * each get a line plus a trailing total, as in POSIX.
 *
 * Return: void
 */
void musr_cmd_wc(int ac, char **av)
{
    struct wc_count one, sum;
    int nfiles = 0;

    sum.lines = sum.words = sum.bytes = 0;

    if (ac < 2) {
        wc_stream(0, &one);
        wc_print(&one, NULL);
        return;
    }

    for (int i = 1; i < ac; i++) {
        char ap[256];
        int fd;

        cwd_to_abs(av[i], ap, 256);
        fd = musr_sc_open(ap, O_RDONLY);
        if (fd < 0) {
            c_red();
            out_puts("wc: ");
            out_puts(av[i]);
            out_puts(": not found\n");
            c_rst();
            continue;
        }
        wc_stream(fd, &one);
        musr_sc_close(fd);
        wc_print(&one, av[i]);
        sum.lines += one.lines;
        sum.words += one.words;
        sum.bytes += one.bytes;
        nfiles++;
    }
    if (nfiles > 1)
        wc_print(&sum, "total");
}
