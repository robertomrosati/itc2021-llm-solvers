#!/usr/bin/env python3
"""First-break-then-schedule decomposition for hard ITC2021 instances (OR-Tools CP-SAT).

Stage 1 chooses a home/away pattern (HAP) h[t, s] for every team that satisfies all the hard
constraints depending on venues only (CA1, BR1, BR2, CA3 and CA4 with every team on one side)
together with necessary conditions for the existence of a timetable with that HAP:
  - n/2 home teams per slot, n-1 home games per team;
  - every pair of teams has a slot with i home and j away and one with the reverse (in phased
    instances, one in each half);
  - for every group G of a CA4 constraint counting the games inside G (teams1 = teams2 = G):
    in each slot at most min(#home in G, #away in G) games inside G, all C(|G|, 2) games inside
    G in each half (phased) or 2 C(|G|, 2) in total, and the CA4 bound on the constrained slots.
The group condition is the one of Miyashiro, Iwasaki and Matsui (2003) for feasible pattern
sets, restricted to the groups of the instance.

Stage 2 fixes the HAP and looks for the games (who plays whom) with the full CP-SAT model of
cpsat_model.py; venue-only constraints are then constants. If stage 2 fails, the HAP is
excluded with a no-good and stage 1 is solved again with another seed.

The decomposition is the classical first-break-then-schedule scheme of sports timetabling
(Nemhauser and Trick 1998; survey of Rasmussen and Trick 2008).

Usage:
  hap.py INSTANCE.xml --out SOL.xml [--time SEC] [--t1 SEC] [--t2 SEC] [--workers N] [--seed N]
Prints one JSON line with the result.
"""
import argparse
import itertools
import json
import os
import platform
import sys
import time

from ortools.sat.python import cp_model

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from cpsat_model import build, ids, read_instance, read_solution  # noqa: E402


class Progress(cp_model.CpSolverSolutionCallback):
    def __init__(self, t0):
        super().__init__()
        self.t0 = t0

    def on_solution_callback(self):
        print(f"    stage 1 solution {self.ObjectiveValue():.0f} at {time.time() - self.t0:.1f}s", file=sys.stderr,
              flush=True)


def hap_model(n, S, phased, cons, pair_cond=True, group_cond=True, relax=False):
    """With relax, the venue constraints and the CA4 bounds of the group conditions become
    penalties (1 per unit of violation) and the model minimises their sum."""
    m = cp_model.CpModel()
    penalties = []

    def le(e, mx):
        if relax:
            d = m.NewIntVar(0, 4 * S * n, "")
            m.Add(e - mx <= d)
            penalties.append(d)
        else:
            m.Add(e <= mx)

    def ge(e, lo):
        if relax:
            d = m.NewIntVar(0, 4 * S * n, "")
            m.Add(lo - e <= d)
            penalties.append(d)
        else:
            m.Add(e >= lo)

    T = range(n)
    half = S // 2
    allteams = set(T)
    h = {(t, s): m.NewBoolVar(f"h{t}_{s}") for t in T for s in range(S)}
    for s in range(S):
        m.Add(sum(h[t, s] for t in T) == n // 2)
    for t in T:
        m.Add(sum(h[t, s] for s in range(S)) == n - 1)
    hb, ab = {}, {}

    def brk(t, s, mode):
        res = []
        if s < 1:
            return res
        if mode in ("H", "HA"):
            if (t, s) not in hb:
                b = m.NewBoolVar("")
                m.AddBoolAnd([h[t, s], h[t, s - 1]]).OnlyEnforceIf(b)
                m.AddBoolOr([h[t, s].Not(), h[t, s - 1].Not()]).OnlyEnforceIf(b.Not())
                hb[t, s] = b
            res.append(hb[t, s])
        if mode in ("A", "HA"):
            if (t, s) not in ab:
                b = m.NewBoolVar("")
                m.AddBoolAnd([h[t, s].Not(), h[t, s - 1].Not()]).OnlyEnforceIf(b)
                m.AddBoolOr([h[t, s], h[t, s - 1]]).OnlyEnforceIf(b.Not())
                ab[t, s] = b
            res.append(ab[t, s])
        return res

    def venue(t, s, mode):
        return h[t, s] if mode == "H" else 1 - h[t, s]

    groups = []
    for el in cons:
        g = el.get
        if g("type") != "HARD":
            continue
        tag = el.tag
        lo = int(g("min") or 0)
        if tag == "CA1":
            sl = ids(g("slots"))
            for t in ids(g("teams")):
                e = sum(venue(t, s, g("mode")) for s in sl)
                le(e, int(g("max")))
                if lo:
                    ge(e, lo)
        elif tag == "CA3":
            if set(ids(g("teams2"))) != allteams or g("mode1") not in ("H", "A"):
                continue
            k = int(g("intp"))
            for t in ids(g("teams1")):
                for f in range(S - k + 1):
                    e = sum(venue(t, s, g("mode1")) for s in range(f, f + k))
                    le(e, int(g("max")))
                    if lo:
                        ge(e, lo)
        elif tag == "BR1":
            mode = g("mode2") or g("homeMode") or "HA"
            for t in ids(g("teams")):
                terms = [b for s in ids(g("slots")) for b in brk(t, s, mode)]
                le(sum(terms), int(g("intp")))
        elif tag == "BR2":
            terms = [b for t in ids(g("teams")) for s in ids(g("slots")) for b in brk(t, s, "HA")]
            le(sum(terms), int(g("intp")))
        elif tag == "FA2":
            sl, k, teams = ids(g("slots")), int(g("intp")), ids(g("teams"))
            for i, j in itertools.combinations(teams, 2):
                for s in sl:
                    diff = sum(h[i, r] - h[j, r] for r in range(s + 1))
                    le(diff, k)
                    le(-diff, k)
        elif tag == "CA4":
            t1, t2, sl, mode = set(ids(g("teams1"))), set(ids(g("teams2"))), ids(g("slots")), g("mode1")
            mx = int(g("max"))
            if t2 == allteams and mode in ("H", "A"):
                # home (away) games of the teams of t1
                slot_sets = [[s] for s in sl] if g("mode2") == "EVERY" else [sl]
                for ss in slot_sets:
                    e = sum(venue(t, s, mode) for t in t1 for s in ss)
                    le(e, mx)
                    if lo:
                        ge(e, lo)
            elif t1 == allteams and mode in ("H", "A"):
                # games with an away (home) team in t2
                slot_sets = [[s] for s in sl] if g("mode2") == "EVERY" else [sl]
                other = "A" if mode == "H" else "H"
                for ss in slot_sets:
                    e = sum(venue(t, s, other) for t in t2 for s in ss)
                    le(e, mx)
                    if lo:
                        ge(e, lo)
            elif t1 == t2 and len(t1) >= 3:
                groups.append((sorted(t1), sl, g("mode2"), mx, mode))
    # group conditions
    if group_cond:
        gvars = {}
        for G, sl, mode2, mx, mode in groups:
            key = tuple(G)
            if key not in gvars:
                ub = len(G) // 2
                gv = {}
                for s in range(S):
                    hs = sum(h[t, s] for t in G)
                    v = m.NewIntVar(0, ub, "")
                    m.Add(v <= hs)
                    m.Add(v <= len(G) - hs)
                    gv[s] = v
                c2 = len(G) * (len(G) - 1) // 2
                if phased:
                    m.Add(sum(gv[s] for s in range(half)) == c2)
                    m.Add(sum(gv[s] for s in range(half, S)) == c2)
                else:
                    m.Add(sum(gv.values()) == 2 * c2)
                gvars[key] = gv
            gv = gvars[key]
            # mode H or A with teams1 = teams2 counts each game inside G once; HA counts it once too
            if mode2 == "EVERY":
                for s in sl:
                    le(gv[s], mx)
            else:
                le(sum(gv[s] for s in sl), mx)
    if pair_cond:
        for i, j in itertools.combinations(T, 2):
            parts = [range(half), range(half, S)] if phased else [range(S)]
            A = {}
            for p, rng in enumerate(parts):
                for (u, v) in ((i, j), (j, i)):
                    lits = []
                    for s in rng:
                        y = m.NewBoolVar("")
                        m.AddImplication(y, h[u, s])
                        m.AddImplication(y, h[v, s].Not())
                        lits.append(y)
                    a = m.NewBoolVar("")
                    m.AddBoolOr(lits).OnlyEnforceIf(a)
                    A[p, u] = a
            if phased:
                c = m.NewBoolVar("")
                m.AddBoolAnd([A[0, i], A[1, j]]).OnlyEnforceIf(c)
                m.AddBoolAnd([A[0, j], A[1, i]]).OnlyEnforceIf(c.Not())
            else:
                m.AddBoolAnd([A[0, i], A[0, j]])
    if relax:
        m.Minimize(sum(penalties))
    return m, h


def write_solution(path, inst_path, games, label):
    with open(path, "w") as f:
        f.write('<?xml version="1.0" encoding="UTF-8"?>\n<Solution>\n  <MetaData>\n')
        f.write(f"    <InstanceName>{os.path.basename(inst_path)}</InstanceName>\n")
        f.write(f"    <SolutionName>{label}</SolutionName>\n")
        f.write('    <ObjectiveValue infeasibility="0" objective="0"/>\n  </MetaData>\n  <Games>\n')
        for hh, aw, s in sorted(games, key=lambda g: (g[2], g[0])):
            f.write(f'    <ScheduledMatch home="{hh}" away="{aw}" slot="{s}"/>\n')
        f.write("  </Games>\n</Solution>\n")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("instance")
    ap.add_argument("--out", required=True)
    ap.add_argument("--time", type=float, default=600, help="total time limit")
    ap.add_argument("--t1", type=float, default=60, help="time limit of each stage-1 solve")
    ap.add_argument("--t2", type=float, default=60, help="time limit of each stage-2 solve")
    ap.add_argument("--workers", type=int, default=os.cpu_count())
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--no-pair", action="store_true")
    ap.add_argument("--no-group", action="store_true")
    ap.add_argument("--relax", action="store_true", help="stage 1 minimises the violation of the venue constraints")
    ap.add_argument("--hint", help="solution whose HAP is the hint of stage 1")
    a = ap.parse_args()
    t0 = time.time()
    name, n, S, phased, cons = read_instance(a.instance)
    m1, h = hap_model(n, S, phased, cons, not a.no_pair, not a.no_group, a.relax)
    if a.hint:
        hs = {(hh, s) for hh, aw, s in read_solution(a.hint)}
        for (t, s), v in h.items():
            m1.AddHint(v, 1 if (t, s) in hs else 0)
    print(f"stage-1 model built in {time.time() - t0:.1f}s", file=sys.stderr, flush=True)
    m2, x = build(n, S, phased, cons, False)
    print(f"stage-2 model built in {time.time() - t0:.1f}s", file=sys.stderr, flush=True)
    res = {"instance": name, "file": a.instance, "workers": a.workers, "seed": a.seed, "time_limit": a.time,
           "t1": a.t1, "t2": a.t2, "pair": not a.no_pair, "group": not a.no_group,
           "ortools": __import__("ortools").__version__, "host": platform.node(), "status": "UNKNOWN"}
    it = 0
    stats = []
    while time.time() - t0 < a.time:
        it += 1
        s1 = cp_model.CpSolver()
        s1.parameters.max_time_in_seconds = min(a.t1, max(1, a.time - (time.time() - t0)))
        s1.parameters.num_search_workers = a.workers
        s1.parameters.random_seed = a.seed * 1000 + it
        s1.parameters.randomize_search = True
        st1 = s1.SolveWithSolutionCallback(m1, Progress(t0)) if a.relax else s1.Solve(m1)
        w1 = s1.WallTime()
        if a.relax and st1 in (cp_model.OPTIMAL, cp_model.FEASIBLE):
            print(f"  it {it}: stage 1 {s1.StatusName(st1)} objective {s1.ObjectiveValue():.0f} "
                  f"bound {s1.BestObjectiveBound():.0f} ({w1:.1f}s)", file=sys.stderr, flush=True)
            if s1.ObjectiveValue() > 0.5:
                stats.append({"it": it, "s1": s1.StatusName(st1), "w1": w1, "obj1": s1.ObjectiveValue()})
                res["status"] = "HAP_VIOLATED"
                res["obj1"] = s1.ObjectiveValue()
                break
        if st1 not in (cp_model.OPTIMAL, cp_model.FEASIBLE):
            print(f"  it {it}: stage 1 {s1.StatusName(st1)} ({w1:.1f}s)", file=sys.stderr, flush=True)
            stats.append({"it": it, "s1": s1.StatusName(st1), "w1": w1})
            if st1 == cp_model.INFEASIBLE:
                res["status"] = "HAP_INFEASIBLE"
                break
            continue
        hv = {k: s1.Value(v) for k, v in h.items()}
        # stage 2 on a copy of the timetable model with the HAP fixed
        m2c = cp_model.CpModel()
        m2c.Proto().CopyFrom(m2.Proto())
        for (hh, aw, s), v in x.items():
            if not (hv[hh, s] and not hv[aw, s]):
                m2c.Add(v == 0)
        s2 = cp_model.CpSolver()
        s2.parameters.max_time_in_seconds = min(a.t2, max(1, a.time - (time.time() - t0)))
        s2.parameters.num_search_workers = a.workers
        s2.parameters.random_seed = a.seed * 1000 + it
        st2 = s2.Solve(m2c)
        w2 = s2.WallTime()
        print(f"  it {it}: stage 1 {s1.StatusName(st1)} ({w1:.1f}s), stage 2 {s2.StatusName(st2)} ({w2:.1f}s)",
              file=sys.stderr, flush=True)
        stats.append({"it": it, "s1": s1.StatusName(st1), "w1": w1, "s2": s2.StatusName(st2), "w2": w2})
        if st2 in (cp_model.OPTIMAL, cp_model.FEASIBLE):
            games = [(hh, aw, s) for (hh, aw, s), v in x.items() if s2.Value(v)]
            write_solution(a.out, a.instance, games, f"hap seed {a.seed} it {it}")
            res["status"] = "FEASIBLE"
            res["out"] = a.out
            break
        # no-good: exclude this pattern set
        m1.AddBoolOr([h[k].Not() if hv[k] else h[k] for k in h])
    res["iterations"] = it
    res["stats"] = stats
    res["wall"] = time.time() - t0
    print(json.dumps(res), flush=True)


if __name__ == "__main__":
    main()
