/*
 * M4KK1 4P1 - chmod.c
 * Description: chmod command - change file mode bits
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

/* Octal only: 644, 0644, 0755, 4755.  Symbolic modes (u+x) are not
 * accepted -- the kernel stores a plain mode word and the surface the
 * shell exposes should not pretend otherwise. */
static int parse_mode(const char *s, uint32_t *out)
{
    uint32_t v = 0;
    int digits = 0;

    for (int i = 0; s[i]; i++) {
        if (s[i] < '0' || s[i] > '7')
            return -1;
        v = v * 8 + (uint32_t)(s[i] - '0');
        digits++;
    }
    if (digits == 0 || digits > 5 || v > 07777)
        return -1;
    *out = v;
    return 0;
}

/**
 * musr_cmd_chmod - Change the mode of files
 * @ac: argument count
 * @av: argument vector
 *
 * chmod MODE path...
 *
 * Return: void
 */
void musr_cmd_chmod(int ac, char **av)
{
    uint32_t mode;
    char abs[256];

    if (ac < 3) {
        out_puts("usage: chmod MODE path...\n");
        return;
    }
    if (parse_mode(av[1], &mode) < 0) {
        c_red();
        out_puts("chmod: invalid mode '");
        out_puts(av[1]);
        out_puts("' (octal, e.g. 644)\n");
        c_rst();
        return;
    }
    for (int i = 2; i < ac; i++) {
        cwd_to_abs(av[i], abs, 256);
        if ((int)m4k_sc2(M4K_SYS_CHMOD, (uint32_t)abs, mode) < 0) {
            c_red();
            out_puts("chmod: ");
            out_puts(av[i]);
            out_puts(": cannot change mode\n");
            c_rst();
        }
    }
}
