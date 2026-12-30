/*
 * M4KK1 4P1 - m4sh_main.c
 * Description: M4KK1 shell with &&, ||, ;, |, quotes, and glob support
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "../m4sh.h"

int out_fd = 1;
char cwd[256];
char envars[16][128];
int envar_cnt;
int musr_login_ok = 0;

musr_cmd_t musr_cmd_table[] = {
    {"help",   musr_cmd_help,   "Show this help"},
    {"cd",     musr_cmd_cd,     "Change directory"},
    {"ls",     musr_cmd_ls,     "List directory"},
    {"cat",    musr_cmd_cat,    "Show file content"},
    {"echo",   musr_cmd_echo,   "Print arguments"},
    {"exit",   musr_cmd_exit,   "Exit shell"},
    {"pwd",    musr_cmd_pwd,    "Print working dir"},
    {"touch",  musr_cmd_touch,  "Create empty file"},
    {"mkdir",  musr_cmd_mkdir,  "Create directory"},
    {"mv",     musr_cmd_mv,     "Move/rename"},
    {"rm",     musr_cmd_rm,     "Remove file"},
    {"rmdir",  musr_cmd_rmdir,  "Remove directory"},
    {"cp",     musr_cmd_cp,     "Copy file"},
    {"ps",     musr_cmd_ps,     "Process list"},
    {"kill",   musr_cmd_kill,   "Send signal"},
    {"nice",   musr_cmd_nice,   "Set priority"},
    {"time",   musr_cmd_time,   "Time command"},
    {"grep",   musr_cmd_grep,   "Search text"},
    {"wc",     musr_cmd_wc,     "Count lines/words"},
    {"chmod",  musr_cmd_chmod,  "Change mode (chmod 644 file...)"},
    {"head",   musr_cmd_head,   "First lines (head [-n N] file)"},
    {"tail",   musr_cmd_tail,   "Last lines (tail [-n N] file)"},
    {"sleep",  musr_cmd_sleep,  "Delay (sleep 5 | 200ms | 1m)"},
    {"ln",     musr_cmd_ln,     "Link (ln -s target link)"},
    {"sed",    musr_cmd_sed,    "Stream edit (sed 's/old/new/g' file)"},
    {"sort",   musr_cmd_sort,   "Sort lines (sort [-nru] [file])"},
    {"uniq",   musr_cmd_uniq,   "Drop adjacent duplicates (uniq [-cdu])"},
    {"tr",     musr_cmd_tr,     "Translate chars (tr a-z A-Z)"},
    {"find",   musr_cmd_find,   "Walk tree (find . -name '*.c')"},
    {"tee",    musr_cmd_tee,    "Copy stdin to stdout and files"},
    {"seq",    musr_cmd_seq,    "Print a number sequence"},
    {"basename", musr_cmd_basename, "Strip directory from a path"},
    {"dirname",  musr_cmd_dirname,  "Strip filename from a path"},
    {"which",  musr_cmd_which,  "Locate a command"},
    {"du",     musr_cmd_du,     "Space used by a tree (du [-s] path)"},
    {"true",   musr_cmd_true,   "Do nothing, successfully"},
    {"false",  musr_cmd_false,  "Do nothing, unsuccessfully"},
    {"printf", musr_cmd_printf, "Formatted output (printf '%s\\n' a b)"},
    {"export", musr_cmd_export, "Set env var"},
    {"last",   musr_cmd_last,   "Show uptime"},
    {"date",   musr_cmd_date,   "Show date/time"},
    {"clear",  musr_cmd_clear,  "Clear screen"},
    {"rain",   musr_cmd_rain,   "Matrix-style digital rain"},
    {"uname",  musr_cmd_uname,  "System info"},
    {"free",   musr_cmd_free,   "Memory stats"},
    {"df",     musr_cmd_df,     "Disk usage"},
    {"mount",  musr_cmd_mount,  "Mount filesystem"},
    {"umount", musr_cmd_umount, "Unmount filesystem"},
    {"at",     musr_cmd_at,     "Schedule command"},
    {"batch",  musr_cmd_batch,  "Batch schedule"},
    {"automission", musr_cmd_automission, "List automissions"},
    {"backup", musr_cmd_backup, "Back up /export"},
    {"spawn",  musr_cmd_spawn,  "Run /bin/<prog> (GUI apps)"},
    {"scrstress", musr_cmd_scrstress, "Scroll-stress rows (probe)"},
    {"calc",   musr_cmd_calc,   "Full bc-replacement calculator"},
    {"blkid",  musr_cmd_blkid,  "Block device info"},
    {"dd",     musr_cmd_dd,     "Copy raw data (if=/of=/bs=/count=)"},
    {"beep",   musr_cmd_beep,   "Play a tone (beep [hz [ms]])"},
    {"cal",    musr_cmd_cal,    "Calendar"},
    {"diff",   musr_cmd_diff,   "Compare files"},
    {"sead",   musr_cmd_sead,   "Stream editor (sed/awk replacement)"},
    {"id",     musr_cmd_id,     "Show user identity"},
    {"login",  musr_cmd_login,  "Authenticate as root"},
    {"quell",  musr_cmd_quell,  "Execute command as root (prime group)"},
    {"passwd", musr_cmd_passwd, "Change password"},
    {"who",    musr_cmd_who,    "Show active sessions"},
    {"usermod",musr_cmd_usermod,"Modify user account"},
    {"groupmod",musr_cmd_groupmod,"Modify group"},
    {"cu",     musr_cmd_cu,     "Change user (switch account)"},
    {"userlog",musr_cmd_userlog,"Show login history"},
    {"gfx_test",musr_cmd_gfx_test,"Draw graphics test pattern"},
    {"pcc",    musr_cmd_pcc,     "Self-hosted C compiler"},
    {"cc",     musr_cmd_cc,      "C compiler (alias for pcc)"},
    {"man",    musr_cmd_man,     "Show manual page (man <name>)"},
    {"eval",   musr_cmd_eval,    "Evaluate arguments as a command"},
    {"shift",  musr_cmd_shift,   "Shift positional parameters"},
    {"trap",   musr_cmd_trap,    "Trap signals (trap CMD INT|TERM|EXIT|ERR)"},
    {"ping",   musr_cmd_ping,    "Send ICMP echo (ping <ip>)"},
    {"wget",   musr_cmd_wget,    "HTTP GET (wget http://ip/path)"},
    {"ifconfig", musr_cmd_ifconfig, "Show network config"},
    {"clip",     musr_cmd_clip,     "Clipboard tool (clip set/get/info/clear)"},
    {"senseless", musr_cmd_senseless, "Phone and desktop session, apps and shared resources"},
    {"tweak-chain", musr_cmd_tweak_chain, "Inspect or control an authorized Senseless session"},
    {"pkgmgr",   musr_cmd_pkgmgr,   "Package manager (pkgmgr -i / -ic / list / info)"},
    {"todo",     musr_cmd_todo,     "Todo list & source TODO scanner"},
    {"ccf",      musr_cmd_ccf,      "Compiler Collection Forked (-prog / -lf / pcc)"},
    {"tar",      musr_cmd_tar,      "Archive utility (tar -cf/-tf/-xf, .tar/.tar.gz)"},
    {"python",   musr_cmd_python,   "Python-subset interpreter (python [-c code | file.py])"},
    {"node",     musr_cmd_node,     "JS-subset interpreter (node [-e code | file.js])"},
    {"lang",     musr_cmd_lang,     "Language toolchain & runtime manager"},
    {"mdb",      musr_cmd_mdb,      "M4KK1 Debugger (ELF/PID/disasm/hex inspector)"},
    {NULL, NULL, NULL}
};

static int valid(const char *n)
{
    for (int i = 0; musr_cmd_table[i].name; i++)
        if (musr_strcmp(n, musr_cmd_table[i].name) == 0)
            return 1;
    return 0;
}

extern int last_exit_code;

/* Append an unsigned number to out[oi..]. */
static int expand_put_num(char *out, int oi, int osize, uint32_t v)
{
    char d[12];
    int n = 0;

    do {
        d[n++] = (char)('0' + (v % 10));
        v /= 10;
    } while (v > 0);
    while (n > 0 && oi < osize - 1)
        out[oi++] = d[--n];
    return oi;
}

static int expand_vars(char *out, const char *in, int osize)
{
    int oi = 0;
    int in_single_quote = 0;
    int in_double_quote = 0;
    
    while (*in && oi < osize - 1) {
        if (*in == '\'' && !in_double_quote) {
            in_single_quote = !in_single_quote;
            /* pass the quote through: tokenize_quoted() performs
             * the actual argument grouping — stripping it here
             * would word-split quoted arguments (e.g. trap "cmd"
             * INT would see 'cmd' words as separate argv slots) */
            out[oi++] = *in++;
            continue;
        }
        if (*in == '"' && !in_single_quote) {
            in_double_quote = !in_double_quote;
            out[oi++] = *in++;   /* keep for tokenize_quoted() */
            continue;
        }
        if (*in == '$' && !in_single_quote) {
            in++;
            char vname[128];
            int vi = 0;
            /* $? and $$ are single characters, not names: handle them
             * before the identifier scan.  Without $? there is no way
             * to branch on a command's status, which is the one thing
             * every shell script does. */
            if (*in == '?') {
                in++;
                oi = expand_put_num(out, oi, osize,
                                    (uint32_t)last_exit_code);
                continue;
            }
            if (*in == '$') {
                in++;
                oi = expand_put_num(out, oi, osize,
                                    (uint32_t)m4k_getpid());
                continue;
            }
            if (*in == '{') {
                in++;
                while (*in && *in != '}' && vi < 127)
                    vname[vi++] = *in++;
                if (*in == '}')
                    in++;
            } else {
                while (*in && ((*in >= 'A' && *in <= 'Z') ||
                               (*in >= 'a' && *in <= 'z') ||
                               (*in >= '0' && *in <= '9') ||
                               *in == '_') && vi < 127)
                    vname[vi++] = *in++;
            }
            vname[vi] = '\0';
            if (vname[0]) {
                int found = 0;
                for (int e = 0; e < envar_cnt; e++) {
                    char *eq;
                    for (eq = envars[e]; *eq && *eq != '='; eq++)
                        ;
                    int nlen = eq - envars[e];
                    if (nlen > 0 && musr_strlen(vname) == nlen) {
                        int match = 1;
                        for (int c = 0; c < nlen; c++)
                            if (vname[c] != envars[e][c]) {
                                match = 0;
                                break;
                            }
                        if (match && *eq == '=') {
                            const char *val = eq + 1;
                            while (*val && oi < osize - 1)
                                out[oi++] = *val++;
                            found = 1;
                            break;
                        }
                    }
                }
                if (!found && oi < osize - 1)
                    out[oi++] = '$';
            }
        } else {
            out[oi++] = *in++;
        }
    }
    out[oi] = '\0';
    return oi;
}

static int tokenize_quoted(char *s, char **av, int mx)
{
    int ac = 0;
    char *p = s;
    
    while (*p) {
        while (*p == ' ' || *p == '\t')
            p++;
        if (!*p || ac >= mx - 1)
            break;
        
        av[ac++] = p;
        char *out = p;
        
        while (*p && *p != ' ' && *p != '\t') {
            if (*p == '\'') {
                p++;
                while (*p && *p != '\'') {
                    *out++ = *p++;
                }
                if (*p == '\'')
                    p++;
            } else if (*p == '"') {
                p++;
                while (*p && *p != '"') {
                    if (*p == '\\' && (p[1] == '"' || p[1] == '\\' || p[1] == '$')) {
                        p++;
                    }
                    *out++ = *p++;
                }
                if (*p == '"')
                    p++;
            } else if (*p == '\\' && p[1]) {
                p++;
                *out++ = *p++;
            } else {
                *out++ = *p++;
            }
        }
        if (*p)
            *p++ = '\0';
        *out = '\0';
    }
    av[ac] = NULL;
    return ac;
}

/* last_exit_code moved to global scope for eval/trap (m4sh_main.c) */
extern int last_exit_code;

/* ── External program execution ────────────────────────────────────
 *
 * m4sh used to answer every non-builtin with "not found", even when the
 * binary existed in /bin: exec_one() only ever consulted musr_cmd_table.
 * That made the shell useless for launching anything graphical -- the
 * desktop icons were the only entry point -- and it lied about the
 * cause (the file was there, it just was not a builtin).
 *
 * Launching follows the same pattern the WM uses (sprach's launchpad):
 * fork, then let the CHILD exec into the new image, so the shell
 * survives.  Before forking we check the ELF magic: a directory or a
 * text file must produce "cannot execute", not a broken process.
 */
static int m4sh_launch_elf(const char *path)
{
    unsigned char magic[4];
    int fd;
    int n;
    int pid;

    fd = musr_sc_open(path, O_RDONLY);
    ser_puts("[m4sh] launch '");
    ser_puts(path);
    ser_puts("' fd=");
    print_u32((uint32_t)fd);
    if (fd < 0) {
        ser_puts("\n");
        return 0;
    }
    n = musr_sc_read(fd, magic, 4);
    musr_sc_close(fd);

    ser_puts(" n=");
    print_u32((uint32_t)n);
    ser_puts(" magic=");
    print_u32(((uint32_t)magic[0] << 24) | ((uint32_t)magic[1] << 16) |
              ((uint32_t)magic[2] << 8) | (uint32_t)magic[3]);
    ser_puts("\n");

    if (n != 4 || magic[0] != 0x7f || magic[1] != 'E' ||
        magic[2] != 'L' || magic[3] != 'F')
        return 0;

    pid = musr_sc_fork();
    ser_puts("[m4sh] fork pid=");
    print_u32((uint32_t)pid);
    ser_puts("\n");
    if (pid == 0) {
        m4k_spawn(path, 0);
        m4k_exit(127);      /* reached only when exec itself failed */
    }
    if (pid < 0)
        return 0;

    out_puts("[");
    print_u32((uint32_t)pid);
    out_puts("] ");
    return 1;
}

static int m4sh_ends_with(const char *s, const char *suf)
{
    int sl = musr_strlen(s);
    int fl = musr_strlen(suf);
    if (fl > sl)
        return 0;
    return musr_strcmp(s + sl - fl, suf) == 0;
}

static void execute_command_list(char *line);

/* Execute a .4sh M4SH script file line by line. */
static int m4sh_run_4sh(const char *path)
{
    int fd = musr_sc_open(path, O_RDONLY);
    if (fd < 0)
        return 0;

    static char sbuf[4096];
    int n = musr_sc_read(fd, sbuf, (int)sizeof(sbuf) - 1);
    musr_sc_close(fd);
    if (n < 0)
        return 0;
    sbuf[n] = '\0';

    int i = 0;
    while (i < n) {
        char line[512];
        int li = 0;
        while (i < n && sbuf[i] != '\n' && sbuf[i] != '\r') {
            if (li < (int)sizeof(line) - 1)
                line[li++] = sbuf[i];
            i++;
        }
        line[li] = '\0';
        while (i < n && (sbuf[i] == '\n' || sbuf[i] == '\r'))
            i++;

        /* Skip leading whitespace and '#' comments */
        char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '\0' || *p == '#')
            continue;
        execute_command_list(p);
    }
    return 1;
}

/* Execute a .prog application bundle (either raw ELF or M4PG container
 * header followed by an embedded ELF payload). */
static int m4sh_run_prog(const char *path)
{
    int fd = musr_sc_open(path, O_RDONLY);
    if (fd < 0)
        return 0;
    unsigned char hdr[16];
    int n = musr_sc_read(fd, hdr, sizeof(hdr));
    musr_sc_close(fd);
    if (n < 4)
        return 0;
    if (hdr[0] == 0x7f && hdr[1] == 'E' && hdr[2] == 'L' && hdr[3] == 'F')
        return m4sh_launch_elf(path);
    if (n >= 12 && hdr[0] == 'M' && hdr[1] == '4' &&
        hdr[2] == 'P' && hdr[3] == 'G') {
        /* M4PG container: bytes 4..7 = payload offset, bytes 8..11 = size */
        uint32_t off = (uint32_t)hdr[4] | ((uint32_t)hdr[5] << 8) |
                       ((uint32_t)hdr[6] << 16) | ((uint32_t)hdr[7] << 24);
        uint32_t psz = (uint32_t)hdr[8] | ((uint32_t)hdr[9] << 8) |
                       ((uint32_t)hdr[10] << 16) | ((uint32_t)hdr[11] << 24);
        if (off < 12 || psz < 4 || psz > 512 * 1024)
            return 0;
        int sfd = musr_sc_open(path, O_RDONLY);
        int dfd = musr_sc_open("/tmp/.m4prog_exec",
                               O_WRONLY | O_CREAT | O_TRUNC);
        if (sfd < 0 || dfd < 0) {
            if (sfd >= 0) musr_sc_close(sfd);
            if (dfd >= 0) musr_sc_close(dfd);
            return 0;
        }
        static unsigned char chunk[1024];
        uint32_t skip = off;
        while (skip > 0) {
            uint32_t take = skip > sizeof(chunk) ? sizeof(chunk) : skip;
            int r = musr_sc_read(sfd, chunk, (int)take);
            if (r <= 0) break;
            skip -= (uint32_t)r;
        }
        uint32_t rem = psz;
        while (rem > 0) {
            uint32_t take = rem > sizeof(chunk) ? sizeof(chunk) : rem;
            int r = musr_sc_read(sfd, chunk, (int)take);
            if (r <= 0) break;
            musr_sc_write(dfd, chunk, r);
            rem -= (uint32_t)r;
        }
        musr_sc_close(sfd);
        musr_sc_close(dfd);
        return m4sh_launch_elf("/tmp/.m4prog_exec");
    }
    return 0;
}

static int m4sh_run_external(const char *name)
{
    static const char *pref[2] = { "/bin/", "/usr/bin/" };
    char path[256];
    int k;

    if (!name || !name[0])
        return 0;

    /* Absolute or relative path (/, ./, ../): resolve and dispatch
     * .4sh scripts, .prog bundles, or raw ELFs. */
    if (name[0] == '/' || (name[0] == '.' && (name[1] == '/' ||
        (name[1] == '.' && name[2] == '/')))) {
        cwd_to_abs(name, path, (int)sizeof(path));
        if (m4sh_ends_with(path, ".4sh"))
            return m4sh_run_4sh(path);
        if (m4sh_ends_with(path, ".prog"))
            return m4sh_run_prog(path);
        return m4sh_launch_elf(path);
    }

    /* Bare script/bundle name in current working directory */
    if (m4sh_ends_with(name, ".4sh")) {
        cwd_to_abs(name, path, (int)sizeof(path));
        if (m4sh_run_4sh(path))
            return 1;
    }
    if (m4sh_ends_with(name, ".prog")) {
        cwd_to_abs(name, path, (int)sizeof(path));
        if (m4sh_run_prog(path))
            return 1;
    }

    /* Bare name: search the two executable directories. */
    for (k = 0; k < 2; k++) {
        int m = 0;
        const char *p;

        for (p = pref[k]; *p && m < (int)sizeof(path) - 1; p++)
            path[m++] = *p;
        for (int i = 0; name[i] && m < (int)sizeof(path) - 1; i++)
            path[m++] = name[i];
        path[m] = '\0';

        if (m4sh_launch_elf(path))
            return 1;

        /* Also try <name>.prog in /bin and /usr/bin */
        if (m + 5 < (int)sizeof(path)) {
            path[m] = '.'; path[m + 1] = 'p'; path[m + 2] = 'r';
            path[m + 3] = 'o'; path[m + 4] = 'g'; path[m + 5] = '\0';
            if (m4sh_run_prog(path))
                return 1;
        }
    }
    return 0;
}

static void exec_one(const char *line)
{
    char expanded[512];
    char globbed[1024];
    expand_vars(expanded, line, 512);
    /* Wildcards are expanded after $VARS (so `$DIR/*.c` works) and
     * before tokenising (so quoting can still suppress them). */
    if (!musr_glob_line(expanded, globbed, (int)sizeof(globbed)))
        musr_strncpy(globbed, expanded, sizeof(globbed));
    char copy[1024], *argv[64];
    musr_strncpy(copy, globbed, sizeof(copy)-1);
    copy[sizeof(copy) - 1] = '\0';
    int ac = tokenize_quoted(copy, argv, 64);
    
    if (ac == 0)
        return;
    
    int cmd_idx = -1;
    for (int i = 0; musr_cmd_table[i].name; i++)
        if (musr_strcmp(argv[0], musr_cmd_table[i].name) == 0) {
            cmd_idx = i;
            break;
        }
    
    if (cmd_idx < 0) {
        /* Not a builtin: try the filesystem before giving up. */
        if (m4sh_run_external(argv[0])) {
            last_exit_code = 0;
            return;
        }
        c_red();
        out_puts("m4sh: ");
        out_puts(argv[0]);
        out_puts(": cannot execute\n");
        c_rst();
        last_exit_code = 126;
        return;
    }
    
    int saved_in = -1, saved_out = -1;
    int restore_in = 0, restore_out = 0;
    int redirect_fd = -1;

    /* There is exactly one output stream here: error messages go to the
     * same place as normal output, so "2>&1" is already true and
     * "2>file" means the same as ">file".  Mapping them instead of
     * ignoring them keeps scripts written elsewhere working, and is
     * honest — nothing is being claimed that the shell does not do. */
    for (int i = 0; i < ac; i++) {
        if (musr_strcmp(argv[i], "2>&1") == 0) {
            for (int j = i; j < ac - 1; j++)
                argv[j] = argv[j + 1];
            ac--;
            argv[ac] = NULL;
            i--;
        } else if (musr_strcmp(argv[i], "2>") == 0) {
            argv[i] = ">";
        } else if (musr_strcmp(argv[i], "2>>") == 0) {
            argv[i] = ">>";
        }
    }

    for (int i = 0; i < ac; i++) {
        int is_append = 0;
        if (musr_strcmp(argv[i], ">") == 0)
            is_append = 0;
        else if (musr_strcmp(argv[i], ">>") == 0)
            is_append = 1;
        else if (musr_strcmp(argv[i], "<") == 0) {
            if (i + 1 >= ac) {
                c_red();
                out_puts("m4sh: syntax error: < missing filename\n");
                c_rst();
                last_exit_code = 2;
                return;
            }
            char path[256];
            cwd_to_abs(argv[i + 1], path, 256);
            int fd = musr_sc_open(path, O_RDONLY);
            if (fd < 0) {
                c_red();
                out_puts("m4sh: ");
                out_puts(argv[i + 1]);
                out_puts(": no such file\n");
                c_rst();
                last_exit_code = 1;
                return;
            }
            saved_in = musr_sc_dup2(0, 11);
            musr_sc_dup2(fd, 0);
            musr_sc_close(fd);
            restore_in = 1;
            int rem = ac - i - 2;
            for (int j = 0; j < rem; j++)
                argv[i + j] = argv[i + 2 + j];
            ac -= 2;
            argv[ac] = NULL;
            i--;
            continue;
        } else {
            continue;
        }
        
        if (i + 1 >= ac) {
            c_red();
            out_puts("m4sh: syntax error: > missing filename\n");
            c_rst();
            last_exit_code = 2;
            return;
        }
        
        char path[256];
        cwd_to_abs(argv[i + 1], path, 256);
        int fd;
        
        if (is_append) {
            int old_fd = musr_sc_open(path, O_RDONLY);
            char old_buf[4096];
            int old_len = 0;
            if (old_fd >= 0) {
                old_len = musr_sc_read(old_fd, old_buf, 4096);
                musr_sc_close(old_fd);
            }
            fd = musr_sc_open(path, O_WRONLY | O_CREAT | O_TRUNC);
            if (fd >= 0 && old_len > 0)
                musr_sc_write(fd, old_buf, old_len);
        } else {
            fd = musr_sc_open(path, O_WRONLY | O_CREAT | O_TRUNC);
        }
        
        if (fd < 0) {
            c_red();
            out_puts("m4sh: ");
            out_puts(argv[i + 1]);
            out_puts(": cannot create\n");
            c_rst();
            last_exit_code = 1;
            return;
        }
        
        saved_out = musr_sc_dup2(1, 10);
        musr_sc_dup2(fd, 1);
        out_fd = fd;
        redirect_fd = fd;
        restore_out = 1;
        
        int rem = ac - i - 2;
        for (int j = 0; j < rem; j++)
            argv[i + j] = argv[i + 2 + j];
        ac -= 2;
        argv[ac] = NULL;
        i--;
    }
    
    /* Commands may report failure two ways: the legacy direct write to
     * last_exit_code (cd, grep, …), or the newer musr_cmd_status.  Both
     * are honoured, and the reset here stops a stale status from a
     * previous command making this one look failed. */
    last_exit_code = 0;
    musr_cmd_status = 0;
    musr_cmd_table[cmd_idx].func(ac, argv);
    if (musr_cmd_status)
        last_exit_code = musr_cmd_status;
    
    /* Restoring stdout/stdin has to cope with the case where fd 1 (or 0)
     * was the *console*, not a VFS file.  dup2() refuses to read a
     * descriptor the VFS does not own, so saved_out comes back -1 and
     * dup2(saved_out, 1) cannot put the console back.  Without the
     * explicit close below, fd 1 stayed marked in use pointing at a
     * closed file, and every later write(1, ...) went into that dead
     * entry — which silently ate the output of anything that writes one
     * byte at a time, `man` being the visible casualty. */
    if (restore_out) {
        if (saved_out >= 0) {
            musr_sc_dup2(saved_out, 1);
            musr_sc_close(saved_out);
        } else {
            musr_sc_close(1);       /* fd 1 was the console */
        }
        if (redirect_fd >= 0)
            musr_sc_close(redirect_fd);
        out_fd = 1;
    }
    if (restore_in) {
        if (saved_in >= 0) {
            musr_sc_dup2(saved_in, 0);
            musr_sc_close(saved_in);
        } else {
            musr_sc_close(0);       /* fd 0 was the console */
        }
    }
}

static void run_pipeline(char *cmdline)
{
    char *parts[8];
    int np = 0;
    char *p = cmdline;
    int in_single_quote = 0;
    int in_double_quote = 0;
    
    while (*p && np < 8) {
        while (*p == ' ')
            p++;
        if (!*p)
            break;
        parts[np++] = p;
        while (*p) {
            if (*p == '\'' && !in_double_quote) {
                in_single_quote = !in_single_quote;
            } else if (*p == '"' && !in_single_quote) {
                in_double_quote = !in_double_quote;
            } else if (*p == '|' && !in_single_quote && !in_double_quote) {
                *p = '\0';
                p++;
                break;
            }
            p++;
        }
    }
    
    if (np == 0)
        return;
    if (np == 1) {
        exec_one(parts[0]);
        return;
    }

    int prev_read = -1;
    for (int i = 0; i < np; i++) {
        int fds[2];
        int is_last = (i == np - 1);
        if (!is_last) {
            if (musr_sc_pipe(fds) < 0) {
                c_red();
                out_puts("pipe: failed\n");
                c_rst();
                return;
            }
        }
        if (prev_read >= 0) {
            musr_sc_dup2(prev_read, 0);
            musr_sc_close(prev_read);
        }
        if (!is_last) {
            musr_sc_dup2(fds[1], 1);
            out_fd = fds[1];
        } else {
            out_fd = 1;
        }
        exec_one(parts[i]);
        if (!is_last) {
            /* fd 1 is a dup of the pipe's write end.  Leave it marked in
             * use and every later write(1, ...) lands in a closed entry
             * (same failure as the redirect path in exec_one). */
            musr_sc_close(1);
            musr_sc_close(fds[1]);
        }
        if (prev_read >= 0) {
            musr_sc_close(0);       /* the read end dup'd onto stdin */
            musr_sc_close(prev_read);
        }
        prev_read = is_last ? -1 : fds[0];
        out_fd = 1;
    }
}

static void execute_command_list(char *line);

int last_exit_code = 0;   /* visible to eval/trap (was file-static) */
/* Commands are `void (int, char **)` for historical reasons, so a
 * failure had nowhere to go and exec_one() always stored 0.  That made
 * `&&`/`||` decorative: `grep x f || echo missing` never took the
 * second branch.  A command that needs to fail sets this instead. */
int musr_cmd_status = 0;

void musr_exec_line(char *line)
{
    execute_command_list(line);
}

static void execute_command_list(char *line)
{
    char *commands[32];
    int operators[32];
    int ncmds = 0;
    
    char *p = line;
    commands[ncmds++] = p;
    
    int in_single_quote = 0;
    int in_double_quote = 0;
    
    while (*p && ncmds < 32) {
        if (*p == '\'' && !in_double_quote) {
            in_single_quote = !in_single_quote;
        } else if (*p == '"' && !in_single_quote) {
            in_double_quote = !in_double_quote;
        } else if (!in_single_quote && !in_double_quote) {
            if (*p == ';') {
                *p = '\0';
                p++;
                operators[ncmds - 1] = 0;
                commands[ncmds++] = p;
                continue;
            } else if (*p == '&' && p[1] == '&') {
                *p = '\0';
                p[1] = '\0';
                p += 2;
                operators[ncmds - 1] = 1;
                commands[ncmds++] = p;
                continue;
            } else if (*p == '|' && p[1] == '|') {
                *p = '\0';
                p[1] = '\0';
                p += 2;
                operators[ncmds - 1] = 2;
                commands[ncmds++] = p;
                continue;
            }
        }
        p++;
    }
    
    for (int i = 0; i < ncmds; i++) {
        if (i > 0) {
            int op = operators[i - 1];
            if (op == 1 && last_exit_code != 0)
                break;
            if (op == 2 && last_exit_code == 0)
                break;
        }
        
        char *cmd = commands[i];
        while (*cmd == ' ')
            cmd++;
        if (!*cmd)
            continue;
        
        if (musr_strchr(cmd, '|')) {
            run_pipeline(cmd);
        } else {
            exec_one(cmd);
        }
    }
}

#define TOKEN_MAX 16
static int tokenize(char *s, char **av, int mx)
{
    return tokenize_quoted(s, av, mx);
}

static char cmd_buf[512];
static int cmd_len;
#define HIST_MAX 16
static char history[HIST_MAX][512];
static int hist_count, hist_cur;
static int tab_count;
static const char *tab_matches[16];

static void tab_comp(void)
{
    if (cmd_len == 0)
        return;
    int n = 0;
    for (int i = 0; musr_cmd_table[i].name; i++)
        if (musr_strpref(musr_cmd_table[i].name, cmd_buf)) {
            int dup = 0;
            for (int j = 0; j < tab_count; j++)
                if (musr_strcmp(tab_matches[j],
                                musr_cmd_table[i].name) == 0)
                    dup = 1;
            if (!dup)
                tab_matches[n++] = musr_cmd_table[i].name;
        }
    if (n == 0)
        return;
    if (n == 1) {
        musr_strncpy(cmd_buf, tab_matches[0], sizeof(cmd_buf)-1);
        cmd_len = musr_strlen(cmd_buf);
        cmd_buf[cmd_len++] = ' ';
        cmd_buf[cmd_len] = '\0';
        tab_count = 0;
    } else {
        tab_count = n;
        ser_puts("\n");
        for (int i = 0; i < n; i++) {
            c_grn();
            ser_puts(tab_matches[i]);
            c_wht();
            ser_puts("  ");
        }
        ser_puts("\n");
    }
}

static void hist_add(const char *c)
{
    if (!c || !*c)
        return;
    if (hist_count > 0 &&
        musr_strcmp(history[hist_count - 1], c) == 0)
        return;
    if (hist_count < HIST_MAX)
        musr_strncpy(history[hist_count++], c, sizeof(history[0])-1);
    else {
        for (int i = 1; i < HIST_MAX; i++)
            musr_strncpy(history[i - 1], history[i], sizeof(history[0])-1);
        musr_strncpy(history[HIST_MAX - 1], c, sizeof(history[0])-1);
    }
}

static void render_line(void)
{
    ser_puts("\r");
    c_ylw();
    ser_puts("[m4kk1]");
    c_wht();
    ser_puts("@");
    c_cyn();
    ser_puts("m4sh");
    c_wht();
    ser_puts(" ~> ");
    if (cmd_len > 0) {
        int wl = 0;
        while (wl < cmd_len && cmd_buf[wl] != ' ')
            wl++;
        if (wl > 0) {
            char save = cmd_buf[wl];
            cmd_buf[wl] = '\0';
            if (valid(cmd_buf))
                c_grn();
            else
                c_red();
            cmd_buf[wl] = save;
            for (int i = 0; i < wl; i++)
                ser_putc(cmd_buf[i]);
        }
        if (wl < cmd_len) {
            c_wht();
            for (int i = wl; i < cmd_len; i++)
                ser_putc(cmd_buf[i]);
        }
    }
    c_wht();
    ser_puts("\x1B[K");
}

static void execute(void)
{
    ser_puts("\n");
    if (cmd_len == 0)
        return;
    char copy[512];
    musr_strncpy(copy, cmd_buf, sizeof(copy)-1);
    hist_add(copy);
    hist_cur = hist_count;

    execute_command_list(copy);
    
    cmd_len = 0;
    cmd_buf[0] = '\0';
    tab_count = 0;
}

static void handle_key(char ch)
{
    if (ch == '\n' || ch == '\r') {
        ser_puts("\n");
        execute();
        render_line();
        return;
    }
    if (ch == '\b' || ch == 0x7F) {
        if (cmd_len > 0) {
            cmd_buf[--cmd_len] = '\0';
            ser_puts("\b \b");
        }
        return;
    }
    if (ch == '\t') {
        tab_comp();
        return;
    }
    if (ch == 0x03) {
        /* Ctrl-C: fire the INT trap if armed (shell-layer signal
         * interception — the kernel has no user-space handlers),
         * then clear the line as usual. */
        musr_trap_fire("INT");
        cmd_len = 0;
        cmd_buf[0] = '\0';
        ser_puts("^C\n");
        return;
    }
    if (ch == 0x04) {
        if (cmd_len == 0) {
            ser_puts("exit\n");
            musr_sc0(S_EXIT);
        }
        return;
    }
    if (ch == 0x0C) {
        /* Ctrl-L: clear the screen, then repaint the prompt and the
         * line typed so far.  Without this a user cannot recover from
         * a screen full of output -- the most used shell shortcut.
         * \x1b[2J clears, \x1b[H homes the cursor. */
        ser_puts("\x1b[2J\x1b[H");
        render_line();
        return;
    }
    if (ch == 0x15) {
        /* Ctrl-U: kill the whole line. */
        while (cmd_len > 0) {
            cmd_buf[--cmd_len] = '\0';
            ser_puts("\b \b");
        }
        cmd_buf[0] = '\0';
        return;
    }
    if (ch == 0x17) {
        /* Ctrl-W: delete the previous word. */
        while (cmd_len > 0 && cmd_buf[cmd_len - 1] == ' ') {
            cmd_buf[--cmd_len] = '\0';
            ser_puts("\b \b");
        }
        while (cmd_len > 0 && cmd_buf[cmd_len - 1] != ' ') {
            cmd_buf[--cmd_len] = '\0';
            ser_puts("\b \b");
        }
        return;
    }
    if (ch >= 0x20 && ch <= 0x7E && cmd_len < 511) {
        cmd_buf[cmd_len++] = ch;
        cmd_buf[cmd_len] = '\0';
        ser_putc(ch);
    }
}

static void handle_esc(int sec)
{
    if (sec != '[')
        return;
    int third = -1;
    for (int w = 0; w < 50000; w++) {
        int c = ser_getc();
        if (c > 0) {
            third = c;
            break;
        }
    }
    if (third == 'A' && hist_cur > 0) {
        hist_cur--;
        musr_strncpy(cmd_buf, history[hist_cur], sizeof(cmd_buf)-1);
        cmd_len = musr_strlen(cmd_buf);
    } else if (third == 'B' && hist_cur < hist_count) {
        hist_cur++;
        if (hist_cur == hist_count)
            cmd_buf[cmd_len = 0] = '\0';
        else {
            musr_strncpy(cmd_buf, history[hist_cur], sizeof(cmd_buf)-1);
            cmd_len = musr_strlen(cmd_buf);
        }
    }
}

void _start(void)
{
    ser_puts("\n====================================\n");
    c_grn();
    ser_puts("  M4KK1 Userspace Shell (M4SH)\n");
    c_wht();
    ser_puts("  Type 'help' for available commands\n");
    ser_puts("====================================\n");
    c_rst();
    cmd_len = 0;
    cmd_buf[0] = '\0';
    hist_count = hist_cur = 0;
    cwd_init();
#ifdef M4SH_GRAPHICAL
    /* Graphical terminal child (spawned by /bin/terminal via
     * fork + exec): we already run with inherited credentials from
     * the logged-in session — skip the serial login gate and the
     * boot-setup path entirely; go straight to the prompt on the
     * pipe. */
    musr_login_ok = 1;
#elif defined(M4SH_NO_LOGIN_GATE)
    /* Test builds (autologin ISO): spawned by MDM with the session
     * credentials already set — skip the interactive serial login
     * gate; it would deadlock (no serial input) and crash inside
     * the password prompt path. */
    musr_login_ok = 1;
#else
    if (m4k_geteuid() == 0) {
        musr_boot_setup();
        if (musr_sc_getpid() == 1) {
            musr_login_ok = 1;
        }
        while (!musr_login_ok) {
            char *login_argv[] = {"login", NULL};
            musr_cmd_login(1, login_argv);
        }
    }
#endif
    musr_setup_env();
    render_line();
    while (1) {
        musr_at_check_jobs();
        int ch = ser_getc();
        if (ch > 0) {
            if (ch == 0x1B) {
                int sec = -1;
                for (int w = 0; w < 50000; w++) {
                    int c = ser_getc();
                    if (c > 0) {
                        sec = c;
                        break;
                    }
                }
                if (sec > 0) {
                    handle_esc(sec);
                    render_line();
                }
            } else {
                int was_tab = (ch == '\t');
                handle_key(ch);
                tab_count = 0;
                if (was_tab)
                    render_line();
            }
        }
        /* hlt-sleep instead of pause busy-poll: the shell idle loop
         * no longer steals cycles from GUI apps at the same priority
         * (5 ms chunks, same pacing the WM servers use). */
        m4k_sleep(5);
    }
}
