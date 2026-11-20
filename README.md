# M4KK1 Operating System

**Author:** makkichan947

**Repository:** https://github.com/makkichan947/M4KK1

**License:** 4P1-Custom (see [LICENSE](LICENSE); sources carry
`SPDX-License-Identifier: 4P1-Custom`)

**Documentation:**
- **[中文 (zh-CN)](docs/zh_CN/README.md)** — 系统文档
- **[English (en)](docs/en_US/README.md)** — English translation

M4KK1 is an operating system for i386, developed from scratch in freestanding C
and NASM assembly. It is an experimental project. This README describes what
**actually exists in the tree today**, and explicitly marks what is
aspirational or not yet wired into the build.

---

## Verified status (2026-11-21)

All results below are from a real run, not inference. Environment: Arch Linux
(WSL2), gcc 16.2.1, GNU ld 2.47, NASM 3.02, GNU Make 4.4.1, QEMU 11.0.3.

| Check | Result |
| :--- | :--- |
| `make iso` (all 4 modes) | **4/4 exit 0** — full 34.79 MB, cmd-only 33.85 MB, minimal 32.85 MB, recovery 33.91 MB |
| QEMU boot, all 4 ISOs | **4/4 start clean** — GRUB → kernel → buddy allocator → GDT; full reaches the MDM login form |
| `make test` | **42 PASS / 0 FAIL / 2 SKIP** (the 2 SKIPs need an interactive guest) |
| `make -C arch/<other>` | **fails fast** with a clear "placeholder" message (by design — see `arch/README.md`) |
| Cross compilers | **absent** (no aarch64/riscv64/powerpc toolchain), so no other arch was built |

Reproduce:

```bash
make iso && make test
mkdir -p output/archive
for m in --full --cmd-only --minimal --recovery; do
    make iso ISO_MODE_ARGS=$m && cp output/*.iso output/archive/   # each build wipes output/*.iso
done
```

Note: `build_krn.sh` runs `rm -f "$OUTPUT_DIR"/*.iso` on every invocation, so
mode ISOs cannot coexist in `output/` — archive them if you need all four.

---

## Current State

### Kernel (Y4KU)

- **Architecture:** i386 (32-bit x86), GRUB-booted ELF with multiboot, protected mode
- **Language:** Freestanding C (`-m32 -nostdlib -nostdinc -ffreestanding`)
- **Design:** Macro-kernel (not microkernel)
- **CPU setup:** GDT, IDT, 1000 Hz PIT timer
- **Syscalls:** `int 0x80` path for compatibility, `int 0x4D` dispatch for the M4KK1
  syscall namespace (numbers use `0x4D00XXXX` format)
- **Process management:** `uint64_t` state_tag bitmask, `m4k_fork_status`,
  `mkrn_waitpid` with zombie reaping
- **Signals:** 10-signal model
- **Namespaces:** per-process mount table (16 entries)
- **Filesystems:** VFS + ramfs + YAFS (log-structured COW B+Tree) + ProcFS
  (`/sys/proc`: status, cmdline, environ, cwd, ns, ctl per PID)
- **Memory:** buddy allocator (`sys/src/mm/memory.c`)
- **Graphics:** VESA framebuffer (`sys/src/kernel/video/vesa.c`), Copland display
  compositor, Sprach window manager, and a set of GUI apps — **built in `--full`
  mode**
- **Networking:** e1000 NIC + ARP/IP/ICMP/TCP (`sys/src/net/`), static IP
  (10.0.2.15, no DHCP yet) — **compiled into every build**
- **Console:** serial (COM1)
- **Security:** salted SHA-256 password hashing; production builds generate a
  random initial password on first boot (no fixed default account)

### Userspace (M4SH / desktop)

- `m4sh`: single-process, Ring 0, freestanding C ELF loaded as init
- 60 built-in commands (`ls`, `cat`, `cd`, `mkdir`, `ps`, `kill`, `grep`, `wc`,
  `mount`, `ping`, `wget`, `ifconfig`, `pcc`, `cc`, `man`, ...). Note `nice` is
  registered but currently prints "not implemented".
- Graphical stack (built in `--full`): MDM (display manager), Copland (display
  server), Sprach (window manager: stack / tiling / scroll), plus terminal, file
  manager, editor (altr), calculator, clock, log viewer, sysmon, player, etc.
- PCC: a self-hosted C-subset compiler (`usr/src/tools/pcc/pcc.c`), installed as
  `/bin/pcc` and `/bin/cc`
- libc: `usr/src/lib/m4k_libc/`

---

## Build System

The **single source of truth** is `tools/build/build_krn.sh`. It:

1. Compiles kernel C sources (`gcc -m32 -nostdlib -nostdinc -ffreestanding`)
2. Assembles NASM entry/boot files (`nasm -f elf32`)
3. Links with `ld -m elf_i386` using `sys/src/init/linker.ld`
4. Builds the userspace ELFs (m4sh, GUI apps, Copland, Sprach, PCC)
5. Embeds each ELF as a C array (`init/*_elf.c`)
6. Verifies flat-address-space ELF overlap (`check_elf_overlap.py`, hard gate)
7. Produces `m4kk1.krn` and a GRUB-bootable ISO (`m4kk1_<ver>-<mode>.iso`)

The top-level `Makefile` is a **thin front-end** that calls this script. The
historical multi-arch make tree (`tools/build/Makefile`, `sys/src/Makefile`,
`arch/*/Makefile`) is retained for reference only and is not a working build
path — see `arch/README.md`.

### Prerequisites

- GCC with 32-bit support (`gcc-multilib` on Debian/Ubuntu)
- NASM, GNU binutils (i386 ld)
- `grub-mkrescue`, `xorriso`, `mtools`
- Python 3 (for `check_elf_overlap.py`)
- QEMU (for testing)
- Zig 0.13.0 (optional; enables Zig hot-path pixel primitives, falls back to C)

### Build

```bash
git clone https://github.com/makkichan947/M4KK1.git
cd M4KK1
make iso                 # full desktop system (default)
```

### Build modes

`tools/build/build_krn.sh` supports **five** modes:

| Mode | Flag | Contents |
| :--- | :--- | :--- |
| Full (default) | `--full` | Graphics drivers, Copland, Sprach, PCC, all tools |
| Command-line | `--cmd-only` | No graphics; kernel + VFS + YAFS + m4sh + text tools |
| Minimal | `--minimal` | Boot + serial banner only; for boot smoke tests |
| Recovery | `--recovery` | Like `--cmd-only`, plus `/bin/fsck` and `/bin/reset-passwd` |
| Full + autologin | `--full-test` | `--full` with `-DM4K_TEST_AUTOLOGIN` for headless QMP/serial tests. **Test-only**: this ISO contains a fixed test credential and must never be shipped |

```bash
make iso                              # full
make iso ISO_MODE_ARGS=--cmd-only     # serial shell
./tools/build/build_krn.sh --help     # all modes
```

### Test in QEMU

```bash
make iso
./scripts/quickrun.sh                                    # newest ISO, serial on stdio
qemu-system-i386 -cdrom output/m4kk1_*_full.iso -m 512 -vga std -serial stdio
```

### Regression suite

```bash
make test          # tools/testing/test_all.sh
```

Covers: ISO/ELF presence, source-level security checks (no fixed default
password, no unsafe string calls), a real `--full` build, QEMU boot with a
**panic assertion**, Copland host unit tests, PCC presence, and command-table
completeness. Checks that need an interactive guest (e.g. `pcc -v`) are reported
as SKIP, never as PASS.

### CI

`.github/workflows/ci.yml` builds all four production modes, runs the
regression suite, and does a best-effort QEMU boot. This replaces the earlier
out-of-repo WSL cron setup.

---

## Project Structure

```
M4KK1/
├── sys/src/                  # Real kernel source tree
│   ├── kernel/               # kmain, process, execve, syscall*, signal, namespace, session
│   ├── arch/m4kk1/           # x86 GDT/IDT/timer
│   ├── fs/                   # VFS, procfs, devfs, yafs/ (B+Tree COW)
│   ├── mm/                   # buddy allocator (+ swap2/, not wired)
│   ├── net/                  # e1000, arp, ip/icmp, tcp
│   ├── drivers/              # console, keyboard, mouse, pci, ata, sb16
│   ├── copland/              # display compositor + protocol
│   ├── security/             # selinux.c (present, NOT wired — see its README)
│   ├── lib/                  # string, debug, kstrtox
│   └── init/                 # entry.asm, linker.ld
├── m4sh/                     # Userspace shell (init ELF)
├── usr/src/                  # Commands, GUI apps, Sprach, PCC, libc
├── usr/bin/                  # Built ELFs
├── init/                     # Embedded ELF C arrays (generated)
├── assets/                   # Desktop SVG icons
├── pkg/                      # Package manager (source present, not in main build)
├── tools/build/              # build_krn.sh + TUI/probes
├── tools/testing/            # test_all.sh + host/QEMU helpers
├── tools/test/               # QMP pixel/interaction verification
├── arch/                     # Placeholder arch trees — see arch/README.md
├── docs/                     # Design notes & documentation
└── .github/workflows/        # CI
```

---

## Limitations (as of this tree)

- **i386 only.** No 64-bit, no SMP, no APIC (legacy PIC only). The
  `arch/{arm,arm64,powerpc,riscv,x86_64}` trees are placeholders, not ports.
- **Single-process userspace** at Ring 0; no MMU/paging isolation.
- **No dynamic linking**; all code statically linked.
- **Networking is basic:** static IP, no DHCP, no full congestion control.
- **YAFS is basic:** no journaling, no crash recovery.
- **`mkrn_spawn` is a stub** (no full ELF loading for a new process); `brk` is a
  stub; `nice` is not implemented.
- **`sys/src/security/selinux.c` and `sys/src/mm/swap2/` are not linked.**
- **No disk-install path** (`scripts/install.sh` intentionally refuses).
- **ELF flat-address overlap** for non-concurrent GUI binaries is tolerated with
  warnings only; concurrent GUI processes can still collide without an MMU.

## Planned (near-term)

- Ring 3 userspace transition and paging/MMU
- Real `spawn`/`execve` ELF loading and working `brk`
- ATA/AHCI disk drivers + block cache
- DHCP and a more complete TCP stack
- Wire up (or remove) `selinux.c`, `swap2`, and the placeholder arch trees
