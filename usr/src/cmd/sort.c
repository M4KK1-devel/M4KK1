/*
 * M4KK1 4P1 - sort.c
 * Description: sort command - sort lines of text
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

/* Sorting needs the whole input resident, so both pools are static:
 * a 32 KB text pool with an offset table costs no stack and keeps the
 * whole command inside one page of BSS.  512 lines is enough for
 * configuration, directory listings and short logs — the things a
 * shell actually pipes through sort. */
#define SORT_POOL   32768
#define SORT_LINES  512

/* Pointers rather than arrays: the storage is a frame in musr_cmd_sort.
 * A static 32 KB buffer would push m4shg past its load ceiling. */
static char *sort_pool;
static int  *sort_off;
static int  *sort_idx;

static int sort_numeric(const char *s)
{
    int sign = 1;
    int v = 0;

    while (*s == ' ' || *s == '\t')
        s++;
    if (*s == '-') {
        sign = -1;
        s++;
    } else if (*s == '+') {
        s++;
    }
    while (*s >= '0' && *s <= '9') {
        v = v * 10 + (*s - '0');
        s++;
    }
    return sign * v;
}

static int sort_cmp(const char *a, const char *b, int numeric)
{
    if (numeric) {
        int x = sort_numeric(a);
        int y = sort_numeric(b);
        if (x != y)
            return (x < y) ? -1 : 1;
    }
    return musr_strcmp(a, b);
}

/* Shell sort: no recursion (the shell's ring-3 stack is small) and
 * O(n^1.3) on the 512-line inputs we cap at, which beats an insertion
 * sort on the reversed listings that are the common case. */
static void sort_run(int n, int numeric, int reverse)
{
    int gap, i, j;

    for (gap = n / 2; gap > 0; gap /= 2) {
        for (i = gap; i < n; i++) {
            int tmp = sort_idx[i];
            for (j = i; j >= gap; j -= gap) {
                int c = sort_cmp(sort_pool + sort_off[sort_idx[j - gap]],
                                 sort_pool + sort_off[tmp], numeric);
                if (reverse)
                    c = -c;
                if (c <= 0)
                    break;
                sort_idx[j] = sort_idx[j - gap];
            }
            sort_idx[j] = tmp;
        }
    }
}

/**
 * musr_cmd_sort - sort the lines of its input
 * @ac: argument count
 * @av: argument vector
 *
 * sort [-n] [-r] [-u] [file...]
 *
 *   -n  compare leading numbers instead of whole lines
 *   -r  reverse the result
 *   -u  drop duplicate lines (after sorting, so it collapses all of them)
 *
 * Without operands it reads standard input.
 */
void musr_cmd_sort(int ac, char **av)
{
    char pool[SORT_POOL];
    int  off[SORT_LINES];
    int  idx[SORT_LINES];
    int numeric = 0, reverse = 0, uniq = 0;
    int nlines = 0;
    int pos = 0;
    int cur = 0;
    int started = 0;
    int nfiles = 0;

    for (int i = 1; i < ac; i++) {
        if (musr_strcmp(av[i], "-n") == 0)
            numeric = 1;
        else if (musr_strcmp(av[i], "-r") == 0)
            reverse = 1;
        else if (musr_strcmp(av[i], "-u") == 0)
            uniq = 1;
        else if (musr_strcmp(av[i], "-rn") == 0
                 || musr_strcmp(av[i], "-nr") == 0) {
            numeric = 1;
            reverse = 1;
        } else if (av[i][0] == '-')
            continue;
        else
            nfiles++;
    }

    sort_pool = pool;
    sort_off = off;
    sort_idx = idx;
    sort_pool[0] = '\0';

    /* A single pass over every input: stdin when no file was named,
     * otherwise each operand in order (sort concatenates them). */
    for (int f = (nfiles == 0) ? -1 : 0; f < nfiles; f++) {
        int fd = 0;
        if (f >= 0) {
            int k = 0;
            char ap[256];
            for (int i = 1; i < ac; i++) {
                if (av[i][0] == '-')
                    continue;
                if (k++ == f) {
                    cwd_to_abs(av[i], ap, sizeof(ap));
                    fd = musr_sc_open(ap, O_RDONLY);
                    if (fd < 0) {
                        c_red();
                        out_puts("sort: ");
                        out_puts(av[i]);
                        out_puts(": not found\n");
                        c_rst();
                        musr_cmd_status = 1;
                        break;
                    }
                    break;
                }
            }
            if (fd <= 0)
                continue;
        }

        {
            char ch;
            while (musr_sc_read(fd, &ch, 1) == 1) {
                if (ch == '\n') {
                    if (nlines < SORT_LINES) {
                        sort_pool[pos] = '\0';
                        sort_off[nlines] = cur;
                        sort_idx[nlines] = nlines;
                        nlines++;
                        pos++;
                        cur = pos;
                    }
                    started = 0;
                    continue;
                }
                if (pos < SORT_POOL - 1) {
                    if (!started) {
                        started = 1;
                        cur = pos;
                    }
                    sort_pool[pos++] = ch;
                }
            }
            /* Trailing line without a newline. */
            if (started && nlines < SORT_LINES) {
                sort_pool[pos] = '\0';
                sort_off[nlines] = cur;
                sort_idx[nlines] = nlines;
                nlines++;
                pos++;
                cur = pos;
                started = 0;
            }
        }
        if (f >= 0)
            musr_sc_close(fd);
        if (fd <= 0 && nfiles)
            break;
    }

    sort_run(nlines, numeric, reverse);

    for (int i = 0; i < nlines; i++) {
        const char *line = sort_pool + sort_off[sort_idx[i]];
        if (uniq && i > 0
            && musr_strcmp(line,
                           sort_pool + sort_off[sort_idx[i - 1]]) == 0)
            continue;
        out_puts(line);
        out_putc('\n');
    }
}
