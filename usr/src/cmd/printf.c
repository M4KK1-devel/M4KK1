/*
 * M4KK1 4P1 - printf.c
 * Description: printf command - formatted output
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * echo cannot emit a number, cannot pad, and cannot promise that its
 * argument stays one line.  Every real shell has printf for exactly
 * those cases, and scripts written elsewhere assume it exists, so its
 * absence was a hard ceiling on what could run here.
 *
 * Supported conversions: %s %c %d %i %u %x %%  and the escapes
 * \\ \n \t \r \f \v \a \b \0NNN.  Field width and precision are parsed
 * and skipped (the text still comes out, just unpadded); this is a
 * shell builtin, not a formatter for reports.
 *
 * POSIX requires the format to be reused while arguments remain, so
 * `printf '%s\n' a b c` prints three lines.  That loop is here.
 */

#include "m4sh.h"

static void pr_uint(uint32_t v, int base)
{
    char b[16];
    int n = 0;

    if (v == 0) {
        out_putc('0');
        return;
    }
    while (v && n < (int)sizeof(b)) {
        int d = (int)(v % (uint32_t)base);
        b[n++] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
        v /= (uint32_t)base;
    }
    while (n-- > 0)
        out_putc(b[n]);
}

static void pr_int(int32_t v)
{
    if (v < 0) {
        out_putc('-');
        pr_uint((uint32_t)(-v), 10);
    } else {
        pr_uint((uint32_t)v, 10);
    }
}

void musr_cmd_printf(int ac, char **av)
{
    const char *fmt;
    int argi = 2;

    if (ac < 2) {
        out_puts("usage: printf format [arg...]\n");
        musr_cmd_status = 1;
        return;
    }
    fmt = av[1];

    for (;;) {
        const char *p = fmt;
        int used_conv = 0;

        while (*p) {
            if (*p == '\\') {
                p++;
                if (!*p) {
                    out_putc('\\');
                    break;
                }
                if (*p == 'n')        out_putc('\n');
                else if (*p == 't')   out_putc('\t');
                else if (*p == 'r')   out_putc('\r');
                else if (*p == 'f')   out_putc('\f');
                else if (*p == 'v')   out_putc('\v');
                else if (*p == 'a')   out_putc('\a');
                else if (*p == 'b')   out_putc('\b');
                else if (*p == '\\')  out_putc('\\');
                else if (*p == '0') {
                    int val = 0;
                    p++;
                    for (int i = 0; i < 3 && *p >= '0' && *p <= '7'; i++) {
                        val = val * 8 + (*p - '0');
                        p++;
                    }
                    out_putc(val);
                    continue;
                } else {
                    out_putc('\\');
                    out_putc(*p);
                }
                p++;
                continue;
            }
            if (*p != '%') {
                out_putc(*p++);
                continue;
            }
            p++;
            if (*p == '%') {
                out_putc('%');
                p++;
                continue;
            }
            /* Width / precision / sign: accepted, not applied. */
            while (*p == '-' || *p == '+' || *p == '.' || *p == '0'
                   || (*p >= '1' && *p <= '9'))
                p++;
            if (!*p) {
                out_putc('%');
                break;
            }

            used_conv = 1;
            {
                const char *a = (argi < ac) ? av[argi++] : "";

                if (*p == 's') {
                    out_puts(a);
                } else if (*p == 'c') {
                    out_putc(a[0] ? a[0] : ' ');
                } else if (*p == 'd' || *p == 'i') {
                    pr_int(musr_atoi(a));
                } else if (*p == 'u') {
                    pr_uint((uint32_t)musr_atoi(a), 10);
                } else if (*p == 'x') {
                    pr_uint((uint32_t)musr_atoi(a), 16);
                } else {
                    /* Unknown conversion: emit it literally. */
                    out_putc('%');
                    out_putc(*p);
                    argi--;
                }
            }
            p++;
        }

        /* Reuse the format while arguments remain (POSIX). */
        if (argi >= ac || !used_conv)
            break;
    }
}
