#include "../m4sh.h"

static void ensure_dir(const char *path)
{
    musr_sc_mkdir(path);
}

static int build_passwd_entry(char *buf, int max,
    const char *user, const char *uid, const char *gid,
    const char *home, const char *shell, const char *gecos,
    const char *hash)
{
    int pos = 0;
    const char *fields[] = {user, uid, gid, home, shell, gecos, hash};
    for (int i = 0; i < 7; i++) {
        const char *f = fields[i];
        while (*f && pos < max - 2) buf[pos++] = *f++;
        buf[pos++] = (i < 6) ? ':' : '\n';
    }
    buf[pos] = '\0';
    return pos;
}

/* Generate a random initial password for first boot.  Entropy is weak
 * (tick counter + stack address) but the requirement is only to avoid a
 * *fixed, publicly-known* default; the value is printed once and must be
 * changed on first login.  Alphabet omits look-alike characters. */
static void gen_initial_password(char *out, int max)
{
    static const char alphabet[] =
        "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789";
    uint32_t seed = (uint32_t)(uintptr_t)&out;
    uint32_t s = (uint32_t)musr_sc_time()
               ^ (musr_sc_uptime() * 2654435761u)
               ^ seed;
    int n = max - 1;
    if (n > 12) n = 12;
    if (n < 1) n = 1;
    for (int i = 0; i < n; i++) {
        s = s * 1664525u + 1013904223u;
        out[i] = alphabet[(s >> 16) % (sizeof(alphabet) - 1)];
    }
    out[n] = '\0';
}

void musr_boot_setup(void)
{
    int fd = musr_sc_open("/export/cfg/passwd.db", O_RDONLY);
    if (fd >= 0) {
        musr_sc_close(fd);
        return;
    }

    c_ylw();
    out_puts("First boot: creating initial user database...\n");
    c_rst();

    ensure_dir("/export/cfg");
    ensure_dir("/export/cfg/testuser");
    ensure_dir("/export/PATH");
    ensure_dir("/export/home/testuser");

    char root_hash[256];
    char testuser_hash[256];
#ifdef M4K_TEST_AUTOLOGIN
    /* Test builds only (full-test ISO): fixed credentials so headless
     * QMP/serial probes can authenticate.  This branch is compiled out
     * of every production ISO (--full / --cmd-only / --minimal /
     * --recovery); see tools/build/build_krn.sh mode definitions. */
    musr_make_password_hash(M4K_TEST_AUTOLOGIN_PW, root_hash);
    musr_make_password_hash("yakumakki", testuser_hash);
#else
    /* Production: generate per-install random initial passwords and
     * print them once.  There is no fixed, publicly-known default
     * account.  The user must change these on first login (passwd). */
    char root_pw[16];
    char test_pw[16];
    gen_initial_password(root_pw, sizeof(root_pw));
    gen_initial_password(test_pw, sizeof(test_pw));
    musr_make_password_hash(root_pw, root_hash);
    musr_make_password_hash(test_pw, testuser_hash);

    c_ylw();
    out_puts("boot: initial credentials (change on first login with 'passwd'):\n");
    out_puts("        root     : ");
    out_puts(root_pw);
    out_puts("\n        testuser : ");
    out_puts(test_pw);
    out_puts("\n");
    c_rst();

    /* Persist them for the first session.
     *
     * The boot log scrolls away and the graphical login screen offers
     * no way to recall it (the console output is not visible from MDM,
     * and a serial line may not exist on real hardware).  Without this
     * file a first-time user who misses the banner can only recover by
     * booting the recovery image and resetting the password.  The file
     * is written once, at first boot, and the login screen tells the
     * user where it is and that it should be removed after use. */
    {
        int cf = musr_sc_open("/export/cfg/firstboot.txt",
                              O_CREAT | O_WRONLY);
        if (cf >= 0) {
            const char *hdr =
                "M4KK1 first-boot credentials\n"
                "Change these with 'passwd', then delete this file.\n"
                "root: ";
            for (const char *p = hdr; *p; p++)
                musr_sc_write(cf, p, 1);
            for (const char *p = root_pw; *p; p++)
                musr_sc_write(cf, p, 1);
            const char *mid = "\ntestuser: ";
            for (const char *p = mid; *p; p++)
                musr_sc_write(cf, p, 1);
            for (const char *p = test_pw; *p; p++)
                musr_sc_write(cf, p, 1);
            musr_sc_write(cf, "\n", 1);
            musr_sc_close(cf);
            out_puts("boot: credentials also saved to /export/cfg/firstboot.txt\n");
        }
    }
#endif

    fd = musr_sc_open("/export/cfg/passwd.db", O_CREAT | O_WRONLY);
    if (fd < 0) {
        c_red();
        out_puts("boot: failed to create passwd.db\n");
        c_rst();
        return;
    }

    char line[512];
    int n;

    n = build_passwd_entry(line, sizeof(line),
        "root", "0", "0", "/export/root", "/bin/m4sh",
        "System Administrator", root_hash);
    musr_sc_write(fd, line, n);

    n = build_passwd_entry(line, sizeof(line),
        "testuser", "1001", "1001", "/home/testuser", "/bin/m4sh",
        "Test User", testuser_hash);
    musr_sc_write(fd, line, n);

    n = build_passwd_entry(line, sizeof(line),
        "nobody", "65534", "65534", "/export/srv/nobody", "/sbin/nologin",
        "Unprivileged", "");
    musr_sc_write(fd, line, n);

    musr_sc_close(fd);

    fd = musr_sc_open("/export/cfg/groups.db", O_CREAT | O_WRONLY);
    if (fd >= 0) {
        static const char g1[] = "prime:1001:testuser,root\n";
        static const char g2[] = "staff:1002:\n";
        musr_sc_write(fd, g1, sizeof(g1) - 1);
        musr_sc_write(fd, g2, sizeof(g2) - 1);
        musr_sc_close(fd);
    }

    fd = musr_sc_open("/export/PATH/testuser", O_CREAT | O_WRONLY);
    if (fd >= 0) {
        static const char p1[] = "/home/testuser/bin:/usr/local/bin:/bin";
        musr_sc_write(fd, p1, sizeof(p1) - 1);
        musr_sc_close(fd);
    }

    fd = musr_sc_open("/export/PATH/root", O_CREAT | O_WRONLY);
    if (fd >= 0) {
        static const char p2[] = "/bin:/sbin:/usr/bin:/usr/sbin";
        musr_sc_write(fd, p2, sizeof(p2) - 1);
        musr_sc_close(fd);
    }

    fd = musr_sc_open("/export/cfg/testuser/welcome.txt", O_CREAT | O_WRONLY);
    if (fd >= 0) {
        static const char w1[] = "Welcome, testuser! This is your config directory.\n";
        musr_sc_write(fd, w1, sizeof(w1) - 1);
        musr_sc_close(fd);
    }

    c_grn();
    out_puts("boot: user database created (root + testuser)\n");
    c_rst();
}

static void set_env(const char *name, const char *value)
{
    for (int i = 0; i < envar_cnt; i++) {
        int k = 0;
        while (envars[i][k] && envars[i][k] != '=' && name[k] && envars[i][k] == name[k])
            k++;
        if (envars[i][k] == '=' && name[k] == '\0') {
            int vi = k + 1;
            int si = 0;
            while (value[si] && vi < 127)
                envars[i][vi++] = value[si++];
            envars[i][vi] = '\0';
            return;
        }
    }
    if (envar_cnt >= 16) return;
    int pos = 0;
    while (*name && pos < 127)
        envars[envar_cnt][pos++] = *name++;
    envars[envar_cnt][pos++] = '=';
    while (*value && pos < 127)
        envars[envar_cnt][pos++] = *value++;
    envars[envar_cnt][pos] = '\0';
    envar_cnt++;
}

static int read_file(const char *path, char *buf, int max)
{
    int fd = musr_sc_open(path, 0);
    if (fd < 0) return -1;
    int n = musr_sc_read(fd, buf, (uint32_t)(max - 1));
    musr_sc_close(fd);
    if (n > 0) buf[n] = '\0';
    return n;
}

void musr_setup_env(void)
{
    passwd_entry_t pw;
    const char *home_dir = "/";
    const char *user_name = "unknown";
    uint32_t uid = musr_sc_getuid();
    if (musr_getpwuid(uid, &pw) == 0) {
        home_dir = pw.home;
        user_name = pw.username;
    }
    set_env("HOME", home_dir);
    set_env("USER", user_name);

    char path_buf[256];
    char path_file[128];
    musr_strncpy(path_file, "/export/PATH/", sizeof(path_file)-1);
    musr_strncat(path_file, user_name, sizeof(path_file)-musr_strlen(path_file)-1);

    int n = read_file(path_file, path_buf, sizeof(path_buf));
    if (n <= 0) {
        n = read_file("/export/PATH/default", path_buf, sizeof(path_buf));
    }
    if (n > 0) {
        while (n > 0 && (path_buf[n-1] == '\n' || path_buf[n-1] == '\r'))
            path_buf[--n] = '\0';
        set_env("PATH", path_buf);
    } else {
        set_env("PATH", "/bin");
    }
}
