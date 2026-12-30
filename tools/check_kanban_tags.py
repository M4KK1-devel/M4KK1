#!/usr/bin/env python3
"""
M4KK1 4P1 - tools/check_kanban_tags.py
Description: Validator for the M4KK1 Week 3 Kanban tagging and L1-L5 claim-limit
             specification (docs/draft_pic/week3/7.jpg):
               1. Status tags ($-prefixed):
                  - mainline side  : $discussing, $code required, $assigned,
                                     $work in progress, $reviewing, $approved,
                                     $merged
                  - unexpected side: $fix required, $assigned, $work in progress,
                                     $reviewing, $merged
               2. Category tags (#-prefixed) across all 9 canonical categories
                  (docs, yafs, toolchain, applications, architects, sprach,
                   kernel, i18n, drivers):
                  - #mainline/<cat>-<desc_with_underscores>-<YYYYMMDD>
                  - #unexpected/<cat>-<desc_with_underscores>-[L1..L5]-<YYYYMMDD>
                    (L1..L5 difficulty tier is optional on unexpected items)
               3. Claim limits & tier policy:
                  - Maximum 2 active (non-$merged) claims per contributor per
                    L1-L5 difficulty tier.
                  - L5 tasks are reserved for core project maintainers.

Usage:
    python3 tools/check_kanban_tags.py --self-test
    python3 tools/check_kanban_tags.py --list
    python3 tools/check_kanban_tags.py --status "$work in progress" --side mainline
    python3 tools/check_kanban_tags.py --tag "#mainline/yafs-atomic_cow_tx-20261218"
    python3 tools/check_kanban_tags.py --claims-json kanban_board.json

Copyright (c) 2026 Yaku Makki
SPDX-License-Identifier: 4P1-Custom
"""

import argparse
import datetime
import json
import os
import re
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple

# Status tag sets defined by Week 3 draft 7.jpg (always prefixed with '$').
MAINLINE_STATUSES: Tuple[str, ...] = (
    "discussing",
    "code required",
    "assigned",
    "work in progress",
    "reviewing",
    "approved",
    "merged",
)

UNEXPECTED_STATUSES: Tuple[str, ...] = (
    "fix required",
    "assigned",
    "work in progress",
    "reviewing",
    "merged",
)

ALL_STATUSES = tuple(dict.fromkeys(MAINLINE_STATUSES + UNEXPECTED_STATUSES))

# Canonical 9 Kanban subsystem categories from Week 3 draft 7.jpg.
CATEGORIES: Tuple[str, ...] = (
    "docs",
    "yafs",
    "toolchain",
    "applications",
    "architects",
    "sprach",
    "kernel",
    "i18n",
    "drivers",
)

# Difficulty tiers (L1-L5) with policy descriptions and per-tier active cap.
DIFFICULTY_LEVELS: Dict[str, str] = {
    "L1": "Beginner-friendly PR (可作为初学者 PR)",
    "L2": "Scoped module fix or small enhancement",
    "L3": "Standard subsystem feature or bugfix",
    "L4": "Complex cross-module or low-level engineering",
    "L5": "Core maintainers only (仅项目核心成员认领)",
}

MAX_CLAIMS_PER_TIER = 2
DEFAULT_CORE_MAINTAINERS = {"@RealYakuMakki", "RealYakuMakki", "yakumakki"}

# Precompiled regexes enforcing exact category-tag grammar without whitespace.
_CAT_ALT = "|".join(CATEGORIES)
MAINLINE_TAG_RE = re.compile(
    rf"^#mainline/({_CAT_ALT})-([a-z0-9_]+)-(\d{{8}})$"
)
UNEXPECTED_TAG_RE = re.compile(
    rf"^#unexpected/({_CAT_ALT})-([a-z0-9_]+)(?:-(L[1-5]))?-(\d{{8}})$"
)


def is_valid_yyyymmdd(date_str: str) -> bool:
    """Return True if date_str represents a real YYYYMMDD calendar date."""
    if len(date_str) != 8 or not date_str.isdigit():
        return False
    year = int(date_str[0:4])
    month = int(date_str[4:6])
    day = int(date_str[6:8])
    try:
        datetime.date(year, month, day)
        return 2020 <= year <= 2100
    except ValueError:
        return False


def validate_status_tag(tag: str, side: Optional[str] = None) -> Tuple[bool, str]:
    """Validate a $-prefixed Kanban status tag, optionally scoped to a side."""
    raw = tag.strip()
    if not raw.startswith("$"):
        return False, f"Status tag '{raw}' must start with '$'."

    body = raw[1:].strip().lower()
    if side == "mainline":
        if body in MAINLINE_STATUSES:
            return True, f"OK: mainline status '${body}'"
        return (
            False,
            f"Status '${body}' is not valid for mainline side "
            f"(allowed: {', '.join('$' + s for s in MAINLINE_STATUSES)})",
        )
    if side == "unexpected":
        if body in UNEXPECTED_STATUSES:
            return True, f"OK: unexpected status '${body}'"
        return (
            False,
            f"Status '${body}' is not valid for unexpected side "
            f"(allowed: {', '.join('$' + s for s in UNEXPECTED_STATUSES)})",
        )
    if body in ALL_STATUSES:
        sides: List[str] = []
        if body in MAINLINE_STATUSES:
            sides.append("mainline")
        if body in UNEXPECTED_STATUSES:
            sides.append("unexpected")
        return True, f"OK: status '${body}' (valid on {'/'.join(sides)})"

    return (
        False,
        f"Unknown status tag '{raw}' "
        f"(allowed: {', '.join('$' + s for s in ALL_STATUSES)})",
    )


def parse_category_tag(tag: str) -> Tuple[bool, Dict[str, Optional[str]], str]:
    """Parse and validate a #mainline/... or #unexpected/... category tag."""
    raw = tag.strip()
    if not raw.startswith("#"):
        return False, {}, f"Category tag '{raw}' must start with '#'."

    # Reject spaces in descriptions explicitly per 7.jpg ('空格以 _ 代替').
    if " " in raw or "\t" in raw:
        return False, {}, f"Category tag '{raw}' must replace spaces with '_'."

    m_main = MAINLINE_TAG_RE.match(raw)
    if m_main:
        cat, desc, date_s = m_main.group(1), m_main.group(2), m_main.group(3)
        if not is_valid_yyyymmdd(date_s):
            return False, {}, f"Invalid date '{date_s}' in tag '{raw}'."
        info: Dict[str, Optional[str]] = {
            "side": "mainline",
            "category": cat,
            "desc": desc,
            "level": None,
            "date": date_s,
        }
        return True, info, f"OK: mainline tag ({cat}, {desc}, {date_s})"

    m_unexp = UNEXPECTED_TAG_RE.match(raw)
    if m_unexp:
        cat, desc, lvl, date_s = (
            m_unexp.group(1),
            m_unexp.group(2),
            m_unexp.group(3),
            m_unexp.group(4),
        )
        if not is_valid_yyyymmdd(date_s):
            return False, {}, f"Invalid date '{date_s}' in tag '{raw}'."
        info = {
            "side": "unexpected",
            "category": cat,
            "desc": desc,
            "level": lvl,
            "date": date_s,
        }
        lvl_str = f", {lvl}" if lvl else ""
        return True, info, f"OK: unexpected tag ({cat}, {desc}{lvl_str}, {date_s})"

    return (
        False,
        {},
        f"Category tag '{raw}' does not match "
        "'#mainline/<cat>-<desc>-<YYYYMMDD>' or "
        "'#unexpected/<cat>-<desc>-[L1..L5]-<YYYYMMDD>' "
        f"(categories: {', '.join(CATEGORIES)}).",
    )


def validate_claims(
    items: List[Dict[str, object]],
    core_maintainers: Optional[set] = None,
) -> Tuple[bool, List[str]]:
    """Validate Kanban board entries for tag grammar, L1-L5 max-2 cap, and L5 policy."""
    errors: List[str] = []
    cores = {c.lower() for c in (core_maintainers or DEFAULT_CORE_MAINTAINERS)}
    # Track active (non-$merged) claim counts keyed by (assignee_lower, level).
    counts: Dict[Tuple[str, str], int] = {}

    for idx, entry in enumerate(items):
        tag = str(entry.get("tag") or entry.get("category_tag") or "").strip()
        status = str(entry.get("status") or "").strip()
        assignee = str(entry.get("assignee") or "").strip()
        explicit_level = str(entry.get("level") or "").strip().upper()

        side: Optional[str] = None
        parsed_level: Optional[str] = None

        if tag:
            ok_t, info, msg_t = parse_category_tag(tag)
            if not ok_t:
                errors.append(f"item[{idx}]: {msg_t}")
            else:
                side = info.get("side")
                parsed_level = info.get("level")

        if status:
            ok_s, msg_s = validate_status_tag(status, side=side)
            if not ok_s:
                errors.append(f"item[{idx}]: {msg_s}")

        level = parsed_level or (explicit_level if explicit_level else None)
        if level and level not in DIFFICULTY_LEVELS:
            errors.append(f"item[{idx}]: invalid difficulty level '{level}' (expected L1..L5)")
            continue

        # Completed ($merged) items no longer occupy an active difficulty claim slot.
        is_merged = status.strip().lower() == "$merged"
        if assignee and level and not is_merged:
            key = (assignee.lower(), level)
            counts[key] = counts.get(key, 0) + 1
            if counts[key] > MAX_CLAIMS_PER_TIER:
                errors.append(
                    f"item[{idx}]: assignee '{assignee}' exceeds max "
                    f"{MAX_CLAIMS_PER_TIER} active claims in tier {level} "
                    f"(current: {counts[key]})"
                )
            # L5 items may only be claimed by core project maintainers (7.jpg).
            if level == "L5" and assignee.lower() not in cores:
                errors.append(
                    f"item[{idx}]: tier L5 is restricted to core maintainers "
                    f"(assignee '{assignee}' is not in core list)"
                )

    return len(errors) == 0, errors


def validate_github_event(event_path: str) -> Tuple[bool, List[str]]:
    """Inspect issue or PR labels from a GitHub Actions event JSON file."""
    msgs: List[str] = []
    try:
        with open(event_path, "r", encoding="utf-8") as fh:
            ev = json.load(fh)
    except (OSError, json.JSONDecodeError) as exc:
        return False, [f"Failed to read GitHub event JSON '{event_path}': {exc}"]

    obj = ev.get("issue") or ev.get("pull_request") or {}
    labels = [str(lb.get("name", "")).strip() for lb in (obj.get("labels") or [])]
    status_tags = [lb for lb in labels if lb.startswith("$")]
    cat_tags = [lb for lb in labels if lb.startswith("#")]

    if not status_tags and not cat_tags:
        return True, ["SKIP: no Kanban ($status / #category) labels on event"]

    ok_all = True
    detected_side: Optional[str] = None
    for ct in cat_tags:
        ok_t, info, msg_t = parse_category_tag(ct)
        msgs.append(f"[{'PASS' if ok_t else 'FAIL'}] {msg_t}")
        if ok_t:
            detected_side = info.get("side")
        else:
            ok_all = False

    for st in status_tags:
        ok_s, msg_s = validate_status_tag(st, side=detected_side)
        msgs.append(f"[{'PASS' if ok_s else 'FAIL'}] {msg_s}")
        if not ok_s:
            ok_all = False

    return ok_all, msgs


def print_spec(as_json: bool) -> int:
    """Print the Week 3 Kanban tagging & L1-L5 specification."""
    spec = {
        "mainline_statuses": [f"${s}" for s in MAINLINE_STATUSES],
        "unexpected_statuses": [f"${s}" for s in UNEXPECTED_STATUSES],
        "categories": list(CATEGORIES),
        "formats": {
            "mainline": "#mainline/<category>-<desc_with_underscores>-<YYYYMMDD>",
            "unexpected": "#unexpected/<category>-<desc_with_underscores>-[L1..L5]-<YYYYMMDD>",
        },
        "difficulty_levels": DIFFICULTY_LEVELS,
        "max_claims_per_tier": MAX_CLAIMS_PER_TIER,
    }
    if as_json:
        print(json.dumps(spec, indent=2, ensure_ascii=False))
        return 0

    print("=== M4KK1 Week 3 Kanban Tag Specification (7.jpg) ===")
    print("Mainline statuses  :", ", ".join(spec["mainline_statuses"]))
    print("Unexpected statuses:", ", ".join(spec["unexpected_statuses"]))
    print("Categories (9)     :", ", ".join(CATEGORIES))
    print("Mainline format    :", spec["formats"]["mainline"])
    print("Unexpected format  :", spec["formats"]["unexpected"])
    print(f"Max active claims  : {MAX_CLAIMS_PER_TIER} per contributor per L1-L5 tier")
    for lvl, desc in DIFFICULTY_LEVELS.items():
        print(f"  {lvl}: {desc}")
    return 0


def run_self_test() -> int:
    """Run comprehensive positive and negative unit tests for all Kanban rules."""
    failures: List[str] = []

    # 1. Status tags across mainline and unexpected sides.
    for s in MAINLINE_STATUSES:
        ok, _ = validate_status_tag(f"${s}", side="mainline")
        if not ok:
            failures.append(f"mainline status '${s}' rejected")
    for s in UNEXPECTED_STATUSES:
        ok, _ = validate_status_tag(f"${s}", side="unexpected")
        if not ok:
            failures.append(f"unexpected status '${s}' rejected")

    # Cross-side status mismatches must fail.
    if validate_status_tag("$fix required", side="mainline")[0]:
        failures.append("$fix required accepted on mainline")
    if validate_status_tag("$discussing", side="unexpected")[0]:
        failures.append("$discussing accepted on unexpected")
    if validate_status_tag("assigned", side="mainline")[0]:
        failures.append("missing '$' prefix accepted")

    # 2. All 9 categories on mainline and unexpected (with and without L1..L5).
    for cat in CATEGORIES:
        ok_m, info_m, _ = parse_category_tag(f"#mainline/{cat}-unit_check-20261218")
        if not ok_m or info_m.get("category") != cat:
            failures.append(f"valid mainline category '{cat}' rejected")
        ok_u, info_u, _ = parse_category_tag(f"#unexpected/{cat}-hotfix_case-L2-20261218")
        if not ok_u or info_u.get("level") != "L2":
            failures.append(f"valid unexpected category '{cat}' with L2 rejected")

    # Optional difficulty tier on unexpected tag must be accepted.
    ok_opt, info_opt, _ = parse_category_tag("#unexpected/docs-typo_fix-20261218")
    if not ok_opt or info_opt.get("level") is not None:
        failures.append("unexpected tag without optional level rejected")

    # Invalid category tags must fail (bad category, spaces, L6, invalid date).
    bad_tags = [
        "#mainline/unknown-test-20261218",
        "#mainline/kernel-has space-20261218",
        "#unexpected/kernel-bug-L6-20261218",
        "#unexpected/yafs-bad_date-L1-20260230",
        "mainline/docs-no_hash-20261218",
    ]
    for bt in bad_tags:
        if parse_category_tag(bt)[0]:
            failures.append(f"invalid category tag '{bt}' accepted")

    # 3. Claim limits: 2 active + 1 merged in L2 passes; 3 active in L2 fails.
    board_ok = [
        {"assignee": "@alice", "status": "$work in progress",
         "tag": "#unexpected/sprach-blur_glitch-L2-20261218"},
        {"assignee": "@alice", "status": "$assigned",
         "tag": "#unexpected/drivers-ata_timeout-L2-20261218"},
        {"assignee": "@alice", "status": "$merged",
         "tag": "#unexpected/docs-old_fix-L2-20261210"},
        {"assignee": "@RealYakuMakki", "status": "$work in progress",
         "tag": "#unexpected/kernel-tlb_shootdown-L5-20261218"},
    ]
    ok_c, errs_c = validate_claims(board_ok)
    if not ok_c:
        failures.append(f"valid board rejected: {errs_c}")

    board_over = board_ok + [
        {"assignee": "@alice", "status": "$reviewing",
         "tag": "#unexpected/yafs-cache_miss-L2-20261218"},
    ]
    ok_over, _ = validate_claims(board_over)
    if ok_over:
        failures.append("3 active claims in L2 unexpectedly passed")

    # 4. L5 core-maintainer restriction must block non-core contributor.
    board_l5_noncore = [
        {"assignee": "@newcomer", "status": "$assigned",
         "tag": "#unexpected/kernel-ring0_fault-L5-20261218"},
    ]
    if validate_claims(board_l5_noncore)[0]:
        failures.append("non-core L5 claim unexpectedly passed")

    if failures:
        for f in failures:
            print(f"[KANBAN SELF-TEST FAIL] {f}", file=sys.stderr)
        return 1

    print(
        "[KANBAN SELF-TEST PASS] Verified all 9 categories, mainline/unexpected "
        "$statuses, L1-L5 tags, max-2-per-tier cap, and L5 core-only rule."
    )
    return 0


def main(argv: List[str]) -> int:
    parser = argparse.ArgumentParser(
        description="M4KK1 Week 3 Kanban tag & L1-L5 claim validator (7.jpg)."
    )
    parser.add_argument("--list", action="store_true", help="Print Kanban tag spec.")
    parser.add_argument("--self-test", action="store_true", help="Run built-in unit tests.")
    parser.add_argument("--status", action="append", default=[], help="Validate $status tag(s).")
    parser.add_argument(
        "--side",
        choices=["mainline", "unexpected"],
        default=None,
        help="Optional Kanban side for --status validation.",
    )
    parser.add_argument("--tag", action="append", default=[], help="Validate #category tag(s).")
    parser.add_argument("--claims-json", default="", help="Validate JSON array of board items.")
    parser.add_argument("--event-path", default="", help="Validate GitHub Actions event JSON labels.")
    parser.add_argument("--json", action="store_true", help="Emit JSON output where supported.")

    args = parser.parse_args(argv)

    if args.list:
        return print_spec(args.json)

    if args.self_test:
        return run_self_test()

    ok_all = True
    ran_any = False

    for st in args.status:
        ran_any = True
        ok, msg = validate_status_tag(st, side=args.side)
        print(f"[{'PASS' if ok else 'FAIL'}] {msg}")
        if not ok:
            ok_all = False

    for tg in args.tag:
        ran_any = True
        ok, _, msg = parse_category_tag(tg)
        print(f"[{'PASS' if ok else 'FAIL'}] {msg}")
        if not ok:
            ok_all = False

    if args.claims_json:
        ran_any = True
        try:
            data = json.loads(Path(args.claims_json).read_text(encoding="utf-8"))
            if not isinstance(data, list):
                raise ValueError("JSON root must be a list of board items")
            ok, errs = validate_claims(data)
            if ok:
                print(f"[PASS] claims-json: {len(data)} item(s) valid")
            else:
                for e in errs:
                    print(f"[FAIL] {e}")
                ok_all = False
        except (OSError, ValueError, json.JSONDecodeError) as exc:
            print(f"[FAIL] claims-json: {exc}")
            ok_all = False

    event_path = args.event_path or (
        os.environ.get("GITHUB_EVENT_PATH", "") if not ran_any else ""
    )
    if args.event_path or (event_path and os.path.isfile(event_path)):
        ran_any = True
        ok, msgs = validate_github_event(event_path)
        for m in msgs:
            print(m)
        if not ok:
            ok_all = False

    if not ran_any:
        parser.print_help()
        return 0

    return 0 if ok_all else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
