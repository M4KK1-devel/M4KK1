#!/usr/bin/env python3
"""
M4KK1 4P1 - tools/checkout_maintainer.py
Description: Query module maintainers for M4KK1 Pull Requests per the Week 2
             PR workflow (docs/draft_pic/week2/2.jpg & CONTRIBUTING.md).

Usage:
    python3 tools/checkout_maintainer.py gui
    python3 tools/checkout_maintainer.py --files usr/src/sprach/sprach.c docs/README.md
    python3 tools/checkout_maintainer.py --git-diff [base_ref]
    python3 tools/checkout_maintainer.py --list
    python3 tools/checkout_maintainer.py --check-branch feature/gui_rendered_pipe_fix

Copyright (c) 2026 Yaku Makki
SPDX-License-Identifier: 4P1-Custom
"""

import argparse
import fnmatch
import json
import os
import re
import subprocess
import sys
from typing import Dict, List, Set, Tuple

PROJECT_LEAD = "@RealYakuMakki"

# Canonical module registry: module key -> metadata, path patterns, and
# 3 maintainers (lead + two module reviewer roles) required by the 2/3 LGTM
# review policy in CONTRIBUTING.md.
MODULES: Dict[str, Dict[str, object]] = {
    # Documentation, roadmap specs, and repository governance files
    "docs": {
        "title": "Documentation & Design Specs (文档)",
        "aliases": ["doc", "spec", "design", "readme"],
        "patterns": [
            "docs/*",
            "README.md",
            "CONTRIBUTING.md",
            "AGENTS.md",
            "LICENSE*",
            "VERSION",
            "arch/README.md",
        ],
        "maintainers": [
            "@RealYakuMakki",
            "@m4kk1-docs-reviewer",
            "@m4kk1-design-reviewer",
        ],
    },
    # Copland display server, Sprach WM, UI kit, and desktop GUI applications
    "gui": {
        "title": "Desktop Shell, Copland & GUI Apps (GUI)",
        "aliases": ["sprach", "copland", "desktop", "ui", "fm", "player", "turing", "stacks", "pref"],
        "patterns": [
            "usr/src/sprach/*",
            "usr/src/lib/libcopland*",
            "usr/src/lib/libgui*",
            "usr/src/lib/libui*",
            "usr/src/lib/ui_apple.h",
            "usr/src/lib/icons*",
            "sys/src/copland/*",
            "sys/src/kernel/video/*",
            "usr/src/cmd/*_gui*",
            "usr/src/cmd/guiapp.h",
            "usr/src/cmd/copland*",
            "usr/src/cmd/cptest*",
            "usr/src/cmd/mdm*",
            "usr/src/cmd/fm*",
            "usr/src/cmd/mpl4yer*",
            "usr/src/cmd/terminal*",
            "usr/src/cmd/sysmon*",
            "usr/src/cmd/logview*",
            "usr/src/cmd/uikit_demo*",
            "usr/src/cmd/init_guide*",
        ],
        "maintainers": [
            "@RealYakuMakki",
            "@m4kk1-gui-reviewer",
            "@m4kk1-compositor-reviewer",
        ],
    },
    # Vioxide (v11de) IDE and Week 2 developer suite utilities
    "vioxide": {
        "title": "Vioxide (v11de) IDE & Developer Suite",
        "aliases": ["v11de", "altr", "ide"],
        "patterns": [
            "usr/src/cmd/altr/*",
            "usr/src/cmd/altr*",
            "usr/src/cmd/vioxide*",
            "usr/src/cmd/qemu_gui*",
            "usr/src/cmd/wiretrap_gui*",
            "usr/src/cmd/bench_gui*",
            "usr/src/cmd/diff_gui*",
        ],
        "maintainers": [
            "@RealYakuMakki",
            "@m4kk1-ide-reviewer",
            "@m4kk1-gui-reviewer",
        ],
    },
    # M2 Creative 7-studio suite (M2ovie / M2edium / M2ontagem / M2atte / M2esh / M2otif / M2ake)
    "m2": {
        "title": "M² Creative Suite (M²ovie / M²edium / M²ontagem / ...)",
        "aliases": ["m2ovie", "m2suite", "creative", "media"],
        "patterns": [
            "usr/src/cmd/m2*",
        ],
        "maintainers": [
            "@RealYakuMakki",
            "@m4kk1-media-reviewer",
            "@m4kk1-gui-reviewer",
        ],
    },
    # Core monolithic kernel, syscall table, process scheduler, and base drivers
    "kernel": {
        "title": "Monolithic Kernel Core, Syscalls & Drivers (内核)",
        "aliases": ["krn", "sys", "drivers", "syscall", "proc", "sched"],
        "patterns": [
            "sys/src/kernel/*",
            "sys/src/drivers/*",
            "sys/src/init/*",
            "sys/src/include/*",
            "sys/src/lib/*",
            "sys/src/security/*",
            "include/*",
            "init/*",
        ],
        "maintainers": [
            "@RealYakuMakki",
            "@m4kk1-kernel-reviewer",
            "@m4kk1-driver-reviewer",
        ],
    },
    # Physical/virtual memory allocator, paging, passby address spaces, and surface arena
    "mm": {
        "title": "Memory Management, Paging & Passby Arena (内存管理)",
        "aliases": ["memory", "paging", "passby", "surface"],
        "patterns": [
            "sys/src/mm/*",
        ],
        "maintainers": [
            "@RealYakuMakki",
            "@m4kk1-mm-reviewer",
            "@m4kk1-kernel-reviewer",
        ],
    },
    # VFS layer, YAFS B-tree/CoW filesystem, and storage block drivers (ATA/AHCI/NVMe)
    "vfs": {
        "title": "VFS, YAFS Persistent Filesystem & Pseudo-FS (文件系统)",
        "aliases": ["fs", "yafs", "storage"],
        "patterns": [
            "sys/src/fs/*",
            "sys/src/kernel/vfs/*",
            "sys/src/kernel/drivers/ata*",
            "sys/src/kernel/drivers/ahci*",
            "sys/src/kernel/drivers/nvme*",
        ],
        "maintainers": [
            "@RealYakuMakki",
            "@m4kk1-fs-reviewer",
            "@m4kk1-kernel-reviewer",
        ],
    },
    # Kernel TCP/IP network stack, e1000 NIC driver, DNS resolver, and socket syscalls
    "net": {
        "title": "Network Stack (e1000 / ARP / TCP / UDP / DNS / Socket)",
        "aliases": ["network", "tcp", "dns", "socket"],
        "patterns": [
            "sys/src/net/*",
            "sys/src/kernel/syscall/syscall_net*",
        ],
        "maintainers": [
            "@RealYakuMakki",
            "@m4kk1-net-reviewer",
            "@m4kk1-kernel-reviewer",
        ],
    },
    # Architecture-dependent HALs and assembly entry stubs (i386 & S4 amd64)
    "arch": {
        "title": "Architecture Backends (i386 / amd64 HAL)",
        "aliases": ["i386", "amd64", "x86", "hal"],
        "patterns": [
            "sys/src/arch/*",
            "arch/*",
        ],
        "maintainers": [
            "@RealYakuMakki",
            "@m4kk1-arch-reviewer",
            "@m4kk1-kernel-reviewer",
        ],
    },
    # M4SH shell core and built-in userspace CLI commands (ccf, mdb, tar, pkgmgr, etc.)
    "m4sh": {
        "title": "M4SH Shell & CLI Coreutils (终端与命令行工具)",
        "aliases": ["shell", "cli", "cmd", "coreutils"],
        "patterns": [
            "m4sh/*",
            "usr/src/cmd/*",
        ],
        "maintainers": [
            "@RealYakuMakki",
            "@m4kk1-shell-reviewer",
            "@m4kk1-userspace-reviewer",
        ],
    },
    # Self-hosted PCC compiler, m4k_libc, build scripts, PR gate scripts, and CI workflows
    "toolchain": {
        "title": "Compiler, Libc & Build Infrastructure (工具链与构建)",
        "aliases": ["pcc", "ccf", "mdb", "libc", "build", "tools", "ci"],
        "patterns": [
            "usr/src/tools/*",
            "usr/src/lib/m4k_libc/*",
            "tools/build/*",
            "tools/checkout_maintainer.py",
            "tools/check_pr_gates.py",
            "scripts/*",
            "Makefile",
            "menuconfig",
            ".github/*",
        ],
        "maintainers": [
            "@RealYakuMakki",
            "@m4kk1-toolchain-reviewer",
            "@m4kk1-build-reviewer",
        ],
    },
    # Regression suites, in-kernel selftests, persistence tests, and host QA scripts
    "tests": {
        "title": "Regression, Selftest & QA Harnesses (测试)",
        "aliases": ["test", "qa", "testing", "selftest"],
        "patterns": [
            "tools/testing/*",
            "*test*.c",
            "*test*.sh",
            "*test*.py",
        ],
        "maintainers": [
            "@RealYakuMakki",
            "@m4kk1-qa-reviewer",
            "@m4kk1-build-reviewer",
        ],
    },
}

# Match specificity order (more specific modules before broad catch-alls like m4sh/kernel)
MATCH_ORDER: List[str] = [
    "tests",
    "docs",
    "vioxide",
    "m2",
    "gui",
    "mm",
    "vfs",
    "net",
    "arch",
    "toolchain",
    "kernel",
    "m4sh",
]


def normalize_path(path: str) -> str:
    """Normalize a repository-relative or absolute path to POSIX forward slashes."""
    # Convert Windows backslashes and strip leading './' prefixes for fnmatch.
    p = path.strip().replace("\\", "/")
    while p.startswith("./"):
        p = p[2:]
    return p


def resolve_module_name(query: str) -> str:
    """Resolve a module name or alias to its canonical module key, or '' if unknown."""
    # Accept exact canonical module keys first, then search alias lists.
    key = query.strip().lower()
    if key in MODULES:
        return key
    for mod, meta in MODULES.items():
        aliases = meta["aliases"]
        if isinstance(aliases, list) and key in aliases:
            return mod
    return ""


def match_file_to_module(path: str) -> str:
    """Map a single file path to its most specific owning module."""
    # Evaluate modules in MATCH_ORDER so specific subsystems beat broad globs.
    norm = normalize_path(path)
    for mod in MATCH_ORDER:
        patterns = MODULES[mod]["patterns"]
        if not isinstance(patterns, list):
            continue
        for pat in patterns:
            if fnmatch.fnmatch(norm, pat):
                return mod
    # Default fallback: kernel tree goes to 'kernel', everything else to 'docs'.
    return "kernel" if norm.startswith("sys/") else "docs"


def collect_git_diff_files(base_ref: str = "") -> List[str]:
    """Return changed file paths from git (staged + unstaged, or diff vs base_ref)."""
    files: Set[str] = set()
    cmds: List[List[str]] = []
    # Disable git octal path quoting so UTF-8/Chinese filenames stay readable.
    if base_ref:
        cmds.append(["git", "-c", "core.quotepath=false", "diff", "--name-only", f"{base_ref}...HEAD"])
    else:
        cmds.append(["git", "-c", "core.quotepath=false", "diff", "--name-only"])
        cmds.append(["git", "-c", "core.quotepath=false", "diff", "--cached", "--name-only"])
        cmds.append(["git", "-c", "core.quotepath=false", "ls-files", "--others", "--exclude-standard"])

    # Merge unique normalized paths from each git invocation.
    for cmd in cmds:
        try:
            res = subprocess.run(
                cmd,
                capture_output=True,
                text=True,
                check=False,
            )
            if res.returncode == 0:
                for line in res.stdout.splitlines():
                    line = line.strip()
                    if line:
                        files.add(normalize_path(line))
        except OSError:
            # Ignore missing git binary; caller handles empty file list.
            pass
    return sorted(files)


def check_branch_name(branch: str) -> Tuple[bool, str]:
    """Validate feature/[模块]_[更新内容] branch name format per Week 2 Page 2."""
    # Enforce lowercase module prefix separated from change summary by '_'.
    m = re.match(r"^feature/([a-z0-9]+)_([a-z0-9][a-z0-9_-]*)$", branch.strip())
    if not m:
        return (
            False,
            "Branch must match 'feature/[module]_[change_summary]' "
            "(e.g. 'feature/gui_rendered_pipe_fix').",
        )
    mod_raw = m.group(1)
    canonical = resolve_module_name(mod_raw)
    if not canonical:
        valid = ", ".join(sorted(MODULES.keys()))
        return (
            False,
            f"Unknown module '{mod_raw}'. Valid modules: {valid}",
        )
    return (True, f"OK: branch '{branch}' maps to module '{canonical}'.")


def print_module_list(as_json: bool) -> int:
    """Display all registered modules and their maintainers."""
    # Support JSON output for CI scripts and aligned table for terminals.
    if as_json:
        print(json.dumps(MODULES, indent=2, ensure_ascii=False))
        return 0
    print(f"{'MODULE':<12} {'MAINTAINERS (3 required; lead: ' + PROJECT_LEAD + ')':<58} DESCRIPTION")
    print("-" * 104)
    for mod in sorted(MODULES.keys()):
        meta = MODULES[mod]
        maint = " ".join(meta["maintainers"])  # type: ignore[arg-type]
        title = str(meta["title"])
        print(f"{mod:<12} {maint:<58} {title}")
    return 0


def format_result(
    matched_modules: Dict[str, List[str]],
    as_json: bool,
) -> int:
    """Output maintainer lookup results in human-readable or JSON format."""
    # Deduplicate reviewers while preserving module order (lead appears first).
    all_maintainers: List[str] = []
    for mod in matched_modules:
        for m in MODULES[mod]["maintainers"]:  # type: ignore[index]
            if m not in all_maintainers:
                all_maintainers.append(m)

    payload = {
        "modules": {
            mod: {
                "title": MODULES[mod]["title"],
                "maintainers": MODULES[mod]["maintainers"],
                "files": files,
            }
            for mod, files in matched_modules.items()
        },
        "mention_line": " ".join(all_maintainers),
        "project_lead": PROJECT_LEAD,
        "policy": "Require >= 2/3 LGTM across 2 review rounds; Rebase & Merge into ahead.",
    }

    if as_json:
        print(json.dumps(payload, indent=2, ensure_ascii=False))
        return 0

    for mod, files in matched_modules.items():
        meta = MODULES[mod]
        maint = " ".join(meta["maintainers"])  # type: ignore[arg-type]
        print(f"[{mod}] {meta['title']}")
        print(f"  Maintainers: {maint}")
        if files:
            preview = files[:8]
            print(f"  Files ({len(files)}): {', '.join(preview)}" + (" ..." if len(files) > 8 else ""))
    print()
    print(f"PR @mention line : {payload['mention_line']}")
    if len(matched_modules) == 1:
        only_mod = next(iter(matched_modules))
        print(f"Branch template  : feature/{only_mod}_<short_change>")
    print(f"Review policy    : {payload['policy']}")
    return 0


def main(argv: List[str]) -> int:
    parser = argparse.ArgumentParser(
        description="M4KK1 PR maintainer lookup tool (Week 2 PR Workflow)."
    )
    parser.add_argument(
        "modules",
        nargs="*",
        help="Module name(s) or alias(es) to query (e.g. gui, docs, vfs, kernel).",
    )
    parser.add_argument(
        "--files",
        nargs="+",
        metavar="PATH",
        help="Map specific repository file path(s) to owning modules & maintainers.",
    )
    parser.add_argument(
        "--git-diff",
        nargs="?",
        const="",
        default=None,
        metavar="BASE_REF",
        help="Auto-detect modules from git diff (working tree, or BASE_REF...HEAD).",
    )
    parser.add_argument(
        "--list",
        action="store_true",
        help="List all M4KK1 modules and their assigned maintainers.",
    )
    parser.add_argument(
        "--check-branch",
        metavar="BRANCH",
        help="Validate a PR branch name against 'feature/[module]_[change]'.",
    )
    parser.add_argument(
        "--json",
        action="store_true",
        help="Emit machine-readable JSON output.",
    )

    args = parser.parse_args(argv)

    if args.list:
        return print_module_list(args.json)

    if args.check_branch is not None:
        ok, msg = check_branch_name(args.check_branch)
        if args.json:
            print(json.dumps({"valid": ok, "branch": args.check_branch, "message": msg}))
        else:
            print(msg)
        return 0 if ok else 1

    matched: Dict[str, List[str]] = {}

    if args.modules:
        unknown: List[str] = []
        for q in args.modules:
            canonical = resolve_module_name(q)
            if not canonical:
                # If caller passed a file path positionally, fall back to path lookup
                if "/" in q or "\\" in q or os.path.exists(q):
                    mod = match_file_to_module(q)
                    matched.setdefault(mod, []).append(normalize_path(q))
                else:
                    unknown.append(q)
            else:
                matched.setdefault(canonical, [])
        if unknown:
            print(
                f"error: unknown module(s): {', '.join(unknown)}. "
                f"Use --list to see valid modules.",
                file=sys.stderr,
            )
            return 2

    if args.files:
        for f in args.files:
            mod = match_file_to_module(f)
            matched.setdefault(mod, []).append(normalize_path(f))

    if args.git_diff is not None:
        changed = collect_git_diff_files(args.git_diff)
        if not changed:
            print("No changed files detected in git diff.", file=sys.stderr)
            return 1
        for f in changed:
            mod = match_file_to_module(f)
            matched.setdefault(mod, []).append(f)

    if not matched:
        parser.print_help()
        return 0

    return format_result(matched, args.json)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
