#!/usr/bin/env python3
"""Independent (unofficial) checker for ITC2021 solutions.

Written directly from the official manual ("ITC2021 - Sports Timetabling Problem
Description and File Format"), without sharing code with the C++ solver, so that the two
can be tested against each other. It is NOT the official validator: results reported in
the project must come from the official RobinX validator once it is available.

Usage:
    check.py INSTANCE.xml SOLUTION.xml [--json] [--per-constraint]
"""
import argparse
import json
import sys
import xml.etree.ElementTree as ET


def ints(text):
    if not text:
        return []
    return [int(x) for x in text.replace(",", ";").split(";") if x.strip() != ""]


def meetings(text):
    out = []
    for item in (text or "").split(";"):
        if item.strip():
            a, b = item.split(",")
            out.append((int(a), int(b)))
    return out


def load_instance(path):
    root = ET.parse(path).getroot()
    n = len(root.findall("./Resources/Teams/team"))
    S = len(root.findall("./Resources/Slots/slot"))
    gm = root.findtext("./Structure/Format/gameMode")
    cons = []
    for el in root.find("Constraints").iter():
        if el.tag in ("CA1", "CA2", "CA3", "CA4", "GA1", "BR1", "BR2", "FA2", "SE1"):
            cons.append(el)
    return {"name": root.findtext("./MetaData/InstanceName"), "n": n, "S": S, "phased": gm == "P", "cons": cons}


def load_solution(path):
    root = ET.parse(path).getroot()
    games = []
    for m in root.iter("ScheduledMatch"):
        games.append((int(m.get("home")), int(m.get("away")), int(m.get("slot"))))
    return games


def structure_errors(inst, games):
    n, S = inst["n"], inst["S"]
    errs = []
    seen = {}
    for h, a, s in games:
        if not (0 <= h < n and 0 <= a < n and h != a and 0 <= s < S):
            errs.append(f"invalid game {h},{a},{s}")
            continue
        if (h, a) in seen:
            errs.append(f"game {h},{a} scheduled twice")
        seen[(h, a)] = s
    for i in range(n):
        for j in range(n):
            if i != j and (i, j) not in seen:
                errs.append(f"game {i},{j} missing")
    plays = {}
    for h, a, s in games:
        for t in (h, a):
            plays[(t, s)] = plays.get((t, s), 0) + 1
    for t in range(n):
        for s in range(S):
            if plays.get((t, s), 0) != 1:
                errs.append(f"team {t} plays {plays.get((t, s), 0)} games in slot {s}")
    if inst["phased"]:
        half = S // 2
        for i in range(n):
            for j in range(i + 1, n):
                if (i, j) in seen and (j, i) in seen and (seen[(i, j)] < half) == (seen[(j, i)] < half):
                    errs.append(f"pair {i},{j} not phased")
    return errs, seen


def evaluate(inst, games):
    n, S = inst["n"], inst["S"]
    errs, slot_of = structure_errors(inst, games)
    if errs:
        return {"structure_errors": errs}
    # venue[t][s] = True if home, opp[t][s]
    venue = [[None] * S for _ in range(n)]
    for (h, a), s in slot_of.items():
        venue[h][s] = True
        venue[a][s] = False
    at = {}  # (home, away) -> slot
    at.update(slot_of)

    def plays_vs(t, j, s, mode):
        """Number of games of team t against j in slot s with the venue mode of t."""
        c = 0
        if mode in ("H", "HA") and at.get((t, j)) == s:
            c += 1
        if mode in ("A", "HA") and at.get((j, t)) == s:
            c += 1
        return c

    def is_break(t, s, mode):
        if s < 1 or venue[t][s - 1] != venue[t][s]:
            return False
        if mode == "HA":
            return True
        return venue[t][s] if mode == "H" else not venue[t][s]

    per = []
    infeas = obj = 0
    for el in inst["cons"]:
        tag = el.tag
        dev = 0
        if tag == "CA1":
            mx = int(el.get("max"))
            mode = el.get("mode")
            for t in ints(el.get("teams")):
                cnt = sum(1 for s in ints(el.get("slots")) if (venue[t][s] if mode == "H" else not venue[t][s]))
                dev += max(0, cnt - mx)
        elif tag == "CA2":
            mx = int(el.get("max"))
            for t in ints(el.get("teams1")):
                cnt = sum(plays_vs(t, j, s, el.get("mode1")) for s in ints(el.get("slots"))
                          for j in ints(el.get("teams2")) if j != t)
                dev += max(0, cnt - mx)
        elif tag == "CA3":
            mx, k = int(el.get("max")), int(el.get("intp"))
            for t in ints(el.get("teams1")):
                for w in range(0, S - k + 1):
                    cnt = sum(plays_vs(t, j, s, el.get("mode1")) for s in range(w, w + k)
                              for j in ints(el.get("teams2")) if j != t)
                    dev += max(0, cnt - mx)
        elif tag == "CA4":
            mx = int(el.get("max"))
            T1, T2 = set(ints(el.get("teams1"))), set(ints(el.get("teams2")))
            mode = el.get("mode1")
            slots = ints(el.get("slots"))

            def count(slotset):
                c = 0
                for (h, a), s in slot_of.items():
                    if s not in slotset:
                        continue
                    hit = False
                    if mode in ("H", "HA") and h in T1 and a in T2:
                        hit = True
                    if mode in ("A", "HA") and a in T1 and h in T2:
                        hit = True
                    c += hit
                return c

            if el.get("mode2") == "GLOBAL":
                dev = max(0, count(set(slots)) - mx)
            else:
                dev = sum(max(0, count({s}) - mx) for s in slots)
        elif tag == "GA1":
            mn, mx = int(el.get("min")), int(el.get("max"))
            slots = set(ints(el.get("slots")))
            cnt = sum(1 for g in meetings(el.get("meetings")) if slot_of[g] in slots)
            dev = max(0, mn - cnt) + max(0, cnt - mx)
        elif tag == "BR1":
            k = int(el.get("intp"))
            for t in ints(el.get("teams")):
                cnt = sum(1 for s in ints(el.get("slots")) if is_break(t, s, el.get("mode2")))
                dev += max(0, cnt - k)
        elif tag == "BR2":
            k = int(el.get("intp"))
            cnt = sum(1 for t in ints(el.get("teams")) for s in ints(el.get("slots")) if is_break(t, s, "HA"))
            dev = max(0, cnt - k)
        elif tag == "FA2":
            k = int(el.get("intp"))
            teams = ints(el.get("teams"))
            slots = ints(el.get("slots"))
            cum = {}
            for t in teams:
                acc, row = 0, []
                for s in range(S):
                    acc += 1 if venue[t][s] else 0
                    row.append(acc)
                cum[t] = row
            for x in range(len(teams)):
                for y in range(x + 1, len(teams)):
                    a, b = teams[x], teams[y]
                    worst = max((abs(cum[a][s] - cum[b][s]) for s in slots), default=0)
                    dev += max(0, worst - k)
        elif tag == "SE1":
            mn = int(el.get("min"))
            teams = ints(el.get("teams"))
            for x in range(len(teams)):
                for y in range(x + 1, len(teams)):
                    a, b = teams[x], teams[y]
                    between = abs(slot_of[(a, b)] - slot_of[(b, a)]) - 1
                    dev += max(0, mn - between)
        cost = dev * int(el.get("penalty", "1"))
        hard = el.get("type") == "HARD"
        per.append({"tag": tag, "hard": hard, "deviation": dev, "cost": cost})
        if hard:
            infeas += cost
        else:
            obj += cost
    return {"infeasibility": infeas, "objective": obj, "per_constraint": per}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("instance")
    ap.add_argument("solution")
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--per-constraint", action="store_true")
    a = ap.parse_args()
    inst = load_instance(a.instance)
    res = evaluate(inst, load_solution(a.solution))
    res["instance"] = inst["name"]
    if not a.per_constraint:
        res.pop("per_constraint", None)
    if a.json:
        print(json.dumps(res))
    elif "structure_errors" in res:
        print("STRUCTURE ERRORS:", *res["structure_errors"][:10], sep="\n  ")
        sys.exit(1)
    else:
        print(f"{inst['name']}: infeasibility={res['infeasibility']} objective={res['objective']}")


if __name__ == "__main__":
    main()
