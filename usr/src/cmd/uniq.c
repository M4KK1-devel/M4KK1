/*
 * M4KK1 4P1 - uniq.c
 * Description: uniq command - filter adjacent duplicate lines
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

#define UNIQ_LINE_MAX 256

/* Print a count right-aligned in 4 columns, the way `uniq -c` does. */
static void uniq_print_count(int c)
{
    char digits[12];
    int n = 0;
    int width = 4;

    do {
        digits[n++] = (char)('0' + c % 10);
        c /= 10;
    } while (c > 0);
    for (int i = n; i < width; i++)
        out_putc(' ');
    for (int i = n - 1; i >= 0; i--)
        out_putc(digits[i]);
    out_putc(' ');
}

/**
 * musr_cmd_uniq - collapse runs of identical lines
 * @ac: argument count
 * @av: argument vector
 *
 * uniq [-cdu] [file]
 *
 *   -c  prefix each output line with its repeat count
 *   -d  print only lines that repeat
 *   -u  print only lines that do not repeat
 *
 * Compares *adjacent* lines only, exactly as POSIX specifies — the
 * usual idiom is `sort f | uniq`.  With no operand it reads stdin.
 */
void musr_cmd_uniq(int ac, char **av)
{
    int show_count = 0, only_dup = 0, only_uniq = 0;
    const char *path = 0;
    int fd = 0;
    char cur[UNIQ_LINE_MAX];
    char next[UNIQ_LINE_MAX];
    int have = 0;
    int count = 0;

    for (int i = 1; i < ac; i++) {
        if (musr_strcmp(av[i], "-c") == 0)
            show_count = 1;
        else if (musr_strcmp(av[i], "-d") == 0)
            only_dup = 1;
        else if (musr_strcmp(av[i], "-u") == 0)
            only_uniq = 1;
        else if (av[i][0] == '-')
            continue;
        else
            path = av[i];
    }
    if (path) {
        char ap[256];
        cwd_to_abs(path, ap, sizeof(ap));
        fd = musr_sc_open(ap, O_RDONLY);
        if (fd < 0) {
            c_red();
            out_puts("uniq: ");
            out_puts(path);
            out_puts(": not found\n");
            c_rst();
            musr_cmd_status = 1;
            return;
        }
    }

    cur[0] = '\0';
    for (;;) {
        /* Read one line of `next` from the stream. */
        int n = 0;
        int got_any = 0;
        char ch;

        while (musr_sc_read(fd, &ch, 1) == 1) {
            got_any = 1;
            if (ch == '\n')
                break;
            if (n < UNIQ_LINE_MAX - 1)
                next[n++] = ch;
        }
        if (!got_any)
            break;
        next[n] = '\0';

        if (!have) {
            musr_strncpy(cur, next, UNIQ_LINE_MAX);
            count = 1;
            have = 1;
            continue;
        }
        if (musr_strcmp(cur, next) != 0) {
            int dup = count > 1;
            if ((!only_dup && !only_uniq)
                || (only_dup && dup)
                || (only_uniq && !dup)) {
                if (show_count)
                    uniq_print_count(count);
                out_puts(cur);
                out_putc('\n');
            }
            musr_strncpy(cur, next, UNIQ_LINE_MAX);
            count = 1;
        } else {
            count++;
        }
    }
    if (have) {
        int dup = count > 1;
        if ((!only_dup && !only_uniq)
            || (only_dup && dup)
            || (only_uniq && !dup)) {
            if (show_count)
                uniq_print_count(count);
            out_puts(cur);
            out_putc('\n');
        }
    }
    if (path)
        musr_sc_close(fd);
}
