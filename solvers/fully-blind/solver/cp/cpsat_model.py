#!/usr/bin/env python3
"""CP-SAT model of an ITC2021 instance (OR-Tools CP-SAT).

Used to find feasible timetables for instances where the local search does not reach
feasibility, and optionally to optimise the soft constraints.

Variables x[h, a, s] = 1 if team h plays at home against team a in slot s. The structure
(compact 2RR, phased if required) and all hard constraints are modelled exactly; with
--soft the soft constraints are added to the objective with their penalties.

Usage:
  cpsat_model.py INSTANCE.xml --out SOL.xml [--time SEC] [--workers N] [--hint SOL.xml]
                 [--soft] [--seed N]
Prints one JSON line with the result.
"""
import argparse
import json
import os
import platform
import sys
import time
import xml.etree.ElementTree as ET

from ortools.sat.python import cp_model


def ids(text):
    if not text:
        return []
    return [int(x) for x in text.replace(",", ";").split(";") if x.strip()]


def meetings(text):
    out = []
    for item in (text or "").split(";"):
        if item.strip():
            h, a = item.split(",")
            out.append((int(h), int(a)))
    return out


def read_instance(path):
    root = ET.parse(path).getroot()
    n = len(root.findall("./Resources/Teams/team"))
    S = len(root.findall("./Resources/Slots/slot"))
    fmt = root.find("./Structure/Format")
    phased = fmt is not None and (fmt.findtext("gameMode") or "").strip() == "P"
    cons = [el for el in root.find("Constraints").iter() if el.tag in
            ("CA1", "CA2", "CA3", "CA4", "GA1", "BR1", "BR2", "FA2", "SE1")]
    name = root.findtext("./MetaData/InstanceName") or path
    return name, n, S, phased, cons


def read_solution(path):
    root = ET.parse(path).getroot()
    return [(int(m.get("home")), int(m.get("away")), int(m.get("slot"))) for m in root.iter("ScheduledMatch")]


def build(n, S, phased, cons, with_soft, relax_hard=False, relax_hap=False):
    m = cp_model.CpModel()
    T = range(n)
    x = {}
    for h in T:
        for a in T:
            if h != a:
                for s in range(S):
                    x[h, a, s] = m.NewBoolVar(f"x{h}_{a}_{s}")
    # structure
    for t in T:
        for s in range(S):
            m.Add(sum(x[t, o, s] + x[o, t, s] for o in T if o != t) == 1)
    for h in T:
        for a in T:
            if h != a:
                m.Add(sum(x[h, a, s] for s in range(S)) == 1)
    half = S // 2
    if phased:
        for i in T:
            for j in T:
                if i < j:
                    m.Add(sum(x[i, j, s] + x[j, i, s] for s in range(half)) == 1)
    else:
        # redundant but useful: the two games of a pair are in different slots (implied)
        pass
    # home indicators
    H = {}
    for t in T:
        for s in range(S):
            H[t, s] = m.NewBoolVar(f"h{t}_{s}")
            m.Add(H[t, s] == sum(x[t, o, s] for o in T if o != t))
    # redundant: n/2 home teams per slot
    for s in range(S):
        m.Add(sum(H[t, s] for t in T) == n // 2)
    # breaks (created lazily)
    HB, AB = {}, {}

    def hbreak(t, s):
        if (t, s) not in HB:
            b = m.NewBoolVar(f"hb{t}_{s}")
            m.AddBoolAnd([H[t, s], H[t, s - 1]]).OnlyEnforceIf(b)
            m.AddBoolOr([H[t, s].Not(), H[t, s - 1].Not()]).OnlyEnforceIf(b.Not())
            HB[t, s] = b
        return HB[t, s]

    def abreak(t, s):
        if (t, s) not in AB:
            b = m.NewBoolVar(f"ab{t}_{s}")
            m.AddBoolAnd([H[t, s].Not(), H[t, s - 1].Not()]).OnlyEnforceIf(b)
            m.AddBoolOr([H[t, s], H[t, s - 1]]).OnlyEnforceIf(b.Not())
            AB[t, s] = b
        return AB[t, s]

    def breaks(t, slots, mode):
        terms = []
        for s in slots:
            if s < 1:
                continue
            if mode in ("H", "HA"):
                terms.append(hbreak(t, s))
            if mode in ("A", "HA"):
                terms.append(abreak(t, s))
        return terms

    def games(t, others, slots, mode):
        terms = []
        for s in slots:
            for o in others:
                if o == t:
                    continue
                if mode in ("H", "HA"):
                    terms.append(x[t, o, s])
                if mode in ("A", "HA"):
                    terms.append(x[o, t, s])
        return terms

    objective = []
    nsoft = 0

    def bound(expr_terms, lo, hi, hard, weight, ub):
        """lo <= sum(expr_terms) <= hi, hard or with penalty weight * deviation."""
        nonlocal nsoft
        e = sum(expr_terms) if expr_terms else 0
        if hard and relax_this:
            hard, weight = False, weight * 1000 if with_soft else weight
        if hard:
            if hi is not None:
                m.Add(e <= hi)
            if lo:
                m.Add(e >= lo)
        else:
            if hi is not None and ub > hi:
                d = m.NewIntVar(0, ub - hi, "")
                m.Add(e - hi <= d)
                objective.append(weight * d)
                nsoft += 1
            if lo:
                d = m.NewIntVar(0, lo, "")
                m.Add(lo - e <= d)
                objective.append(weight * d)
                nsoft += 1

    for el in cons:
        g = el.get
        hard = g("type") == "HARD"
        if not hard and not with_soft:
            continue
        hap_like = el.tag in ("CA1", "BR1", "BR2", "CA3") or (el.tag == "CA4" and g("mode2") == "EVERY")
        relax_this = relax_hard or (relax_hap and hap_like)
        w = int(g("penalty") or 1)
        lo = int(g("min") or 0)
        tag = el.tag
        if tag == "CA1":
            sl = ids(g("slots"))
            for t in ids(g("teams")):
                terms = [H[t, s] if g("mode") == "H" else 1 - H[t, s] for s in sl]
                bound(terms, lo, int(g("max")), hard, w, len(sl))
        elif tag == "CA2":
            sl, o2 = ids(g("slots")), ids(g("teams2"))
            for t in ids(g("teams1")):
                terms = games(t, o2, sl, g("mode1"))
                bound(terms, lo, int(g("max")), hard, w, len(sl))
        elif tag == "CA3":
            k, o2 = int(g("intp")), ids(g("teams2"))
            for t in ids(g("teams1")):
                for f in range(S - k + 1):
                    bound(games(t, o2, range(f, f + k), g("mode1")), lo, int(g("max")), hard, w, k)
        elif tag == "CA4":
            sl, t1, t2, mode = ids(g("slots")), ids(g("teams1")), ids(g("teams2")), g("mode1")

            def between(slots):
                terms = []
                for s in slots:
                    for i in t1:
                        for j in t2:
                            if i == j:
                                continue
                            if mode in ("H", "HA"):
                                terms.append(x[i, j, s])
                            if mode == "A" or (mode == "HA" and not (j in t1 and i in t2)):
                                terms.append(x[j, i, s])
                return terms

            if g("mode2") == "EVERY":
                for s in sl:
                    bound(between([s]), lo, int(g("max")), hard, w, n // 2)
            else:
                bound(between(sl), lo, int(g("max")), hard, w, len(sl) * n // 2)
        elif tag == "GA1":
            sl = ids(g("slots"))
            terms = [x[h, a, s] for (h, a) in meetings(g("meetings")) for s in sl]
            bound(terms, lo, int(g("max")), hard, w, len(meetings(g("meetings"))))
        elif tag == "BR1":
            sl = ids(g("slots"))
            mode = g("mode2") or g("homeMode") or "HA"
            for t in ids(g("teams")):
                bound(breaks(t, sl, mode), 0, int(g("intp")), hard, w, len(sl))
        elif tag == "BR2":
            sl = ids(g("slots"))
            terms = []
            for t in ids(g("teams")):
                terms += breaks(t, sl, "HA")
            bound(terms, 0, int(g("intp")), hard, w, len(terms))
        elif tag == "FA2":
            sl, k, teams = ids(g("slots")), int(g("intp")), ids(g("teams"))
            for a in range(len(teams)):
                for b in range(a + 1, len(teams)):
                    i, j = teams[a], teams[b]
                    dev = m.NewIntVar(0, S, "")
                    for s in sl:
                        diff = sum(H[i, r] - H[j, r] for r in range(s + 1))
                        m.Add(diff - k <= dev)
                        m.Add(-diff - k <= dev)
                    if hard and not relax_this:
                        m.Add(dev == 0)
                    else:
                        objective.append((w * 1000 if hard and with_soft else w) * dev)
                        nsoft += 1
        elif tag == "SE1":
            k, teams = int(g("min")), ids(g("teams"))
            for a in range(len(teams)):
                for b in range(a + 1, len(teams)):
                    i, j = teams[a], teams[b]
                    si = sum(s * x[i, j, s] for s in range(S))
                    sj = sum(s * x[j, i, s] for s in range(S))
                    diff = m.NewIntVar(-S, S, "")
                    m.Add(diff == si - sj)
                    gap = m.NewIntVar(0, S, "")
                    m.AddAbsEquality(gap, diff)
                    if hard and not relax_this:
                        m.Add(gap - 1 >= k)
                    else:
                        dev = m.NewIntVar(0, k, "")
                        m.Add(k - (gap - 1) <= dev)
                        objective.append((w * 1000 if hard and with_soft else w) * dev)
                        nsoft += 1
    if objective:
        m.Minimize(sum(objective))
    return m, x


class Progress(cp_model.CpSolverSolutionCallback):
    def __init__(self, t0):
        super().__init__()
        self.t0 = t0

    def on_solution_callback(self):
        print(f"  solution: objective {self.ObjectiveValue():.0f} at {time.time() - self.t0:.1f}s", file=sys.stderr,
              flush=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("instance")
    ap.add_argument("--out", required=True)
    ap.add_argument("--time", type=float, default=600)
    ap.add_argument("--workers", type=int, default=os.cpu_count())
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--hint")
    ap.add_argument("--fix-hap", help="fix the home/away pattern of every team to that of this solution")
    ap.add_argument("--fix-pairs", help="fix who meets whom in every slot (venues free) to this solution")
    ap.add_argument("--soft", action="store_true")
    ap.add_argument("--relax-hard", action="store_true", help="hard constraints as penalties (x1000 with --soft)")
    ap.add_argument("--relax-hap", action="store_true", help="only venue-pattern hard constraints as penalties")
    a = ap.parse_args()
    t0 = time.time()
    name, n, S, phased, cons = read_instance(a.instance)
    m, x = build(n, S, phased, cons, a.soft, a.relax_hard, a.relax_hap)
    if a.fix_hap:
        hs = {(h, s) for h, aw, s in read_solution(a.fix_hap)}
        for (h, aw, s), v in x.items():
            if (h, s) not in hs or (aw, s) in hs:
                m.Add(v == 0)
    if a.fix_pairs:
        ps = {(min(h, aw), max(h, aw), s) for h, aw, s in read_solution(a.fix_pairs)}
        for (h, aw, s), v in x.items():
            if (min(h, aw), max(h, aw), s) not in ps:
                m.Add(v == 0)
    if a.hint:
        sol = {(h, aw): s for h, aw, s in read_solution(a.hint)}
        for (h, aw, s), v in x.items():
            m.AddHint(v, 1 if sol.get((h, aw)) == s else 0)
    solver = cp_model.CpSolver()
    solver.parameters.max_time_in_seconds = a.time
    solver.parameters.num_search_workers = a.workers
    solver.parameters.random_seed = a.seed
    status = solver.SolveWithSolutionCallback(m, Progress(t0)) if (a.soft or a.relax_hard or a.relax_hap) else solver.Solve(m)
    st = solver.StatusName(status)
    res = {"instance": name, "file": a.instance, "status": st, "wall": time.time() - t0,
           "workers": a.workers, "seed": a.seed, "time_limit": a.time, "soft": a.soft,
           "ortools": __import__("ortools").__version__, "host": platform.node()}
    if status in (cp_model.OPTIMAL, cp_model.FEASIBLE):
        games = [(h, aw, s) for (h, aw, s), v in x.items() if solver.Value(v)]
        res["objective_cp"] = solver.ObjectiveValue() if a.soft else None
        with open(a.out, "w") as f:
            f.write('<?xml version="1.0" encoding="UTF-8"?>\n<Solution>\n  <MetaData>\n')
            f.write(f"    <InstanceName>{os.path.basename(a.instance)}</InstanceName>\n")
            f.write(f"    <SolutionName>cpsat seed {a.seed}</SolutionName>\n")
            f.write('    <ObjectiveValue infeasibility="0" objective="0"/>\n  </MetaData>\n  <Games>\n')
            for h, aw, s in sorted(games, key=lambda g: (g[2], g[0])):
                f.write(f'    <ScheduledMatch home="{h}" away="{aw}" slot="{s}"/>\n')
            f.write("  </Games>\n</Solution>\n")
        res["out"] = a.out
    print(json.dumps(res), flush=True)


if __name__ == "__main__":
    main()
