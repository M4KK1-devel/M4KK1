/*
 * M4KK1 4P1 - tr.c
 * Description: tr command - translate or delete characters
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

/* Expand a SET argument into a byte table.
 *
 * Supports the escapes that matter on a terminal (\n, \t, \r, \\) and
 * the range form a-z, which is what every real use of tr relies on
 * ("tr a-z A-Z", "tr \n \t").  Returns the number of bytes. */
static int tr_expand(const char *s, unsigned char *out, int max)
{
    int n = 0;

    while (*s && n < max) {
        unsigned char c;

        if (*s == '\\' && s[1]) {
            s++;
            switch (*s) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case '0': c = '\0'; break;
            case '\\': c = '\\'; break;
            default:  c = (unsigned char)*s; break;
            }
            s++;
            out[n++] = c;
            continue;
        }
        /* Range: X-Y, but only when Y follows a literal X. */
        if (s[1] == '-' && s[2] && s[2] != '\\') {
            unsigned char lo = (unsigned char)s[0];
            unsigned char hi = (unsigned char)s[2];
            s += 3;
            if (hi >= lo) {
                for (unsigned int c = lo; c <= hi && n < max; c++)
                    out[n++] = (unsigned char)c;
            }
            continue;
        }
        out[n++] = (unsigned char)*s;
        s++;
    }
    return n;
}

/**
 * musr_cmd_tr - translate, squeeze or delete characters from stdin
 * @ac: argument count
 * @av: argument vector
 *
 *   tr SET1 SET2      translate SET1[i] to SET2[i]
 *   tr -d SET1        delete every character in SET1
 *   tr -s SET1 [SET2] squeeze runs of a character into one
 *
 * Reads stdin only, like the real thing: `cat f | tr a-z A-Z`.
 */
void musr_cmd_tr(int ac, char **av)
{
    unsigned char set1[512], set2[512];
    int n1 = 0, n2 = 0;
    int del = 0, squeeze = 0;
    int ai = 1;
    unsigned char map[256];
    int last_out = -1;
    char buf[256];
    char out[256];
    int n, o;

    while (ai < ac && av[ai][0] == '-' && av[ai][1]) {
        if (musr_strcmp(av[ai], "-d") == 0)
            del = 1;
        else if (musr_strcmp(av[ai], "-s") == 0)
            squeeze = 1;
        else if (musr_strcmp(av[ai], "-ds") == 0
                 || musr_strcmp(av[ai], "-sd") == 0) {
            del = 1;
            squeeze = 1;
        } else if (musr_strcmp(av[ai], "--") == 0) {
            ai++;
            break;
        } else {
            break;      /* a SET starting with '-' */
        }
        ai++;
    }
    if (ai >= ac) {
        out_puts("usage: tr [-d] [-s] set1 [set2]\n");
        musr_cmd_status = 1;
        return;
    }
    n1 = tr_expand(av[ai++], set1, (int)sizeof(set1));
    if (ai < ac)
        n2 = tr_expand(av[ai], set2, (int)sizeof(set2));
    if (!del && n2 == 0) {
        out_puts("tr: missing operand\n");
        musr_cmd_status = 1;
        return;
    }

    for (int i = 0; i < 256; i++)
        map[i] = (unsigned char)i;
    if (!del) {
        for (int i = 0; i < n1; i++) {
            /* POSIX: if SET2 is short, its last character is repeated. */
            unsigned char to = (i < n2) ? set2[i] : set2[n2 - 1];
            map[set1[i]] = to;
        }
    }

    while ((n = musr_sc_read(0, buf, (int)sizeof(buf))) > 0) {
        o = 0;
        for (int i = 0; i < n; i++) {
            unsigned char c = (unsigned char)buf[i];

            if (o >= (int)sizeof(out)) {
                for (int k = 0; k < o; k++)
                    out_putc(out[k]);
                o = 0;
            }
            if (del) {
                int drop = 0;
                for (int k = 0; k < n1; k++)
                    if (set1[k] == c) {
                        drop = 1;
                        break;
                    }
                if (drop)
                    continue;
                /* -d -s squeezes what survives deletion. */
                if (squeeze) {
                    if (last_out == (int)c)
                        continue;
                    last_out = (int)c;
                }
                out[o++] = (char)c;
                continue;
            }
            c = map[c];
            if (squeeze && last_out == (int)c)
                continue;
            last_out = (int)c;
            out[o++] = (char)c;
        }
        for (int k = 0; k < o; k++)
            out_putc(out[k]);
    }
}
