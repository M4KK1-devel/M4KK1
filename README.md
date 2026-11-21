# M4KK1 Operating System

**Author:** makkichan947

**Repository:** https://github.com/makkichan947/M4KK1

**License:** 4P1-Custom (see [LICENSE](LICENSE); sources carry
`SPDX-License-Identifier: 4P1-Custom`)

**Documentation:**
- **[中文 (zh-CN)](docs/zh_CN/README.md)** — 系统文档
- **[English (en)](docs/en_US/README.md)** — English translation

M4KK1 is an operating system for i386, developed from scratch in freestanding C
and NASM assembly, with a separate x86-64 long-mode kernel backend. It is an
experimental project. This README describes what **actually exists in the tree
today**, and explicitly marks what is aspirational or not yet wired into the
build.

---

## Verified status (2026-11-21)

All results below are from a real run, not inference. Environment: Arch Linux
(WSL2), gcc 16.2.1, GNU ld 2.47, NASM 3.02, GNU Make 4.4.1, QEMU 11.0.3.

| Check | Result |
| :--- | :--- |
| `make iso` (all 4 modes) | **4/4 exit 0** — full 34.79 MB, cmd-only 33.85 MB, minimal 32.85 MB, recovery 33.91 MB |
| QEMU boot, all 4 ISOs | **4/4 start clean** — GRUB → kernel → buddy allocator → GDT; full reaches the MDM login form |
| `make test` (regression) | **43 PASS / 0 FAIL / 2 SKIP** (the 2 SKIPs need an interactive guest) |
| `make test-selftest` (S5/S6) | **PASS** — `SELFTEST SUMMARY pass=15 fail=0` |
| `make test-persist` (S6) | **PASS** — boot 1 writes, boot 2 mounts the existing tree, both `fail=0` |
| `make test-amd64` (S4) | **PASS** — `AMD64 SELFTEST SUMMARY pass=20 fail=0` |
| `make check-arch` (S0) | **PASS** — baseline debt 44 hits / 7 files, no new raw x86 in common layers |
| Cross compilers | **absent** (no aarch64/riscv64/powerpc toolchain); ARM/ARM64/RISC-V backends are deferred by decision |

Reproduce:

```bash
make iso && make test
make test-selftest && make test-persist && make test-amd64
mkdir -p output/archive
for m in --full --cmd-only --minimal --recovery; do
    make iso ISO_MODE_ARGS=$m && cp output/*.iso output/archive/   # each build wipes output/*.iso
done
```

Note: `build_krn.sh` runs `rm -f "$OUTPUT_DIR"/*.iso` on every invocation, so
mode ISOs cannot coexist in `output/` — archive them if you need all four.
`build_amd64.sh` writes its own `*-amd64.iso` and does not touch them.

---

## Delivered stages

This tree ships four completed stages of the "daily-driver" roadmap:

| Stage | What it means here | Evidence |
| :--- | :--- | :--- |
| **S0 基座可信** | CI is green on real runners; the six fake `arch/*` trees are deleted; build products (`usr/bin/`, `init/*_elf.c`) are out of the index; a machine-checked arch-purity gate replaces the missing HAL | `check_arch_purity.sh`, `.gitignore`, this README |
| **S4 amd64 主线** | A real x86-64 long-mode kernel: PAE → EFER.LME → CR0.PG, 4-level paging with 2 MiB pages, 256-entry IDT, PIC remap, PIT 100 Hz, CPUID, LAPIC/IOAPIC probe, #PF handling | `sys/src/arch/amd64/`, `tools/build/build_amd64.sh`, `make test-amd64` (20/20) |
| **S5 并发模型** | `spawn` creates a *new* process (not an image replace), `brk` is real (query/grow/shrink with a hard ceiling and collision refusal), `nice` sets real scheduling priority | `SELFTEST PASS brk-*` (5), `nice-*` (4), `spawn-*` (4) |
| **S6 硬件日用化（第一刀）** | The root filesystem lives on a real ATA disk: YAFS is backed by the first MBR partition, the B+Tree root is persisted on every write, `FLUSH CACHE` + soft-reset retry make writes survive a reboot | `make test-persist` (2 boots, 1 disk), `YAFS DEV: 32-block round-trip OK` |

Explicitly **not** delivered, per decision: ARM/ARM64/RISC-V backends, the S1
HAL abstraction, RISC-V S2 work, full UEFI/USB/ACPI/GOP support.

---

## Current State

### Kernel (Y4KU)

- **Architecture:** i386 (32-bit x86), GRUB-booted ELF with multiboot, protected mode
- **Language:** Freestanding C (`-m32 -nostdlib -nostdinc -ffreestanding`)
- **Design:** Macro-kernel (not microkernel)
- **CPU setup:** GDT, IDT, 1000 Hz PIT timer
- **Syscalls:** `int 0x80` path for compatibility, `int 0x4D` dispatch for the M4KK1
  syscall namespace (numbers use `0x4D00XXXX` format). S5 added
  `SETPRIORITY` (`0x4D000044`), `GETPRIORITY` (`0x4D000045`) and
  `SPAWN_PROC` (`0x4D000046`).
- **Process management:** `uint64_t` state_tag bitmask, `m4k_fork_status`,
  `mkrn_waitpid` with zombie reaping. `mkrn_spawn` now loads a **new**
  process from a VFS path into its own PCB + kernel stack (a 1 MiB buddy
  staging buffer holds the ELF, image-window collisions against live
  processes are refused). Priorities are `M4K_PRIO_LOW/NORMAL/HIGH`: HIGH gets
  a 4× syscall-yield quantum, LOW is skipped once per ready-queue pass.
- **`brk`:** real. `brk(0)` queries, growth is zero-filled, the ceiling is
  `next 1 MiB slot - 64 KiB`, and requests below the image end are refused.
- **Signals:** 10-signal model
- **Namespaces:** per-process mount table (16 entries)
- **Filesystems:** VFS + ramfs + YAFS (log-structured COW B+Tree) + ProcFS
  (`/sys/proc`: status, cmdline, environ, cwd, ns, ctl per PID). The YAFS
  device layer is **persistent**: it mounts the first MBR partition of the
  ATA disk, persists the live B+Tree root on every write, and flushes.
- **Memory:** buddy allocator (`sys/src/mm/memory.c`)
- **Graphics:** VESA framebuffer (`sys/src/kernel/video/vesa.c`), Copland display
  compositor, Sprach window manager, and a set of GUI apps — **built in `--full`
  mode**
- **Networking:** e1000 NIC + ARP/IP/ICMP/TCP (`sys/src/net/`), static IP
  (10.0.2.15, no DHCP yet) — **compiled into every build**
- **Console:** serial (COM1)
- **Security:** salted SHA-256 password hashing; production builds generate a
  random initial password on first boot (no fixed default account)
- **amd64 backend (S4):** `sys/src/arch/amd64/` — a separate long-mode kernel
  (`boot.asm`, `isr.asm`, `kmain64.c`, `linker64.ld`) that enters 64-bit mode
  with 4-level paging, takes real IRQs, and runs 20 white-box assertions.
  **Kernel-only by design** — it does not link the 32-bit userland, because
  the user ABI (`int 0x4D` + fixed link addresses) does not exist in 64-bit.

### Userspace (M4SH / desktop)

- `m4sh`: single-process, Ring 0, freestanding C ELF loaded as init
- 60 built-in commands (`ls`, `cat`, `cd`, `mkdir`, `ps`, `kill`, `grep`, `wc`,
  `mount`, `ping`, `wget`, `ifconfig`, `pcc`, `cc`, `man`, ...). `nice` is a
  real command as of S5: `nice` / `nice <pid>` / `nice <pid> high|normal|low`.
- Graphical stack (built in `--full`): MDM (display manager), Copland (display
  server), Sprach (window manager: stack / tiling / scroll), plus terminal, file
  manager, editor (altr), calculator, clock, log viewer, sysmon, player, etc.
- PCC: a self-hosted C-subset compiler (`usr/src/tools/pcc/pcc.c`), installed as
  `/bin/pcc` and `/bin/cc`
- libc: `usr/src/lib/m4k_libc/`

---

## Build System

There are **two** real build entry points.

### `tools/build/build_krn.sh` — i386, the shipping product

1. Compiles kernel C sources (`gcc -m32 -nostdlib -nostdinc -ffreestanding`)
2. Assembles NASM entry/boot files (`nasm -f elf32`)
3. Links with `ld -m elf_i386` using `sys/src/init/linker.ld`
4. Builds the userspace ELFs (m4sh, GUI apps, Copland, Sprach, PCC)
5. Embeds each ELF as a C array (`init/*_elf.c`)
6. Verifies flat-address-space ELF overlap (`check_elf_overlap.py`, hard gate)
7. Produces `m4kk1.krn` and a GRUB-bootable ISO (`m4kk1_<ver>-<mode>.iso`)

### `tools/build/build_amd64.sh` — amd64 long mode (S4)

Assembles `boot.asm` / `isr.asm` (`nasm -f elf64`), compiles `kmain64.c` with
`-m64 -mcmodel=kernel -mno-red-zone -mno-sse -mno-sse2 -mno-mmx
-mgeneral-regs-only`, links with `ld -m elf_x86_64 -T linker64.ld`, and wraps
the result in a serial-console GRUB ISO (`*-amd64.iso`). It is a separate
pipeline on purpose: an amd64 break cannot take down the i386 product.

> The `-mno-sse -mgeneral-regs-only` flags are **not optional**. GCC happily
> emits `pxor %xmm5,%xmm5` for constant moves; with `CR4.OSFXSR` still clear
> that is a `#UD` before the first C statement, i.e. a triple fault.

### `tools/build/mkdisk.sh` — the disk behind persistence

Creates a raw ATA image with a valid MBR (partition 1 at LBA 2048, type
`0x83`, `0x55AA` signature) so the kernel's ATA driver has something to mount:

```bash
tools/build/mkdisk.sh --force                       # output/m4kk1-disk.img, 64 MiB
tools/build/mkdisk.sh --size-mb 128 --out /tmp/d.img --force
```

The top-level `Makefile` is a **thin front-end** that calls these scripts. The
historical multi-arch make tree (`tools/build/Makefile`, `sys/src/Makefile`)
is retained for reference only and is not a working build path — see
`arch/README.md`.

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
| Full + autologin | `--full-test` | `--full` with `-DM4K_TEST_AUTOLOGIN -DM4SH_NO_LOGIN_GATE -DM4K_SELFTEST` for headless QEMU/serial tests. **Test-only**: this ISO contains a fixed test credential and must never be shipped |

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

# With a persistent disk attached (S6):
tools/build/mkdisk.sh --force
qemu-system-i386 -cdrom output/m4kk1_*_full.iso -m 512 -vga std -serial stdio \
    -drive file=output/m4kk1-disk.img,format=raw,if=ide,index=0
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

### White-box test suite (S4 / S5 / S6)

These three scripts are the actual acceptance gates for the delivered stages.
Each boots QEMU, reads the serial log, and stops the VM as soon as the expected
summary line arrives — so they finish in seconds, not minutes.

| Command | What it proves |
| :--- | :--- |
| `make test-selftest` | Boots a `--full-test` ISO against a scratch disk; fails on any `SELFTEST FAIL`, a missing/non-zero summary, a panic, or a failed ATA round-trip. 15 assertions: FS probe, `brk` (5), `nice` (4), `spawn` (4), persistence counter |
| `make test-persist` | Fresh disk → boot 1 provisions YAFS and writes `/persist.seq` → boot 2 must find `Existing YAFS found`, mount it, read the counter back as `boot=2 (disk)`. Both boots must be `fail=0` with no panic |
| `make test-amd64` | Boots the long-mode ISO under `qemu-system-x86_64` and asserts `AMD64 SELFTEST SUMMARY ... fail=0` (20 assertions: CPUID, EFER, CR0/CR4, PML4/PDPT/PD, identity map, 4 GiB coverage, PIT IRQ0, `int3`, LAPIC/IOAPIC, `#PF` + CR2) |

The assertions live in the kernel behind `-DM4K_SELFTEST`
(`sys/src/kernel/selftest.c` for i386, `sys/src/arch/amd64/kmain64.c` for
amd64), so they exercise the same code paths the system actually uses — this is
white-box, not an external probe.

### Architecture purity gate

```bash
make check-arch            # tools/testing/host/check_arch_purity.sh
```

Fails if new raw x86 constructs (`__asm__`, `inb/outb`, `cli/sti`, `hlt`,
`rdmsr/wrmsr`, `lgdt/lidt`, `lcr3`) appear in architecture-independent layers.
A checked-in baseline (`arch_purity_baseline.txt`, 44 hits / 7 files) records
the debt that S1's HAL must eventually remove; the gate is monotonic — it can
only go down.

### CI

`.github/workflows/ci.yml` runs six jobs: `build` (all four production modes +
artifacts), `test` (arch-purity gate + regression suite), `amd64` (S4 build and
boot assertion), `selftest` (S5/S6 in-kernel assertions), `persist` (S6
two-boot reboot test), and a best-effort desktop `boot-smoke`. The first five
are blocking merge gates.

---

## Project Structure

```
M4KK1/
├── sys/src/                  # Real kernel source tree
│   ├── kernel/               # kmain, process, execve, syscall*, signal, namespace, session, selftest
│   ├── arch/m4kk1/           # i386 GDT/IDT/PIT/ISR
│   ├── arch/amd64/           # S4 long mode: boot.asm, isr.asm, kmain64.c, linker64.ld
│   ├── fs/                   # VFS, procfs, devfs, yafs/ (B+Tree COW, ATA-backed)
│   ├── mm/                   # buddy allocator (+ swap2/, not wired)
│   ├── net/                  # e1000, arp, ip/icmp, tcp
│   ├── drivers/              # console, keyboard, mouse, pci, ata, sb16
│   ├── copland/              # display compositor + protocol
│   ├── security/             # selinux.c (present, NOT wired — see its README)
│   ├── lib/                  # string, debug, kstrtox
│   └── init/                 # entry.asm, linker.ld
├── m4sh/                     # Userspace shell (init ELF)
├── usr/src/                  # Commands, GUI apps, Sprach, PCC, libc
├── usr/bin/                  # Built ELFs (generated, not tracked)
├── init/                     # Embedded ELF C arrays (generated, not tracked)
├── assets/                   # Desktop SVG icons
├── pkg/                      # Package manager (source present, not in main build)
├── tools/build/              # build_krn.sh, build_amd64.sh, mkdisk.sh, TUI/probes
├── tools/testing/            # test_all.sh, test_selftest.sh, test_persist.sh,
│                             #   test_amd64.sh, host/ (arch purity, style)
├── tools/test/               # QMP pixel/interaction verification
├── arch/                     # Docs only — placeholder trees deleted in S0
├── docs/                     # Design notes & documentation
└── .github/workflows/        # CI (6 jobs)
```

---

## Limitations (as of this tree)

- **i386 is the shipping target.** No SMP, no APIC-based interrupt routing
  (legacy PIC only), no MMU/paging isolation.
- **amd64 is kernel-only.** It reaches long mode and passes its tests, but does
  not run the 32-bit userland, so there is no amd64 desktop. ARM/ARM64/RISC-V
  backends do not exist (deferred).
- **Single-process userspace** at Ring 0; `spawn` creates real processes but
  they share one flat address space, so a bad pointer still takes down the box.
- **No dynamic linking**; all code statically linked.
- **Networking is basic:** static IP, no DHCP, no full congestion control.
- **YAFS persistence is single-partition and non-journaled.** No crash
  recovery: a reset mid-write can corrupt the tree (the ATA layer retries and
  flushes, which narrows but does not close the window).
- **`sys/src/security/selinux.c` and `sys/src/mm/swap2/` are not linked.**
- **No disk-install path** (`scripts/install.sh` intentionally refuses); the
  disk image is created by `tools/build/mkdisk.sh`, not by an installer.
- **ELF flat-address overlap** for non-concurrent GUI binaries is tolerated with
  warnings only; `spawn` refuses collisions against *live* processes, which is
  the best that is possible without an MMU.

## Planned (near-term)

- S1: `arch_*` HAL so the purity baseline can be driven to zero
- Ring 3 userspace and paging/MMU isolation (the prerequisite for real
  multi-process concurrency and for a non-trivial amd64 userland)
- ARM64 backend on top of the HAL (S2/RISC-V work stays deferred)
- NVMe/AHCI in addition to ATA PIO, plus a block cache and YAFS journaling
- DHCP and a more complete TCP stack
- Wire up (or remove) `selinux.c` and `swap2`
