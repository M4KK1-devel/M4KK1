/*
 * M4KK1 4P1 - time.c
 * Description: time command - measure command execution time
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

/**
 * musr_cmd_time - Measure and display execution time of a command
 * @ac: argument count
 * @av: argument vector
 *
 * Measured with the timer-driven uptime clock, not the epoch clock:
 * QEMU boots without an RTC in this configuration ("RTC/CMOS skipped"),
 * so the epoch clock is frozen and every measurement used to read
 * "0 sec".  uptime advances at the 1 kHz tick and is what sleep() is
 * actually scheduled against.
 *
 * Return: void
 */
void musr_cmd_time(int ac, char **av)
{
    uint32_t t0;
    musr_cmd_f f = NULL;

    if (ac < 2) {
        out_puts("usage: time <cmd> [args...]\n");
        return;
    }
    for (int i = 0; musr_cmd_table[i].name; i++)
        if (musr_strcmp(av[1], musr_cmd_table[i].name) == 0) {
            f = musr_cmd_table[i].func;
            break;
        }
    if (!f) {
        c_red();
        out_puts("time: unknown command\n");
        c_rst();
        return;
    }

    t0 = musr_sc_uptime();
    f(ac - 1, av + 1);
    {
        uint32_t ms = musr_sc_uptime() - t0;
        out_puts("time: ");
        print_u32(ms);
        out_puts(" ms (");
        print_u32(ms / 1000);
        out_puts(".");
        print_u32((ms % 1000) / 100);
        out_puts(" sec)\n");
    }
}
