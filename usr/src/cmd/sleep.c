/*
 * M4KK1 4P1 - sleep.c
 * Description: sleep command - delay for a given time
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

/* Parse a duration: plain seconds ("5"), or with a unit suffix
 * ("500ms", "2s", "1m").  Returns milliseconds, or -1 on bad input. */
static int parse_duration(const char *s, uint32_t *ms)
{
    uint32_t v = 0;
    int digits = 0;
    uint32_t scale = 1000;      /* default unit: seconds */

    for (int i = 0; s[i]; i++) {
        if (s[i] >= '0' && s[i] <= '9') {
            v = v * 10 + (uint32_t)(s[i] - '0');
            digits++;
            if (digits > 6)
                return -1;
            continue;
        }
        /* Suffix: only at the end of the string. */
        if (s[i] == 'm' && s[i + 1] == 's' && s[i + 2] == 0) {
            scale = 1;
        } else if (s[i] == 's' && s[i + 1] == 0) {
            scale = 1000;
        } else if (s[i] == 'm' && s[i + 1] == 0) {
            scale = 60 * 1000;
        } else if (s[i] == 'h' && s[i + 1] == 0) {
            scale = 60 * 60 * 1000;
        } else {
            return -1;
        }
        break;
    }
    if (digits == 0)
        return -1;
    *ms = v * scale;
    return 0;
}

/**
 * musr_cmd_sleep - Delay for the given duration
 * @ac: argument count
 * @av: argument vector
 *
 * sleep DURATION...   DURATION in seconds, or with ms/s/m/h suffix.
 * Several durations are summed, as in POSIX.
 *
 * Return: void
 */
void musr_cmd_sleep(int ac, char **av)
{
    uint32_t total = 0;

    if (ac < 2) {
        out_puts("usage: sleep 5 | sleep 200ms | sleep 1m\n");
        return;
    }
    for (int i = 1; i < ac; i++) {
        uint32_t ms;
        if (parse_duration(av[i], &ms) < 0) {
            c_red();
            out_puts("sleep: invalid duration '");
            out_puts(av[i]);
            out_puts("'\n");
            c_rst();
            return;
        }
        total += ms;
    }

    /* m4k_sleep takes a timeout the scheduler may round up; issuing one
     * call per second keeps a long sleep from depending on that. */
    while (total > 0) {
        uint32_t chunk = (total > 1000) ? 1000 : total;
        m4k_sleep(chunk);
        total -= chunk;
    }
}
