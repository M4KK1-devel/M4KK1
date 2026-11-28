/*
 * M4KK1 4P1 - tee.c
 * Description: tee command - copy standard input to output and files
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

#define TEE_MAX_FILES 16

/* There is no O_APPEND in this VFS, so "-a" keeps the old contents by
 * reading them back before truncating — the same technique the shell's
 * own ">>" uses.  Files here are small configuration and log files, so
 * a whole-file round trip is acceptable. */
static int tee_open_append(const char *abs)
{
    char old[2048];
    int n = 0;
    int fd = musr_sc_open(abs, O_RDONLY);

    if (fd >= 0) {
        n = musr_sc_read(fd, old, (int)sizeof(old));
        musr_sc_close(fd);
    }
    fd = musr_sc_open(abs, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd >= 0 && n > 0)
        musr_sc_write(fd, old, (uint32_t)n);
    return fd;
}

/**
 * musr_cmd_tee - duplicate stdin to stdout and to each file
 * @ac: argument count
 * @av: argument vector
 *
 * tee [-a] [file...]
 *
 * Used to keep a copy of a pipeline: `make 2>&1 | tee build.log`.
 */
void musr_cmd_tee(int ac, char **av)
{
    int fds[TEE_MAX_FILES];
    int nf = 0;
    int append = 0;
    char buf[512];
    int n;

    for (int i = 1; i < ac; i++) {
        if (musr_strcmp(av[i], "-a") == 0) {
            append = 1;
            continue;
        }
        if (nf >= TEE_MAX_FILES) {
            c_red();
            out_puts("tee: too many files\n");
            c_rst();
            musr_cmd_status = 1;
            break;
        }
        char ap[256];
        cwd_to_abs(av[i], ap, sizeof(ap));
        int fd = append ? tee_open_append(ap)
                        : musr_sc_open(ap, O_WRONLY | O_CREAT | O_TRUNC);
        if (fd < 0) {
            c_red();
            out_puts("tee: ");
            out_puts(av[i]);
            out_puts(": cannot write\n");
            c_rst();
            musr_cmd_status = 1;
            continue;
        }
        fds[nf++] = fd;
    }

    while ((n = musr_sc_read(0, buf, (int)sizeof(buf))) > 0) {
        if (out_fd == 1) {
            for (int i = 0; i < n; i++)
                ser_putc(buf[i]);
        } else {
            int off = 0;
            while (off < n) {
                int w = musr_sc_write(out_fd, buf + off,
                                      (uint32_t)(n - off));
                if (w <= 0)
                    break;
                off += w;
            }
        }
        for (int f = 0; f < nf; f++) {
            int off = 0;
            while (off < n) {
                int w = musr_sc_write(fds[f], buf + off,
                                      (uint32_t)(n - off));
                if (w <= 0) {
                    musr_cmd_status = 1;
                    break;
                }
                off += w;
            }
        }
    }
    for (int f = 0; f < nf; f++)
        musr_sc_close(fds[f]);
}
