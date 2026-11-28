/*
 * M4KK1 4P1 - ln.c
 * Description: ln command - make links
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

/* The path resolver only splices in targets that are absolute (see
 * lookup_path), so a relative target is resolved against the current
 * directory before it is stored.  That differs from POSIX ln(1), which
 * stores the string verbatim, but it is the only form this VFS can
 * follow — and it is what the FHS table itself does.
 */
static void ln_make(const char *target, const char *linkpath)
{
    char tgt[256];
    char lnk[256];
    int r;

    if (target[0] == '/')
        musr_strncpy(tgt, target, sizeof(tgt));
    else
        cwd_to_abs(target, tgt, sizeof(tgt));
    cwd_to_abs(linkpath, lnk, sizeof(lnk));

    r = m4k_symlink(tgt, lnk);
    if (r < 0) {
        c_red();
        out_puts("ln: ");
        out_puts(linkpath);
        out_puts(": cannot create link\n");
        c_rst();
        musr_cmd_status = 1;
    }
}

/**
 * musr_cmd_ln - create a symbolic link
 * @ac: argument count
 * @av: argument vector
 *
 *   ln -s TARGET LINK_NAME
 *   ln -s TARGET... DIRECTORY
 *
 * Hard links are refused with an explanation rather than silently
 * creating a second name: YAFS has a link count in the inode but no
 * way to add a directory entry that shares inode with another, so a
 * "hard link" here would really be a copy.
 */
void musr_cmd_ln(int ac, char **av)
{
    int symbolic = 0;
    int first = 1;

    while (first < ac && av[first][0] == '-' && av[first][1]) {
        if (musr_strcmp(av[first], "-s") == 0)
            symbolic = 1;
        else if (musr_strcmp(av[first], "-sf") == 0
                 || musr_strcmp(av[first], "-fs") == 0)
            symbolic = 1;   /* -f accepted: creation refuses to clobber */
        else if (musr_strcmp(av[first], "--") == 0) {
            first++;
            break;
        } else {
            out_puts("ln: unknown option ");
            out_puts(av[first]);
            out_puts("\n");
            musr_cmd_status = 1;
            return;
        }
        first++;
    }

    if (!symbolic) {
        out_puts("ln: hard links are not supported on YAFS; use ln -s\n");
        musr_cmd_status = 1;
        return;
    }
    if (ac - first < 2) {
        out_puts("usage: ln -s target link_name\n");
        musr_cmd_status = 1;
        return;
    }

    /* Last operand is the destination.  When it names a directory every
     * preceding operand is linked inside it under its own basename. */
    {
        const char *dest = av[ac - 1];
        char dabs[256];
        int ndest = ac - first - 1;

        cwd_to_abs(dest, dabs, sizeof(dabs));
        if (musr_is_dir(dabs)) {
            for (int i = first; i < ac - 1; i++) {
                char lp[256];
                musr_path_join(lp, (int)sizeof(lp), dest,
                               musr_basename(av[i]));
                ln_make(av[i], lp);
            }
            return;
        }
        if (ndest != 1) {
            out_puts("ln: target is not a directory\n");
            musr_cmd_status = 1;
            return;
        }
        ln_make(av[first], dest);
    }
}
