/*
 * M4KK1 4P1 - which.c
 * Description: which command - locate a command
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

static const char *which_dirs[] = {
    "/usr/bin", "/bin", "/usr/local/bin", 0
};

static int which_is_builtin(const char *name)
{
    for (int i = 0; musr_cmd_table[i].name; i++)
        if (musr_strcmp(musr_cmd_table[i].name, name) == 0)
            return 1;
    return 0;
}

static int which_is_elf(const char *path)
{
    unsigned char m[4];
    int fd = musr_sc_open(path, O_RDONLY);
    int n;

    if (fd < 0)
        return 0;
    n = musr_sc_read(fd, m, 4);
    musr_sc_close(fd);
    return n == 4 && m[0] == 0x7F && m[1] == 'E'
           && m[2] == 'L' && m[3] == 'F';
}

/**
 * musr_cmd_which - report where a command comes from
 * @ac: argument count
 * @av: argument vector
 *
 * Most commands are built into m4sh (the whole command set is linked
 * into the shell ELF), so "which ls" has to say so rather than lie
 * about a /bin/ls that does not exist.  Only real ELF programs are
 * reported with a path.
 */
void musr_cmd_which(int ac, char **av)
{
    if (ac < 2) {
        out_puts("usage: which command...\n");
        musr_cmd_status = 1;
        return;
    }
    for (int i = 1; i < ac; i++) {
        const char *name = av[i];
        int found = 0;

        if (which_is_builtin(name)) {
            out_puts(name);
            out_puts(": shell builtin\n");
            continue;
        }
        for (int d = 0; which_dirs[d] && !found; d++) {
            char path[256];
            musr_path_join(path, (int)sizeof(path), which_dirs[d], name);
            if (which_is_elf(path)) {
                out_puts(path);
                out_putc('\n');
                found = 1;
            }
        }
        if (!found) {
            c_red();
            out_puts("which: no ");
            out_puts(name);
            out_puts(" in PATH\n");
            c_rst();
            musr_cmd_status = 1;
        }
    }
}
