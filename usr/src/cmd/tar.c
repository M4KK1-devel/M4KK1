/*
 * ==== TAR — POSIX ustar Archiver & .tar.gz Extractor ====
 * M4KK1 4P1 - usr/src/cmd/tar.c
 * Description: Real POSIX ustar tar create (-cf), list (-tf), and extract (-xf)
 *              with built-in RFC 1951 DEFLATE (inflate) support for gzip (.tar.gz)
 *              source archives used by pkgmgr -ic.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

#define TAR_BLK      512
#define TAR_BUF_CAP  (64 * 1024)

static unsigned char tar_raw[TAR_BUF_CAP];
static unsigned char tar_out[TAR_BUF_CAP];

/* ── Minimal RFC 1951 DEFLATE Inflater (stored, fixed & dynamic Huffman) ── */
struct inf_bitstream {
    const unsigned char *src;
    int len;
    int pos;
    uint32_t bitbuf;
    int bitcnt;
};

static uint32_t inf_bits(struct inf_bitstream *bs, int n)
{
    while (bs->bitcnt < n) {
        if (bs->pos >= bs->len)
            return 0;
        bs->bitbuf |= ((uint32_t)bs->src[bs->pos++]) << bs->bitcnt;
        bs->bitcnt += 8;
    }
    uint32_t v = bs->bitbuf & ((1u << n) - 1u);
    bs->bitbuf >>= n;
    bs->bitcnt -= n;
    return v;
}

static void inf_align(struct inf_bitstream *bs)
{
    bs->bitbuf = 0;
    bs->bitcnt = 0;
}

struct inf_huff {
    int count[16];
    int sym[288];
};

static int inf_build_huff(struct inf_huff *h, const uint8_t *lens, int n)
{
    int offs[16];
    for (int i = 0; i < 16; i++) h->count[i] = 0;
    for (int i = 0; i < n; i++) {
        if (lens[i] < 16) h->count[lens[i]]++;
    }
    h->count[0] = 0;
    int sum = 0;
    for (int i = 1; i < 16; i++) {
        offs[i] = sum;
        sum += h->count[i];
    }
    for (int i = 0; i < n; i++) {
        if (lens[i] > 0 && lens[i] < 16)
            h->sym[offs[lens[i]]++] = i;
    }
    return 0;
}

static int inf_decode(struct inf_bitstream *bs, const struct inf_huff *h)
{
    int code = 0, first = 0, idx = 0;
    for (int len = 1; len <= 15; len++) {
        code |= (int)inf_bits(bs, 1);
        int cnt = h->count[len];
        if (code - cnt < first)
            return h->sym[idx + (code - first)];
        idx += cnt;
        first += cnt;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

static int inf_gunzip(const unsigned char *in, int in_len,
                      unsigned char *out, int out_cap)
{
    if (in_len < 18 || in[0] != 0x1Fu || in[1] != 0x8Bu || in[2] != 8u)
        return -1;

    uint8_t flg = in[3];
    int pos = 10;
    if (flg & 0x04u) { /* FEXTRA */
        if (pos + 2 > in_len) return -1;
        int xlen = in[pos] | (in[pos + 1] << 8);
        pos += 2 + xlen;
    }
    if (flg & 0x08u) { /* FNAME */
        while (pos < in_len && in[pos] != 0) pos++;
        pos++;
    }
    if (flg & 0x10u) { /* FCOMMENT */
        while (pos < in_len && in[pos] != 0) pos++;
        pos++;
    }
    if (flg & 0x02u) pos += 2; /* FHCRC */
    if (pos >= in_len) return -1;

    struct inf_bitstream bs;
    bs.src = in;
    bs.len = in_len;
    bs.pos = pos;
    bs.bitbuf = 0;
    bs.bitcnt = 0;

    static const uint16_t lbase[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,
        35,43,51,59,67,83,99,115,131,163,195,227,258
    };
    static const uint8_t lext[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,
        3,3,3,3,4,4,4,4,5,5,5,5,0
    };
    static const uint16_t dbase[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,
        257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
    };
    static const uint8_t dext[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,
        7,7,8,8,9,9,10,10,11,11,12,12,13,13
    };
    static const uint8_t cl_order[19] = {
        16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
    };

    int out_pos = 0;
    int bfinal = 0;
    while (!bfinal) {
        bfinal = (int)inf_bits(&bs, 1);
        int btype = (int)inf_bits(&bs, 2);

        if (btype == 0) {
            inf_align(&bs);
            if (bs.pos + 4 > bs.len) return -1;
            int len = bs.src[bs.pos] | (bs.src[bs.pos + 1] << 8);
            bs.pos += 4;
            if (bs.pos + len > bs.len || out_pos + len > out_cap)
                return -1;
            memcpy(out + out_pos, bs.src + bs.pos, len);
            bs.pos += len;
            out_pos += len;
        } else if (btype == 1 || btype == 2) {
            static struct inf_huff lit_h, dist_h, cl_h;
            uint8_t lens[320];
            if (btype == 1) {
                for (int i = 0; i <= 143; i++) lens[i] = 8;
                for (int i = 144; i <= 255; i++) lens[i] = 9;
                for (int i = 256; i <= 279; i++) lens[i] = 7;
                for (int i = 280; i <= 287; i++) lens[i] = 8;
                inf_build_huff(&lit_h, lens, 288);
                for (int i = 0; i < 32; i++) lens[i] = 5;
                inf_build_huff(&dist_h, lens, 32);
            } else {
                int hlit = (int)inf_bits(&bs, 5) + 257;
                int hdist = (int)inf_bits(&bs, 5) + 1;
                int hclen = (int)inf_bits(&bs, 4) + 4;
                uint8_t cl_lens[19];
                memset(cl_lens, 0, sizeof(cl_lens));
                for (int i = 0; i < hclen; i++)
                    cl_lens[cl_order[i]] = (uint8_t)inf_bits(&bs, 3);
                inf_build_huff(&cl_h, cl_lens, 19);
                int idx = 0;
                int total = hlit + hdist;
                if (total > 320) return -1;
                while (idx < total) {
                    int s = inf_decode(&bs, &cl_h);
                    if (s < 0) return -1;
                    if (s < 16) {
                        lens[idx++] = (uint8_t)s;
                    } else if (s == 16) {
                        int rep = (int)inf_bits(&bs, 2) + 3;
                        uint8_t prev = idx > 0 ? lens[idx - 1] : 0;
                        while (rep-- > 0 && idx < total) lens[idx++] = prev;
                    } else if (s == 17) {
                        int rep = (int)inf_bits(&bs, 3) + 3;
                        while (rep-- > 0 && idx < total) lens[idx++] = 0;
                    } else {
                        int rep = (int)inf_bits(&bs, 7) + 11;
                        while (rep-- > 0 && idx < total) lens[idx++] = 0;
                    }
                }
                inf_build_huff(&lit_h, lens, hlit);
                inf_build_huff(&dist_h, lens + hlit, hdist);
            }

            for (;;) {
                int s = inf_decode(&bs, &lit_h);
                if (s < 0) return -1;
                if (s < 256) {
                    if (out_pos >= out_cap) return -1;
                    out[out_pos++] = (unsigned char)s;
                } else if (s == 256) {
                    break;
                } else {
                    int li = s - 257;
                    if (li < 0 || li >= 29) return -1;
                    int length = lbase[li] + (int)inf_bits(&bs, lext[li]);
                    int ds = inf_decode(&bs, &dist_h);
                    if (ds < 0 || ds >= 30) return -1;
                    int dist = dbase[ds] + (int)inf_bits(&bs, dext[ds]);
                    if (dist <= 0 || dist > out_pos || out_pos + length > out_cap)
                        return -1;
                    for (int k = 0; k < length; k++) {
                        out[out_pos] = out[out_pos - dist];
                        out_pos++;
                    }
                }
            }
        } else {
            return -1;
        }
    }
    return out_pos;
}

/* ── POSIX ustar helpers ── */
static uint32_t tar_parse_octal(const unsigned char *p, int n)
{
    uint32_t v = 0;
    int i = 0;
    while (i < n && (p[i] == ' ' || p[i] == '\0')) i++;
    while (i < n && p[i] >= '0' && p[i] <= '7') {
        v = (v << 3) | (uint32_t)(p[i] - '0');
        i++;
    }
    return v;
}

static void tar_write_octal(unsigned char *dst, int width, uint32_t val)
{
    dst[width - 1] = '\0';
    int i = width - 2;
    for (; i >= 0; i--) {
        dst[i] = (unsigned char)('0' + (val & 7u));
        val >>= 3;
    }
}

static int tar_is_zero_block(const unsigned char *blk)
{
    for (int i = 0; i < TAR_BLK; i++)
        if (blk[i] != 0) return 0;
    return 1;
}

static void tar_ensure_parents(const char *path)
{
    char tmp[256];
    musr_strncpy(tmp, path, sizeof(tmp) - 1);
    tmp[sizeof(tmp) - 1] = '\0';
    for (int i = 1; tmp[i]; i++) {
        if (tmp[i] == '/') {
            tmp[i] = '\0';
            musr_sc_mkdir(tmp);
            tmp[i] = '/';
        }
    }
}

static int tar_write_header(int out_fd_ar, const char *name, uint32_t size,
                            char typeflag)
{
    unsigned char hdr[TAR_BLK];
    memset(hdr, 0, TAR_BLK);
    while (*name == '/') name++;
    musr_strncpy((char *)hdr, name, 99);
    tar_write_octal(hdr + 100, 8, typeflag == '5' ? 0755u : 0644u);
    tar_write_octal(hdr + 108, 8, 0u);
    tar_write_octal(hdr + 116, 8, 0u);
    tar_write_octal(hdr + 124, 12, size);
    tar_write_octal(hdr + 136, 12, 0u);
    memset(hdr + 148, ' ', 8);
    hdr[156] = (unsigned char)typeflag;
    memcpy(hdr + 257, "ustar", 6);
    hdr[263] = '0';
    hdr[264] = '0';

    uint32_t csum = 0;
    for (int i = 0; i < TAR_BLK; i++)
        csum += hdr[i];
    tar_write_octal(hdr + 148, 7, csum);
    hdr[155] = ' ';
    return musr_sc_write(out_fd_ar, hdr, TAR_BLK);
}

static int tar_add_entry(int ar_fd, const char *abs_path,
                         const char *rel_name, int verbose)
{
    if (musr_is_dir(abs_path)) {
        char dname[104];
        musr_strncpy(dname, rel_name, 96);
        dname[96] = '\0';
        int l = musr_strlen(dname);
        if (l > 0 && dname[l - 1] != '/') {
            dname[l] = '/';
            dname[l + 1] = '\0';
        }
        if (dname[0]) {
            tar_write_header(ar_fd, dname, 0, '5');
            if (verbose) { out_puts(dname); out_putc('\n'); }
        }
        int dfd = musr_sc_open(abs_path, O_RDONLY);
        if (dfd < 0) return 0;
        struct dirent de;
        while (musr_sc_getdents(dfd, &de, 1) > 0) {
            if (de.name[0] == '.' &&
                (de.name[1] == '\0' || (de.name[1] == '.' && de.name[2] == '\0')))
                continue;
            char c_abs[256], c_rel[256];
            if (musr_path_join(c_abs, sizeof(c_abs), abs_path, de.name) < 0)
                continue;
            if (rel_name[0])
                musr_path_join(c_rel, sizeof(c_rel), rel_name, de.name);
            else
                musr_strncpy(c_rel, de.name, sizeof(c_rel) - 1);
            tar_add_entry(ar_fd, c_abs, c_rel, verbose);
        }
        musr_sc_close(dfd);
        return 0;
    }

    /* Pass 1: measure exact file size via streaming reads so files >64 KiB
     * are never silently truncated (R3-02). */
    int sfd = musr_sc_open(abs_path, O_RDONLY);
    if (sfd < 0) {
        out_puts("tar: cannot open ");
        out_puts(rel_name);
        out_putc('\n');
        return 1;
    }
    uint32_t total_len = 0;
    for (;;) {
        int r = musr_sc_read(sfd, tar_raw, 4096);
        if (r < 0) {
            musr_sc_close(sfd);
            out_puts("tar: read error on ");
            out_puts(rel_name);
            out_putc('\n');
            return 1;
        }
        if (r == 0) break;
        total_len += (uint32_t)r;
    }
    musr_sc_close(sfd);

    tar_write_header(ar_fd, rel_name, total_len, '0');

    /* Pass 2: stream exact total_len bytes into the archive with full write checks */
    sfd = musr_sc_open(abs_path, O_RDONLY);
    if (sfd < 0) return 1;
    uint32_t written = 0;
    while (written < total_len) {
        uint32_t want = total_len - written;
        if (want > 4096u) want = 4096u;
        int r = musr_sc_read(sfd, tar_raw, (int)want);
        if (r <= 0) {
            musr_sc_close(sfd);
            out_puts("tar: short read on ");
            out_puts(rel_name);
            out_putc('\n');
            return 1;
        }
        int off = 0;
        while (off < r) {
            int w = musr_sc_write(ar_fd, tar_raw + off, r - off);
            if (w <= 0) {
                musr_sc_close(sfd);
                out_puts("tar: write error\n");
                return 1;
            }
            off += w;
        }
        written += (uint32_t)r;
    }
    musr_sc_close(sfd);

    int pad = (int)((TAR_BLK - (total_len % TAR_BLK)) % TAR_BLK);
    if (pad > 0) {
        unsigned char z[TAR_BLK];
        memset(z, 0, pad);
        if (musr_sc_write(ar_fd, z, pad) != pad) {
            out_puts("tar: padding write error\n");
            return 1;
        }
    }
    if (verbose) { out_puts(rel_name); out_putc('\n'); }
    return 0;
}

static int tar_load_archive(const char *path, const unsigned char **data_out,
                            int *len_out)
{
    int fd = musr_sc_open(path, O_RDONLY);
    if (fd < 0) {
        out_puts("tar: cannot open ");
        out_puts(path);
        out_putc('\n');
        return -1;
    }
    int n = 0;
    while (n < TAR_BUF_CAP) {
        int r = musr_sc_read(fd, tar_raw + n, TAR_BUF_CAP - n);
        if (r <= 0) break;
        n += r;
    }
    musr_sc_close(fd);
    if (n <= 0) {
        out_puts("tar: empty archive\n");
        return -1;
    }

    /* Auto-detect gzip (.tar.gz) */
    if (n >= 18 && tar_raw[0] == 0x1Fu && tar_raw[1] == 0x8Bu) {
        int dlen = inf_gunzip(tar_raw, n, tar_out, TAR_BUF_CAP);
        if (dlen < 0) {
            out_puts("tar: gzip decompression failed\n");
            return -1;
        }
        *data_out = tar_out;
        *len_out = dlen;
        return 0;
    }
    *data_out = tar_raw;
    *len_out = n;
    return 0;
}

static void tar_usage(void)
{
    out_puts("Usage: tar -[c|t|x][v][z]f <archive.tar[.gz]> [files...] [-C dir]\n");
    out_puts("  -cf <ar> <files...>   Create POSIX ustar .tar archive\n");
    out_puts("  -tf <ar>              List entries in .tar or .tar.gz archive\n");
    out_puts("  -xf <ar> [-C dir]     Extract .tar or .tar.gz archive\n");
}

/**
 * musr_cmd_tar - POSIX ustar archive & .tar.gz extraction command
 * @ac: argument count
 * @av: argument vector
 *
 * Return: void
 */
void musr_cmd_tar(int ac, char **av)
{
    if (ac < 3 || musr_strcmp(av[1], "-h") == 0 ||
        musr_strcmp(av[1], "--help") == 0) {
        tar_usage();
        musr_cmd_status = (ac < 3) ? 1 : 0;
        return;
    }

    const char *flags = av[1];
    if (flags[0] == '-') flags++;
    int mode = 0; /* 'c', 't', 'x' */
    int verbose = 0;
    int has_f = 0;
    for (int i = 0; flags[i]; i++) {
        if (flags[i] == 'c' || flags[i] == 't' || flags[i] == 'x')
            mode = flags[i];
        else if (flags[i] == 'v')
            verbose = 1;
        else if (flags[i] == 'f')
            has_f = 1;
    }
    if (!mode || !has_f) {
        tar_usage();
        musr_cmd_status = 1;
        return;
    }

    char ar_abs[256];
    cwd_to_abs(av[2], ar_abs, (int)sizeof(ar_abs));

    if (mode == 'c') {
        if (ac < 4) {
            out_puts("tar: -cf requires at least one input file\n");
            musr_cmd_status = 1;
            return;
        }
        int ar_fd = musr_sc_open(ar_abs, O_WRONLY | O_CREAT | O_TRUNC);
        if (ar_fd < 0) {
            out_puts("tar: cannot create ");
            out_puts(av[2]);
            out_putc('\n');
            musr_cmd_status = 1;
            return;
        }
        int err = 0;
        for (int i = 3; i < ac; i++) {
            char f_abs[256];
            cwd_to_abs(av[i], f_abs, (int)sizeof(f_abs));
            const char *rel = av[i];
            while (*rel == '/' || (rel[0] == '.' && rel[1] == '/'))
                rel += (*rel == '/') ? 1 : 2;
            err |= tar_add_entry(ar_fd, f_abs, rel[0] ? rel : musr_basename(f_abs),
                                 verbose);
        }
        unsigned char eof_blks[TAR_BLK * 2];
        memset(eof_blks, 0, sizeof(eof_blks));
        musr_sc_write(ar_fd, eof_blks, (int)sizeof(eof_blks));
        musr_sc_close(ar_fd);
        musr_cmd_status = err ? 1 : 0;
        return;
    }

    /* -tf or -xf */
    char dest_dir[256];
    musr_strncpy(dest_dir, cwd, sizeof(dest_dir) - 1);
    dest_dir[sizeof(dest_dir) - 1] = '\0';
    for (int i = 3; i + 1 < ac; i++) {
        if (musr_strcmp(av[i], "-C") == 0) {
            cwd_to_abs(av[i + 1], dest_dir, (int)sizeof(dest_dir));
            musr_sc_mkdir(dest_dir);
        }
    }

    const unsigned char *data = NULL;
    int dlen = 0;
    if (tar_load_archive(ar_abs, &data, &dlen) != 0) {
        musr_cmd_status = 1;
        return;
    }

    int off = 0;
    int entries = 0;
    while (off + TAR_BLK <= dlen) {
        const unsigned char *hdr = data + off;
        if (tar_is_zero_block(hdr))
            break;
        char name[101];
        memcpy(name, hdr, 100);
        name[100] = '\0';
        uint32_t sz = tar_parse_octal(hdr + 124, 12);
        char type = (char)hdr[156];
        off += TAR_BLK;

        if ((uint32_t)off + sz > (uint32_t)dlen)
            break;

        entries++;
        if (mode == 't') {
            if (verbose) {
                out_putc(type == '5' ? 'd' : '-');
                out_puts("rw-r--r-- ");
                print_pad_u32(sz, 8);
                out_putc(' ');
            }
            out_puts(name);
            out_putc('\n');
        } else {
            /* mode == 'x' */
            const char *rel = name;
            while (*rel == '/' || (rel[0] == '.' && rel[1] == '/'))
                rel += (*rel == '/') ? 1 : 2;
            if (rel[0]) {
                char dst[256];
                musr_path_join(dst, (int)sizeof(dst), dest_dir, rel);
                int dl = musr_strlen(dst);
                if (type == '5' || (dl > 0 && dst[dl - 1] == '/')) {
                    if (dl > 1 && dst[dl - 1] == '/') dst[dl - 1] = '\0';
                    tar_ensure_parents(dst);
                    musr_sc_mkdir(dst);
                } else {
                    tar_ensure_parents(dst);
                    int ofd = musr_sc_open(dst, O_WRONLY | O_CREAT | O_TRUNC);
                    if (ofd >= 0) {
                        if (sz > 0)
                            musr_sc_write(ofd, data + off, (int)sz);
                        musr_sc_close(ofd);
                    }
                }
                if (verbose) {
                    out_puts(rel);
                    out_putc('\n');
                }
            }
        }
        uint32_t blocks = (sz + TAR_BLK - 1u) / TAR_BLK;
        off += (int)(blocks * TAR_BLK);
    }

    if (entries == 0) {
        out_puts("tar: no valid ustar entries found\n");
        musr_cmd_status = 1;
        return;
    }
    musr_cmd_status = 0;
}
