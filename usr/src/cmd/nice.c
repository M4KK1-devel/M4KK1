/*
 * M4KK1 4P1 - nice.c
 * Description: nice command - inspect/set the scheduling class
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

static const char *prio_name(int p)
{
    switch (p) {
    case 0: return "high";
    case 1: return "normal";
    case 2: return "low";
    default: return "?";
    }
}

static int prio_parse(const char *s)
{
    if (!s) return -1;
    if (s[0] == '0' && s[1] == '\0') return 0;
    if (s[0] == '1' && s[1] == '\0') return 1;
    if (s[0] == '2' && s[1] == '\0') return 2;

    /* Accept the names too; comparing without strcmp keeps this
     * self-contained (m4sh has no strcmp in its freestanding build). */
    const char *names[3] = { "high", "normal", "low" };
    for (int i = 0; i < 3; i++) {
        const char *a = s, *b = names[i];
        while (*a && *b && *a == *b) { a++; b++; }
        if (*a == '\0' && *b == '\0')
            return i;
    }
    return -1;
}

static int parse_pid(const char *s, int *out)
{
    if (!s || !*s) return -1;
    int v = 0;
    for (const char *p = s; *p; p++) {
        if (*p < '0' || *p > '9') return -1;
        v = v * 10 + (*p - '0');
    }
    *out = v;
    return 0;
}

/**
 * musr_cmd_nice - show or change a scheduling class
 * @ac: argument count
 * @av: argument vector
 *
 *   nice                     priority of this shell
 *   nice <pid>               priority of <pid>
 *   nice <pid> high|normal|low|0|1|2
 *
 * HIGH gets a 4x longer CPU quantum, NORMAL is the tuned default, LOW
 * yields on every syscall and sits out every other scheduler pick.
 * Return: void
 */
void musr_cmd_nice(int ac, char **av)
{
    int pid = 0;
    int prio = -1;

    if (ac >= 2) {
        if (parse_pid(av[1], &pid) != 0) {
            out_puts("nice: bad pid\n");
            return;
        }
    }
    if (ac >= 3)
        prio = prio_parse(av[2]);
    if (ac >= 3 && prio < 0) {
        out_puts("nice: priority must be high|normal|low|0|1|2\n");
        return;
    }

    if (prio >= 0) {
        if (m4k_setpriority(pid, prio) != 0) {
            out_puts("nice: setpriority failed (permission or bad pid)\n");
            return;
        }
    }

    int cur = m4k_getpriority(pid);
    if (cur < 0) {
        out_puts("nice: no such process\n");
        return;
    }

    out_puts(prio >= 0 ? "nice: set pid " : "nice: pid ");
    print_u32((uint32_t)(pid == 0 ? m4k_getpid() : pid));
    out_puts(" -> ");
    out_puts(prio_name(cur));
    out_puts("\n");
}
