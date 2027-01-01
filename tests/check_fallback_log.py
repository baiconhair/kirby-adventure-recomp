#!/usr/bin/env python3
"""Validate NESRECOMP_FALLBACK_LOG JSONL output against a known-entry allowlist."""

import argparse
import json
import sys


def parse_allowlist(path):
    exact = set()
    any_bank = set()
    with open(path, "r", encoding="utf-8") as fp:
        for lineno, raw in enumerate(fp, 1):
            line = raw.split("#", 1)[0].strip()
            if not line:
                continue
            parts = line.split()
            if len(parts) != 2:
                raise ValueError(f"{path}:{lineno}: expected '<bank|ANY> <$ADDR>', got {line!r}")
            bank_tok, addr_tok = parts
            addr = addr_tok.upper()
            if not addr.startswith("$"):
                addr = f"${addr}"
            addr_val = int(addr[1:], 16)
            addr_norm = f"${addr_val:04X}"
            if bank_tok.upper() == "ANY":
                any_bank.add(addr_norm)
            else:
                exact.add((int(bank_tok), addr_norm))
    return exact, any_bank


def parse_fallback_log(path):
    totals = {}
    session_end = None
    with open(path, "r", encoding="utf-8") as fp:
        for raw in fp:
            line = raw.strip()
            if not line:
                continue
            ev = json.loads(line)
            if ev.get("event") in ("sample", "session_end"):
                if ev.get("event") == "session_end":
                    session_end = ev
                for ent in ev.get("entries", []):
                    key = (int(ent["bank"]), str(ent["entry"]).upper())
                    calls = int(ent.get("total_calls", ent.get("calls", 0)))
                    instrs = int(ent.get("total_instrs", ent.get("instrs", 0)))
                    prev = totals.get(key, (0, 0))
                    if instrs >= prev[1]:
                        totals[key] = (calls, instrs)
    return session_end, totals


def is_allowed(bank, addr, exact, any_bank):
    return addr in any_bank or (bank, addr) in exact


def main():
    parser = argparse.ArgumentParser(
        description="Audit NESRECOMP_FALLBACK_LOG JSONL against an allowlist."
    )
    parser.add_argument("log_path", help="Path to JSONL log written by NESRECOMP_FALLBACK_LOG")
    parser.add_argument("allowlist_path", help="Path to allowlist file")
    parser.add_argument(
        "--report-only",
        action="store_true",
        help="Print summary and unexpected entries without failing on allowlist mismatches",
    )
    args = parser.parse_args()

    exact, any_bank = parse_allowlist(args.allowlist_path)
    session_end, totals = parse_fallback_log(args.log_path)

    errors = []
    if session_end is None:
        errors.append("missing session_end event in fallback log")
    else:
        for field in (
            "total_watchdog_trips",
            "total_declines",
            "total_policy_traps",
            "total_dispatch_misses",
        ):
            val = int(session_end.get(field, 0))
            if val != 0:
                errors.append(f"{field}={val} (expected 0)")

    unexpected = []
    ram_instrs = 0
    vm_instrs = 0
    other_instrs = 0
    seen_exact = set()

    for (bank, addr), (calls, instrs) in sorted(totals.items()):
        addr_val = int(addr[1:], 16)
        if addr_val < 0x2000 or (0x6000 <= addr_val < 0x8000):
            ram_instrs += instrs
        elif bank == 31 and 0xCF2E <= addr_val <= 0xD580:
            vm_instrs += instrs
        else:
            other_instrs += instrs

        if (bank, addr) in exact:
            seen_exact.add((bank, addr))
        if not is_allowed(bank, addr, exact, any_bank):
            unexpected.append((bank, addr, calls, instrs))

    total_instrs = int(session_end.get("total_instrs", 0)) if session_end else sum(i for _, i in totals.values())
    total_runs = int(session_end.get("total_runs", 0)) if session_end else sum(c for c, _ in totals.values())
    print(
        f"Fallback summary: total_instrs={total_instrs} total_runs={total_runs} "
        f"entries={len(totals)} (ram={ram_instrs}, b31_vm={vm_instrs}, other={other_instrs})"
    )

    if unexpected:
        print(f"Unexpected interpreter entries ({len(unexpected)}):")
        for bank, addr, calls, instrs in sorted(unexpected, key=lambda x: -x[3]):
            print(f"  bank={bank:2d} entry={addr} calls={calls} instrs={instrs}")
        if not args.report_only:
            errors.append(f"{len(unexpected)} unexpected interpreter entry(ies) outside allowlist")

    missing_from_run = sorted(exact - seen_exact)
    if missing_from_run:
        print(f"Allowlisted entries not seen in this run ({len(missing_from_run)}):")
        for bank, addr in missing_from_run:
            print(f"  bank={bank:2d} entry={addr}")

    if errors:
        for err in errors:
            print(f"FAIL: {err}", file=sys.stderr)
        return 1

    print("PASS: fallback log audit clean.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
