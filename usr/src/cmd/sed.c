/*
 * M4KK1 4P1 - sed.c
 * Description: sed command - stream editor (subset)
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * Supported: addresses (line number, $, /re/), the commands s/p/d/q,
 * the -n flag, and the g/p flags on s.  That is the intersection that
 * appears in shell scripts and build rules; the rest of the language
 * (hold space, branches, comma ranges) is not here, and the usage text
 * says so rather than failing silently.
 *
 * The compiled regex is a caller-owned object threaded down explicitly
 * instead of a global: regex_t is ~28 KB, and the only frame with room
 * for it is musr_cmd_sed's (the ring-3 stack is 64 KB).
 */

#include "m4sh.h"
#include "core/regex.h"

#define SED_MAX_CMDS   8
#define SED_LINE_MAX   512

enum {
    SED_ADDR_NONE = 0,
    SED_ADDR_LINE,
    SED_ADDR_LAST,
    SED_ADDR_RE
};

struct sed_cmd {
    int  addr_type;
    int  addr_line;
    char addr_pat[128];
    char cmd;              /* s, p, d, q */
    char pat[128];
    char repl[192];
    int  sub_g;
    int  sub_p;
};

static struct sed_cmd sed_cmds[SED_MAX_CMDS];
static int sed_ncmds;
static int sed_suppress;        /* -n */

/* Read a delimited field starting at *pp (just past the opening
 * delimiter), stopping at an unescaped @delim. */
static int sed_field(const char **pp, char delim, char *out, int osize)
{
    const char *p = *pp;
    int n = 0;

    while (*p && *p != delim) {
        if (*p == '\\' && p[1] == delim) {
            if (n < osize - 1)
                out[n++] = delim;
            p += 2;
            continue;
        }
        if (n < osize - 1)
            out[n++] = *p;
        p++;
    }
    out[n] = '\0';
    if (*p == delim)
        p++;
    *pp = p;
    return n;
}

/**
 * sed_parse - turn a script string into the command table
 * @script: sed script, commands separated by ';' or newline
 *
 * Return: 0 on success, -1 on a syntax error or an empty script.
 */
static int sed_parse(const char *script)
{
    const char *p = script;

    sed_ncmds = 0;
    while (*p) {
        struct sed_cmd *c;

        while (*p == ' ' || *p == '\t' || *p == ';' || *p == '\n')
            p++;
        if (!*p)
            break;
        if (sed_ncmds >= SED_MAX_CMDS) {
            out_puts("sed: too many commands (max 8)\n");
            return -1;
        }
        c = &sed_cmds[sed_ncmds];
        memset(c, 0, sizeof(*c));

        /* ── address ── */
        if (*p >= '0' && *p <= '9') {
            int v = 0;
            while (*p >= '0' && *p <= '9')
                v = v * 10 + (*p++ - '0');
            c->addr_type = SED_ADDR_LINE;
            c->addr_line = v;
        } else if (*p == '$') {
            c->addr_type = SED_ADDR_LAST;
            p++;
        } else if (*p == '/') {
            p++;
            sed_field(&p, '/', c->addr_pat, (int)sizeof(c->addr_pat));
            c->addr_type = SED_ADDR_RE;
        } else {
            c->addr_type = SED_ADDR_NONE;
        }

        if (!*p)
            return -1;

        /* ── command ── */
        c->cmd = *p++;
        if (c->cmd == 's') {
            char delim = *p++;
            if (!delim) {
                out_puts("sed: missing delimiter after s\n");
                return -1;
            }
            sed_field(&p, delim, c->pat, (int)sizeof(c->pat));
            sed_field(&p, delim, c->repl, (int)sizeof(c->repl));
        } else if (c->cmd != 'p' && c->cmd != 'd' && c->cmd != 'q') {
            out_puts("sed: unsupported command '");
            out_putc(c->cmd);
            out_puts("'\n");
            return -1;
        }

        /* ── flags (only s takes any) ── */
        while (*p && *p != ';' && *p != '\n'
               && *p != ' ' && *p != '\t') {
            if (c->cmd == 's') {
                if (*p == 'g')
                    c->sub_g = 1;
                else if (*p == 'p')
                    c->sub_p = 1;
            }
            p++;
        }
        sed_ncmds++;
    }
    return sed_ncmds > 0 ? 0 : -1;
}

/* Copy the replacement text for one match: & is the whole match,
 * \1..\9 are capture groups. */
static void sed_emit_repl(char *out, int osize, int *pos,
                          const char *repl, const char *line,
                          const regex_result_t *res)
{
    const char *r = repl;

    while (*r) {
        int from = -1;
        int to = -1;

        if (*r == '&') {
            from = res->groups[0].start;
            to = res->groups[0].end;
            r++;
        } else if (*r == '\\' && r[1] >= '1' && r[1] <= '9') {
            int g = r[1] - '0';
            if (g <= res->num_groups) {
                from = res->groups[g].start;
                to = res->groups[g].end;
            }
            r += 2;
        } else {
            if (*pos < osize - 1)
                out[(*pos)++] = *r;
            r++;
            continue;
        }
        if (from >= 0 && to >= from) {
            for (int i = from; i < to && *pos < osize - 1; i++)
                out[(*pos)++] = line[i];
        }
    }
    out[*pos] = '\0';
}

/* Apply s/// to one line.  Returns 1 if it changed something. */
static int sed_subst(struct sed_cmd *c, const char *in,
                     char *out, int osize, regex_t *re)
{
    int inpos = 0;
    int outpos = 0;
    int changed = 0;
    int ilen = musr_strlen(in);

    out[0] = '\0';
    if (!re || regex_compile(re, c->pat) < 0)
        return 0;

    while (inpos <= ilen) {
        regex_result_t res;
        int mstart, mend;
        int i;

        if (!regex_search(re, in + inpos, &res))
            break;
        mstart = inpos + res.groups[0].start;
        mend = inpos + res.groups[0].end;

        for (i = inpos; i < mstart && outpos < osize - 1; i++)
            out[outpos++] = in[i];

        /* Group offsets are relative to the search origin; shift them
         * so & and \N index the whole line. */
        for (i = 0; i <= res.num_groups && i < REGEX_MAX_GROUPS; i++) {
            if (res.groups[i].start >= 0)
                res.groups[i].start += inpos;
            if (res.groups[i].end >= 0)
                res.groups[i].end += inpos;
        }
        sed_emit_repl(out, osize, &outpos, c->repl, in, &res);
        changed = 1;

        if (mend <= mstart) {
            /* Empty match: emit one character so the scan advances. */
            if (mstart < ilen && outpos < osize - 1)
                out[outpos++] = in[mstart];
            inpos = mstart + 1;
        } else {
            inpos = mend;
        }
        if (!c->sub_g)
            break;
    }
    for (; inpos < ilen && outpos < osize - 1; inpos++)
        out[outpos++] = in[inpos];
    out[outpos] = '\0';
    return changed;
}

/* Run every parsed command against one line.  Returns 1 to quit. */
static int sed_exec_line(char *work, long lineno, long total_lines,
                         regex_t *re)
{
    char tmp[SED_LINE_MAX];
    int deleted = 0;

    for (int ci = 0; ci < sed_ncmds; ci++) {
        struct sed_cmd *c = &sed_cmds[ci];
        int hit = 0;

        if (c->addr_type == SED_ADDR_NONE) {
            hit = 1;
        } else if (c->addr_type == SED_ADDR_LINE) {
            hit = (c->addr_line == lineno);
        } else if (c->addr_type == SED_ADDR_LAST) {
            hit = (total_lines > 0 && lineno == total_lines);
        } else {
            regex_result_t res;
            hit = (regex_compile(re, c->addr_pat) == 0
                   && regex_search(re, work, &res));
        }
        if (!hit)
            continue;

        if (c->cmd == 's') {
            if (sed_subst(c, work, tmp, (int)sizeof(tmp), re)) {
                musr_strncpy(work, tmp, SED_LINE_MAX);
                if (c->sub_p) {
                    out_puts(work);
                    out_putc('\n');
                }
            }
        } else if (c->cmd == 'p') {
            out_puts(work);
            out_putc('\n');
        } else if (c->cmd == 'd') {
            deleted = 1;
            break;
        } else if (c->cmd == 'q') {
            if (!sed_suppress) {
                out_puts(work);
                out_putc('\n');
            }
            return 1;
        }
    }
    if (!deleted && !sed_suppress) {
        out_puts(work);
        out_putc('\n');
    }
    return 0;
}

/* Apply the whole script to one input stream.  Returns 1 when a "q"
 * command asked to stop. */
static int sed_run_fd(int fd, long total_lines, regex_t *re)
{
    char work[SED_LINE_MAX];
    int n = 0;
    long lineno = 0;
    unsigned char ch;
    int got = 0;

    for (;;) {
        int r = musr_sc_read(fd, &ch, 1);

        if (r != 1 || ch == '\n') {
            if (r != 1 && !got)
                break;              /* clean EOF on a line boundary */
            work[n] = '\0';
            lineno++;
            got = 0;
            n = 0;
            if (sed_exec_line(work, lineno, total_lines, re))
                return 1;
            if (r != 1)
                break;
            continue;
        }
        got = 1;
        if (n < SED_LINE_MAX - 1)
            work[n++] = (char)ch;
    }
    return 0;
}

/* Count the lines in @abs so that "$" is addressable.  Returns -1 when
 * the file cannot be read. */
static long sed_count_lines(const char *abs)
{
    int fd = musr_sc_open(abs, O_RDONLY);
    long n = 0;
    int last_nl = 1;
    unsigned char b;

    if (fd < 0)
        return -1;
    while (musr_sc_read(fd, &b, 1) == 1) {
        if (b == '\n') {
            n++;
            last_nl = 1;
        } else {
            last_nl = 0;
        }
    }
    if (!last_nl)
        n++;
    musr_sc_close(fd);
    return n;
}

/**
 * musr_cmd_sed - edit a stream of text
 * @ac: argument count
 * @av: argument vector
 *
 * sed [-n] [-e] SCRIPT [file...]
 *
 * A file operand is read twice: once to count its lines (so "$" can be
 * addressed) and once to edit them.  Standard input cannot be rewound,
 * so it streams and "$" simply never matches there.
 */
void musr_cmd_sed(int ac, char **av)
{
    /* Function scope on purpose: this is the only frame with room for a
     * 28 KB regex_t under the 64 KB ring-3 stack. */
    regex_t re;
    const char *script = 0;
    int nfiles = 0;

    sed_suppress = 0;

    for (int i = 1; i < ac; i++) {
        if (musr_strcmp(av[i], "-n") == 0) {
            sed_suppress = 1;
        } else if (musr_strcmp(av[i], "-e") == 0 && i + 1 < ac) {
            script = av[++i];
        } else if (av[i][0] == '-' && av[i][1]) {
            out_puts("sed: unknown option ");
            out_puts(av[i]);
            out_puts("\n");
            musr_cmd_status = 1;
            return;
        } else if (!script) {
            script = av[i];
        } else {
            nfiles++;
        }
    }
    if (!script) {
        out_puts("usage: sed [-n] 's/old/new/[g]' [file...]\n");
        musr_cmd_status = 1;
        return;
    }
    if (sed_parse(script) != 0) {
        musr_cmd_status = 1;
        return;
    }

    if (nfiles == 0) {
        sed_run_fd(0, -1, &re);
        return;
    }

    {
        int seen = 0;
        for (int i = 1; i < ac && seen < nfiles; i++) {
            char ap[256];
            long total;
            int fd;

            if (av[i][0] == '-' && av[i][1])
                continue;
            if (av[i] == script)
                continue;
            if (i > 1 && musr_strcmp(av[i - 1], "-e") == 0)
                continue;
            seen++;

            cwd_to_abs(av[i], ap, sizeof(ap));
            total = sed_count_lines(ap);
            if (total < 0) {
                c_red();
                out_puts("sed: ");
                out_puts(av[i]);
                out_puts(": not found\n");
                c_rst();
                musr_cmd_status = 1;
                continue;
            }
            fd = musr_sc_open(ap, O_RDONLY);
            if (fd < 0)
                continue;
            if (sed_run_fd(fd, total, &re)) {
                musr_sc_close(fd);
                return;
            }
            musr_sc_close(fd);
        }
    }
}
