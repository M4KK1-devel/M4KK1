/*
 * M4KK1 4P1 - mkdir.c
 * Description: mkdir command - create directories
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

/* Create one path, optionally creating missing parents.
 *
 * "Already exists" is only tolerated when the existing node really is a
 * directory: `mkdir -p /a/b` must be idempotent, but `mkdir -p /etc/x`
 * where /etc is a file must fail loudly instead of reporting success. */
static int mkdir_one(const char *abs, int parents)
{
    char tmp[256];
    int len;

    if (!parents)
        return musr_sc_mkdir(abs);

    len = musr_strlen(abs);
    if (len <= 0 || len >= 256)
        return -1;
    musr_strncpy(tmp, abs, sizeof(tmp));

    for (int i = 1; i <= len; i++) {
        char save;
        if (tmp[i] != '/' && tmp[i] != 0)
            continue;
        save = tmp[i];
        tmp[i] = 0;
        if (musr_sc_mkdir(tmp) < 0 && !musr_is_dir(tmp)) {
            tmp[i] = save;
            return -1;
        }
        tmp[i] = save;
        if (save == 0)
            break;
    }
    return 0;
}

/**
 * musr_cmd_mkdir - Create directories
 * @ac: argument count
 * @av: argument vector
 *
 * Supports -p (create missing parents) and several operands.
 *
 * Return: void
 */
void musr_cmd_mkdir(int ac, char **av)
{
    const char *op[32];
    char abs[256];
    int nop = 0, parents = 0;

    for (int i = 1; i < ac; i++) {
        const char *a = av[i];
        if (a[0] == '-' && a[1] != 0) {
            for (int k = 1; a[k]; k++) {
                if (a[k] == 'p') {
                    parents = 1;
                } else {
                    c_red();
                    out_puts("mkdir: unknown option -");
                    out_putc(a[k]);
                    out_puts("\n");
                    c_rst();
                    out_puts("usage: mkdir [-p] dir...\n");
                    return;
                }
            }
        } else if (nop < 32) {
            op[nop++] = a;
        }
    }

    if (nop == 0) {
        out_puts("usage: mkdir [-p] dir...\n");
        return;
    }

    for (int i = 0; i < nop; i++) {
        cwd_to_abs(op[i], abs, 256);
        if (mkdir_one(abs, parents) < 0) {
            c_red();
            out_puts("mkdir: ");
            out_puts(op[i]);
            out_puts(": cannot create directory\n");
            c_rst();
        }
    }
}
