#!/usr/bin/env python3
"""Instance features computed from the instance file only.

Each hard constraint is classified by what its cost depends on:
  pattern  only the home/away pattern of the teams (CA1, BR1, BR2, FA2, and CA2/CA3/CA4 counted
           against all opponents with venue H or A)
  pairing  only which pairs meet in which slot, not the venue (CA2/CA3 in mode HA, CA4 whose
           counted games include both venues of every pair, SE1)
  game     both (GA1 and everything else)
The same classes decide how tools/cpsat_model.py writes each constraint. The features may be
used to configure the solver automatically (ITC2021 rule 11), never to recognise an instance.

Usage:
    features.py INSTANCE.xml [...] [--out features.csv]
"""
import argparse
import csv
import os
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check  # noqa: E402

KINDS = ("CA1", "CA2", "CA3", "CA4", "GA1", "BR1", "BR2", "FA2", "SE1")


def dependency(el, n):
    tag, ints = el.tag, check.ints
    if tag in ("CA1", "BR1", "BR2", "FA2"):
        return "pattern"
    if tag == "SE1":
        return "pairing"
    if tag in ("CA2", "CA3"):
        T2, mode = set(ints(el.get("teams2"))), el.get("mode1")
        if mode == "HA":
            return "pairing"
        if all(T2 >= set(range(n)) - {t} for t in ints(el.get("teams1"))):
            return "pattern"
        return "game"
    if tag == "CA4":
        T1, T2, mode = set(ints(el.get("teams1"))), set(ints(el.get("teams2"))), el.get("mode1")
        if T2 == set(range(n)) and mode in ("H", "A"):
            return "pattern"
        if mode == "HA" or T1 == T2:
            return "pairing"
        return "game"
    return "game"


def features(inst):
    n, S = inst["n"], inst["S"]
    f = {"instance": inst["name"], "teams": n, "slots": S, "phased": int(inst["phased"])}
    hard = [el for el in inst["cons"] if el.get("type") == "HARD"]
    soft = [el for el in inst["cons"] if el.get("type") != "HARD"]
    hk, sk = Counter(el.tag for el in hard), Counter(el.tag for el in soft)
    for k in KINDS:
        f[f"hard_{k}"] = hk[k]
        f[f"soft_{k}"] = sk[k]
    f["hard_total"], f["soft_total"] = len(hard), len(soft)
    dep = Counter(dependency(el, n) for el in hard)
    for d in ("pattern", "pairing", "game"):
        f[f"hard_{d}"] = dep[d]
        f[f"hard_{d}_share"] = round(dep[d] / len(hard), 4) if hard else 0.0
    br2 = [el for el in hard if el.tag == "BR2"]
    # allowed breaks over the possible ones (team x slot >= 1) of the tightest hard BR2
    ratios = [int(el.get("intp")) / max(1, len(check.ints(el.get("teams"))) *
                                        len([s for s in check.ints(el.get("slots")) if s >= 1])) for el in br2]
    f["br2_hard_ratio"] = round(min(ratios), 4) if ratios else ""
    groups = {frozenset(check.ints(el.get("teams1"))) for el in hard if el.tag in ("CA2", "CA4")
              and set(check.ints(el.get("teams1"))) == set(check.ints(el.get("teams2")))
              and 3 <= len(check.ints(el.get("teams1"))) < n}
    f["hard_groups"] = len(groups)
    return f


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("instances", nargs="+")
    ap.add_argument("--out")
    a = ap.parse_args()
    rows = [features(check.load_instance(p)) for p in a.instances]
    out = open(a.out, "w", newline="") if a.out else sys.stdout
    w = csv.DictWriter(out, fieldnames=list(rows[0]))
    w.writeheader()
    w.writerows(rows)


if __name__ == "__main__":
    main()
