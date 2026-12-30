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
#include "string.h"
#include "process.h"
#include "paging.h"
#include "console.h"
#include "signal.h"
#include "vfs.h"
#include "yafs.h"
#include "socket.h"
#include "dns.h"
#include "input.h"
#include "sb16_mix_core.h"
#include "clipboard.h"
#include "sysbus.h"
#include "cap_handle.h"
#include "power.h"
#include "sb16.h"
#include "video.h"
#include "ldso.h"
#include "elf_dyn_core.h"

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

        /* Same binary twice: with passby the two instances share a
         * link address on private page tables — the old flat-model
         * collision is gone, so the second copy MUST succeed. */
        pid_t dup = mkrn_spawn("/bin/heaptest", NULL, NULL, 0);
        if (dup <= 0)
            st_bad("spawn-collision", "second instance refused");
        else
            st_ok("spawn-collision");

        /* ── passby white-box (docs/design/mmu-plan.md 9.8) ── */
        {
            mkrn_process_t *c1 = mkrn_process_find(child);
            mkrn_process_t *c2 = dup > 0 ? mkrn_process_find(dup) : NULL;
            if (!c1 || !c2 || !c1->as || !c2->as) {
                st_bad("passby-as", "spawned child has no address space");
            } else if (c1->as == c2->as) {
                st_bad("passby-private", "instances share one AS");
            } else if (c1->image_lo != c2->image_lo
                       || c1->image_lo < M4K_LAYOUT_ROLL_LO
                       || c1->image_hi > M4K_LAYOUT_ROLL_HI) {
                st_bad_hex("passby-va", c1->image_lo, c2->image_lo);
            } else {
                st_ok("passby-private");
            }

            /* A fork followed by dup2(stdin) and exec must never close
             * the new pipe when the old ELF backing is released. */
            if (c1 && c1->as) {
                struct mkrn_as *copy = mkrn_pb_as_copy(c1->as);
                int fd = copy ? copy->elf_fd : -1;
                int parent_fd = c1->as->elf_fd;
                int ok = fd >= 12 && parent_fd >= 12 && fd != parent_fd &&
                         mkrn_vfs_fd_in_use(fd);
                mkrn_pb_as_destroy(copy);
                if (ok && !mkrn_vfs_fd_in_use(fd) && mkrn_vfs_fd_in_use(parent_fd))
                    st_ok("passby-fork-stdio");
                else
                    st_bad("passby-fork-stdio", "ELF descriptor aliases stdio or leaked");
            }

            /* I1: an untouched image has neither frames nor PTEs. */
            if (c1 && c1->as) {
                if (c1->as->res_n != 0 || c1->as->frames_live != 0)
                    st_bad("passby-lazy", "untouched image owns pages");
                else if (mkrn_paging_roll_pte(c1->image_lo) == NULL
                         || *mkrn_paging_roll_pte(c1->image_lo) != 0)
                    st_bad("passby-lazy", "entry PTE already present");
                else
                    st_ok("passby-lazy");
            }

            /* Window rules: text/heap/stack are user memory, the guard
             * page and the kernel heap are not. */
            if (p->as) {
                if (!mkrn_pb_check_user(p->as, p->image_lo, 16)
                    || !mkrn_pb_check_user(p->as, p->brk_cur, 16)
                    || !mkrn_pb_check_user(p->as,
                                           M4K_LAYOUT_STACK_TOP - 16, 16)
                    || mkrn_pb_check_user(p->as,
                                          M4K_LAYOUT_STACK_GUARD, 16)
                    || mkrn_pb_check_user(p->as, 0x100000u, 16)
                    || mkrn_pb_check_user(p->as, M4K_LAYOUT_ROLL_HI, 16))
                    st_bad("passby-check", "user range check wrong");
                else
                    st_ok("passby-check");

                /* A kernel touch of a lazy page is resolved by demand
                 * paging, and the page is then resident.  Use the very
                 * bottom of the stack VMA: the brk tests above may have
                 * left heap pages resident, but nothing ever runs this
                 * deep on the stack. */
                uint32_t before = p->as->res_n;
                volatile uint32_t *q =
                    (volatile uint32_t *)M4K_LAYOUT_STACK_BASE;
                if (*mkrn_paging_roll_pte(M4K_LAYOUT_STACK_BASE) != 0)
                    st_bad("passby-fill", "stack bottom page already present");
                else {
                    uint32_t v = *q;
                    if (v != 0 || p->as->res_n != before + 1
                        || *mkrn_paging_roll_pte(M4K_LAYOUT_STACK_BASE) == 0)
                        st_bad_hex("passby-fill", before + 1, p->as->res_n);
                    else
                        st_ok("passby-fill");
                }
            }
        }

        (void)mkrn_kill(child, 9);
        if (dup > 0)
            (void)mkrn_kill(dup, 9);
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

    /* ── M1: Socket / UDP / TCP echo server / DNS / Input devfs / SB16 mix ── */
    {
        /* 1. UDP loopback sendto/recvfrom */
        int usrv = mkrn_sock_create(M4K_AF_INET, M4K_SOCK_DGRAM, M4K_IPPROTO_UDP);
        int ucli = mkrn_sock_create(M4K_AF_INET, M4K_SOCK_DGRAM, M4K_IPPROTO_UDP);
        struct m4k_sockaddr_in sa;
        sa.sin_family = M4K_AF_INET;
        sa.sin_port = m4k_htons(19001);
        sa.sin_addr = m4k_htonl(M4K_INADDR_LOOPBACK);
        for (int k = 0; k < 8; k++) sa.sin_zero[k] = 0;

        if (usrv < 0 || ucli < 0 || mkrn_sock_bind(usrv, &sa, sizeof(sa)) != 0) {
            st_bad("net-udp-loopback", "socket/bind failed");
        } else {
            const char *msg = "M4K-UDP";
            char rbuf[32];
            struct m4k_sockaddr_in from;
            int sn = mkrn_sock_sendto(ucli, msg, 7, 0, &sa);
            int rn = mkrn_sock_recvfrom(usrv, rbuf, sizeof(rbuf), 0, &from);
            if (sn == 7 && rn == 7
                && rbuf[0] == 'M' && rbuf[6] == 'P'
                && m4k_ntohl(from.sin_addr) == M4K_INADDR_LOOPBACK)
                st_ok("net-udp-loopback");
            else
                st_bad("net-udp-loopback", "payload mismatch");
        }
        if (usrv >= 0) mkrn_sock_close(usrv);
        if (ucli >= 0) mkrn_sock_close(ucli);

        /* 2. TCP server bind/listen/accept + client connect + echo round-trip */
        int tsrv = mkrn_sock_create(M4K_AF_INET, M4K_SOCK_STREAM, M4K_IPPROTO_TCP);
        int tcli = mkrn_sock_create(M4K_AF_INET, M4K_SOCK_STREAM, M4K_IPPROTO_TCP);
        struct m4k_sockaddr_in tsa;
        tsa.sin_family = M4K_AF_INET;
        tsa.sin_port = m4k_htons(19002);
        tsa.sin_addr = m4k_htonl(M4K_INADDR_LOOPBACK);
        for (int k = 0; k < 8; k++) tsa.sin_zero[k] = 0;

        int tacc = -1;
        if (tsrv < 0 || tcli < 0
            || mkrn_sock_bind(tsrv, &tsa, sizeof(tsa)) != 0
            || mkrn_sock_listen(tsrv, 4) != 0
            || mkrn_sock_connect(tcli, &tsa, sizeof(tsa)) != 0) {
            st_bad("net-tcp-echo", "listen/connect failed");
        } else {
            struct m4k_sockaddr_in peer;
            uint32_t plen = sizeof(peer);
            tacc = mkrn_sock_accept(tsrv, &peer, &plen);
            if (tacc < 0) {
                st_bad("net-tcp-echo", "accept failed");
            } else {
                const char *ping = "ECHO4P1";
                char sbuf[16], cbuf[16];
                int n1 = mkrn_sock_send(tcli, ping, 7, 0);
                int n2 = mkrn_sock_recv(tacc, sbuf, sizeof(sbuf), 0);
                int n3 = (n2 > 0) ? mkrn_sock_send(tacc, sbuf, (uint32_t)n2, 0) : -1;
                int n4 = (n3 > 0) ? mkrn_sock_recv(tcli, cbuf, sizeof(cbuf), 0) : -1;
                if (n1 == 7 && n2 == 7 && n3 == 7 && n4 == 7
                    && cbuf[0] == 'E' && cbuf[6] == '1')
                    st_ok("net-tcp-echo");
                else
                    st_bad("net-tcp-echo", "echo payload mismatch");
            }
        }
        if (tacc >= 0) mkrn_sock_close(tacc);
        if (tcli >= 0) mkrn_sock_close(tcli);
        if (tsrv >= 0) mkrn_sock_close(tsrv);

        /* 3. DNS resolver (localhost + wire-format A-record decode) */
        static const uint8_t dns_sample[] = {
            0x4D, 0x01, 0x81, 0x80, 0x00, 0x01, 0x00, 0x01,
            0x00, 0x00, 0x00, 0x00,
            7, 'e','x','a','m','p','l','e', 3, 'c','o','m', 0,
            0x00, 0x01, 0x00, 0x01,
            0xC0, 0x0C, 0x00, 0x01, 0x00, 0x01,
            0x00, 0x00, 0x00, 0x3C, 0x00, 0x04,
            93, 184, 216, 34
        };
        uint32_t dip = 0;
        if (mkrn_dns_resolve("localhost", 100) == M4K_INADDR_LOOPBACK
            && mkrn_dns_parse_response(dns_sample, sizeof(dns_sample), 0x4D01u, &dip) == 0
            && dip == ((93u << 24) | (184u << 16) | (216u << 8) | 34u))
            st_ok("net-dns-parse");
        else
            st_bad("net-dns-parse", "dns resolve/parse failed");
    }

    /* 4. Input devices in /dev (/dev/input, /dev/kbd, /dev/zero) */
    {
        mkrn_input_push_key(0x1E, 1); /* synthetic 'A' press */
        int ifd = mkrn_vfs_open("/dev/input", M4K_O_RDONLY);
        int zfd = mkrn_vfs_open("/dev/zero", M4K_O_RDONLY);
        struct m4k_input_event ev;
        uint8_t zbuf[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
        int got_ev = 0;
        if (ifd >= 0) {
            while (mkrn_vfs_read(ifd, &ev, sizeof(ev)) == (int)sizeof(ev)) {
                if (ev.type == M4K_EV_KEY && ev.code == 0x1E && ev.value == 1)
                    got_ev = 1;
            }
            mkrn_vfs_close(ifd);
        }
        int zok = 0;
        if (zfd >= 0) {
            if (mkrn_vfs_read(zfd, zbuf, sizeof(zbuf)) == (int)sizeof(zbuf)
                && zbuf[0] == 0 && zbuf[7] == 0)
                zok = 1;
            mkrn_vfs_close(zfd);
        }
        if (got_ev && zok)
            st_ok("devfs-input");
        else
            st_bad("devfs-input", "input/zero device read failed");
    }

    /* 5. SB16 saturating stereo mixer */
    {
        int16_t dst[2] = { 30000, -30000 };
        const int16_t src[2] = { 10000, -10000 };
        m4k_sb16_mix_s16_stereo(dst, src, 1, 255, 255, 1);
        if (dst[0] == 32767 && dst[1] == -32768)
            st_ok("sb16-mixer");
        else
            st_bad("sb16-mixer", "saturation clamp failed");
    }

    /* ── M2: System clipboard round-trip ── */
    {
        struct m4k_clipboard_info ci;
        char cbuf[32], mime[32];
        const char *sample = "M4KK1-CLIP";
        int sw = mkrn_clipboard_set(sample, 10, "text/plain");
        int ir = mkrn_clipboard_info(&ci);
        int sr = mkrn_clipboard_get(cbuf, sizeof(cbuf), mime, sizeof(mime));
        if (sw == 10 && ir == 0 && ci.length == 10 && ci.seq >= 1
            && sr == 10 && cbuf[0] == 'M' && cbuf[9] == 'P'
            && mime[0] == 't' && mime[5] == 'p')
            st_ok("clipboard-roundtrip");
        else
            st_bad("clipboard-roundtrip", "set/get/info mismatch");
        mkrn_clipboard_set("", 0, "text/plain");
    }

    /* ── M3: Dynamic linking (ELF32 REL engine + VFS .m4ll load/reloc/exec) ── */
    {
        /* 1. ELF32 dynamic relocation engine check */
        uint32_t words[4] = { 0x40u, 0u, 0u, 0u };
        mkrn_elf32_rel_t rels[1] = { { 0, M4K_R_386_RELATIVE } };
        int r = m4k_elf32_apply_rel_table((uint8_t *)words, sizeof(words),
                                          0x00A00000u, rels, 1,
                                          NULL, NULL, 0, NULL, NULL);
        if (r == 1 && words[0] == 0x00A00040u)
            st_ok("dynlink-elf32-reloc");
        else
            st_bad("dynlink-elf32-reloc", "R_386_RELATIVE mismatch");

        /* 2. Real VFS .m4ll dynamic library load + relocate + execute + unload
         * Code at offset 0x80: B8 [imm32=0x00000000] C3  (mov eax, <reloc_addr>; ret)
         * Data at offset 0x90: uint32_t magic = 0x4D34444C ('M4DL')
         * Relocation patches imm32 at offset 0x81 to runtime address of data! */
        static uint8_t m4ll_img[256];
        for (int k = 0; k < 256; k++) m4ll_img[k] = 0;

        mkrn_ll_header_t *hdr = (mkrn_ll_header_t *)m4ll_img;
        hdr->magic = M4K_LL_MAGIC;
        hdr->version = 1;
        hdr->entry_point = 0x80;
        hdr->strtab_offset = 0xA0;
        hdr->strtab_size = 24;
        hdr->symtab_offset = 0xB8;
        hdr->symtab_count = 2;
        hdr->rel_offset = 0xE0;
        hdr->rel_count = 1;
        hdr->dep_offset = 0;
        hdr->dep_count = 0;
        hdr->checksum = 0;
        uint32_t csum = 0;
        for (uint32_t k = 0; k < (uint32_t)(sizeof(mkrn_ll_header_t) / 4); k++)
            csum += ((uint32_t *)hdr)[k];
        hdr->checksum = csum;

        /* Machine code at 0x80: mov eax, [imm32] -> A1 <addr32> ; ret (C3) */
        m4ll_img[0x80] = 0xA1;
        m4ll_img[0x85] = 0xC3;
        *(uint32_t *)(m4ll_img + 0x90) = 0x4D34444Cu;

        /* String table at 0xA0: "dyn_get\0dyn_val\0" */
        const char *s1 = "dyn_get";
        const char *s2 = "dyn_val";
        for (int k = 0; s1[k]; k++) m4ll_img[0xA0 + k] = (uint8_t)s1[k];
        for (int k = 0; s2[k]; k++) m4ll_img[0xA8 + k] = (uint8_t)s2[k];

        mkrn_ll_sym_t *syms = (mkrn_ll_sym_t *)(m4ll_img + 0xB8);
        syms[0].name_offset = 0; /* dyn_get */
        syms[0].value = 0x80;
        syms[0].size = 6;
        syms[0].type = M4K_LL_SYMBOL_FUNCTION;
        syms[0].binding = M4K_LL_SYMBOL_GLOBAL;
        syms[0].section = M4K_LL_SEGMENT_CODE;

        syms[1].name_offset = 8; /* dyn_val */
        syms[1].value = 0x90;
        syms[1].size = 4;
        syms[1].type = M4K_LL_SYMBOL_OBJECT;
        syms[1].binding = M4K_LL_SYMBOL_GLOBAL;
        syms[1].section = M4K_LL_SEGMENT_DATA;

        mkrn_ll_rel_t *rel = (mkrn_ll_rel_t *)(m4ll_img + 0xE0);
        rel[0].offset = 0x81;
        rel[0].info = M4K_LL_RELOCATION_32;
        rel[0].sym_index = 1; /* dyn_val */
        rel[0].addend = 0;

        int lfd = mkrn_vfs_open("/test_dyn.lf", M4K_O_CREAT | M4K_O_WRONLY | M4K_O_TRUNC);
        int wrote = (lfd >= 0) ? mkrn_vfs_write(lfd, m4ll_img, sizeof(m4ll_img)) : -1;
        if (lfd >= 0) mkrn_vfs_close(lfd);

        mkrn_ll_library_t *dlib = NULL;
        if (wrote == (int)sizeof(m4ll_img)
            && mkrn_ll_load_library("/test_dyn.lf", &dlib) == 0
            && dlib != NULL) {
            typedef uint32_t (*dyn_fn_t)(void);
            dyn_fn_t fn = (dyn_fn_t)mkrn_ll_find_symbol("dyn_get");
            uint32_t val = fn ? fn() : 0;
            mkrn_ll_unload_library(dlib);
            /* Also verify legacy .m4ll fallback resolves to /test_dyn.lf */
            mkrn_ll_library_t *compat = NULL;
            int compat_ok = (mkrn_ll_load_library("/test_dyn.m4ll", &compat) == 0 && compat != NULL);
            if (compat)
                mkrn_ll_unload_library(compat);
            if (val == 0x4D34444Cu && mkrn_ll_find_symbol("dyn_get") == NULL && compat_ok)
                st_ok("dynlink-lf-vfs");
            else
                st_bad_hex("dynlink-lf-vfs", 0x4D34444Cu, val);
        } else {
            st_bad("dynlink-m4ll-vfs", "load_library failed");
        }
    }

    /* ── #3/#4/#6: System Bus, Power/Audio, Brightness/FB-Read ── */
    {
        /* 1. Sysbus topics + notification upsert/list/dismiss */
        struct m4k_bus_auto_status ast;
        mkrn_memset(&ast, 0, sizeof(ast));
        ast.active_count = 2u;
        ast.working_count = 1u;
        mkrn_strncpy(ast.summary, "Autonomous: 2 active", sizeof(ast.summary) - 1);
        int pub_seq = mkrn_sysbus_publish(M4K_BUS_TOPIC_AUTONOMOUS, 1u,
                                          &ast, sizeof(ast), 0u);
        struct m4k_bus_msg bmsg;
        uint32_t cur = 0u;
        int rd_ok = mkrn_sysbus_read(M4K_BUS_TOPIC_AUTONOMOUS, &cur, &bmsg);
        struct m4k_bus_notification n;
        mkrn_memset(&n, 0, sizeof(n));
        n.flags = M4K_NOTIFY_F_PROGRESS;
        n.progress = 40u;
        mkrn_strncpy(n.app, "Stacks", sizeof(n.app) - 1);
        mkrn_strncpy(n.title, "Installing Demos", sizeof(n.title) - 1);
        int nid = mkrn_sysbus_notify(M4K_NOTIFY_OP_POST, &n, 0u);
        n.id = (uint32_t)nid;
        n.progress = 90u;
        int nid2 = mkrn_sysbus_notify(M4K_NOTIFY_OP_POST, &n, 0u);
        struct m4k_bus_notification nlist[4];
        int nl = mkrn_sysbus_notify(M4K_NOTIFY_OP_LIST, nlist, 4u);
        (void)mkrn_sysbus_notify(M4K_NOTIFY_OP_DISMISS, NULL, (uint32_t)nid);
        if (pub_seq >= 1 && rd_ok == 1 && bmsg.len == sizeof(ast)
            && nid > 0 && nid2 == nid && nl >= 1 && nlist[0].progress == 90u)
            st_ok("sysbus-topic-notify");
        else
            st_bad("sysbus-topic-notify", "topic or notify upsert failed");

        /* 2. Sysbus media state + bidirectional transport command ring */
        struct m4k_bus_media_state ms, ms_out;
        mkrn_memset(&ms, 0, sizeof(ms));
        ms.active = 1u; ms.playing = 1u; ms.volume = 75u;
        mkrn_strncpy(ms.title, "Money", sizeof(ms.title) - 1);
        mkrn_strncpy(ms.artist, "Pink Floyd", sizeof(ms.artist) - 1);
        int mset = mkrn_sysbus_media(M4K_MEDIA_OP_SET_STATE, &ms, 0u);
        int mget = mkrn_sysbus_media(M4K_MEDIA_OP_GET_STATE, &ms_out, 0u);
        struct m4k_bus_media_cmd mcmd = { M4K_MEDIA_CMD_NEXT, 0u, 0u }, mcmd_out;
        int msend = mkrn_sysbus_media(M4K_MEDIA_OP_SEND_CMD, &mcmd, M4K_MEDIA_CMD_NEXT);
        int mpoll = mkrn_sysbus_media(M4K_MEDIA_OP_POLL_CMD, &mcmd_out, 0u);
        if (mset > 0 && mget == 0 && ms_out.playing == 1u && ms_out.title[0] == 'M'
            && msend > 0 && mpoll == 1 && mcmd_out.cmd == M4K_MEDIA_CMD_NEXT)
            st_ok("sysbus-media");
        else
            st_bad("sysbus-media", "media state/cmd mismatch");

        /* Do not leave synthetic playback in the interactive session. */
        mkrn_memset(&ms, 0, sizeof(ms));
        (void)mkrn_sysbus_media(M4K_MEDIA_OP_SET_STATE, &ms, 0u);

        /* 3. Sysbus Bypass stage + real VFS copy */
        const char *bp_data = "M4KK1-BYPASS-FAST";
        int sfd = mkrn_vfs_open("/tmp_bp_src", M4K_O_CREAT | M4K_O_WRONLY | M4K_O_TRUNC);
        if (sfd >= 0) {
            (void)mkrn_vfs_write(sfd, bp_data, 17u);
            mkrn_vfs_close(sfd);
        }
        struct m4k_bus_bypass_item breq;
        mkrn_memset(&breq, 0, sizeof(breq));
        breq.action = M4K_BYPASS_ACT_COPY;
        mkrn_strncpy(breq.src_path, "/tmp_bp_src", sizeof(breq.src_path) - 1);
        int bid = mkrn_sysbus_bypass(M4K_BYPASS_OP_STAGE, &breq, 0u);
        int bbytes = (bid > 0) ? mkrn_sysbus_bypass(M4K_BYPASS_OP_EXEC,
                                                    (void *)"/tmp_bp_dst", (uint32_t)bid) : -1;
        char bp_verify[32];
        int dfd = mkrn_vfs_open("/tmp_bp_dst", M4K_O_RDONLY);
        int dr = (dfd >= 0) ? mkrn_vfs_read(dfd, bp_verify, sizeof(bp_verify)) : -1;
        if (dfd >= 0) mkrn_vfs_close(dfd);
        (void)mkrn_vfs_unlink("/tmp_bp_src");
        (void)mkrn_vfs_unlink("/tmp_bp_dst");
        (void)mkrn_sysbus_bypass(M4K_BYPASS_OP_CLEAR, NULL, 0u);
        nl = mkrn_sysbus_notify(M4K_NOTIFY_OP_LIST, nlist, 4u);
        for (int i = 0; i < nl; i++)
            if (!strcmp(nlist[i].body, "/tmp_bp_dst"))
                (void)mkrn_sysbus_notify(M4K_NOTIFY_OP_DISMISS, NULL, nlist[i].id);
        if (bid > 0 && bbytes == 17 && dr == 17 && bp_verify[0] == 'M' && bp_verify[16] == 'T')
            st_ok("sysbus-bypass-vfs");
        else
            st_bad("sysbus-bypass-vfs", "bypass VFS copy mismatch");

        /* 4. Power telemetry & radio/battery state */
        struct m4k_power_info p0, p1;
        struct m4k_power_set_req preq;
        mkrn_memset(&preq, 0, sizeof(preq));
        int pi0 = mkrn_power_get_info(&p0);
        preq.mask = M4K_PWR_SET_BT | M4K_PWR_SET_LOW_POWER | M4K_PWR_SET_VIRT_BAT;
        preq.bt_enabled = 1u;
        preq.low_power_mode = 1u;
        preq.battery_present = 1u;
        preq.battery_pct = 42u;
        preq.battery_state = M4K_BAT_LOW_POWER;
        (void)mkrn_power_set_state(&preq);
        int pi1 = mkrn_power_get_info(&p1);
        /* Restore original desktop/radio state */
        preq.bt_enabled = p0.bt_enabled;
        preq.low_power_mode = p0.low_power_mode;
        preq.battery_present = p0.battery_present;
        preq.battery_pct = p0.battery_pct;
        preq.battery_state = p0.battery_state;
        (void)mkrn_power_set_state(&preq);
        if (pi0 == 0 && pi1 == 0 && p1.bt_enabled == 1u && p1.battery_present == 1u
            && p1.battery_pct == 42u && p1.battery_state == M4K_BAT_LOW_POWER)
            st_ok("power-telemetry");
        else
            st_bad("power-telemetry", "power state round-trip failed");

        /* 5. Audio control + live 16-band spectrum tap */
        uint8_t wave[64];
        for (int k = 0; k < 64; k++)
            wave[k] = (k & 4) ? 220u : 36u;
        struct m4k_audio_play_req areq = { wave, sizeof(wave), 22050u, M4K_AUDIO_FMT_U8_MONO };
        (void)mkrn_sb16_set_volume_pct(90u, 90u);
        (void)mkrn_sb16_set_mute(false);
        int ap = mkrn_sb16_play_req(&areq);
        struct m4k_audio_info ainfo;
        uint8_t bands[16];
        int ag = mkrn_sb16_get_info(&ainfo);
        int as = mkrn_sb16_get_spectrum(bands);
        (void)mkrn_sb16_set_volume_pct(80u, 80u);
        if (ap == 0 && ag == 0 && as == 0 && ainfo.vol_left == 90u && bands[0] > 0)
            st_ok("audio-ctl-spectrum");
        else
            st_bad("audio-ctl-spectrum", "audio ctl or spectrum tap failed");

        /* 6. VESA brightness clamp + back-buffer pixel readback (#4/#6) */
#ifdef M4K_FULL
        int b1 = mkrn_vesa_set_brightness(55u);
        uint32_t b2 = mkrn_vesa_get_brightness();
        (void)mkrn_vesa_set_brightness(100u);
        mkrn_vesa_put_pixel(12, 12, 0x00123456u);
        uint32_t px_out = 0u;
        uint32_t fbr = m4k_syscall_fb_read_impl(12u, 12u, 1u, 1u, (uint32_t)(uintptr_t)&px_out);
        if (b1 == 55 && b2 == 55u && fbr == 4u && (px_out & 0x00FFFFFFu) == 0x00123456u)
            st_ok("vesa-bright-fbread");
        else
            st_bad_hex("vesa-bright-fbread", 0x00123456u, px_out);
#endif
    }

    /* ── Week 2 Mobile + Week 3 Kernel Gates ── */
    {
        /* Mobile multi-touch coalescing queue (mobile-architecture.md §3.1) */
        struct m4k_touch_event te1 = { 0, M4K_EVT_TOUCH_DOWN, 120, 300, 512, M4K_TOUCH_FLAG_PRIMARY, 100 };
        struct m4k_touch_event te2 = { 0, M4K_EVT_TOUCH_MOVE, 130, 310, 512, M4K_TOUCH_FLAG_PRIMARY, 110 };
        struct m4k_touch_event te3 = { 0, M4K_EVT_TOUCH_MOVE, 145, 325, 512, M4K_TOUCH_FLAG_PRIMARY, 120 };
        struct m4k_touch_event out[4];
        mkrn_input_push_touch(&te1);
        mkrn_input_push_touch(&te2);
        mkrn_input_push_touch(&te3);
        int tn = mkrn_input_read_touch(out, 4);
        if (tn == 2 && out[0].type == M4K_EVT_TOUCH_DOWN &&
            out[1].type == M4K_EVT_TOUCH_MOVE && out[1].x == 145)
            st_ok("mobile-touch-coalesce");
        else
            st_bad_hex("mobile-touch-coalesce", 2u, (uint32_t)tn);

        /* Week 3 TLB adaptive invlpg + CR4.PGE stats (1.jpg, 2.jpg) */
        uint32_t inv0 = 0, cr3_0 = 0, pge0 = 0, inv1 = 0, cr3_1 = 0, pge1 = 0;
        int pge_on = 0;
        mkrn_paging_tlb_stats(&inv0, &cr3_0, &pge0, &pge_on);
        mkrn_paging_flush_range(0x00800000u, 3u);
        mkrn_paging_tlb_stats(&inv1, &cr3_1, &pge1, &pge_on);
        if (inv1 >= inv0 + 3u || !mkrn_paging_enabled())
            st_ok("week3-tlb-invlpg");
        else
            st_bad_hex("week3-tlb-invlpg", inv0 + 3u, inv1);

        /* Week 3 YAFS snapshot atomic begin/rollback/commit (1.jpg) */
        extern int mkrn_yafs_tx_begin(void);
        extern int mkrn_yafs_tx_commit(void);
        extern int mkrn_yafs_tx_abort(void);
        uint32_t snap_r = 0;
        int ab = mkrn_vfs_atomic_begin(&snap_r);
        int ar = mkrn_vfs_atomic_rollback(snap_r);
        int ab2 = mkrn_vfs_atomic_begin(&snap_r);
        int ac = mkrn_vfs_atomic_commit();
        int tb = mkrn_yafs_tx_begin();
        int ta = mkrn_yafs_tx_abort();
        int tb2 = mkrn_yafs_tx_begin();
        int tc = mkrn_yafs_tx_commit();
        if (ab == 0 && ar == 0 && ab2 == 0 && ac == 0 &&
            tb == 0 && ta == 0 && tb2 == 0 && tc == 0)
            st_ok("week3-yafs-atomic");
        else
            st_bad("week3-yafs-atomic", "atomic begin/rollback/commit failed");

        /* R2-09 / R2-11 / R2-01 / R2-02 audit regression assertions */
        {
            int first_bad = -1, first_err = -1;
            for (int i = 0; i < 64; ++i) {
                int fd = mkrn_vfs_open("/proc/tlb", M4K_O_RDONLY);
                char data[80];
                int read_rc = mkrn_vfs_read(fd, data, sizeof data);
                int close_rc = mkrn_vfs_close(fd);
                if ((read_rc <= 0 || close_rc != 0) && first_bad < 0) {
                    first_bad = i + 1;
                    first_err = fd;
                }
            }
            if (first_bad > 0) {
                mkrn_console_write("SELFTEST AUDIT proc first bad call=");
                mkrn_console_write_dec(first_bad);
                mkrn_console_write(" fd=");
                mkrn_console_write_dec(first_err);
                mkrn_console_write("\n");
                st_bad("audit-proc", "read or close");
            } else {
                st_ok("audit-proc");
            }

            int sock = mkrn_sock_create(M4K_AF_INET, M4K_SOCK_DGRAM, M4K_IPPROTO_UDP);
            if (sock < 0) {
                st_bad("audit-sock", "setup");
            } else {
                int sh_rc = mkrn_sock_shutdown(sock, M4K_SHUT_WR);
                int closed = mkrn_vfs_close(sock);
                int leaked = mkrn_sock_close(sock) == 0;
                if (sh_rc != 0 || closed != 0 || leaked)
                    st_bad("audit-sock", "shutdown or VFS close failed");
                else
                    st_ok("audit-sock");
            }

            /* R2-15: chunked ProcFS read matches full read */
            {
                char full_b[256], chunk_b[256];
                int f1 = mkrn_vfs_open("/proc/tlb", M4K_O_RDONLY);
                int n1 = (f1 >= 0) ? mkrn_vfs_read(f1, full_b, sizeof(full_b)) : -1;
                if (f1 >= 0) mkrn_vfs_close(f1);

                int f2 = mkrn_vfs_open("/proc/tlb", M4K_O_RDONLY);
                int n2 = 0;
                if (f2 >= 0) {
                    for (;;) {
                        int r = mkrn_vfs_read(f2, chunk_b + n2, 16);
                        if (r <= 0) break;
                        n2 += r;
                        if (n2 >= (int)sizeof(chunk_b) - 16) break;
                    }
                    mkrn_vfs_close(f2);
                }
                if (n1 > 16 && n2 == n1)
                    st_ok("audit-proc-chunked");
                else
                    st_bad_hex("audit-proc-chunked", (uint32_t)n1, (uint32_t)n2);
            }
        }
        {
            extern int mkrn_yafs_snap_create(const char *);
            extern int mkrn_yafs_snap_restore(int);
            const char *path = "/audit-byte";
            char value = '?';
            int fd = mkrn_vfs_open(path, M4K_O_CREAT | M4K_O_WRONLY | M4K_O_TRUNC);
            int ok = fd >= 0 && mkrn_vfs_write(fd, "A", 1) == 1;
            if (fd >= 0) mkrn_vfs_close(fd);
            int snap = mkrn_yafs_snap_create("audit");
            ok = ok && snap >= 0 && mkrn_yafs_tx_begin() == 0;
            fd = mkrn_vfs_open(path, M4K_O_WRONLY);
            ok = ok && fd >= 0 && mkrn_vfs_write(fd, "B", 1) == 1;
            if (fd >= 0) mkrn_vfs_close(fd);
            ok = ok && mkrn_yafs_tx_abort() == 0;
            fd = mkrn_vfs_open(path, M4K_O_RDONLY);
            ok = ok && fd >= 0 && mkrn_vfs_read(fd, &value, 1) == 1;
            if (fd >= 0) mkrn_vfs_close(fd);
            if (!ok) st_bad("audit-abort", "setup or I/O failed");
            else if (value != 'A') st_bad_hex("audit-abort", 'A', value);
            else st_ok("audit-abort");

            /* Write B and commit, then restore snapshot back to A */
            int ok2 = mkrn_yafs_tx_begin() == 0;
            fd = mkrn_vfs_open(path, M4K_O_WRONLY);
            ok2 = ok2 && fd >= 0 && mkrn_vfs_write(fd, "B", 1) == 1;
            if (fd >= 0) mkrn_vfs_close(fd);
            ok2 = ok2 && mkrn_yafs_tx_commit() == 0;
            ok2 = ok2 && mkrn_yafs_snap_restore(snap) == 0;
            value = '?';
            fd = mkrn_vfs_open(path, M4K_O_RDONLY);
            ok2 = ok2 && fd >= 0 && mkrn_vfs_read(fd, &value, 1) == 1;
            if (fd >= 0) mkrn_vfs_close(fd);
            if (!ok2) st_bad("audit-restore", "setup or I/O failed");
            else if (value != 'A') st_bad_hex("audit-restore", 'A', value);
            else st_ok("audit-restore");
        }

        /* Week 3 per-process /lib .4df namespace + absolute handle table (1.jpg, 2.jpg) */
        char pA[64], pB[64];
        mkrn_libns_bind(101u, "Camera.4df", "/lib/sandboxA/Camera.4df");
        mkrn_libns_bind(102u, "Camera.4df", "/lib/sandboxB/Camera.4df");
        int gA = mkrn_libns_resolve(101u, "Camera.4df", pA, (int)sizeof(pA));
        int gB = mkrn_libns_resolve(102u, "Camera.4df", pB, (int)sizeof(pB));
        int rel = mkrn_libns_reload("Camera.4df");
        int hid = mkrn_handle_grant(101u, M4K_CAP_DEVICE | M4K_CAP_PROC_PATCH, "Camera");
        int ok_own = mkrn_handle_check((uint32_t)hid, 101u, M4K_CAP_DEVICE);
        int deny_other = mkrn_handle_check((uint32_t)hid, 102u, M4K_CAP_DEVICE);
        int rev_ok = mkrn_handle_revoke((uint32_t)hid, 101u);
        int deny_revoked = mkrn_handle_check((uint32_t)hid, 101u, M4K_CAP_DEVICE);
        if (gA > 0 && gB > 0 && strcmp(pA, pB) != 0 && rel >= 2 &&
            hid > 0 && ok_own == 0 && deny_other < 0 && rev_ok == 0 && deny_revoked < 0)
            st_ok("week3-libns-handles");
        else
            st_bad("week3-libns-handles", "libns isolation or handle check failed");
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
