/*
 * M4KK1 4P1 - usr/src/cmd/stacks_gui/crypto.c
 * Description: Bounded buffers, VFS helpers, RFC 6234 SHA-256 & passwd.db.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "stacks.h"

void sb_init(struct st_buf *b, char *mem, int cap)
{
    b->data = mem;
    b->len = 0;
    b->cap = cap;
    if (cap > 0)
        b->data[0] = '\0';
}

void sb_putc(struct st_buf *b, char c)
{
    if (b->len < b->cap - 1) {
        b->data[b->len++] = c;
        b->data[b->len] = '\0';
    }
}

void sb_puts(struct st_buf *b, const char *s)
{
    while (s && *s && b->len < b->cap - 1) {
        b->data[b->len++] = *s++;
    }
    if (b->cap > 0)
        b->data[b->len] = '\0';
}

void sb_put_u32(struct st_buf *b, uint32_t v)
{
    char tmp[16];
    int n = 0;
    do {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v > 0 && n < 15);
    while (n > 0)
        sb_putc(b, tmp[--n]);
}

void sb_put_ip(struct st_buf *b, uint32_t ip)
{
    uint8_t *o = (uint8_t *)&ip;
    for (int i = 3; i >= 0; i--) {
        sb_put_u32(b, (uint32_t)o[i]);
        if (i > 0)
            sb_putc(b, '.');
    }
}

int st_write_file(const char *path, const char *data, int len)
{
    /* Never pass O_TRUNC on YAFS: mkrn_yafs_truncate_inode() can fail
     * after freeing extents and destroy the existing file (see pwd.c:339). */
    int fd = musr_sc_open(path, 0x102); /* O_CREAT | O_WRONLY */
    if (fd < 0)
        fd = musr_sc_open(path, 0x01);  /* fallback */
    if (fd < 0)
        return -1;
    int w = musr_sc_write(fd, data, len);
    musr_sc_close(fd);
    return (w == len) ? 0 : -1;
}

int st_file_exists(const char *path)
{
    int fd = musr_sc_open(path, 0);
    if (fd < 0)
        fd = musr_sc_open(path, O_RDONLY);
    if (fd < 0)
        return 0;
    musr_sc_close(fd);
    return 1;
}

void st_ensure_dir(const char *path)
{
    if (!st_file_exists(path))
        musr_sc_mkdir(path);
}

/* ── Self-contained RFC 6234 SHA-256 (bit-exact with m4sh/lib/pwd.c) ── */

#define ST_SHA256_BLOCK   64
#define ST_SHA256_DIGEST  32
#define ST_SALT_SIZE      16

static const uint32_t st_sha256_k[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
    0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
    0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
    0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

#define ST_ROTR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
#define ST_CH(x, y, z) (((x) & (y)) ^ ((~(x)) & (z)))
#define ST_MAJ(x, y, z) (((x) & (y)) ^ ((x) & (z)) ^ ((y) & (z)))
#define ST_EP0(x) (ST_ROTR(x, 2) ^ ST_ROTR(x, 13) ^ ST_ROTR(x, 22))
#define ST_EP1(x) (ST_ROTR(x, 6) ^ ST_ROTR(x, 11) ^ ST_ROTR(x, 25))
#define ST_SIG0(x) (ST_ROTR(x, 7) ^ ST_ROTR(x, 18) ^ ((x) >> 3))
#define ST_SIG1(x) (ST_ROTR(x, 17) ^ ST_ROTR(x, 19) ^ ((x) >> 10))

struct st_sha256_ctx {
    uint32_t state[8];
    uint32_t count;
    uint32_t total;
    uint8_t buf[ST_SHA256_BLOCK];
};

static void st_sha256_transform(struct st_sha256_ctx *ctx, const uint8_t *blk)
{
    uint32_t w[64], a, b, c, d, e, f, g, h, t1, t2;
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)blk[4 * i] << 24)
             | ((uint32_t)blk[4 * i + 1] << 16)
             | ((uint32_t)blk[4 * i + 2] << 8)
             | (uint32_t)blk[4 * i + 3];
    }
    for (int i = 16; i < 64; i++)
        w[i] = ST_SIG1(w[i - 2]) + w[i - 7] + ST_SIG0(w[i - 15]) + w[i - 16];

    a = ctx->state[0]; b = ctx->state[1]; c = ctx->state[2]; d = ctx->state[3];
    e = ctx->state[4]; f = ctx->state[5]; g = ctx->state[6]; h = ctx->state[7];
    for (int i = 0; i < 64; i++) {
        t1 = h + ST_EP1(e) + ST_CH(e, f, g) + st_sha256_k[i] + w[i];
        t2 = ST_EP0(a) + ST_MAJ(a, b, c);
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

static void st_sha256_init(struct st_sha256_ctx *ctx)
{
    ctx->state[0] = 0x6a09e667u;
    ctx->state[1] = 0xbb67ae85u;
    ctx->state[2] = 0x3c6ef372u;
    ctx->state[3] = 0xa54ff53au;
    ctx->state[4] = 0x510e527fu;
    ctx->state[5] = 0x9b05688cu;
    ctx->state[6] = 0x1f83d9abu;
    ctx->state[7] = 0x5be0cd19u;
    ctx->count = 0;
    ctx->total = 0;
}

static void st_sha256_update(struct st_sha256_ctx *ctx, const uint8_t *data,
                             uint32_t len)
{
    for (uint32_t i = 0; i < len; i++) {
        ctx->buf[ctx->count++] = data[i];
        ctx->total++;
        if (ctx->count == ST_SHA256_BLOCK) {
            st_sha256_transform(ctx, ctx->buf);
            ctx->count = 0;
        }
    }
}

static void st_sha256_final(struct st_sha256_ctx *ctx, uint8_t *digest)
{
    uint32_t bits_lo = ctx->total << 3;
    uint32_t bits_hi = ctx->total >> 29;
    ctx->buf[ctx->count++] = 0x80u;
    if (ctx->count > 56) {
        while (ctx->count < ST_SHA256_BLOCK)
            ctx->buf[ctx->count++] = 0;
        st_sha256_transform(ctx, ctx->buf);
        ctx->count = 0;
    }
    while (ctx->count < 56)
        ctx->buf[ctx->count++] = 0;
    ctx->buf[56] = (uint8_t)((bits_hi >> 24) & 0xFFu);
    ctx->buf[57] = (uint8_t)((bits_hi >> 16) & 0xFFu);
    ctx->buf[58] = (uint8_t)((bits_hi >> 8) & 0xFFu);
    ctx->buf[59] = (uint8_t)(bits_hi & 0xFFu);
    ctx->buf[60] = (uint8_t)((bits_lo >> 24) & 0xFFu);
    ctx->buf[61] = (uint8_t)((bits_lo >> 16) & 0xFFu);
    ctx->buf[62] = (uint8_t)((bits_lo >> 8) & 0xFFu);
    ctx->buf[63] = (uint8_t)(bits_lo & 0xFFu);
    st_sha256_transform(ctx, ctx->buf);
    for (int i = 0; i < 8; i++) {
        digest[4 * i]     = (uint8_t)((ctx->state[i] >> 24) & 0xFFu);
        digest[4 * i + 1] = (uint8_t)((ctx->state[i] >> 16) & 0xFFu);
        digest[4 * i + 2] = (uint8_t)((ctx->state[i] >> 8) & 0xFFu);
        digest[4 * i + 3] = (uint8_t)(ctx->state[i] & 0xFFu);
    }
}

static void st_to_hex(const uint8_t *bin, uint32_t len, char *hex)
{
    static const char hextab[] = "0123456789abcdef";
    for (uint32_t i = 0; i < len; i++) {
        hex[2 * i]     = hextab[(bin[i] >> 4) & 0xFu];
        hex[2 * i + 1] = hextab[bin[i] & 0xFu];
    }
    hex[2 * len] = '\0';
}

/* Generates salt_hex$sha256(password || salt), matching m4sh/lib/pwd.c */
void st_make_salted_hash(const char *password, char *out)
{
    uint8_t salt[ST_SALT_SIZE];
    uint32_t t = (uint32_t)musr_sc_time();
    uint32_t u = musr_sc_uptime();
    uint32_t a = (uint32_t)(uintptr_t)&out;
    for (int i = 0; i < ST_SALT_SIZE; i++) {
        salt[i] = (uint8_t)((t ^ u ^ a ^ (t << (i & 7)) ^ (u >> (i & 7))) & 0xFFu);
        t = t * 1103515245u + 12345u;
        u = u * 1664525u + 1013904223u;
    }
    st_to_hex(salt, ST_SALT_SIZE, out);
    out[2 * ST_SALT_SIZE] = '$';

    struct st_sha256_ctx ctx;
    uint8_t digest[ST_SHA256_DIGEST];
    st_sha256_init(&ctx);
    st_sha256_update(&ctx, (const uint8_t *)password,
                     (uint32_t)ga_strlen(password));
    st_sha256_update(&ctx, salt, ST_SALT_SIZE);
    st_sha256_final(&ctx, digest);
    st_to_hex(digest, ST_SHA256_DIGEST, out + 2 * ST_SALT_SIZE + 1);
}

void st_gen_random_pw(char *out, int len)
{
    static const char alpha[] =
        "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789";
    uint32_t s = (uint32_t)musr_sc_time()
               ^ (musr_sc_uptime() * 2654435761u)
               ^ (uint32_t)(uintptr_t)&out;
    for (int i = 0; i < len; i++) {
        s = s * 1664525u + 1013904223u;
        out[i] = alpha[(s >> 16) % (sizeof(alpha) - 1)];
    }
    out[len] = '\0';
}


/* ── Salted SHA-256 passwd.db persistence (both /export/cfg & /etc) ── */

int persist_user_account(const char *uname, const char *gecos,
                                const char *pw, int is_admin)
{
    static char raw[3072];
    static char outbuf[3584];
    int rlen = 0;
    uint32_t next_uid = 1002u;

    if (!uname || !uname[0] || !pw || !pw[0])
        return -1;

    st_ensure_dir("/etc");
    st_ensure_dir("/export");
    st_ensure_dir("/export/cfg");
    st_ensure_dir("/export/home");
    st_ensure_dir("/home");
    st_ensure_dir("/export/PATH");

    /* Read existing passwd.db using flags=0 (same as m4sh/lib/pwd.c:239) */
    int fd = musr_sc_open("/export/cfg/passwd.db", 0);
    if (fd < 0)
        fd = musr_sc_open("/etc/passwd.db", 0);
    if (fd >= 0) {
        rlen = musr_sc_read(fd, raw, (int)sizeof(raw) - 1);
        musr_sc_close(fd);
        if (rlen < 0)
            rlen = 0;
    }
    raw[rlen] = '\0';

    /* Build salted SHA-256 hash */
    char hash[128];
    st_make_salted_hash(pw, hash);

    /* Copy all existing lines (preserving root/testuser/nobody), replacing
     * uname only if already present. */
    struct st_buf sb;
    sb_init(&sb, outbuf, (int)sizeof(outbuf));
    uint32_t existing_uid = 0;
    int preserved_lines = 0;
    int saw_root = 0;

    int i = 0;
    while (i < rlen) {
        int start = i;
        while (i < rlen && raw[i] != '\n')
            i++;
        int llen = i - start;
        if (i < rlen && raw[i] == '\n')
            i++;
        if (llen <= 0)
            continue;

        /* Extract username before first ':' */
        char luser[64];
        int ui = 0;
        while (ui < llen && raw[start + ui] != ':' && ui < 63) {
            luser[ui] = raw[start + ui];
            ui++;
        }
        luser[ui] = '\0';

        /* Extract uid after first ':' */
        uint32_t luid = 0;
        if (ui < llen && raw[start + ui] == ':') {
            int p = ui + 1;
            while (p < llen && raw[start + p] >= '0' && raw[start + p] <= '9') {
                luid = luid * 10u + (uint32_t)(raw[start + p] - '0');
                p++;
            }
            if (luid >= next_uid && luid < 60000u)
                next_uid = luid + 1u;
        }

        if (musr_strcmp(luser, uname) == 0) {
            existing_uid = luid;
            if (musr_strcmp(luser, "root") == 0)
                saw_root = 1;
            continue;  /* replace with updated entry below */
        }

        if (musr_strcmp(luser, "root") == 0)
            saw_root = 1;

        for (int k = 0; k < llen; k++)
            sb_putc(&sb, raw[start + k]);
        sb_putc(&sb, '\n');
        preserved_lines++;
    }

    uint32_t uid = existing_uid ? existing_uid : next_uid;
    uint32_t gid = is_admin ? 1001u : 1002u;

    /* Format: username:uid:gid:home:shell:gecos:salt_hex$sha256_hex */
    sb_puts(&sb, uname);
    sb_putc(&sb, ':');
    sb_put_u32(&sb, uid);
    sb_putc(&sb, ':');
    sb_put_u32(&sb, gid);
    sb_puts(&sb, ":/home/");
    sb_puts(&sb, uname);
    sb_puts(&sb, ":/bin/m4sh:");
    sb_puts(&sb, (gecos && gecos[0]) ? gecos : uname);
    sb_putc(&sb, ':');
    sb_puts(&sb, hash);
    sb_putc(&sb, '\n');

    /* Safety: never clobber /export/cfg/passwd.db if existing root entry
     * could not be read; always write /etc/passwd.db. */
    int r1 = -1;
    if (saw_root || preserved_lines > 0) {
        r1 = st_write_file("/export/cfg/passwd.db", sb.data, sb.len);
    } else {
        ser_puts("[STACKS] WARN: skipped /export/cfg/passwd.db overwrite (no root read)\n");
    }
    int r2 = st_write_file("/etc/passwd.db", sb.data, sb.len);

    /* Create user directories & PATH */
    char pbuf[96];
    struct st_buf pb;
    sb_init(&pb, pbuf, (int)sizeof(pbuf));
    sb_puts(&pb, "/home/");
    sb_puts(&pb, uname);
    st_ensure_dir(pb.data);

    sb_init(&pb, pbuf, (int)sizeof(pbuf));
    sb_puts(&pb, "/export/home/");
    sb_puts(&pb, uname);
    st_ensure_dir(pb.data);

    sb_init(&pb, pbuf, (int)sizeof(pbuf));
    sb_puts(&pb, "/export/cfg/");
    sb_puts(&pb, uname);
    st_ensure_dir(pb.data);

    sb_init(&pb, pbuf, (int)sizeof(pbuf));
    sb_puts(&pb, "/export/PATH/");
    sb_puts(&pb, uname);
    const char *def_path = "/bin:/usr/bin:/usr/local/bin";
    st_write_file(pb.data, def_path, ga_strlen(def_path));

    /* Update /export/cfg/groups.db with new user */
    if (is_admin) {
        char gbuf[256];
        struct st_buf gb;
        sb_init(&gb, gbuf, (int)sizeof(gbuf));
        sb_puts(&gb, "prime:1001:root,testuser,");
        sb_puts(&gb, uname);
        sb_puts(&gb, "\nstaff:1002:\n");
        st_write_file("/export/cfg/groups.db", gb.data, gb.len);
    }

    ser_puts("[STACKS] USER CREATED ");
    ser_puts(uname);
    ser_puts(" (salted SHA-256 -> /etc/passwd.db & /export/cfg/passwd.db)\n");
    return (r1 == 0 || r2 == 0) ? 0 : -1;
}

int validate_and_save_user(int allow_autogen)
{
    if (!usr_name[0]) {
        musr_strncpy(usr_msg, "Username cannot be empty", sizeof(usr_msg) - 1);
        usr_msg_err = 1;
        return -1;
    }
    char pw_use[36];
    if (usr_pass[0]) {
        if (ga_strlen(usr_pass) < 3) {
            musr_strncpy(usr_msg, "Password must be at least 3 chars",
                         sizeof(usr_msg) - 1);
            usr_msg_err = 1;
            return -1;
        }
        if (usr_conf[0] && musr_strcmp(usr_pass, usr_conf) != 0) {
            musr_strncpy(usr_msg, "Password confirmation does not match",
                         sizeof(usr_msg) - 1);
            usr_msg_err = 1;
            return -1;
        }
        musr_strncpy(pw_use, usr_pass, sizeof(pw_use) - 1);
    } else if (allow_autogen) {
        /* Per-install random password (no hardcoded credential) */
        st_gen_random_pw(pw_use, 10);
        char fb_buf[128];
        struct st_buf fb;
        sb_init(&fb, fb_buf, (int)sizeof(fb_buf));
        sb_puts(&fb, "Stacks generated password for ");
        sb_puts(&fb, usr_name);
        sb_puts(&fb, ": ");
        sb_puts(&fb, pw_use);
        sb_putc(&fb, '\n');
        st_write_file("/export/cfg/stacks_firstboot.txt", fb.data, fb.len);
    } else {
        musr_strncpy(usr_msg, "Enter a password (min 3 chars)",
                     sizeof(usr_msg) - 1);
        usr_msg_err = 1;
        return -1;
    }

    if (persist_user_account(usr_name, usr_gecos, pw_use, usr_admin) == 0) {
        usr_saved = 1;
        usr_msg_err = 0;
        struct st_buf mb;
        sb_init(&mb, usr_msg, (int)sizeof(usr_msg));
        sb_puts(&mb, "Saved '");
        sb_puts(&mb, usr_name);
        sb_puts(&mb, "' to /etc/passwd.db (SHA-256)");
        return 0;
    }
    musr_strncpy(usr_msg, "Error writing passwd.db", sizeof(usr_msg) - 1);
    usr_msg_err = 1;
    return -1;
}
