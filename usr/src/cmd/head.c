/*
 * M4KK1 4P1 - head.c
 * Description: head command - print the first lines of a file
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

static int head_lines = 10;

/* Stream until @nlines newlines have been emitted.  Reading stops at
 * the newline itself, so a file without a trailing newline still
 * prints its last line. */
static void head_fd(int fd, int nlines)
{
    char buf[256];
    int n, lines = 0;

    while ((n = musr_sc_read(fd, buf, 256)) > 0) {
        for (int i = 0; i < n; i++) {
            out_putc(buf[i]);
            if (buf[i] == '\n' && ++lines >= nlines)
                return;
        }
    }
}

/**
 * musr_cmd_head - Print the first N lines
 * @ac: argument count
 * @av: argument vector
 *
 * head [-n N] [file]   (stdin when no file is given)
 *
 * Return: void
 */
void musr_cmd_head(int ac, char **av)
{
    const char *file = NULL;
    char abs[256];
    int i = 1;

    head_lines = 10;
    while (i < ac) {
        const char *a = av[i];
        if (a[0] == '-' && a[1] == 'n') {
            if (a[2]) {
                head_lines = musr_atoi(a + 2);
                i++;
            } else if (i + 1 < ac) {
                head_lines = musr_atoi(av[i + 1]);
                i += 2;
            } else {
                out_puts("head: option -n needs a count\n");
                return;
            }
        } else if (a[0] == '-' && a[1] != 0) {
            c_red();
            out_puts("head: unknown option ");
            out_puts(a);
            out_puts("\n");
            c_rst();
            out_puts("usage: head [-n N] [file]\n");
            return;
        } else {
            file = a;
            i++;
        }
    }
    if (head_lines < 0)
        head_lines = 0;

    if (!file) {
        head_fd(0, head_lines);
        return;
    }
    cwd_to_abs(file, abs, 256);
    {
        int fd = musr_sc_open(abs, O_RDONLY);
        if (fd < 0) {
            c_red();
            out_puts("head: ");
            out_puts(file);
            out_puts(": not found\n");
            c_rst();
            return;
        }
        head_fd(fd, head_lines);
        musr_sc_close(fd);
    }
}
