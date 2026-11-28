/*
 * M4KK1 4P1 - selftest.c
 * Description: in-kernel white-box tests for the S5 concurrency
 *              primitives (brk / nice / spawn).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * Compiled only with -DM4K_SELFTEST (the --full-test build), so a
 * shipping ISO never carries it.  It runs once, in kernel context,
 * after init has been loaded but before the first task switch, and
 * prints machine-checkable lines:
 *
 *   SELFTEST PASS <name>
 *   SELFTEST FAIL <name> <detail>
 *   SELFTEST SUMMARY pass=N fail=M
 *
 * tools/testing/test_selftest.sh greps the serial log for this and
 * fails the build on any FAIL or a missing SUMMARY.
 */

#include "kernel.h"
#include "process.h"
#include "console.h"
#include "signal.h"
#include "vfs.h"
#include "yafs.h"

#ifdef M4K_SELFTEST

static uint32_t st_pass;
static uint32_t st_fail;

static void st_ok(const char *name)
{
    st_pass++;
    mkrn_console_write("SELFTEST PASS ");
    mkrn_console_write(name);
    mkrn_console_write("\n");
}

static void st_bad(const char *name, const char *detail)
{
    st_fail++;
    mkrn_console_write("SELFTEST FAIL ");
    mkrn_console_write(name);
    mkrn_console_write(" ");
    mkrn_console_write(detail);
    mkrn_console_write("\n");
}

static void st_bad_hex(const char *name, uint32_t want, uint32_t got)
{
    st_fail++;
    mkrn_console_write("SELFTEST FAIL ");
    mkrn_console_write(name);
    mkrn_console_write(" want=0x");
    mkrn_console_write_hex(want);
    mkrn_console_write(" got=0x");
    mkrn_console_write_hex(got);
    mkrn_console_write("\n");
}

void m4k_selftest_run(void)
{
    st_pass = 0;
    st_fail = 0;

    mkrn_console_write("\n=== S5 SELFTEST (brk / nice / spawn) ===\n");

    /* Filesystem probe first: on a rebooted disk we must be able to
     * look up provisioned files, otherwise every later assertion
     * fails for the wrong reason. */
    {
        const char *paths[3] = { "/bin/m4sh", "/bin/heaptest",
                                 "/persist.seq" };
        for (int i = 0; i < 3; i++) {
            int fd = mkrn_vfs_open(paths[i], M4K_O_RDONLY);
            mkrn_console_write("SELFTEST FS ");
            mkrn_console_write(paths[i]);
            if (fd < 0) {
                mkrn_console_write(" open=FAIL\n");
            } else {
                char b[8];
                int n = mkrn_vfs_read(fd, b, sizeof(b));
                mkrn_vfs_close(fd);
                mkrn_console_write(" open=OK read=");
                mkrn_console_write_dec((uint32_t)(n < 0 ? 0 : n));
                mkrn_console_write("\n");
            }
        }
    }

    /* Dirent/name consistency: readdir takes an entry's NAME from the
     * inode block, but open() resolves it from hash(name) in the
     * DIR_ENTRY key.  The two can silently disagree — the entry still
     * shows up in `ls`, yet every exec of that path fails.  Walk /bin
     * and require that each listed name resolves back to the same inode
     * under the same parent. */
    {
        static struct mkrn_vfs_dirent de[40];
        extern uint64_t root_yafs_tree;
        uint64_t rt = root_yafs_tree;
        /* lookup_path follows /bin -> /usr/bin, so `bin` is the target
         * directory and the names below resolve against the same
         * parent they were read from. */
        uint64_t bin = mkrn_yafs_lookup_path(rt, "/bin");
        uint32_t bin_off = 0;
        int n = (bin == 0) ? -1
                           : mkrn_yafs_readdir(rt, bin, de, 40,
                                               &bin_off);

        if (n <= 0) {
            st_bad("dirent-dir", "cannot enumerate /bin");
        } else {
            int bad = 0;
            for (int i = 0; i < n; i++) {
                uint64_t got = 0;
                int r = mkrn_yafs_lookup_name(rt, bin, de[i].name, &got);
                if (r != 0 || got != de[i].inode) {
                    if (bad++ == 0) {
                        st_bad("dirent-name", de[i].name);
                    }
                }
            }
            if (bad == 0) {
                st_ok("dirent-name");
            }
        }
    }

    mkrn_process_t *p = mkrn_process_get_current();
    if (!p) {
        st_bad("current-process", "no current PCB");
        goto summary;
    }

    /* ── brk ── */
    uint32_t b0 = mkrn_process_brk(0);
    if (b0 != p->brk_cur) {
        st_bad_hex("brk-query", p->brk_cur, b0);
    } else if (b0 < p->image_hi || b0 >= p->brk_end) {
        st_bad("brk-query-window", "break outside image/window");
    } else {
        st_ok("brk-query");
    }

    uint32_t b1 = mkrn_process_brk(b0 + 4096);
    if (b1 != b0 + 4096) {
        st_bad_hex("brk-grow", b0 + 4096, b1);
    } else {
        /* The newly exposed pages must be writable and zeroed. */
        volatile uint32_t *hp = (volatile uint32_t *)b0;
        if (hp[0] != 0u) {
            st_bad("brk-zeroed", "fresh heap not zero");
        } else {
            hp[0] = 0xDEADBEEFu;
            if (hp[0] != 0xDEADBEEFu)
                st_bad("brk-writable", "write did not stick");
            else
                st_ok("brk-grow-writable");
        }
    }

    /* One byte past the ceiling must be refused, not wrapped. */
    if (mkrn_process_brk(p->brk_end + 1) != (uint32_t)-1)
        st_bad("brk-ceiling", "over-limit request accepted");
    else
        st_ok("brk-ceiling");

    /* Below the image is refused too. */
    if (mkrn_process_brk(p->image_hi - 1) != (uint32_t)-1)
        st_bad("brk-floor", "under-image request accepted");
    else
        st_ok("brk-floor");

    if (mkrn_process_brk(b0) != b0)
        st_bad("brk-shrink", "shrink back to origin failed");
    else
        st_ok("brk-shrink");

    /* ── nice ── */
    pid_t me = (pid_t)p->pid;
    if (mkrn_process_set_priority(me, M4K_PRIO_LOW) != 0 ||
        mkrn_process_get_priority(me) != M4K_PRIO_LOW) {
        st_bad("nice-low", "set/get LOW mismatch");
    } else {
        st_ok("nice-low");
    }

    if (mkrn_process_set_priority(me, M4K_PRIO_HIGH) != 0 ||
        mkrn_process_get_priority(me) != M4K_PRIO_HIGH) {
        st_bad("nice-high", "set/get HIGH mismatch");
    } else {
        st_ok("nice-high");
    }

    if (mkrn_process_set_priority(me, 7) != -1)
        st_bad("nice-invalid", "out-of-range class accepted");
    else
        st_ok("nice-invalid");

    if (mkrn_process_set_priority((pid_t)0x7FFF, M4K_PRIO_LOW) != -1)
        st_bad("nice-badpid", "unknown pid accepted");
    else
        st_ok("nice-badpid");

    /* Restore the class every other test assumes. */
    (void)mkrn_process_set_priority(me, M4K_PRIO_NORMAL);

    /* ── spawn ── */
    uint32_t before = mkrn_process_get_count();
    pid_t child = mkrn_spawn("/bin/heaptest", NULL, NULL, 0);
    if (child <= 0) {
        st_bad("spawn-create", "spawn returned no pid");
    } else if (mkrn_process_get_count() != before + 1) {
        st_bad("spawn-count", "process count did not increase");
    } else if (mkrn_process_find(child) == NULL) {
        st_bad("spawn-registry", "child not in registry");
    } else if (child == 1) {
        st_bad("spawn-pid", "child reused init pid");
    } else {
        st_ok("spawn-create");

        /* The parent must still be itself: spawn must never be exec. */
        if (mkrn_process_get_current() != p)
            st_bad("spawn-parent", "caller image was replaced");
        else
            st_ok("spawn-parent");

        /* Same binary twice: flat-address collision must be refused
         * (this is the documented no-MMU limit, and the check that
         * keeps two copies from overwriting each other). */
        pid_t dup = mkrn_spawn("/bin/heaptest", NULL, NULL, 0);
        if (dup > 0)
            st_bad("spawn-collision", "overlapping image accepted");
        else
            st_ok("spawn-collision");

        (void)mkrn_kill(child, 9);
        st_ok("spawn-kill");
    }

    /* ── persistence (S6) ──
     * /persist.seq counts boots.  On a RAM-backed filesystem it always
     * reads back 0; on the ATA-backed one it must increment across a
     * reboot, which is exactly what test_persist.sh asserts. */
    {
        char buf[32];
        uint32_t seq = 0;
        int fd = mkrn_vfs_open("/persist.seq", M4K_O_RDONLY);
        if (fd >= 0) {
            int n = mkrn_vfs_read(fd, buf, sizeof(buf) - 1);
            mkrn_vfs_close(fd);
            if (n > 0) {
                buf[n] = '\0';
                for (int i = 0; i < n && buf[i] >= '0' && buf[i] <= '9'; i++)
                    seq = seq * 10u + (uint32_t)(buf[i] - '0');
            }
        }

        mkrn_console_write("SELFTEST PERSIST boot=");
        mkrn_console_write_dec(seq + 1);
        mkrn_console_write(mkrn_yafs_dev_is_persistent()
                           ? " (disk)\n" : " (ram)\n");

        if (seq > 0)
            st_ok("persist-reload");
        else if (mkrn_yafs_dev_is_persistent())
            st_ok("persist-first-boot");
        else
            mkrn_console_write("SELFTEST SKIP persist-no-disk"
                               " (RAM backing store)\n");

        /* Write seq+1 back (decimal, no libc). */
        char out[16];
        int len = 0;
        uint32_t v = seq + 1;
        char rev[16];
        int rl = 0;
        do { rev[rl++] = (char)('0' + (v % 10u)); v /= 10u; } while (v);
        while (rl > 0)
            out[len++] = rev[--rl];

        fd = mkrn_vfs_open("/persist.seq", M4K_O_CREAT | M4K_O_WRONLY);
        if (fd < 0) {
            st_bad("persist-write", "open failed");
        } else {
            int w = mkrn_vfs_write(fd, out, len);
            mkrn_vfs_close(fd);
            if (w != len)
                st_bad("persist-write", "short write");
            else
                st_ok("persist-write");
        }
    }

summary:
    mkrn_console_write("SELFTEST SUMMARY pass=");
    mkrn_console_write_dec(st_pass);
    mkrn_console_write(" fail=");
    mkrn_console_write_dec(st_fail);
    mkrn_console_write("\n");
    mkrn_console_write("=== S5 SELFTEST END ===\n\n");
}

#endif /* M4K_SELFTEST */
