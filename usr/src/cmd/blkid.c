/*
 * M4KK1 4P1 - blkid.c
 * Description: blkid command - display real block devices, MBR/GPT partitions,
 *              and YAFS persistence/cache status parsed from /proc/disks.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

static const char *blk_next_tok(const char *p, char *out, int cap)
{
    int i = 0;
    while (*p == ' ' || *p == '\t')
        p++;
    while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r') {
        if (i < cap - 1)
            out[i++] = *p;
        p++;
    }
    out[i] = '\0';
    return p;
}

static uint32_t blk_parse_u32(const char *s)
{
    uint32_t v = 0;
    while (*s >= '0' && *s <= '9') {
        uint32_t d = (uint32_t)(*s - '0');
        if (v > 429496729u)
            return 0xFFFFFFFFu;
        v = v * 10u + d;
        s++;
    }
    return v;
}

/**
 * musr_cmd_blkid - Display detected block devices, partitions, and YAFS info
 * @ac: argument count
 * @av: argument vector
 *
 * Return: void
 */
void musr_cmd_blkid(int ac, char **av)
{
    (void)ac;
    (void)av;

    static char pbuf[2048];
    int fd = musr_sc_open("/proc/disks", 0);
    if (fd < 0)
        fd = musr_sc_open("/proc/disks", O_RDONLY);
    if (fd < 0)
        fd = musr_sc_open("/sys/proc/disks", 0);

    int have_proc = 0;
    int plen = 0;
    if (fd >= 0) {
        plen = musr_sc_read(fd, pbuf, (int)sizeof(pbuf) - 1);
        musr_sc_close(fd);
        if (plen > 0) {
            pbuf[plen] = '\0';
            have_proc = 1;
        }
    }

    struct statfs fs;
    int have_fs = (musr_sc_statfs(&fs) == 0 && fs.total_blocks > 0);
    int printed_yafs = 0;

    if (have_proc) {
        const char *p = pbuf;
        while (*p) {
            const char *line = p;
            while (*p && *p != '\n')
                p++;
            int llen = (int)(p - line);
            if (*p == '\n')
                p++;
            if (llen <= 0)
                continue;

            char lbuf[160];
            int cpy = llen < (int)sizeof(lbuf) - 1 ? llen : (int)sizeof(lbuf) - 1;
            for (int i = 0; i < cpy; i++)
                lbuf[i] = line[i];
            while (cpy > 0 && lbuf[cpy - 1] == '\r')
                cpy--;
            lbuf[cpy] = '\0';

            char tag[12];
            const char *q = blk_next_tok(lbuf, tag, (int)sizeof(tag));
            if (musr_strcmp(tag, "DISK") == 0) {
                char name[16], ch[8], mode[12], secs[16], mb[16];
                char rds[16], wrs[16], errs[16];
                q = blk_next_tok(q, name, (int)sizeof(name));
                q = blk_next_tok(q, ch, (int)sizeof(ch));
                q = blk_next_tok(q, mode, (int)sizeof(mode));
                q = blk_next_tok(q, secs, (int)sizeof(secs));
                q = blk_next_tok(q, mb, (int)sizeof(mb));
                q = blk_next_tok(q, rds, (int)sizeof(rds));
                q = blk_next_tok(q, wrs, (int)sizeof(wrs));
                q = blk_next_tok(q, errs, (int)sizeof(errs));
                while (*q == ' ' || *q == '\t')
                    q++;
                (void)secs;

                out_puts("/dev/");
                out_puts(name);
                out_puts(": MODEL=\"");
                out_puts(*q ? q : "ATA Disk");
                out_puts("\" SIZE=\"");
                out_puts(mb);
                out_puts("MB\" MODE=\"");
                out_puts(mode);
                out_puts("\" CH=\"");
                out_puts(ch);
                out_puts("\" IO=\"");
                out_puts(rds);
                out_puts("/");
                out_puts(wrs);
                out_puts("/");
                out_puts(errs);
                out_puts("\"\n");
            } else if (musr_strcmp(tag, "PART") == 0) {
                char disk[16], idx[8], scheme[8], ptype[12], lstart[16], lcnt[16];
                q = blk_next_tok(q, disk, (int)sizeof(disk));
                q = blk_next_tok(q, idx, (int)sizeof(idx));
                q = blk_next_tok(q, scheme, (int)sizeof(scheme));
                q = blk_next_tok(q, ptype, (int)sizeof(ptype));
                q = blk_next_tok(q, lstart, (int)sizeof(lstart));
                q = blk_next_tok(q, lcnt, (int)sizeof(lcnt));

                out_puts("/dev/");
                out_puts(disk);
                out_puts("p");
                out_puts(idx);
                out_puts(": PTTYPE=\"");
                out_puts(scheme);
                out_puts("\" PARTTYPE=\"0x");
                out_puts(ptype);
                out_puts("\" START=\"");
                out_puts(lstart);
                out_puts("\" SECTORS=\"");
                out_puts(lcnt);
                out_puts("\"\n");
            } else if (musr_strcmp(tag, "YAFS") == 0) {
                char pers[8], tb[16], ub[16], chits[16], cmiss[16];
                q = blk_next_tok(q, pers, (int)sizeof(pers));
                q = blk_next_tok(q, tb, (int)sizeof(tb));
                q = blk_next_tok(q, ub, (int)sizeof(ub));
                q = blk_next_tok(q, chits, (int)sizeof(chits));
                q = blk_next_tok(q, cmiss, (int)sizeof(cmiss));

                uint32_t hits = blk_parse_u32(chits);
                uint32_t miss = blk_parse_u32(cmiss);
                uint32_t tot_io = hits + miss;
                uint32_t hit_pct = tot_io ? ((hits * 100u) / tot_io) : 100u;

                out_puts("/dev/yafs0: TYPE=\"yafs\" PERSIST=\"");
                out_puts(pers[0] == '1' ? "yes" : "no");
                out_puts("\" BLOCKSIZE=\"");
                print_u32(have_fs ? fs.block_size : 4096u);
                out_puts("\" BLOCKS=\"");
                out_puts(ub);
                out_puts("/");
                out_puts(tb);
                out_puts("\" CACHE=\"");
                print_u32(hit_pct);
                out_puts("% (");
                out_puts(chits);
                out_puts("h/");
                out_puts(cmiss);
                out_puts("m)\"\n");
                printed_yafs = 1;
            }
        }
    }

    if (!printed_yafs) {
        if (!have_fs) {
            out_puts("blkid: error\n");
            return;
        }
        out_puts("/dev/yafs0: TYPE=\"yafs\" BLOCKSIZE=\"");
        print_u32(fs.block_size);
        out_puts("\" TOTAL=\"");
        print_u32(fs.total_blocks);
        out_puts("\" USAGE=\"");
        print_u32(fs.used_blocks * 100u
                  / (fs.total_blocks ? fs.total_blocks : 1u));
        out_puts("%\"\n");
    }
}
