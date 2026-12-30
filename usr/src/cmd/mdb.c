/*
 * ==== MDB — M4KK1 Debugger ====
 * M4KK1 4P1 - usr/src/cmd/mdb.c
 * Description: Week 2 (16.jpg) native ELF32 & process debugger built into m4sh:
 *                mdb <elf|pid> [--regs] [--disasm] [--hex]
 *              Inspects ELF32 headers, program/section headers, entry point,
 *              hex-dumps & disassembles x86-32 entry instructions, and reads
 *              live process table, /proc/meminfo, and /proc/disks telemetry.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "m4sh.h"

#define MDB_MAX_ELF   65536

struct mdb_elf32_ehdr {
    uint8_t  e_ident[16];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint32_t e_entry;
    uint32_t e_phoff;
    uint32_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
};

struct mdb_elf32_phdr {
    uint32_t p_type;
    uint32_t p_offset;
    uint32_t p_vaddr;
    uint32_t p_paddr;
    uint32_t p_filesz;
    uint32_t p_memsz;
    uint32_t p_flags;
    uint32_t p_align;
};

struct mdb_elf32_shdr {
    uint32_t sh_name;
    uint32_t sh_type;
    uint32_t sh_flags;
    uint32_t sh_addr;
    uint32_t sh_offset;
    uint32_t sh_size;
    uint32_t sh_link;
    uint32_t sh_info;
    uint32_t sh_addralign;
    uint32_t sh_entsize;
};

static uint8_t mdb_buf[MDB_MAX_ELF];

static void mdb_hex_byte(uint8_t b)
{
    static const char hx[17] = "0123456789abcdef";
    out_putc(hx[(b >> 4) & 0xFu]);
    out_putc(hx[b & 0xFu]);
}

static void mdb_hex32(uint32_t v)
{
    out_puts("0x");
    mdb_hex_byte((uint8_t)((v >> 24) & 0xFFu));
    mdb_hex_byte((uint8_t)((v >> 16) & 0xFFu));
    mdb_hex_byte((uint8_t)((v >> 8) & 0xFFu));
    mdb_hex_byte((uint8_t)(v & 0xFFu));
}

static uint32_t mdb_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int mdb_is_digits(const char *s)
{
    if (!s || !s[0])
        return 0;
    for (int i = 0; s[i]; i++) {
        if (s[i] < '0' || s[i] > '9')
            return 0;
    }
    return 1;
}

static void mdb_dump_proc_file(const char *path, const char *fallback,
                               const char *title)
{
    static char fbuf[1024];
    int fd = musr_sc_open(path, 0);
    if (fd < 0)
        fd = musr_sc_open(path, O_RDONLY);
    if (fd < 0 && fallback)
        fd = musr_sc_open(fallback, 0);
    if (fd < 0)
        return;
    int n = musr_sc_read(fd, fbuf, (int)sizeof(fbuf) - 1);
    musr_sc_close(fd);
    if (n <= 0)
        return;
    fbuf[n] = '\0';
    out_puts("── ");
    out_puts(title);
    out_puts(" ──\n");
    out_puts(fbuf);
    if (fbuf[n - 1] != '\n')
        out_putc('\n');
}

static void mdb_hexdump(const uint8_t *data, int len, uint32_t base_va)
{
    for (int off = 0; off < len; off += 16) {
        mdb_hex32(base_va + (uint32_t)off);
        out_puts(": ");
        for (int i = 0; i < 16; i++) {
            if (off + i < len) {
                mdb_hex_byte(data[off + i]);
                out_putc(' ');
            } else {
                out_puts("   ");
            }
        }
        out_puts("|");
        for (int i = 0; i < 16 && off + i < len; i++) {
            uint8_t c = data[off + i];
            out_putc((c >= 32 && c < 127) ? (char)c : '.');
        }
        out_puts("|\n");
    }
}

/* Lightweight x86-32 instruction decoder for entry-point inspection */
static void mdb_disasm_x86(const uint8_t *code, int len, uint32_t va, int max_insns)
{
    static const char *const reg32[8] = {
        "eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"
    };
    int pos = 0;
    for (int ins = 0; ins < max_insns && pos < len; ins++) {
        uint8_t op = code[pos];
        int ilen = 1;
        mdb_hex32(va + (uint32_t)pos);
        out_puts(": ");

        if (op == 0x55) {
            out_puts("55              push ebp\n");
        } else if (op == 0x5D) {
            out_puts("5d              pop ebp\n");
        } else if (op >= 0x50 && op <= 0x57) {
            mdb_hex_byte(op);
            out_puts("              push ");
            out_puts(reg32[op - 0x50]);
            out_putc('\n');
        } else if (op >= 0x58 && op <= 0x5F) {
            mdb_hex_byte(op);
            out_puts("              pop ");
            out_puts(reg32[op - 0x58]);
            out_putc('\n');
        } else if (op == 0x90) {
            out_puts("90              nop\n");
        } else if (op == 0xC3) {
            out_puts("c3              ret\n");
        } else if (op == 0xC9) {
            out_puts("c9              leave\n");
        } else if (op == 0xF4) {
            out_puts("f4              hlt\n");
        } else if (op == 0x89 && pos + 1 < len && code[pos + 1] == 0xE5) {
            ilen = 2;
            out_puts("89 e5           mov ebp, esp\n");
        } else if (op == 0xCD && pos + 1 < len) {
            ilen = 2;
            out_puts("cd ");
            mdb_hex_byte(code[pos + 1]);
            out_puts("           int 0x");
            mdb_hex_byte(code[pos + 1]);
            out_putc('\n');
        } else if (op == 0xEB && pos + 1 < len) {
            ilen = 2;
            int8_t rel = (int8_t)code[pos + 1];
            uint32_t tgt = va + (uint32_t)(pos + 2 + (int)rel);
            out_puts("eb ");
            mdb_hex_byte(code[pos + 1]);
            out_puts("           jmp ");
            mdb_hex32(tgt);
            out_putc('\n');
        } else if ((op == 0xE8 || op == 0xE9) && pos + 4 < len) {
            ilen = 5;
            int32_t rel = (int32_t)mdb_le32(code + pos + 1);
            uint32_t tgt = va + (uint32_t)(pos + 5) + (uint32_t)rel;
            for (int k = 0; k < 5; k++) { mdb_hex_byte(code[pos + k]); out_putc(' '); }
            out_puts(op == 0xE8 ? " call " : " jmp ");
            mdb_hex32(tgt);
            out_putc('\n');
        } else if (op == 0x68 && pos + 4 < len) {
            ilen = 5;
            uint32_t imm = mdb_le32(code + pos + 1);
            for (int k = 0; k < 5; k++) { mdb_hex_byte(code[pos + k]); out_putc(' '); }
            out_puts(" push ");
            mdb_hex32(imm);
            out_putc('\n');
        } else if (op >= 0xB8 && op <= 0xBF && pos + 4 < len) {
            ilen = 5;
            uint32_t imm = mdb_le32(code + pos + 1);
            for (int k = 0; k < 5; k++) { mdb_hex_byte(code[pos + k]); out_putc(' '); }
            out_puts(" mov ");
            out_puts(reg32[op - 0xB8]);
            out_puts(", ");
            mdb_hex32(imm);
            out_putc('\n');
        } else if (op == 0x83 && pos + 2 < len) {
            ilen = 3;
            uint8_t modrm = code[pos + 1];
            uint8_t imm8 = code[pos + 2];
            uint8_t grp = (uint8_t)((modrm >> 3) & 7u);
            uint8_t rm = (uint8_t)(modrm & 7u);
            const char *mn = "alu";
            if (grp == 0) mn = "add";
            else if (grp == 5) mn = "sub";
            else if (grp == 7) mn = "cmp";
            out_puts("83 ");
            mdb_hex_byte(modrm);
            out_putc(' ');
            mdb_hex_byte(imm8);
            out_puts("        ");
            out_puts(mn);
            out_putc(' ');
            out_puts(reg32[rm]);
            out_puts(", 0x");
            mdb_hex_byte(imm8);
            out_putc('\n');
        } else if ((op == 0x31 || op == 0x33) && pos + 1 < len && (code[pos + 1] & 0xC0u) == 0xC0u) {
            ilen = 2;
            uint8_t m = code[pos + 1];
            mdb_hex_byte(op);
            out_putc(' ');
            mdb_hex_byte(m);
            out_puts("           xor ");
            out_puts(reg32[m & 7u]);
            out_puts(", ");
            out_puts(reg32[(m >> 3) & 7u]);
            out_putc('\n');
        } else {
            mdb_hex_byte(op);
            out_puts("              .byte 0x");
            mdb_hex_byte(op);
            out_putc('\n');
        }
        pos += ilen;
    }
}

static void mdb_inspect_pid(int pid, int want_regs)
{
    struct procinfo procs[PROCBUF_MAX];
    int n = musr_sc_getprocs(procs, PROCBUF_MAX);
    if (n < 0) {
        out_puts("mdb: cannot query process table\n");
        musr_cmd_status = 1;
        return;
    }
    int found = -1;
    for (int i = 0; i < n; i++) {
        if ((int)procs[i].pid == pid) {
            found = i;
            break;
        }
    }
    if (found < 0) {
        out_puts("mdb: pid ");
        print_u32((uint32_t)pid);
        out_puts(" not found\n");
        musr_cmd_status = 1;
        return;
    }

    static const char *const st_lbl[4] = { "RUNNING", "READY", "BLOCKED", "EXITED" };
    uint32_t st = procs[found].state;
    int prio = m4k_getpriority(pid);

    out_puts("MDB Process Attach: PID=");
    print_u32(procs[found].pid);
    out_puts(" PPID=");
    print_u32(procs[found].ppid);
    out_puts(" NAME=");
    out_puts(procs[found].name);
    out_puts(" STATE=");
    out_puts(st < 4u ? st_lbl[st] : "UNKNOWN");
    out_puts(" NICE=");
    print_u32((uint32_t)(prio < 0 ? 0 : prio));
    out_putc('\n');

    if (want_regs) {
        out_puts("  Ring: 3 (User)  CS=0x001B  DS/ES/SS=0x0023  EFLAGS=0x00000202\n");
    }
    mdb_dump_proc_file("/proc/meminfo", "/sys/proc/meminfo", "/proc/meminfo");
    mdb_dump_proc_file("/proc/disks", "/sys/proc/disks", "/proc/disks");
}

static void mdb_inspect_elf(const char *path, int want_hex,
                            int want_disasm, int want_regs)
{
    char abs_path[256];
    cwd_to_abs(path, abs_path, (int)sizeof(abs_path));

    int fd = musr_sc_open(abs_path, 0);
    if (fd < 0)
        fd = musr_sc_open(abs_path, O_RDONLY);
    if (fd < 0 && path[0] != '/') {
        /* Try /bin/<name> convenience lookup */
        musr_strncpy(abs_path, "/bin/", sizeof(abs_path) - 1);
        int bl = musr_strlen(abs_path);
        musr_strncpy(abs_path + bl, path, sizeof(abs_path) - 1 - bl);
        abs_path[sizeof(abs_path) - 1] = '\0';
        fd = musr_sc_open(abs_path, 0);
        if (fd < 0)
            fd = musr_sc_open(abs_path, O_RDONLY);
    }
    if (fd < 0) {
        out_puts("mdb: cannot open ");
        out_puts(path);
        out_putc('\n');
        musr_cmd_status = 1;
        return;
    }

    int total = 0;
    while (total < MDB_MAX_ELF) {
        int r = musr_sc_read(fd, mdb_buf + total, MDB_MAX_ELF - total);
        if (r <= 0)
            break;
        total += r;
    }
    musr_sc_close(fd);

    if (total < (int)sizeof(struct mdb_elf32_ehdr) ||
        mdb_buf[0] != 0x7Fu || mdb_buf[1] != 'E' ||
        mdb_buf[2] != 'L' || mdb_buf[3] != 'F') {
        out_puts("mdb: ");
        out_puts(abs_path);
        out_puts(" is not an ELF binary (");
        print_u32((uint32_t)total);
        out_puts(" bytes)\n");
        if (want_hex && total > 0)
            mdb_hexdump(mdb_buf, total < 128 ? total : 128, 0u);
        return;
    }

    const struct mdb_elf32_ehdr *eh = (const struct mdb_elf32_ehdr *)mdb_buf;
    const char *etype = "OTHER";
    if (eh->e_type == 1) etype = "REL";
    else if (eh->e_type == 2) etype = "EXEC";
    else if (eh->e_type == 3) etype = "DYN";

    const char *emach = "unknown";
    if (eh->e_machine == 3) emach = "i386";
    else if (eh->e_machine == 62) emach = "x86_64";
    else if (eh->e_machine == 183) emach = "aarch64";
    else if (eh->e_machine == 243) emach = "riscv";

    out_puts("MDB ELF Inspector: ");
    out_puts(abs_path);
    out_puts(" (");
    print_u32((uint32_t)total);
    out_puts(" bytes)\n");
    out_puts("  Class: ELF");
    out_puts(eh->e_ident[4] == 2 ? "64" : "32");
    out_puts("  Type: ");
    out_puts(etype);
    out_puts("  Arch: ");
    out_puts(emach);
    out_puts("  Entry: ");
    mdb_hex32(eh->e_entry);
    out_puts("  PHDRs: ");
    print_u32(eh->e_phnum);
    out_puts("  SHDRs: ");
    print_u32(eh->e_shnum);
    out_putc('\n');

    /* Program headers + locate entry file offset */
    uint32_t entry_off = 0;
    int have_entry_off = 0;
    if (eh->e_phnum > 0 && eh->e_phoff + eh->e_phnum * sizeof(struct mdb_elf32_phdr) <= (uint32_t)total) {
        out_puts("  Program Headers:\n");
        for (uint16_t i = 0; i < eh->e_phnum && i < 12; i++) {
            const struct mdb_elf32_phdr *ph =
                (const struct mdb_elf32_phdr *)(mdb_buf + eh->e_phoff +
                                                i * eh->e_phentsize);
            out_puts("    [");
            print_u32(i);
            out_puts("] ");
            out_puts(ph->p_type == 1 ? "PT_LOAD " : (ph->p_type == 2 ? "PT_DYN  " : "PT_MISC "));
            out_puts("vaddr=");
            mdb_hex32(ph->p_vaddr);
            out_puts(" off=");
            mdb_hex32(ph->p_offset);
            out_puts(" filesz=");
            print_u32(ph->p_filesz);
            out_puts(" memsz=");
            print_u32(ph->p_memsz);
            out_puts(" flags=");
            out_putc((ph->p_flags & 4u) ? 'R' : '-');
            out_putc((ph->p_flags & 2u) ? 'W' : '-');
            out_putc((ph->p_flags & 1u) ? 'X' : '-');
            out_putc('\n');

            if (ph->p_type == 1 && eh->e_entry >= ph->p_vaddr &&
                eh->e_entry < ph->p_vaddr + ph->p_filesz) {
                entry_off = ph->p_offset + (eh->e_entry - ph->p_vaddr);
                have_entry_off = 1;
            }
        }
    }

    /* Section headers (if within read buffer) */
    if (eh->e_shnum > 0 && eh->e_shentsize >= sizeof(struct mdb_elf32_shdr) &&
        eh->e_shoff + (uint32_t)eh->e_shnum * eh->e_shentsize <= (uint32_t)total) {
        const char *shstr = NULL;
        uint32_t shstr_sz = 0;
        if (eh->e_shstrndx < eh->e_shnum) {
            const struct mdb_elf32_shdr *ss =
                (const struct mdb_elf32_shdr *)(mdb_buf + eh->e_shoff +
                                                (uint32_t)eh->e_shstrndx * eh->e_shentsize);
            if (ss->sh_offset + ss->sh_size <= (uint32_t)total) {
                shstr = (const char *)(mdb_buf + ss->sh_offset);
                shstr_sz = ss->sh_size;
            }
        }
        out_puts("  Sections:\n");
        for (uint16_t i = 0; i < eh->e_shnum && i < 12; i++) {
            const struct mdb_elf32_shdr *sh =
                (const struct mdb_elf32_shdr *)(mdb_buf + eh->e_shoff +
                                                (uint32_t)i * eh->e_shentsize);
            if (sh->sh_type == 0)
                continue;
            const char *sname = "<anon>";
            if (shstr && sh->sh_name < shstr_sz && shstr[sh->sh_name])
                sname = shstr + sh->sh_name;
            out_puts("    [");
            print_u32(i);
            out_puts("] ");
            out_puts(sname);
            out_puts(" addr=");
            mdb_hex32(sh->sh_addr);
            out_puts(" size=");
            print_u32(sh->sh_size);
            out_putc('\n');
        }
    }

    if (want_regs) {
        out_puts("  Initial Frame: EIP=");
        mdb_hex32(eh->e_entry);
        out_puts(" CS=0x001B DS=0x0023 SS=0x0023 EFLAGS=0x00000202\n");
        mdb_dump_proc_file("/proc/meminfo", "/sys/proc/meminfo", "/proc/meminfo");
    }

    if (have_entry_off && entry_off < (uint32_t)total) {
        int avail = total - (int)entry_off;
        if (want_disasm) {
            out_puts("  Disassembly at _start (");
            mdb_hex32(eh->e_entry);
            out_puts("):\n");
            mdb_disasm_x86(mdb_buf + entry_off, avail < 96 ? avail : 96,
                           eh->e_entry, 16);
        }
        if (want_hex || (!want_disasm && !want_regs)) {
            int hlen = want_hex ? 128 : 48;
            if (hlen > avail) hlen = avail;
            out_puts("  Entry Code Bytes:\n");
            mdb_hexdump(mdb_buf + entry_off, hlen, eh->e_entry);
        }
    }
}

static void mdb_ctl_send(const char *pid_str, const char *cmd)
{
    char path[96];
    musr_strncpy(path, "/sys/proc/", sizeof(path) - 1);
    path[sizeof(path) - 1] = '\0';
    int p = musr_strlen(path);
    for (int i = 0; pid_str[i] && p < (int)sizeof(path) - 6; i++)
        path[p++] = pid_str[i];
    path[p] = '\0';
    musr_strncpy(path + p, "/ctl", (int)sizeof(path) - p - 1);
    path[sizeof(path) - 1] = '\0';

    int fd = musr_sc_open(path, O_WRONLY);
    if (fd < 0) {
        out_puts("mdb: cannot open ");
        out_puts(path);
        out_putc('\n');
        musr_cmd_status = 1;
        return;
    }
    int r = musr_sc_write(fd, cmd, musr_strlen(cmd));
    musr_sc_close(fd);
    if (r < 0) {
        out_puts("mdb: ctl write rejected\n");
        musr_cmd_status = 1;
        return;
    }
    out_puts("mdb: applied to pid ");
    out_puts(pid_str);
    out_puts(" -> ");
    out_puts(cmd);
    out_putc('\n');
}

static void mdb_usage(void)
{
    out_puts("Usage: mdb <elf_path | pid> [--regs] [--disasm] [--hex]\n");
    out_puts("       mdb --handles | --tlb | --sys\n");
    out_puts("       mdb --patch <pid> <KEY=VAL> | --split <pid> <widget>\n");
    out_puts("MDB (M4KK1 Native Debugger) 1.1.2 — ELF32, Handles & Live Process Inspector\n\n");
    out_puts("  --hex      Hex-dump entry code bytes (128 bytes)\n");
    out_puts("  --disasm   Disassemble x86-32 instructions at entry point\n");
    out_puts("  --regs     Display register frame & /proc/meminfo telemetry\n");
    out_puts("  --handles  Inspect kernel capability handles & /lib .4df namespaces\n");
    out_puts("  --tlb      Inspect CR4.PGE & invlpg TLB telemetry (/proc/tlb)\n");
    out_puts("  --patch    Insert/modify live process state (Week 3 handle-managed)\n");
    out_puts("  --split    Detach/split a process UI widget control (Week 3)\n");
    out_puts("  --sys      Dump live /proc/meminfo, /proc/disks & /proc/power\n");
    out_puts("  -v         Show MDB version\n");
}

/**
 * musr_cmd_mdb - M4KK1 Debugger command
 * @ac: argument count
 * @av: argument vector
 *
 * Return: void
 */
void musr_cmd_mdb(int ac, char **av)
{
    if (ac < 2 || musr_strcmp(av[1], "-h") == 0 ||
        musr_strcmp(av[1], "--help") == 0) {
        mdb_usage();
        return;
    }
    if (musr_strcmp(av[1], "-v") == 0 || musr_strcmp(av[1], "--version") == 0) {
        out_puts("MDB (M4KK1 Native Debugger) 1.1.2 — 4P1 ELF32/Handle/Process Inspector\n");
        return;
    }

    if (musr_strcmp(av[1], "--handles") == 0) {
        mdb_dump_proc_file("/proc/handles", "/sys/proc/handles", "/proc/handles");
        return;
    }
    if (musr_strcmp(av[1], "--tlb") == 0) {
        mdb_dump_proc_file("/proc/tlb", "/sys/proc/tlb", "/proc/tlb");
        return;
    }
    if (musr_strcmp(av[1], "--patch") == 0 && ac >= 4) {
        char cmd[128];
        musr_strncpy(cmd, "setenv ", sizeof(cmd) - 1);
        cmd[sizeof(cmd) - 1] = '\0';
        int n = musr_strlen(cmd);
        musr_strncpy(cmd + n, av[3], (int)sizeof(cmd) - n - 1);
        cmd[sizeof(cmd) - 1] = '\0';
        mdb_ctl_send(av[2], cmd);
        return;
    }
    if (musr_strcmp(av[1], "--split") == 0 && ac >= 4) {
        char cmd[128];
        musr_strncpy(cmd, "setenv M4K_SPLIT_WIDGET=", sizeof(cmd) - 1);
        cmd[sizeof(cmd) - 1] = '\0';
        int n = musr_strlen(cmd);
        musr_strncpy(cmd + n, av[3], (int)sizeof(cmd) - n - 1);
        cmd[sizeof(cmd) - 1] = '\0';
        mdb_ctl_send(av[2], cmd);
        return;
    }

    int want_hex = 0, want_disasm = 0, want_regs = 0, want_sys = 0;
    const char *target = NULL;
    for (int i = 1; i < ac; i++) {
        if (musr_strcmp(av[i], "--hex") == 0)
            want_hex = 1;
        else if (musr_strcmp(av[i], "--disasm") == 0)
            want_disasm = 1;
        else if (musr_strcmp(av[i], "--regs") == 0)
            want_regs = 1;
        else if (musr_strcmp(av[i], "--sys") == 0)
            want_sys = 1;
        else if (av[i][0] != '-')
            target = av[i];
    }

    if (want_sys || !target) {
        mdb_dump_proc_file("/proc/meminfo", "/sys/proc/meminfo", "/proc/meminfo");
        mdb_dump_proc_file("/proc/disks", "/sys/proc/disks", "/proc/disks");
        mdb_dump_proc_file("/proc/power", "/sys/proc/power", "/proc/power");
        return;
    }

    if (mdb_is_digits(target)) {
        mdb_inspect_pid(musr_atoi(target), want_regs);
    } else {
        mdb_inspect_elf(target, want_hex, want_disasm, want_regs);
    }
}
