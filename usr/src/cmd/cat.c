/*
 * M4KK1 4P1 - cat.c
 * Description: cat command - concatenate and display files
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

/* Copy everything from fd to the current output.
 *
 * The old version read 512 bytes, NUL-terminated the buffer and called
 * out_puts() — so the copy stopped at the first zero byte of the input.
 * "cat /bin/m4shg > /tmp/x" produced 12665 of 454868 bytes and said
 * nothing about it: fine for text, silent data loss for anything else.
 * Raw bytes go out through write(2) instead. */
static void cat_copy_fd(int fd)
{
    char buf[512];
    int n;

    while ((n = musr_sc_read(fd, buf, sizeof(buf))) > 0) {
        if (out_fd == 1) {
            /* Console: the serial path takes one character at a time
             * and does the CRLF translation the terminal needs. */
            for (int i = 0; i < n; i++)
                ser_putc(buf[i]);
        } else {
            int off = 0;
            while (off < n) {
                int w = musr_sc_write(out_fd,
                                      buf + off,
                                      (uint32_t)(n - off));
                if (w <= 0)
                    return;     /* device full or closed: give up */
                off += w;
            }
        }
    }
}

/**
 * musr_cmd_cat - Print file contents to stdout
 * @ac: argument count
 * @av: argument vector
 *
 * cat [file...]   Concatenates every operand in order.  With no
 * operand it copies standard input, so "grep x f | cat" works.
 *
 * Return: void
 */
void musr_cmd_cat(int ac, char **av)
{
    int failed = 0;

    if (ac < 2) {
        cat_copy_fd(0);
        return;
    }
    for (int i = 1; i < ac; i++) {
        char ap[256];
        int fd;

        cwd_to_abs(av[i], ap, sizeof(ap));
        fd = musr_sc_open(ap, O_RDONLY);
        if (fd < 0) {
            c_red();
            out_puts("cat: ");
            out_puts(av[i]);
            out_puts(": not found\n");
            c_rst();
            failed = 1;
            continue;
        }
        cat_copy_fd(fd);
        musr_sc_close(fd);
    }
    (void)failed;
}
