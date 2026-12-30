#!/usr/bin/env python3
"""
M4KK1 4P1 - tools/check_pr_gates.py
Description: Automated Pull Request quality gate enforcing the Week 2 PR
             workflow (docs/draft_pic/week2/2.jpg & CONTRIBUTING.md):
               1. Branch naming: feature/[module]_[change] (via checkout_maintainer.py)
               2. Comment ratio >= 10% across changed C/H/Py/Sh source files
               3. Module maintainer lookup & PR @mention verification
               4. Conventional Commits, Signed-off-by (DCO), and AI-assisted
                  code disclosure check
               5. Static security & syntax checks (zero musr_strcpy/sprintf(,
                  py_compile, bash -n)
               6. Architecture purity gate (tools/testing/host/check_arch_purity.sh)

Usage:
    python3 tools/check_pr_gates.py --self-test --run-arch-check
    python3 tools/check_pr_gates.py --pr --base ahead --branch feature/gui_fix \\
        --event-path "$GITHUB_EVENT_PATH" --run-arch-check
    python3 tools/check_pr_gates.py --files usr/src/cmd/ccf.c tools/check_pr_gates.py

Copyright (c) 2026 Yaku Makki
SPDX-License-Identifier: 4P1-Custom
"""

import argparse
import json
import os
import py_compile
import re
import subprocess
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple

# Resolve repository and tools directories so checkout_maintainer can be imported
# regardless of the caller's current working directory.
REPO_ROOT = Path(__file__).resolve().parent.parent
TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import checkout_maintainer as cm  # noqa: E402

# Conventional Commits header grammar per CONTRIBUTING.md §3.2.
CONVENTIONAL_RE = re.compile(
    r"^(feat|fix|refactor|docs|test|perf|style|chore|build|ci)"
    r"(\([a-z0-9_./-]+\))?!?: .+"
)

# Accepted headings/phrases for mandatory AI-assisted code disclosure (2.jpg §3.2).
AI_DISCLOSURE_PATTERNS = [
    re.compile(r"AI\s*辅助编写声明", re.IGNORECASE),
    re.compile(r"是否使用\s*AI", re.IGNORECASE),
    re.compile(r"AI[\s_-]*disclosure", re.IGNORECASE),
    re.compile(r"AI[\s_-]*assisted", re.IGNORECASE),
    re.compile(r"(no|without)\s+AI\b", re.IGNORECASE),
    re.compile(r"未使用\s*AI", re.IGNORECASE),
    re.compile(r"AI\s*编写", re.IGNORECASE),
]

# Third-party vendored trees excluded from style/comment/security audits.
EXCLUDED_PATH_PARTS = (
    "pcc-20220331/",
    "make-4.4.1/",
    "repos/",
    "docs/draft_pic/",
)

# Auto-generated C/H outputs (xxd ELF arrays, icon bitmaps, version stamp).
GENERATED_SUFFIXES = (
    "_elf.c",
    "icons_data.c",
    "m4k_version.h",
)

# Source extensions subject to the >= 10% comment ratio gate.
SOURCE_EXTS = {".c", ".h", ".py", ".sh"}
# Branches exempt from feature/[module]_[change] naming on push events.
PROTECTED_BRANCHES = {"main", "ahead", "legacy"}


def is_excluded_source(path: str) -> bool:
    """Return True if path is vendored third-party or auto-generated code."""
    norm = cm.normalize_path(path)
    for part in EXCLUDED_PATH_PARTS:
        if part in norm:
            return True
    for suf in GENERATED_SUFFIXES:
        if norm.endswith(suf):
            return True
    return False


def count_c_comment_lines(text: str) -> Tuple[int, int]:
    """Count (comment_lines, non_empty_lines) for C/H source text."""
    non_empty = 0
    comment_lines = 0
    in_block = False

    for raw in text.splitlines():
        line = raw.strip()
        if not line:
            continue
        non_empty += 1
        has_comment = False
        i = 0
        n = len(line)
        in_str = ""

        if in_block:
            has_comment = True

        while i < n:
            ch = line[i]
            nxt = line[i + 1] if i + 1 < n else ""
            # Inside a multi-line /* ... */ block: advance until closing delimiter.
            if in_block:
                if ch == "*" and nxt == "/":
                    in_block = False
                    i += 2
                    continue
                i += 1
                continue
            # Inside a C string or char literal: ignore comment tokens and escapes.
            if in_str:
                if ch == "\\" and i + 1 < n:
                    i += 2
                    continue
                if ch == in_str:
                    in_str = ""
                i += 1
                continue
            # Enter string/char literal state.
            if ch in ('"', "'"):
                in_str = ch
                i += 1
                continue
            # Single-line // comment consumes the rest of the line.
            if ch == "/" and nxt == "/":
                has_comment = True
                break
            # Multi-line /* comment begins here and may span future lines.
            if ch == "/" and nxt == "*":
                has_comment = True
                in_block = True
                i += 2
                continue
            i += 1

        if has_comment:
            comment_lines += 1

    return comment_lines, non_empty


def count_hash_comment_lines(text: str, allow_docstrings: bool) -> Tuple[int, int]:
    """Count (comment_lines, non_empty_lines) for Python or Shell text."""
    non_empty = 0
    comment_lines = 0
    in_doc = ""

    for raw in text.splitlines():
        line = raw.strip()
        if not line:
            continue
        non_empty += 1

        if allow_docstrings and in_doc:
            comment_lines += 1
            if in_doc in line:
                in_doc = ""
            continue

        if line.startswith("#"):
            comment_lines += 1
            continue

        if allow_docstrings:
            for quote in ('"""', "'''"):
                if line.startswith(quote):
                    comment_lines += 1
                    rest = line[3:]
                    if quote not in rest:
                        in_doc = quote
                    break
            else:
                # Check for inline '#' outside quotes
                in_q = ""
                for idx, ch in enumerate(line):
                    if in_q:
                        if ch == "\\" and idx + 1 < len(line):
                            continue
                        if ch == in_q:
                            in_q = ""
                    elif ch in ('"', "'"):
                        in_q = ch
                    elif ch == "#":
                        comment_lines += 1
                        break
        else:
            # Shell inline '#'
            in_q = ""
            for ch in line:
                if in_q:
                    if ch == in_q:
                        in_q = ""
                elif ch in ('"', "'"):
                    in_q = ch
                elif ch == "#":
                    comment_lines += 1
                    break

    return comment_lines, non_empty


def compute_comment_ratio(file_path: Path) -> Tuple[int, int, float]:
    """Compute (comment_lines, non_empty_lines, ratio) for a source file."""
    text = file_path.read_text(encoding="utf-8", errors="replace")
    ext = file_path.suffix.lower()
    if ext in (".c", ".h"):
        c_lines, total = count_c_comment_lines(text)
    elif ext == ".py":
        c_lines, total = count_hash_comment_lines(text, allow_docstrings=True)
    else:
        c_lines, total = count_hash_comment_lines(text, allow_docstrings=False)
    ratio = (c_lines / total) if total > 0 else 1.0
    return c_lines, total, ratio


def check_c_static_safety(file_path: Path) -> List[str]:
    """Verify changed C file contains no musr_strcpy or sprintf( call sites."""
    issues: List[str] = []
    if file_path.suffix.lower() != ".c":
        return issues
    norm = cm.normalize_path(str(file_path))
    if is_excluded_source(norm) or file_path.name == "stdio.c":
        return issues

    text = file_path.read_text(encoding="utf-8", errors="replace")
    for lineno, raw in enumerate(text.splitlines(), start=1):
        stripped = raw.strip()
        if stripped.startswith(("/*", "*", "//")):
            continue
        if "musr_strcpy(" in raw and "musr_strncpy(" not in raw:
            issues.append(f"{norm}:{lineno}: forbidden musr_strcpy() call")
        if "sprintf(" in raw and "snprintf(" not in raw and "vsprintf(" not in raw:
            issues.append(f"{norm}:{lineno}: forbidden sprintf() call")
    return issues


def check_branch_gate(branch: str, is_pr: bool, base_branch: str) -> Tuple[bool, str]:
    """Validate branch naming rules per Week 2 Page 2."""
    b = branch.strip()
    if not b:
        return True, "SKIP: no branch name provided"
    if not is_pr and b in PROTECTED_BRANCHES:
        return True, f"OK: protected branch '{b}' (push/dispatch event)"
    if is_pr and b == "ahead" and base_branch == "main":
        return True, "OK: release integration PR (ahead -> main)"
    ok, msg = cm.check_branch_name(b)
    return ok, msg


def check_conventional_title(title: str) -> Tuple[bool, str]:
    """Validate Conventional Commits format on PR title or commit subject."""
    t = title.strip()
    if not t:
        return False, "FAIL: empty PR title / commit subject"
    if t.startswith("Merge "):
        return True, f"OK: merge commit '{t}'"
    if CONVENTIONAL_RE.match(t):
        return True, f"OK: Conventional Commit title '{t}'"
    return (
        False,
        f"FAIL: title '{t}' does not match Conventional Commits "
        "(<type>(<scope>): <subject>)",
    )


def check_pr_body_metadata(
    body: str,
    required_maintainers: List[str],
    require_signoff: bool = True,
) -> List[Tuple[str, bool, str]]:
    """Verify PR description contains maintainer @mentions, AI disclosure & Sign-off."""
    results: List[Tuple[str, bool, str]] = []
    text = body or ""

    # 1. Maintainer @mention check
    mentioned = [m for m in required_maintainers if m.lower() in text.lower()]
    lead_mentioned = cm.PROJECT_LEAD.lower() in text.lower()
    if mentioned or lead_mentioned:
        results.append((
            "pr-maintainers",
            True,
            f"OK: PR mentions {', '.join(mentioned or [cm.PROJECT_LEAD])}",
        ))
    else:
        suggest = " ".join(required_maintainers) if required_maintainers else cm.PROJECT_LEAD
        results.append((
            "pr-maintainers",
            False,
            f"FAIL: PR body must @mention module maintainers (suggested: {suggest})",
        ))

    # 2. AI-assisted code disclosure check (Week 2 Page 2 §3.2)
    ai_ok = any(pat.search(text) for pat in AI_DISCLOSURE_PATTERNS)
    if ai_ok:
        results.append(("pr-ai-disclosure", True, "OK: AI-assisted disclosure present"))
    else:
        results.append((
            "pr-ai-disclosure",
            False,
            "FAIL: PR body missing AI-assisted code disclosure "
            "(include 'AI 辅助编写声明' / 'AI Disclosure')",
        ))

    # 3. Signed-off-by DCO trailer check (Week 2 Page 2 §3.1)
    if require_signoff:
        has_signoff = bool(re.search(r"Signed-off-by:\s*.+<.+>", text, re.IGNORECASE))
        if has_signoff:
            results.append(("pr-signoff", True, "OK: Signed-off-by trailer present"))
        else:
            results.append((
                "pr-signoff",
                False,
                "FAIL: PR body missing 'Signed-off-by: Name <email>' trailer",
            ))

    return results


def run_arch_purity_gate() -> Tuple[bool, str]:
    """Run tools/testing/host/check_arch_purity.sh from repo root."""
    script = REPO_ROOT / "tools" / "testing" / "host" / "check_arch_purity.sh"
    if not script.is_file():
        return False, f"FAIL: arch purity script not found at {script}"
    res = subprocess.run(
        ["bash", str(script)],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        check=False,
    )
    out = (res.stdout + "\n" + res.stderr).strip().splitlines()
    tail = out[-1] if out else f"exit={res.returncode}"
    return res.returncode == 0, tail


def get_changed_files_for_base(base_ref: str) -> List[str]:
    """Return repository-relative changed files against base_ref (or working tree)."""
    if base_ref:
        # Try origin/<base_ref> first in shallow/CI checkouts, fallback to <base_ref>
        for ref in (f"origin/{base_ref}", base_ref):
            res = subprocess.run(
                ["git", "-c", "core.quotepath=false", "diff", "--name-only", f"{ref}...HEAD"],
                cwd=str(REPO_ROOT),
                capture_output=True,
                text=True,
                check=False,
            )
            if res.returncode == 0:
                files = [cm.normalize_path(x) for x in res.stdout.splitlines() if x.strip()]
                if files:
                    return sorted(set(files))
    return cm.collect_git_diff_files("")


def run_self_test() -> int:
    """Verify all PR gate validators with deterministic positive/negative cases."""
    failures: List[str] = []

    # 1. Branch naming: accept feature/<mod>_<desc> and ahead->main, reject raw names.
    ok, _ = check_branch_gate("feature/gui_rendered_pipe_fix", True, "ahead")
    if not ok:
        failures.append("valid feature branch rejected")
    ok, _ = check_branch_gate("ahead", True, "main")
    if not ok:
        failures.append("ahead -> main release PR rejected")
    ok, _ = check_branch_gate("bad_branch_name", True, "ahead")
    if ok:
        failures.append("invalid PR branch accepted")

    # 2. Comment ratio parser: verify both C block comments and Python docstrings/# lines.
    c_sample = "/* header */\nint main(void) {\n    /* body */\n    return 0;\n}\n"
    c_cnt, c_tot = count_c_comment_lines(c_sample)
    if c_cnt != 2 or c_tot != 5:
        failures.append(f"C comment count mismatch: {c_cnt}/{c_tot}")

    py_sample = '"""doc"""\n# comment\nx = 1\ny = 2\n'
    p_cnt, p_tot = count_hash_comment_lines(py_sample, allow_docstrings=True)
    if p_cnt != 2 or p_tot != 4:
        failures.append(f"Py comment count mismatch: {p_cnt}/{p_tot}")

    # 3. Conventional commits: accept typed headers, reject freeform titles.
    ok, _ = check_conventional_title("feat(gui): add Week 2 global menubar")
    if not ok:
        failures.append("valid conventional title rejected")
    ok, _ = check_conventional_title("update stuff")
    if ok:
        failures.append("invalid title accepted")

    # 4. PR metadata: verify maintainer @mention, AI disclosure, and Signed-off-by.
    good_body = (
        "## AI 辅助编写声明\n- 是否使用 AI 辅助：否\n"
        "Maintainers: @RealYakuMakki @m4kk1-gui-reviewer @m4kk1-compositor-reviewer\n"
        "Signed-off-by: Test User <test@m4kk1.org>\n"
    )
    res_good = check_pr_body_metadata(good_body, ["@RealYakuMakki", "@m4kk1-gui-reviewer"])
    if not all(ok for _, ok, _ in res_good):
        failures.append(f"valid PR body failed: {res_good}")

    res_bad = check_pr_body_metadata("just a short note", ["@RealYakuMakki"])
    if any(ok for _, ok, _ in res_bad):
        failures.append(f"invalid PR body unexpectedly passed: {res_bad}")

    # 5. Dogfood: ensure check_pr_gates.py itself satisfies the >= 10% comment gate.
    own_c, own_t, own_r = compute_comment_ratio(Path(__file__).resolve())
    if own_r < 0.10:
        failures.append(f"check_pr_gates.py own comment ratio too low: {own_r:.1%}")

    # 6. Dogfood: ensure checkout_maintainer.py exists and satisfies >= 10% comments.
    cm_path = TOOLS_DIR / "checkout_maintainer.py"
    if not cm_path.is_file():
        failures.append("tools/checkout_maintainer.py missing")
    else:
        _, _, cm_r = compute_comment_ratio(cm_path)
        if cm_r < 0.10:
            failures.append(f"checkout_maintainer.py comment ratio too low: {cm_r:.1%}")

    if failures:
        for f in failures:
            print(f"[SELF-TEST FAIL] {f}", file=sys.stderr)
        return 1
    print(
        f"[SELF-TEST PASS] All PR gate validators verified "
        f"(check_pr_gates.py comment ratio: {own_c}/{own_t} = {own_r:.1%})"
    )
    return 0


def main(argv: List[str]) -> int:
    parser = argparse.ArgumentParser(
        description="M4KK1 Week 2 Automated PR Quality Gates (2.jpg / CONTRIBUTING.md)."
    )
    parser.add_argument("--pr", action="store_true", help="Enforce strict Pull Request gates.")
    parser.add_argument("--base", default="ahead", help="Base branch for git diff (default: ahead).")
    parser.add_argument("--branch", default="", help="Head branch name to validate.")
    parser.add_argument("--title", default="", help="PR title or commit subject to validate.")
    parser.add_argument("--pr-body", default="", help="PR description text to validate.")
    parser.add_argument(
        "--event-path",
        default="",
        help="Path to GitHub Actions event JSON ($GITHUB_EVENT_PATH).",
    )
    parser.add_argument(
        "--files",
        nargs="+",
        default=None,
        help="Explicit list of repository-relative files to check instead of git diff.",
    )
    parser.add_argument(
        "--min-comment-ratio",
        type=float,
        default=0.10,
        help="Minimum aggregate comment ratio for changed source files (default: 0.10).",
    )
    parser.add_argument(
        "--run-arch-check",
        action="store_true",
        help="Also run tools/testing/host/check_arch_purity.sh (make check-arch).",
    )
    parser.add_argument(
        "--self-test",
        action="store_true",
        help="Run built-in unit self-tests for all PR gate checks.",
    )

    args = parser.parse_args(argv)
    overall_ok = True

    if args.self_test:
        if run_self_test() != 0:
            overall_ok = False
        if args.run_arch_check:
            ok, msg = run_arch_purity_gate()
            print(f"[{'PASS' if ok else 'FAIL'}] arch-purity: {msg}")
            if not ok:
                overall_ok = False
        return 0 if overall_ok else 1

    # Load PR metadata from GitHub event JSON when provided
    branch = args.branch or os.environ.get("GITHUB_HEAD_REF", "")
    base_branch = args.base or os.environ.get("GITHUB_BASE_REF", "ahead")
    title = args.title
    body = args.pr_body
    is_pr = args.pr or (os.environ.get("GITHUB_EVENT_NAME") == "pull_request")

    event_path = args.event_path or os.environ.get("GITHUB_EVENT_PATH", "")
    if event_path and os.path.isfile(event_path):
        try:
            with open(event_path, "r", encoding="utf-8") as fh:
                ev = json.load(fh)
            pr = ev.get("pull_request") or {}
            if pr:
                is_pr = True
                branch = branch or (pr.get("head") or {}).get("ref", "")
                base_branch = (pr.get("base") or {}).get("ref", base_branch)
                title = title or pr.get("title", "")
                body = body or pr.get("body") or ""
        except (OSError, json.JSONDecodeError) as exc:
            print(f"[WARN] Could not parse event JSON '{event_path}': {exc}")

    if not branch:
        res = subprocess.run(
            ["git", "rev-parse", "--abbrev-ref", "HEAD"],
            cwd=str(REPO_ROOT),
            capture_output=True,
            text=True,
            check=False,
        )
        if res.returncode == 0:
            branch = res.stdout.strip()

    # Gate 1: Branch naming
    ok, msg = check_branch_gate(branch, is_pr, base_branch)
    print(f"[{'PASS' if ok else 'FAIL'}] branch-name: {msg}")
    if not ok:
        overall_ok = False

    # Collect changed files
    if args.files is not None:
        files = [cm.normalize_path(f) for f in args.files]
    else:
        files = get_changed_files_for_base(base_branch if is_pr else "")

    # Gate 2: Module maintainer mapping via checkout_maintainer.py
    matched: Dict[str, List[str]] = {}
    for f in files:
        mod = cm.match_file_to_module(f)
        matched.setdefault(mod, []).append(f)

    required_maintainers: List[str] = []
    for mod in matched:
        for m in cm.MODULES[mod]["maintainers"]:  # type: ignore[index]
            if m not in required_maintainers:
                required_maintainers.append(m)

    if matched:
        mod_list = ", ".join(sorted(matched.keys()))
        print(
            f"[PASS] maintainers: mapped {len(files)} file(s) -> [{mod_list}] "
            f"({' '.join(required_maintainers)})"
        )
    else:
        print("[PASS] maintainers: no changed files to map")

    # Gate 3: Comment ratio >= 10% + static security & syntax checks
    total_comment_lines = 0
    total_non_empty = 0
    checked_sources = 0
    safety_issues: List[str] = []
    syntax_issues: List[str] = []

    for rel in files:
        full = REPO_ROOT / rel
        if not full.is_file() or is_excluded_source(rel):
            continue
        ext = full.suffix.lower()
        if ext in SOURCE_EXTS:
            c_lines, n_lines, ratio = compute_comment_ratio(full)
            total_comment_lines += c_lines
            total_non_empty += n_lines
            checked_sources += 1
            if ratio < args.min_comment_ratio:
                print(
                    f"  [INFO] {rel}: comment ratio {ratio:.1%} "
                    f"({c_lines}/{n_lines}) < {args.min_comment_ratio:.0%}"
                )
        safety_issues.extend(check_c_static_safety(full))
        if ext == ".py":
            try:
                py_compile.compile(str(full), doraise=True)
            except py_compile.PyCompileError as exc:
                syntax_issues.append(f"{rel}: {exc}")
        elif ext == ".sh":
            r = subprocess.run(
                ["bash", "-n", str(full)],
                capture_output=True,
                text=True,
                check=False,
            )
            if r.returncode != 0:
                syntax_issues.append(f"{rel}: {r.stderr.strip()}")

    if checked_sources > 0 and total_non_empty > 0:
        agg_ratio = total_comment_lines / total_non_empty
        ok = agg_ratio >= args.min_comment_ratio
        print(
            f"[{'PASS' if ok else 'FAIL'}] comment-ratio: {agg_ratio:.1%} "
            f"({total_comment_lines}/{total_non_empty} lines across {checked_sources} file(s); "
            f"min {args.min_comment_ratio:.0%})"
        )
        if not ok:
            overall_ok = False
    else:
        print("[PASS] comment-ratio: no eligible source files changed")

    if safety_issues:
        for iss in safety_issues:
            print(f"[FAIL] static-safety: {iss}")
        overall_ok = False
    else:
        print("[PASS] static-safety: zero musr_strcpy/sprintf( violations")

    if syntax_issues:
        for iss in syntax_issues:
            print(f"[FAIL] script-syntax: {iss}")
        overall_ok = False
    else:
        print("[PASS] script-syntax: all changed .py/.sh files valid")

    # Gate 4: PR title, AI disclosure, Sign-off, and maintainer mentions
    if is_pr or title:
        if not title:
            r = subprocess.run(
                ["git", "log", "-1", "--format=%s"],
                cwd=str(REPO_ROOT),
                capture_output=True,
                text=True,
                check=False,
            )
            title = r.stdout.strip() if r.returncode == 0 else ""
        ok, msg = check_conventional_title(title)
        print(f"[{'PASS' if ok else 'FAIL'}] conventional-commit: {msg}")
        if not ok:
            overall_ok = False

    if is_pr or body:
        for name, ok, msg in check_pr_body_metadata(body, required_maintainers):
            print(f"[{'PASS' if ok else 'FAIL'}] {name}: {msg}")
            if not ok:
                overall_ok = False

    # Gate 5: Architecture purity (make check-arch)
    if args.run_arch_check:
        ok, msg = run_arch_purity_gate()
        print(f"[{'PASS' if ok else 'FAIL'}] arch-purity: {msg}")
        if not ok:
            overall_ok = False

    print(f"=== PR GATES SUMMARY: {'PASS' if overall_ok else 'FAIL'} ===")
    return 0 if overall_ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
