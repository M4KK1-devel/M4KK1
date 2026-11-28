/*
 * M4KK1 4P1 - last.c
 * Description: last command - show uptime
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

/**
 * musr_cmd_last - Display system uptime
 * @ac: argument count
 * @av: argument vector
 *
 * The number printed used to be musr_sc_time() — the epoch clock —
 * labelled "uptime".  On a QEMU guest that boots without an RTC the
 * epoch reads as whatever the CMOS happens to hold, so the command
 * reported millions of seconds of "uptime" that had nothing to do
 * with the boot.  Read the timer-driven uptime instead, and print it
 * broken down the way people actually read it.
 *
 * Return: void
 */
void musr_cmd_last(int ac, char **av)
{
    uint32_t secs = musr_sc_uptime() / 1000;
    uint32_t days = secs / 86400;
    uint32_t hours = (secs / 3600) % 24;
    uint32_t mins = (secs / 60) % 60;

    (void)ac;
    (void)av;

    out_puts("uptime: ");
    if (days > 0) {
        print_u32(days);
        out_puts("d ");
    }
    if (days > 0 || hours > 0) {
        print_u32(hours);
        out_puts("h ");
    }
    print_u32(mins);
    out_puts("m ");
    print_u32(secs % 60);
    out_puts("s\n");
    out_puts("total:  ");
    print_u32(secs);
    out_puts(" sec\n");
    out_puts("last: only current session recorded\n");
}
