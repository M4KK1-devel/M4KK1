/*
 * M4KK1 4P1 - seq.c
 * Description: seq command - print a sequence of numbers
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

#define SEQ_MAX_TERMS 100000

/* Integers only: this shell has no floating point, and `seq` in
 * scripts is used to drive loops, which are integral anyway. */
static int seq_num(const char *s, int *out)
{
    int sign = 1;
    int v = 0;
    int any = 0;

    if (*s == '-') {
        sign = -1;
        s++;
    } else if (*s == '+') {
        s++;
    }
    while (*s) {
        if (*s < '0' || *s > '9')
            return -1;
        v = v * 10 + (*s - '0');
        any = 1;
        s++;
    }
    if (!any)
        return -1;
    *out = sign * v;
    return 0;
}

static void seq_print(int v)
{
    if (v < 0) {
        out_putc('-');
        print_u32((uint32_t)(-v));
    } else {
        print_u32((uint32_t)v);
    }
    out_putc('\n');
}

/**
 * musr_cmd_seq - print FIRST, FIRST+INC, ... up to LAST
 * @ac: argument count
 * @av: argument vector
 *
 *   seq LAST
 *   seq FIRST LAST
 *   seq FIRST INCREMENT LAST
 *
 * A zero or "wrong direction" increment produces nothing, which is what
 * POSIX seq does; looping forever instead would be a trap.
 */
void musr_cmd_seq(int ac, char **av)
{
    int first = 1, inc = 1, last = 1;
    int v, n;

    if (ac < 2) {
        out_puts("usage: seq [first [inc]] last\n");
        musr_cmd_status = 1;
        return;
    }
    if (ac == 2) {
        if (seq_num(av[1], &last) < 0)
            goto bad;
    } else if (ac == 3) {
        if (seq_num(av[1], &first) < 0
            || seq_num(av[2], &last) < 0)
            goto bad;
    } else if (ac == 4) {
        if (seq_num(av[1], &first) < 0
            || seq_num(av[2], &inc) < 0
            || seq_num(av[3], &last) < 0)
            goto bad;
    } else {
        out_puts("seq: too many arguments\n");
        musr_cmd_status = 1;
        return;
    }

    if (inc == 0) {
        out_puts("seq: increment must not be zero\n");
        musr_cmd_status = 1;
        return;
    }
    if (inc > 0 && first > last)
        return;
    if (inc < 0 && first < last)
        return;

    for (v = first, n = 0; n < SEQ_MAX_TERMS; v += inc, n++) {
        if (inc > 0 ? v > last : v < last)
            break;
        seq_print(v);
    }
    return;

bad:
    out_puts("seq: invalid number\n");
    musr_cmd_status = 1;
}
