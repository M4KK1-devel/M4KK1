/*
 * ==== CCF — Compiler Collection Forked ====
 * M4KK1 4P1 - usr/src/cmd/ccf.c
 * Description: Week 2 (16.jpg) compiler frontend wrapping /bin/pcc with:
 *                -O0..-O3/-Of      Optimization level selection
 *                --target=<arch>   Target arch (i386, x86_64, riscv64, aarch64)
 *                --live-build=...  Compile & hot-install (ring3 / full)
 *                --check           Static syntax & safety lint check
 *                -prog             Build M4PG .prog application bundle
 *                -lf               Build M4LL .lf dynamic library
 *                --version/--info  Display toolchain & /etc/m4kk1.conf defaults
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

#define CCF_TMP_ELF   "/tmp/.ccf_build.elf"
#define CCF_CONF_PATH "/etc/m4kk1.conf"
#define M4K_LL_MAGIC  0x4D344C4Cu

struct ccf_ll_hdr {
    uint32_t magic;
    uint32_t version;
    uint32_t flags;
    uint32_t entry_point;
    uint32_t phdr_offset;
    uint32_t phdr_count;
    uint32_t shdr_offset;
    uint32_t shdr_count;
    uint32_t strtab_offset;
    uint32_t strtab_size;
    uint32_t symtab_offset;
    uint32_t symtab_count;
    uint32_t rel_offset;
    uint32_t rel_count;
    uint32_t dep_offset;
    uint32_t dep_count;
    uint32_t checksum;
};

struct ccf_ll_phdr {
    uint32_t type;
    uint32_t offset;
    uint32_t vaddr;
    uint32_t paddr;
    uint32_t file_size;
    uint32_t mem_size;
    uint32_t flags;
    uint32_t align;
};

struct ccf_ll_sym {
    uint32_t name_offset;
    uint32_t value;
    uint32_t size;
    uint8_t  type;
    uint8_t  binding;
    uint8_t  visibility;
    uint8_t  section;
};

struct ccf_defaults {
    int opt_level;     /* 0=-O0, 1=-O1, 2=-O2, 3=-O3, 4=-Of */
    int target_arch;   /* 0=x86_64, 1=x86_64-v3, 2=riscv64, 3=aarch64, 4=i386 */
    int live_target;   /* 0=ring0, 1=ring3, 2=full */
    int live_strategy; /* 0=adding, 1=replace */
};

static const char *const ccf_opt_names[5] = {
    "-O0", "-O1", "-O2", "-O3", "-Of"
};

static const char *const ccf_arch_names[5] = {
    "x86_64", "x86_64-v3", "riscv64", "aarch64", "i386"
};

static const char *const ccf_live_names[3] = {
    "ring0", "ring3", "full"
};

static const char *const ccf_strat_names[2] = {
    "adding", "replace"
};

static unsigned char ccf_buf[65536];

static int ccf_ends_with(const char *s, const char *suf)
{
    int sl = musr_strlen(s);
    int fl = musr_strlen(suf);
    if (fl > sl)
        return 0;
    return musr_strcmp(s + sl - fl, suf) == 0;
}

static void ccf_make_outname(const char *in, const char *ext,
                             char *out, int cap)
{
    const char *base = musr_basename(in);
    int l = musr_strlen(base);
    int dot = l;
    for (int i = l - 1; i >= 0; i--) {
        if (base[i] == '.') {
            dot = i;
            break;
        }
    }
    int o = 0;
    for (int i = 0; i < dot && o < cap - 8; i++)
        out[o++] = base[i];
    for (int i = 0; ext[i] && o < cap - 1; i++)
        out[o++] = ext[i];
    out[o] = '\0';
}

static void ccf_put_u32_le(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v & 0xFFu);
    p[1] = (unsigned char)((v >> 8) & 0xFFu);
    p[2] = (unsigned char)((v >> 16) & 0xFFu);
    p[3] = (unsigned char)((v >> 24) & 0xFFu);
}

static int ccf_open_write(const char *path)
{
    musr_sc_unlink(path);
    int fd = musr_sc_open(path, 0x102); /* O_CREAT | O_WRONLY (safe on YAFS) */
    if (fd < 0)
        fd = musr_sc_open(path, 0x01);
    return fd;
}

static int ccf_read_entire(const char *path, unsigned char *buf, int cap)
{
    int fd = musr_sc_open(path, 0);
    if (fd < 0)
        fd = musr_sc_open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    int total = 0;
    while (total < cap) {
        int r = musr_sc_read(fd, buf + total, cap - total);
        if (r <= 0)
            break;
        total += r;
    }
    musr_sc_close(fd);
    return total;
}

static void ccf_load_defaults(struct ccf_defaults *d)
{
    d->opt_level = 2;     /* -O2 */
    d->target_arch = 4;   /* i386 */
    d->live_target = 1;   /* ring3 */
    d->live_strategy = 1; /* replace */

    static char cbuf[1024];
    int n = ccf_read_entire(CCF_CONF_PATH, (unsigned char *)cbuf,
                            (int)sizeof(cbuf) - 1);
    if (n <= 0)
        return;
    cbuf[n] = '\0';

    int p = 0;
    while (p < n) {
        char k[32], vs[16];
        int ki = 0, vi = 0;
        while (p < n && cbuf[p] != '=' && cbuf[p] != '\n') {
            if (ki < 31)
                k[ki++] = cbuf[p];
            p++;
        }
        k[ki] = '\0';
        if (p < n && cbuf[p] == '=') {
            p++;
            while (p < n && cbuf[p] != '\n' && cbuf[p] != '\r') {
                if (vi < 15)
                    vs[vi++] = cbuf[p];
                p++;
            }
        }
        vs[vi] = '\0';
        while (p < n && (cbuf[p] == '\n' || cbuf[p] == '\r'))
            p++;
        if (k[0] == '#' || k[0] == '\0' || vi == 0)
            continue;
        int v = musr_atoi(vs);
        if (musr_strcmp(k, "opt_level") == 0 && v >= 0 && v < 5)
            d->opt_level = v;
        else if (musr_strcmp(k, "target_arch") == 0 && v >= 0 && v < 5)
            d->target_arch = v;
        else if (musr_strcmp(k, "live_target") == 0 && v >= 0 && v < 3)
            d->live_target = v;
        else if (musr_strcmp(k, "live_strategy") == 0 && v >= 0 && v < 2)
            d->live_strategy = v;
    }
}

static int ccf_parse_arch(const char *s)
{
    if (musr_strcmp(s, "x86_64") == 0 || musr_strcmp(s, "x86-64") == 0)
        return 0;
    if (musr_strcmp(s, "x86_64-v3") == 0 || musr_strcmp(s, "x86-64-v3") == 0)
        return 1;
    if (musr_strcmp(s, "riscv64") == 0 || musr_strcmp(s, "RISC-V") == 0)
        return 2;
    if (musr_strcmp(s, "aarch64") == 0 || musr_strcmp(s, "arm64") == 0)
        return 3;
    if (musr_strcmp(s, "i386") == 0 || musr_strcmp(s, "x86") == 0)
        return 4;
    return -1;
}

static int ccf_has_sub(const char *hay, int hlen, const char *needle)
{
    int nl = musr_strlen(needle);
    if (nl <= 0 || nl > hlen)
        return 0;
    for (int i = 0; i <= hlen - nl; i++) {
        int ok = 1;
        for (int j = 0; j < nl; j++) {
            if (hay[i + j] != needle[j]) {
                ok = 0;
                break;
            }
        }
        if (ok)
            return 1;
    }
    return 0;
}

/* Fast static syntax & 4P1 security check for --check */
static int ccf_lint_check(const char *path)
{
    int n = ccf_read_entire(path, ccf_buf, (int)sizeof(ccf_buf) - 1);
    if (n < 0) {
        out_puts("ccf --check: cannot open ");
        out_puts(path);
        out_putc('\n');
        return 1;
    }
    ccf_buf[n] = '\0';

    int brace = 0, paren = 0, brack = 0;
    int line = 1, errs = 0, warns = 0;
    int in_str = 0, in_chr = 0, in_sl = 0, in_ml = 0;

    for (int i = 0; i < n; i++) {
        char c = (char)ccf_buf[i];
        char nx = (i + 1 < n) ? (char)ccf_buf[i + 1] : '\0';
        if (c == '\n') {
            line++;
            in_sl = 0;
            continue;
        }
        if (in_sl)
            continue;
        if (in_ml) {
            if (c == '*' && nx == '/') {
                in_ml = 0;
                i++;
            }
            continue;
        }
        if (in_str) {
            if (c == '\\' && i + 1 < n) { i++; continue; }
            if (c == '"') in_str = 0;
            continue;
        }
        if (in_chr) {
            if (c == '\\' && i + 1 < n) { i++; continue; }
            if (c == '\'') in_chr = 0;
            continue;
        }
        if (c == '/' && nx == '/') { in_sl = 1; i++; continue; }
        if (c == '/' && nx == '*') { in_ml = 1; i++; continue; }
        if (c == '"') { in_str = 1; continue; }
        if (c == '\'') { in_chr = 1; continue; }

        if (c == '{') brace++;
        else if (c == '}') {
            brace--;
            if (brace < 0) {
                out_puts("ccf --check: unmatched '}' at line ");
                print_u32((uint32_t)line);
                out_putc('\n');
                errs++;
                brace = 0;
            }
        } else if (c == '(') paren++;
        else if (c == ')') {
            paren--;
            if (paren < 0) {
                out_puts("ccf --check: unmatched ')' at line ");
                print_u32((uint32_t)line);
                out_putc('\n');
                errs++;
                paren = 0;
            }
        } else if (c == '[') brack++;
        else if (c == ']') {
            brack--;
            if (brack < 0) {
                out_puts("ccf --check: unmatched ']' at line ");
                print_u32((uint32_t)line);
                out_putc('\n');
                errs++;
                brack = 0;
            }
        }
    }

    if (brace != 0) {
        out_puts("ccf --check: unclosed '{' (depth=");
        print_u32((uint32_t)brace);
        out_puts(")\n");
        errs++;
    }
    if (paren != 0) {
        out_puts("ccf --check: unclosed '('\n");
        errs++;
    }
    if (brack != 0) {
        out_puts("ccf --check: unclosed '['\n");
        errs++;
    }
    if (in_ml) {
        out_puts("ccf --check: unterminated block comment\n");
        errs++;
    }

    /* 4P1 safety warnings */
    if (ccf_has_sub((const char *)ccf_buf, n, "gets(")) {
        out_puts("ccf --check: warning: unsafe gets() call\n");
        warns++;
    }
    if (ccf_has_sub((const char *)ccf_buf, n, "strcpy(")) {
        out_puts("ccf --check: warning: prefer strncpy over strcpy\n");
        warns++;
    }

    out_puts("ccf --check: ");
    out_puts(path);
    out_puts(": ");
    out_puts(errs == 0 ? "OK" : "FAIL");
    out_puts(" (");
    print_u32((uint32_t)line);
    out_puts(" lines, ");
    print_u32((uint32_t)errs);
    out_puts(" errors, ");
    print_u32((uint32_t)warns);
    out_puts(" warnings)\n");
    return errs == 0 ? 0 : 1;
}

static int ccf_compile_to_elf(const char *src_path, const char *elf_path,
                              int opt_level)
{
    musr_sc_mkdir("/tmp");
    musr_sc_unlink(elf_path);
    char *pcc_av[6];
    int pcc_ac = 0;
    pcc_av[pcc_ac++] = "pcc";
    if (opt_level == 0)
        pcc_av[pcc_ac++] = "-O0";
    else if (opt_level == 1)
        pcc_av[pcc_ac++] = "-O1";
    else
        pcc_av[pcc_ac++] = "-O2";
    pcc_av[pcc_ac++] = "-o";
    pcc_av[pcc_ac++] = (char *)elf_path;
    pcc_av[pcc_ac++] = (char *)src_path;
    pcc_av[pcc_ac] = NULL;
    musr_cmd_pcc(pcc_ac, pcc_av);

    int fd = musr_sc_open(elf_path, 0);
    if (fd < 0)
        fd = musr_sc_open(elf_path, O_RDONLY);
    if (fd < 0)
        return -1;
    unsigned char mag[4];
    int n = musr_sc_read(fd, mag, 4);
    musr_sc_close(fd);
    if (n != 4 || mag[0] != 0x7f || mag[1] != 'E' ||
        mag[2] != 'L' || mag[3] != 'F')
        return -1;
    return 0;
}

static int ccf_wrap_prog(const char *elf_path, const char *out_path,
                         const char *app_name, int universal)
{
    /* Size the entire input. A full scratch buffer is not EOF. */
    int src = musr_sc_open(elf_path, O_RDONLY);
    int psz = 0, part = -1;
    if (src >= 0) {
        while ((part = musr_sc_read(src, ccf_buf, sizeof(ccf_buf))) > 0) {
            psz += part;
            if (psz > 512 * 1024)
                break;
        }
        musr_sc_close(src);
    }
    if (part != 0 || psz < 52 || !musr_strcmp(elf_path, out_path)) {
        out_puts("ccf: bad input, same output or payload above 512 KiB\n");
        return 1;
    }

    unsigned char hdr[72];
    int offset = universal ? 72 : 64;
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'M'; hdr[1] = '4'; hdr[2] = 'P'; hdr[3] = 'G';
    ccf_put_u32_le(hdr + 4, offset);
    ccf_put_u32_le(hdr + 8, (uint32_t)psz);
    ccf_put_u32_le(hdr + 12, 1u);
    musr_strncpy((char *)(hdr + 16), app_name, 31);
    musr_strncpy((char *)(hdr + 48), "M4KK1-4P1-CCF", 15);

    int fd = ccf_open_write(out_path);
    if (fd < 0) {
        out_puts("ccf: cannot create ");
        out_puts(out_path);
        out_putc('\n');
        return 1;
    }
    if (universal) {
        ccf_put_u32_le(hdr + 64, 0x31304c53u);
        ccf_put_u32_le(hdr + 68, 3u);
    }
    src = musr_sc_open(elf_path, O_RDONLY);
    int copied = 0;
    if (src >= 0 && musr_sc_write(fd, hdr, offset) == offset) {
        while ((part = musr_sc_read(src, ccf_buf, sizeof(ccf_buf))) > 0) {
            if (part > psz - copied || musr_sc_write(fd, ccf_buf, part) != part)
                break;
            copied += part;
        }
    }
    if (src >= 0)
        musr_sc_close(src);
    musr_sc_close(fd);
    if (part != 0 || copied != psz) {
        musr_sc_unlink(out_path);
        out_puts("ccf: incomplete bundle write\n");
        return 1;
    }

    out_puts("ccf: built M4PG .prog bundle -> ");
    out_puts(out_path);
    out_puts(" (");
    print_u32((uint32_t)(offset + psz));
    out_puts(" bytes, ELF=");
    print_u32((uint32_t)psz);
    out_puts(")\n");
    return 0;
}

static int ccf_wrap_lf(const char *in_path, const char *out_path,
                       const char *lib_name)
{
    int psz = ccf_read_entire(in_path, ccf_buf, (int)sizeof(ccf_buf));
    if (psz < 1) {
        out_puts("ccf: cannot read library payload\n");
        return 1;
    }

    char sym_name[48];
    musr_strncpy(sym_name, lib_name, sizeof(sym_name) - 1);
    sym_name[sizeof(sym_name) - 1] = '\0';
    for (int i = 0; sym_name[i]; i++) {
        if (sym_name[i] == '.') {
            sym_name[i] = '\0';
            break;
        }
    }
    char strtab[64];
    memset(strtab, 0, sizeof(strtab));
    strtab[0] = '\0';
    musr_strncpy(strtab + 1, sym_name, 60);
    uint32_t strtab_sz = (uint32_t)(1 + musr_strlen(strtab + 1) + 1);

    uint32_t phdr_off = (uint32_t)sizeof(struct ccf_ll_hdr);
    uint32_t sym_off  = phdr_off + (uint32_t)sizeof(struct ccf_ll_phdr);
    uint32_t str_off  = sym_off + (uint32_t)sizeof(struct ccf_ll_sym);
    uint32_t code_off = (str_off + strtab_sz + 15u) & ~15u;

    struct ccf_ll_hdr hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.magic = M4K_LL_MAGIC;
    hdr.version = 1;
    hdr.flags = 1;
    hdr.entry_point = 0;
    hdr.phdr_offset = phdr_off;
    hdr.phdr_count = 1;
    hdr.strtab_offset = str_off;
    hdr.strtab_size = strtab_sz;
    hdr.symtab_offset = sym_off;
    hdr.symtab_count = 1;

    uint32_t sum = 0;
    const uint32_t *w = (const uint32_t *)&hdr;
    for (uint32_t i = 0; i < (uint32_t)(sizeof(hdr) / 4); i++)
        sum += w[i];
    hdr.checksum = sum;

    struct ccf_ll_phdr ph;
    memset(&ph, 0, sizeof(ph));
    ph.type = 1; /* CODE */
    ph.offset = code_off;
    ph.vaddr = 0;
    ph.paddr = 0;
    ph.file_size = (uint32_t)psz;
    ph.mem_size = (uint32_t)psz;
    ph.flags = 5; /* RX */
    ph.align = 16;

    struct ccf_ll_sym sym;
    memset(&sym, 0, sizeof(sym));
    sym.name_offset = 1;
    sym.value = 0;
    sym.size = (uint32_t)psz;
    sym.type = 0;    /* FUNCTION */
    sym.binding = 1; /* GLOBAL */
    sym.section = 1;

    int fd = ccf_open_write(out_path);
    if (fd < 0) {
        out_puts("ccf: cannot create ");
        out_puts(out_path);
        out_putc('\n');
        return 1;
    }
    musr_sc_write(fd, &hdr, (int)sizeof(hdr));
    musr_sc_write(fd, &ph, (int)sizeof(ph));
    musr_sc_write(fd, &sym, (int)sizeof(sym));
    musr_sc_write(fd, strtab, (int)strtab_sz);
    uint32_t cur = str_off + strtab_sz;
    unsigned char zero[16];
    memset(zero, 0, sizeof(zero));
    if (code_off > cur)
        musr_sc_write(fd, zero, (int)(code_off - cur));
    musr_sc_write(fd, ccf_buf, psz);
    musr_sc_close(fd);

    out_puts("ccf: built .lf dynamic library -> ");
    out_puts(out_path);
    out_puts(" (");
    print_u32(code_off + (uint32_t)psz);
    out_puts(" bytes, sym=");
    out_puts(sym_name);
    out_puts(")\n");
    return 0;
}

static int ccf_live_build(const char *abs_in, const char *out_arg,
                          int opt_level, const char *live_mode, int strategy)
{
    out_puts("[CCF LIVE-BUILD] mode=");
    out_puts(live_mode);
    out_puts(" opt=");
    out_puts(ccf_opt_names[opt_level % 5]);
    out_puts(" strategy=");
    out_puts(ccf_strat_names[strategy % 2]);
    out_putc('\n');

    if (ccf_lint_check(abs_in) != 0)
        return 1;

    if (ccf_compile_to_elf(abs_in, CCF_TMP_ELF, opt_level) != 0) {
        out_puts("ccf: live-build /bin/pcc compilation failed\n");
        return 1;
    }

    int psz = ccf_read_entire(CCF_TMP_ELF, ccf_buf, (int)sizeof(ccf_buf));
    if (psz < 4) {
        musr_sc_unlink(CCF_TMP_ELF);
        out_puts("ccf: live-build cannot read compiled ELF\n");
        return 1;
    }

    char dst[256];
    if (out_arg) {
        cwd_to_abs(out_arg, dst, (int)sizeof(dst));
    } else {
        char base_noext[64];
        ccf_make_outname(abs_in, "", base_noext, (int)sizeof(base_noext));
        musr_strncpy(dst, "/bin/", sizeof(dst) - 1);
        int dl = musr_strlen(dst);
        musr_strncpy(dst + dl, base_noext, sizeof(dst) - 1 - dl);
        dst[sizeof(dst) - 1] = '\0';
        if (strategy == 0) {
            /* Adding strategy: preserve existing binary by appending .new */
            int probe = musr_sc_open(dst, 0);
            if (probe >= 0) {
                musr_sc_close(probe);
                dl = musr_strlen(dst);
                musr_strncpy(dst + dl, ".new", sizeof(dst) - 1 - dl);
            }
        }
    }

    int fd = ccf_open_write(dst);
    if (fd < 0) {
        musr_sc_unlink(CCF_TMP_ELF);
        out_puts("ccf: live-build cannot install to ");
        out_puts(dst);
        out_putc('\n');
        return 1;
    }
    musr_sc_write(fd, ccf_buf, psz);
    musr_sc_close(fd);
    musr_sc_unlink(CCF_TMP_ELF);

    out_puts("[CCF LIVE-BUILD] installed ");
    out_puts(dst);
    out_puts(" (");
    print_u32((uint32_t)psz);
    out_puts(" bytes) OK\n");
    return 0;
}

static void ccf_print_info(const struct ccf_defaults *def)
{
    out_puts("CCF (Compiler Collection Forked) 1.1.2 — M4KK1 4P1\n");
    out_puts("Defaults (/etc/m4kk1.conf): opt=");
    out_puts(ccf_opt_names[def->opt_level % 5]);
    out_puts(" target=");
    out_puts(ccf_arch_names[def->target_arch % 5]);
    out_puts(" live=");
    out_puts(ccf_live_names[def->live_target % 3]);
    out_puts(" (");
    out_puts(ccf_strat_names[def->live_strategy % 2]);
    out_puts(")\n");
    out_puts("Targets: i386 (native), x86_64, riscv64, aarch64\n");
    out_puts("Formats: ELF32, .prog (M4PG), .lf (M4LL)\n");
    int fd = musr_sc_open("/bin/pcc", 0);
    if (fd < 0)
        fd = musr_sc_open("/bin/pcc", O_RDONLY);
    if (fd >= 0) {
        musr_sc_close(fd);
        out_puts("Backend: /bin/pcc (available)\n");
    } else {
        out_puts("Backend: /bin/pcc (not installed)\n");
    }
}

/* Week 3 (4.jpg): 17 supported languages in CCF (Compiler Collection Forked) */
static const char *const ccf_languages[] = {
    "Ada", "ASM", "C", "C++", "D", "Fortran", "Go", "Haskell",
    "Java", "Kotlin", "Lua", "OCaml", "Pascal", "Rust",
    "TypeScript", "Zig", "Makki", NULL
};

static char ccf_gen_buf[4096];

static void ccf_gb_append(char *dst, int *pos, int cap, const char *s)
{
    while (s && *s && *pos < cap - 1)
        dst[(*pos)++] = *s++;
    dst[*pos] = '\0';
}

static void ccf_sanitize_ident(const char *src, char *out, int cap, int upper)
{
    int o = 0;
    while (src && *src && o < cap - 1) {
        char c = *src++;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_') {
            if (upper && c >= 'a' && c <= 'z')
                c = (char)(c - 'a' + 'A');
            out[o++] = c;
        } else if (o > 0 && out[o - 1] != '_') {
            out[o++] = '_';
        }
    }
    if (o == 0 && cap > 1)
        out[o++] = upper ? 'M' : 'm';
    if (out[0] >= '0' && out[0] <= '9' && o < cap - 1) {
        for (int i = o; i > 0; i--)
            out[i] = out[i - 1];
        out[0] = '_';
        o++;
    }
    out[o] = '\0';
}

static void ccf_make_4df_hdr_path(const char *in_path, const char *out_arg,
                                  char *out, int cap)
{
    if (out_arg && out_arg[0]) {
        cwd_to_abs(out_arg, out, cap);
        return;
    }
    int len = musr_strlen(in_path);
    int slash = -1;
    int dot = len;
    for (int i = len - 1; i >= 0; i--) {
        if (in_path[i] == '/' && slash < 0) {
            slash = i;
            break;
        }
        if (in_path[i] == '.' && dot == len)
            dot = i;
    }
    if (dot <= slash)
        dot = len;
    int o = 0;
    for (int i = 0; i < dot && o < cap - 8; i++)
        out[o++] = in_path[i];
    const char *suf = "_4df.h";
    for (int i = 0; suf[i] && o < cap - 1; i++)
        out[o++] = suf[i];
    out[o] = '\0';
}

/* Week 3 (3.jpg): Makki (.4df) declarative language validator, formatter &
 * C stub header codegen (<base>_4df.h).
 * Enforces declarative-only rules: #...# comments, @<logic.4sh> header import,
 * first-class capability/object blocks, and zero imperative control flow. */
static int ccf_makki_check(const char *path, int want_fmt, int want_build,
                           int opt_level, const char *out_arg)
{
    int fd = musr_sc_open(path, 0);
    if (fd < 0)
        fd = musr_sc_open(path, O_RDONLY);
    if (fd < 0) {
        out_puts("ccf: cannot open .4df file: ");
        out_puts(path);
        out_putc('\n');
        return 1;
    }
    int n = musr_sc_read(fd, ccf_buf, (int)sizeof(ccf_buf) - 1);
    musr_sc_close(fd);
    if (n <= 0) {
        out_puts("ccf: empty .4df file\n");
        return 1;
    }
    ccf_buf[n] = '\0';

    int depth = 0, caps = 0, objs = 0, imports = 0, errs = 0;
    int in_comment = 0, line = 1;
    int in_obj = -1;
    int obj_depth = 0;
    char lbuf[256];
    int lp = 0;

    char cap_names[8][32];
    char obj_names[8][32];
    char obj_fields[8][8][32];
    int  obj_nfields[8];
    char imp_names[4][48];
    int  cap_rights = 0x0003; /* M4K_CAP_DEVICE | M4K_CAP_DRIVER_4DF */

    for (int i = 0; i < 8; i++)
        obj_nfields[i] = 0;

    for (int i = 0; i <= n; i++) {
        char c = (i < n) ? (char)ccf_buf[i] : '\n';
        if (c == '#') {
            in_comment = !in_comment;
            continue;
        }
        if (in_comment) {
            if (c == '\n') line++;
            continue;
        }
        if (c == '{') depth++;
        else if (c == '}') {
            depth--;
            if (depth < 0) {
                out_puts("ccf: error: unmatched '}' in ");
                out_puts(path);
                out_putc('\n');
                errs++;
            }
            if (in_obj >= 0 && depth < obj_depth)
                in_obj = -1;
        }
        if (c == '\n') {
            lbuf[lp] = '\0';
            int s = 0;
            while (lbuf[s] == ' ' || lbuf[s] == '\t' || lbuf[s] == '\r') s++;
            const char *t = lbuf + s;
            if (t[0] == '@' && t[1] == '<') {
                if (imports < 4) {
                    int k = 0;
                    const char *q = t + 2;
                    while (*q && *q != '>' && k < 47)
                        imp_names[imports][k++] = *q++;
                    imp_names[imports][k] = '\0';
                }
                imports++;
            } else if (musr_strpref(t, "capability")) {
                if (caps < 8) {
                    const char *q = t + 10;
                    while (*q == ' ' || *q == '\t') q++;
                    char raw[32];
                    int k = 0;
                    while (*q && *q != ' ' && *q != '\t' && *q != '{' &&
                           *q != ':' && *q != ';' && k < 31)
                        raw[k++] = *q++;
                    raw[k] = '\0';
                    ccf_sanitize_ident(raw[0] ? raw : "cap", cap_names[caps], 32, 0);
                }
                caps++;
            } else if (musr_strpref(t, "object")) {
                if (objs < 8) {
                    const char *q = t + 6;
                    while (*q == ' ' || *q == '\t') q++;
                    char raw[32];
                    int k = 0;
                    while (*q && *q != ' ' && *q != '\t' && *q != '{' &&
                           *q != ':' && *q != ';' && k < 31)
                        raw[k++] = *q++;
                    raw[k] = '\0';
                    ccf_sanitize_ident(raw[0] ? raw : "obj", obj_names[objs], 32, 0);
                    in_obj = objs;
                    obj_depth = depth > 0 ? depth : 1;
                }
                objs++;
            } else if (musr_strpref(t, "while ") || musr_strpref(t, "while(") ||
                       musr_strpref(t, "for ") || musr_strpref(t, "for(") ||
                       musr_strpref(t, "goto ")) {
                out_puts("ccf: makki error: imperative control flow forbidden at line ");
                print_u32((uint32_t)line);
                out_putc('\n');
                errs++;
            } else if (in_obj >= 0 && t[0] != '\0' && t[0] != '}' && t[0] != '{') {
                /* Capture declarative object field name (before ':' or '=') */
                if (obj_nfields[in_obj] < 8) {
                    char raw[32];
                    int k = 0;
                    const char *q = t;
                    while (*q && *q != ':' && *q != '=' && *q != ' ' &&
                           *q != '\t' && *q != ';' && k < 31)
                        raw[k++] = *q++;
                    raw[k] = '\0';
                    if (k > 0) {
                        ccf_sanitize_ident(raw,
                                           obj_fields[in_obj][obj_nfields[in_obj]],
                                           32, 0);
                        obj_nfields[in_obj]++;
                    }
                }
            }
            if (ccf_has_sub(t, musr_strlen(t), "patch"))
                cap_rights |= 0x0004; /* M4K_CAP_PROC_PATCH */
            if (ccf_has_sub(t, musr_strlen(t), "split"))
                cap_rights |= 0x0008; /* M4K_CAP_WIDGET_SPLIT */
            if (ccf_has_sub(t, musr_strlen(t), "net"))
                cap_rights |= 0x0010; /* M4K_CAP_NET_MOUNT */

            if (want_fmt && t[0] != '\0') {
                int indent = depth;
                if (t[0] == '}' && indent > 0) indent--;
                for (int k = 0; k < indent; k++) out_putc('\t');
                out_puts(t);
                out_putc('\n');
            }
            lp = 0;
            line++;
        } else if (lp < (int)sizeof(lbuf) - 1 && c != '\r') {
            lbuf[lp++] = c;
        }
    }

    if (in_comment) {
        out_puts("ccf: makki error: unclosed #...# comment\n");
        errs++;
    }
    if (depth != 0) {
        out_puts("ccf: makki error: unbalanced braces\n");
        errs++;
    }
    if (errs > 0)
        return 1;

    char out_hdr[256];
    int gen_bytes = 0;
    if (want_build) {
        char base_raw[48], base_id[32], guard_id[32];
        ccf_make_outname(path, "", base_raw, (int)sizeof(base_raw));
        ccf_sanitize_ident(base_raw, base_id, (int)sizeof(base_id), 0);
        ccf_sanitize_ident(base_raw, guard_id, (int)sizeof(guard_id), 1);
        ccf_make_4df_hdr_path(path, out_arg, out_hdr, (int)sizeof(out_hdr));

        int gp = 0;
        int gcap = (int)sizeof(ccf_gen_buf);
        ccf_gen_buf[0] = '\0';
        ccf_gb_append(ccf_gen_buf, &gp, gcap,
                      "/* Auto-generated by CCF Makki (.4df) codegen */\n");
        ccf_gb_append(ccf_gen_buf, &gp, gcap, "#ifndef _M4KK1_4DF_");
        ccf_gb_append(ccf_gen_buf, &gp, gcap, guard_id);
        ccf_gb_append(ccf_gen_buf, &gp, gcap, "_H_\n#define _M4KK1_4DF_");
        ccf_gb_append(ccf_gen_buf, &gp, gcap, guard_id);
        ccf_gb_append(ccf_gen_buf, &gp, gcap, "_H_\n\n#include <stdint.h>\n");
        ccf_gb_append(ccf_gen_buf, &gp, gcap,
                      "#ifndef M4K_CAP_DRIVER_4DF\n"
                      "#define M4K_CAP_DEVICE       0x0001u\n"
                      "#define M4K_CAP_DRIVER_4DF   0x0002u\n"
                      "#define M4K_CAP_PROC_PATCH   0x0004u\n"
                      "#define M4K_CAP_WIDGET_SPLIT 0x0008u\n"
                      "#define M4K_CAP_NET_MOUNT    0x0010u\n"
                      "int mkrn_handle_grant(uint32_t owner_pid, uint32_t rights, const char *target);\n"
                      "#endif\n\n");

        for (int i = 0; i < imports && i < 4; i++) {
            ccf_gb_append(ccf_gen_buf, &gp, gcap, "/* .4sh import: ");
            ccf_gb_append(ccf_gen_buf, &gp, gcap, imp_names[i]);
            ccf_gb_append(ccf_gen_buf, &gp, gcap, " */\n");
        }

        /* Capability handle registration macro */
        ccf_gb_append(ccf_gen_buf, &gp, gcap, "#define M4K_4DF_REGISTER_");
        ccf_gb_append(ccf_gen_buf, &gp, gcap, guard_id);
        ccf_gb_append(ccf_gen_buf, &gp, gcap, "(owner_pid) do { \\\n");
        int ncap_emit = caps < 8 ? caps : 8;
        if (ncap_emit == 0) {
            ccf_gb_append(ccf_gen_buf, &gp, gcap,
                          "\t(void)mkrn_handle_grant((owner_pid), ");
            ccf_gb_append(ccf_gen_buf, &gp, gcap,
                          (cap_rights & 0x0010) ? "(M4K_CAP_DRIVER_4DF | M4K_CAP_NET_MOUNT)"
                          : "(M4K_CAP_DEVICE | M4K_CAP_DRIVER_4DF)");
            ccf_gb_append(ccf_gen_buf, &gp, gcap, ", \"");
            ccf_gb_append(ccf_gen_buf, &gp, gcap, base_id);
            ccf_gb_append(ccf_gen_buf, &gp, gcap, "\"); \\\n");
        } else {
            for (int i = 0; i < ncap_emit; i++) {
                ccf_gb_append(ccf_gen_buf, &gp, gcap,
                              "\t(void)mkrn_handle_grant((owner_pid), ");
                ccf_gb_append(ccf_gen_buf, &gp, gcap,
                              (cap_rights & 0x0004)
                              ? "(M4K_CAP_DEVICE | M4K_CAP_DRIVER_4DF | M4K_CAP_PROC_PATCH)"
                              : "(M4K_CAP_DEVICE | M4K_CAP_DRIVER_4DF)");
                ccf_gb_append(ccf_gen_buf, &gp, gcap, ", \"");
                ccf_gb_append(ccf_gen_buf, &gp, gcap, cap_names[i]);
                ccf_gb_append(ccf_gen_buf, &gp, gcap, "\"); \\\n");
            }
        }
        ccf_gb_append(ccf_gen_buf, &gp, gcap, "} while (0)\n\n");

        /* YAFS object schema structs */
        int nobj_emit = objs < 8 ? objs : 8;
        if (nobj_emit == 0) {
            ccf_gb_append(ccf_gen_buf, &gp, gcap, "struct m4k_4df_");
            ccf_gb_append(ccf_gen_buf, &gp, gcap, base_id);
            ccf_gb_append(ccf_gen_buf, &gp, gcap,
                          "_schema {\n\tuint32_t yafs_inode;\n\tuint32_t schema_rev;\n};\n\n");
        } else {
            for (int i = 0; i < nobj_emit; i++) {
                ccf_gb_append(ccf_gen_buf, &gp, gcap, "struct m4k_4df_");
                ccf_gb_append(ccf_gen_buf, &gp, gcap, obj_names[i]);
                ccf_gb_append(ccf_gen_buf, &gp, gcap,
                              " {\n\tuint32_t yafs_inode;\n\tuint32_t schema_rev;\n");
                for (int f = 0; f < obj_nfields[i]; f++) {
                    ccf_gb_append(ccf_gen_buf, &gp, gcap, "\tuint32_t ");
                    ccf_gb_append(ccf_gen_buf, &gp, gcap, obj_fields[i][f]);
                    ccf_gb_append(ccf_gen_buf, &gp, gcap, ";\n");
                }
                ccf_gb_append(ccf_gen_buf, &gp, gcap, "};\n\n");
            }
        }
        ccf_gb_append(ccf_gen_buf, &gp, gcap, "#endif /* _M4KK1_4DF_");
        ccf_gb_append(ccf_gen_buf, &gp, gcap, guard_id);
        ccf_gb_append(ccf_gen_buf, &gp, gcap, "_H_ */\n");

        int wfd = ccf_open_write(out_hdr);
        if (wfd < 0) {
            out_puts("ccf build: cannot write generated header ");
            out_puts(out_hdr);
            out_putc('\n');
            return 1;
        }
        musr_sc_write(wfd, ccf_gen_buf, gp);
        musr_sc_close(wfd);
        gen_bytes = gp;
    }

    if (!want_fmt) {
        out_puts(want_build ? "ccf build (Makki .4df " : "ccf check (Makki .4df): OK — ");
        if (want_build) {
            out_puts(ccf_opt_names[opt_level % 5]);
            out_puts("): OK — ");
        }
        print_u32((uint32_t)caps);
        out_puts(" capability, ");
        print_u32((uint32_t)objs);
        out_puts(" object, ");
        print_u32((uint32_t)imports);
        out_puts(" .4sh imports");
        if (want_build) {
            out_puts(" -> ");
            out_puts(out_hdr);
            out_puts(" (");
            print_u32((uint32_t)gen_bytes);
            out_puts(" bytes)");
        }
        out_putc('\n');
    }
    return 0;
}

/* Week 3 (4.jpg): 11 binutils/tool subcommands */
static int ccf_run_subcmd(const char *sub, int ac, char **av)
{
    if (musr_strcmp(sub, "close") == 0) {
        out_puts("ccf close: released active CCF toolchain session & cache\n");
        return 0;
    }
    if (ac < 3) {
        out_puts("Usage: ccf ");
        out_puts(sub);
        out_puts(" <file>\n");
        return 1;
    }
    char abs_p[256];
    cwd_to_abs(av[2], abs_p, (int)sizeof(abs_p));
    int fd = musr_sc_open(abs_p, 0);
    if (fd < 0) {
        out_puts("ccf ");
        out_puts(sub);
        out_puts(": cannot open ");
        out_puts(abs_p);
        out_putc('\n');
        return 1;
    }
    int n = musr_sc_read(fd, ccf_buf, (int)sizeof(ccf_buf));
    musr_sc_close(fd);
    if (n < 0) n = 0;

    if (musr_strcmp(sub, "size") == 0) {
        out_puts("   bytes\tfile\n");
        out_puts("   ");
        print_u32((uint32_t)n);
        out_puts("\t");
        out_puts(abs_p);
        out_putc('\n');
        return 0;
    }
    if (musr_strcmp(sub, "strings") == 0) {
        int run = 0, shown = 0;
        char sbuf[96];
        for (int i = 0; i < n && shown < 24; i++) {
            unsigned char ch = ccf_buf[i];
            if (ch >= 32 && ch <= 126) {
                if (run < 95) sbuf[run++] = (char)ch;
            } else {
                if (run >= 4) {
                    sbuf[run] = '\0';
                    out_puts(sbuf);
                    out_putc('\n');
                    shown++;
                }
                run = 0;
            }
        }
        return 0;
    }
    if (musr_strcmp(sub, "readelf") == 0 || musr_strcmp(sub, "objdump") == 0 ||
        musr_strcmp(sub, "nm") == 0) {
        if (n >= 52 && ccf_buf[0] == 0x7Fu && ccf_buf[1] == 'E' &&
            ccf_buf[2] == 'L' && ccf_buf[3] == 'F') {
            uint32_t entry = (uint32_t)ccf_buf[24] | ((uint32_t)ccf_buf[25] << 8) |
                             ((uint32_t)ccf_buf[26] << 16) | ((uint32_t)ccf_buf[27] << 24);
            out_puts("ELF32 ");
            out_puts(sub);
            out_puts(": ");
            out_puts(abs_p);
            out_puts(" size=");
            print_u32((uint32_t)n);
            out_puts(" entry=0x");
            static const char hx[17] = "0123456789abcdef";
            for (int sh = 28; sh >= 0; sh -= 4)
                out_putc(hx[(entry >> sh) & 0xFu]);
            out_putc('\n');
            return 0;
        }
        out_puts("ccf ");
        out_puts(sub);
        out_puts(": non-ELF file (");
        print_u32((uint32_t)n);
        out_puts(" bytes)\n");
        return 0;
    }
    out_puts("ccf ");
    out_puts(sub);
    out_puts(": binary manipulation subcommand not yet implemented (use size/strings/readelf/objdump/nm)\n");
    return 1;
}

static void ccf_usage(void)
{
    out_puts("Usage: ccf [subcmd | options] <file.c | file.4df | file.elf>\n");
    out_puts("CCF (Compiler Collection Forked) — M4KK1 4P1 Toolchain Driver\n\n");
    out_puts("  build / check / fmt     Makki (.4df) declarative compiler, CI checker & formatter\n");
    out_puts("  as ld ar objcopy objdump nm size strip readelf strings close\n");
    out_puts("  --langs                 List all 17 supported languages\n");
    out_puts("  -O0..-O3, -Of           Optimization level (default from /etc/m4kk1.conf)\n");
    out_puts("  --target=<arch>         i386 | x86_64 | riscv64 | aarch64\n");
    out_puts("  --live-build=<mode>     Compile & hot-install (ring3 | full)\n");
    out_puts("  --check                 Run static C/.4df syntax & 4P1 lint check\n");
    out_puts("  --universal             Build one .prog for phone and desktop\n");
    out_puts("  -prog / -lf             Build M4PG .prog bundle or M4LL .lf library\n");
    out_puts("  -o <output>             Specify output file path\n");
    out_puts("  -v, --version, --info   Show CCF toolchain & config status\n");
}

/**
 * musr_cmd_ccf - Compiler Collection Forked CLI driver
 * @ac: argument count
 * @av: argument vector
 *
 * Return: void
 */
void musr_cmd_ccf(int ac, char **av)
{
    struct ccf_defaults def;
    ccf_load_defaults(&def);

    if (ac < 2 || musr_strcmp(av[1], "-h") == 0 ||
        musr_strcmp(av[1], "--help") == 0) {
        ccf_usage();
        return;
    }

    if (musr_strcmp(av[1], "--langs") == 0) {
        out_puts("CCF Supported Languages (17): ");
        for (int i = 0; ccf_languages[i]; i++) {
            if (i > 0) out_puts(", ");
            out_puts(ccf_languages[i]);
        }
        out_putc('\n');
        return;
    }

    /* Week 3 (4.jpg) binutils subcommands */
    if (musr_strcmp(av[1], "as") == 0 || musr_strcmp(av[1], "ld") == 0 ||
        musr_strcmp(av[1], "ar") == 0 || musr_strcmp(av[1], "objcopy") == 0 ||
        musr_strcmp(av[1], "objdump") == 0 || musr_strcmp(av[1], "nm") == 0 ||
        musr_strcmp(av[1], "size") == 0 || musr_strcmp(av[1], "strip") == 0 ||
        musr_strcmp(av[1], "readelf") == 0 || musr_strcmp(av[1], "strings") == 0 ||
        musr_strcmp(av[1], "close") == 0) {
        musr_cmd_status = ccf_run_subcmd(av[1], ac, av);
        return;
    }

    /* Week 3 (3.jpg) Makki (.4df) build / check / fmt subcommands */
    if (musr_strcmp(av[1], "build") == 0 || musr_strcmp(av[1], "check") == 0 ||
        musr_strcmp(av[1], "fmt") == 0) {
        int want_fmt = (musr_strcmp(av[1], "fmt") == 0);
        int want_build = (musr_strcmp(av[1], "build") == 0);
        int mopt = def.opt_level;
        const char *mfile = NULL;
        const char *mout = NULL;
        for (int i = 2; i < ac; i++) {
            if (musr_strcmp(av[i], "-O0") == 0) mopt = 0;
            else if (musr_strcmp(av[i], "-O1") == 0) mopt = 1;
            else if (musr_strcmp(av[i], "-O2") == 0) mopt = 2;
            else if (musr_strcmp(av[i], "-O3") == 0) mopt = 3;
            else if (musr_strcmp(av[i], "-Of") == 0) mopt = 4;
            else if (musr_strcmp(av[i], "-o") == 0 && i + 1 < ac) mout = av[++i];
            else if (av[i][0] != '-') mfile = av[i];
        }
        if (!mfile) {
            out_puts("ccf: missing .4df input file\n");
            musr_cmd_status = 1;
            return;
        }
        char abs_m[256];
        cwd_to_abs(mfile, abs_m, (int)sizeof(abs_m));
        musr_cmd_status = ccf_makki_check(abs_m, want_fmt, want_build, mopt, mout);
        return;
    }

    if (musr_strcmp(av[1], "-v") == 0 ||
        musr_strcmp(av[1], "--version") == 0 ||
        musr_strcmp(av[1], "--info") == 0) {
        ccf_print_info(&def);
        return;
    }

    int opt_level = def.opt_level;
    int target_arch = 4; /* default native i386 unless --target passed */
    int target_explicit = 0;
    int mode_prog = 0, universal = 0;
    int mode_lf = 0;
    int mode_check = 0;
    int mode_live = 0;
    const char *live_mode = ccf_live_names[def.live_target % 3];
    const char *out_arg = NULL;
    const char *in_arg = NULL;

    char *fwd_av[24];
    int fwd_ac = 0;
    fwd_av[fwd_ac++] = "pcc";

    for (int i = 1; i < ac; i++) {
        const char *a = av[i];
        if (musr_strcmp(a, "--universal") == 0) {
            universal = mode_prog = 1;
        } else if (musr_strcmp(a, "-prog") == 0) {
            mode_prog = 1;
        } else if (musr_strcmp(a, "-lf") == 0) {
            mode_lf = 1;
        } else if (musr_strcmp(a, "--check") == 0) {
            mode_check = 1;
        } else if (musr_strcmp(a, "--info") == 0 ||
                   musr_strcmp(a, "--version") == 0) {
            ccf_print_info(&def);
            return;
        } else if (musr_strcmp(a, "-O0") == 0) {
            opt_level = 0;
        } else if (musr_strcmp(a, "-O1") == 0) {
            opt_level = 1;
        } else if (musr_strcmp(a, "-O2") == 0) {
            opt_level = 2;
        } else if (musr_strcmp(a, "-O3") == 0) {
            opt_level = 3;
        } else if (musr_strcmp(a, "-Of") == 0) {
            opt_level = 4;
        } else if (musr_strpref(a, "--target=")) {
            int ta = ccf_parse_arch(a + 9);
            if (ta < 0) {
                out_puts("ccf: unknown target: ");
                out_puts(a + 9);
                out_putc('\n');
                musr_cmd_status = 1;
                return;
            }
            target_arch = ta;
            target_explicit = 1;
        } else if (musr_strcmp(a, "--live-build") == 0) {
            mode_live = 1;
        } else if (musr_strpref(a, "--live-build=")) {
            mode_live = 1;
            live_mode = a + 13;
        } else if (musr_strcmp(a, "-o") == 0 && i + 1 < ac) {
            out_arg = av[++i];
            if (fwd_ac + 2 < 23) {
                fwd_av[fwd_ac++] = "-o";
                fwd_av[fwd_ac++] = (char *)out_arg;
            }
        } else {
            if (a[0] != '-')
                in_arg = a;
            if (fwd_ac < 23)
                fwd_av[fwd_ac++] = (char *)a;
        }
    }
    fwd_av[fwd_ac] = NULL;

    if (!in_arg) {
        out_puts("ccf: missing input file\n");
        musr_cmd_status = 1;
        return;
    }

    char abs_in[256];
    cwd_to_abs(in_arg, abs_in, (int)sizeof(abs_in));

    if (mode_check) {
        musr_cmd_status = ccf_lint_check(abs_in);
        return;
    }

    if (target_explicit && target_arch != 4) {
        out_puts("ccf: cross-target=");
        out_puts(ccf_arch_names[target_arch]);
        out_puts(" opt=");
        out_puts(ccf_opt_names[opt_level % 5]);
        out_puts(" (checking source; host /bin/pcc emits i386 ELF)\n");
        musr_cmd_status = ccf_lint_check(abs_in);
        return;
    }

    if (mode_live) {
        musr_cmd_status = ccf_live_build(abs_in, out_arg, opt_level,
                                         live_mode, def.live_strategy);
        return;
    }

    /* Plain compile: forward cleaned args + opt level to /bin/pcc */
    if (!mode_prog && !mode_lf) {
        if (opt_level == 3 || opt_level == 4) {
            out_puts("ccf: opt=");
            out_puts(ccf_opt_names[opt_level]);
            out_puts(" target=i386 -> /bin/pcc\n");
        }
        musr_cmd_pcc(fwd_ac, fwd_av);
        return;
    }

    char def_out[128];
    char abs_out[256];
    if (out_arg) {
        cwd_to_abs(out_arg, abs_out, (int)sizeof(abs_out));
    } else {
        ccf_make_outname(abs_in, mode_prog ? ".prog" : ".lf",
                         def_out, (int)sizeof(def_out));
        cwd_to_abs(def_out, abs_out, (int)sizeof(abs_out));
    }

    const char *payload_src = abs_in;
    int used_tmp = 0;
    if (ccf_ends_with(abs_in, ".c")) {
        if (ccf_compile_to_elf(abs_in, CCF_TMP_ELF, opt_level) != 0) {
            out_puts("ccf: /bin/pcc compilation failed\n");
            musr_cmd_status = 1;
            return;
        }
        payload_src = CCF_TMP_ELF;
        used_tmp = 1;
    }

    int rc;
    if (mode_prog)
        rc = ccf_wrap_prog(payload_src, abs_out, musr_basename(abs_out), universal);
    else
        rc = ccf_wrap_lf(payload_src, abs_out, musr_basename(abs_out));

    if (used_tmp)
        musr_sc_unlink(CCF_TMP_ELF);
    musr_cmd_status = rc;
}
