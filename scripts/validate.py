#!/usr/bin/env python3
"""Check every solution listed in solutions/summary.csv with the RobinX validator.

For each row, runs `RobinX -i INSTANCE -s SOLUTION`, reads the final "Objective:" line
(infeasibility, then objective) and compares it with the values in summary.csv and with the
validator output archived next to the solution (SOLUTION.robinx.txt). The instance files are
looked up by name anywhere under --instances (for example a folder with the 45 ITC2021
instances and the 518 additional instances, as downloaded from the official site).

Usage:
  scripts/validate.py --robinx validator/bin/RobinX --instances INSTANCES_DIR
  scripts/validate.py ... --write-output   # rewrite the archived outputs
Exit code 0 when every value agrees.
"""
import argparse
import csv
import hashlib
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OBJ = re.compile(r"Objective:\s+(\d+)\s+(\d+)")


def parse(text):
    m = OBJ.findall(text)
    return (int(m[-1][0]), int(m[-1][1])) if m else None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--robinx", required=True, help="compiled RobinX validator (scripts/build_robinx.sh)")
    ap.add_argument("--instances", required=True, help="folder searched recursively for INSTANCE.xml")
    ap.add_argument("--summary", default=os.path.join(ROOT, "solutions", "summary.csv"))
    ap.add_argument("--write-output", action="store_true", help="write SOLUTION.robinx.txt")
    a = ap.parse_args()

    files = {}
    for d, _, names in os.walk(a.instances):
        for n in names:
            if n.endswith(".xml"):
                files.setdefault(n[:-4], os.path.join(d, n))

    bad = 0
    with open(a.summary) as f:
        rows = list(csv.DictReader(f))
    for r in rows:
        sol = os.path.join(ROOT, r["file"])
        inst = files.get(r["instance"])
        if inst is None:
            print(f"MISSING INSTANCE {r['instance']}")
            bad += 1
            continue
        with open(sol, "rb") as g:
            if hashlib.sha256(g.read()).hexdigest() != r["sha256"]:
                print(f"SHA-256 MISMATCH {r['file']}")
                bad += 1
        p = subprocess.run([a.robinx, "-i", inst, "-s", sol], capture_output=True, text=True, timeout=600)
        got = parse(p.stdout)
        want = (int(r["infeasibility"]), int(r["objective"]))
        out_path = sol[:-4] + ".robinx.txt"
        if a.write_output:
            with open(out_path, "w") as g:
                g.write(p.stdout)
        elif os.path.exists(out_path):
            with open(out_path) as g:
                if parse(g.read()) != got:
                    print(f"ARCHIVED OUTPUT DIFFERS {out_path}")
                    bad += 1
        status = "ok" if got == want else "DIFFERENT"
        if got != want:
            bad += 1
        print(f"{status:9} {r['set']:14} {r['solver']:16} {r['selection']:9} {r['instance']:24} "
              f"robinx {got} summary {want}")
    print(f"{len(rows)} solutions, {bad} problems")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
