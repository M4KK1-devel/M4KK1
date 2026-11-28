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

static int wc_show_lines;
static int wc_show_words;
static int wc_show_bytes;

/* Count one stream to EOF. */
static void wc_stream(int fd, struct wc_count *c)
{
    char buf[1024];
    int n, inword = 0;

    c->lines = c->words = c->bytes = 0;
    while ((n = musr_sc_read(fd, buf, (uint32_t)sizeof(buf))) > 0) {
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
    if (wc_show_lines) {
        out_puts(" ");
        print_u32((uint32_t)c->lines);
    }
    if (wc_show_words) {
        out_puts("  ");
        print_u32((uint32_t)c->words);
    }
    if (wc_show_bytes) {
        out_puts("  ");
        print_u32((uint32_t)c->bytes);
    }
    if (name) {
        out_puts("  ");
        out_puts(name);
    }
    out_putc('\n');
}

/**
 * musr_cmd_wc - Count lines, words, and bytes
 * @ac: argument count
 * @av: argument vector
 *
 * wc [-lwc] [file...]
 *
 *   -l  lines   -w  words   -c  bytes
 *
 * With no flag all three columns print.  With no operand it counts
 * standard input, so "grep x f | wc -l" is a match count.
 */
void musr_cmd_wc(int ac, char **av)
{
    struct wc_count one, sum;
    int nfiles = 0;
    int any_flag = 0;

    sum.lines = sum.words = sum.bytes = 0;
    wc_show_lines = wc_show_words = wc_show_bytes = 0;

    {
        int i = 1;
        while (i < ac && av[i][0] == '-' && av[i][1]) {
            if (musr_strcmp(av[i], "--") == 0) {
                i++;
                break;
            }
            for (int k = 1; av[i][k]; k++) {
                if (av[i][k] == 'l')
                    wc_show_lines = 1;
                else if (av[i][k] == 'w')
                    wc_show_words = 1;
                else if (av[i][k] == 'c')
                    wc_show_bytes = 1;
                else {
                    c_red();
                    out_puts("wc: unknown option -");
                    out_putc(av[i][k]);
                    out_puts("\n");
                    c_rst();
                    musr_cmd_status = 1;
                    return;
                }
            }
            any_flag = 1;
            i++;
        }
        if (!any_flag)
            wc_show_lines = wc_show_words = wc_show_bytes = 1;

        if (i >= ac) {
            wc_stream(0, &one);
            wc_print(&one, NULL);
            return;
        }

        for (; i < ac; i++) {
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
                musr_cmd_status = 1;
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
    }
    if (nfiles > 1)
        wc_print(&sum, "total");
}
