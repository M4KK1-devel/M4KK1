/*
 * M4KK1 4P1 - tail.c
 * Description: tail command - print the last lines of a file
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

static int tail_lines = 10;

/* Count newlines in a whole file.  Two passes (count, then skip) keep
 * memory at one 256-byte buffer: there is no malloc here, and reading
 * the file into a fixed array would cap the size of a file tail can
 * handle. */
static int tail_count(const char *path)
{
    char buf[256];
    int fd, n, lines = 0;
    char last = '\n';

    fd = musr_sc_open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    while ((n = musr_sc_read(fd, buf, 256)) > 0) {
        for (int i = 0; i < n; i++)
            if (buf[i] == '\n')
                lines++;
        last = buf[n - 1];
    }
    musr_sc_close(fd);
    /* A final line without a newline is still a line. */
    if (last != '\n')
        lines++;
    return lines;
}

static void tail_fd(int fd, int skip)
{
    char buf[256];
    int n, skipped = 0, started = (skip <= 0);

    while ((n = musr_sc_read(fd, buf, 256)) > 0) {
        for (int i = 0; i < n; i++) {
            if (!started) {
                if (buf[i] == '\n' && ++skipped >= skip)
                    started = 1;
                continue;
            }
            out_putc(buf[i]);
        }
    }
}

/**
 * musr_cmd_tail - Print the last N lines of a file
 * @ac: argument count
 * @av: argument vector
 *
 * tail [-n N] file
 *
 * stdin is not supported: the file is scanned twice, which needs a
 * seekable path.  The shell's pipes are not seekable, so failing
 * clearly beats printing the whole stream.
 *
 * Return: void
 */
void musr_cmd_tail(int ac, char **av)
{
    const char *file = NULL;
    char abs[256];
    int i = 1, total, skip;

    tail_lines = 10;
    while (i < ac) {
        const char *a = av[i];
        if (a[0] == '-' && a[1] == 'n') {
            if (a[2]) {
                tail_lines = musr_atoi(a + 2);
                i++;
            } else if (i + 1 < ac) {
                tail_lines = musr_atoi(av[i + 1]);
                i += 2;
            } else {
                out_puts("tail: option -n needs a count\n");
                return;
            }
        } else if (a[0] == '-' && a[1] != 0) {
            c_red();
            out_puts("tail: unknown option ");
            out_puts(a);
            out_puts("\n");
            c_rst();
            out_puts("usage: tail [-n N] file\n");
            return;
        } else {
            file = a;
            i++;
        }
    }

    if (!file) {
        out_puts("usage: tail [-n N] file   (stdin not supported)\n");
        return;
    }
    if (tail_lines < 0)
        tail_lines = 0;

    cwd_to_abs(file, abs, 256);
    total = tail_count(abs);
    if (total < 0) {
        c_red();
        out_puts("tail: ");
        out_puts(file);
        out_puts(": not found\n");
        c_rst();
        return;
    }
    skip = total - tail_lines;
    if (skip < 0)
        skip = 0;
    {
        int fd = musr_sc_open(abs, O_RDONLY);
        if (fd < 0)
            return;
        tail_fd(fd, skip);
        musr_sc_close(fd);
    }
}
