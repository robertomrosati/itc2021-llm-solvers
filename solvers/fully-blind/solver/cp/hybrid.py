#!/usr/bin/env python3
"""Pattern-preserving large neighbourhood search with CP-SAT for ITC2021 feasibility.

Observation behind it (diary, session 1): on the hardest phased instances the local search
finds home/away patterns (HAP) that satisfy the venue constraints, but not the pairings that
satisfy the CA4 constraints between groups of teams, while CP-SAT finds such pairings easily
when the venue constraints are left out. This search keeps the venue pattern of most of the
(team, slot) cells fixed and lets CP-SAT choose all the pairings, minimising the total
violation of the hard constraints (the full CP-SAT model of cpsat_model.py with the hard
constraints as penalties):

  - opp:    the HAP of every team is fixed, all pairings are free;
  - teams:  the HAP of k teams is free as well;
  - window: the HAP of every team in w consecutive slots is free as well.

With every HAP fixed, x[h, a, s] can be 1 only if h is at home and a away in slot s, which
reduces the model by a factor four. A sub-solution is accepted if it is not worse.

Usage:
  hybrid.py INSTANCE.xml --init SOL.xml --out SOL.xml [--time SEC] [--sub-time SEC]
            [--workers N] [--seed N] [--k-teams N] [--window W]
Prints one JSON line with the result.
"""
import argparse
import json
import os
import platform
import random
import sys
import time

from ortools.sat.python import cp_model

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from cpsat_model import build, read_instance, read_solution  # noqa: E402
from lns import Inst, Timetable, evaluate  # noqa: E402


def violated_hard(inst, tt):
    """(teams, slots) involved in each violated hard constraint."""
    per = []
    evaluate(inst, tt, per)
    out = []
    S = inst.S
    for c, cost in zip(inst.cons, per):
        if not c["hard"] or cost <= 0:
            continue
        tag = c["tag"]
        teams, slots = set(), set()
        if tag in ("CA1", "BR1"):
            teams, slots = set(c["teams"]), set(c["slots"])
        elif tag == "CA2":
            teams = set(c["teams1"])
            slots = set(c["slots"])
            teams |= {tt.opp[t][s] for t in c["teams1"] for s in c["slots"] if tt.opp[t][s] in c["teams2"]}
        elif tag == "CA3":
            k = c["intp"]
            for t in c["teams1"]:
                x = [1 if (tt.opp[t][s] in c["teams2"] and (c["mode"] == "HA" or (c["mode"] == "H") == bool(tt.home[t][s])))
                     else 0 for s in range(S)]
                for f in range(S - k + 1):
                    if sum(x[f:f + k]) > c["max"]:
                        teams.add(t)
                        slots.update(range(f, f + k))
        elif tag == "CA4":
            t1, t2 = set(c["teams1"]), c["teams2"]
            slots = set(c["slots"])
            for s in c["slots"]:
                for t in t1:
                    if tt.opp[t][s] in t2:
                        teams.update((t, tt.opp[t][s]))
            if not teams:
                teams = t1
        elif tag == "GA1":
            for h, aw in c["meetings"]:
                teams.update((h, aw))
                slots.add(tt.slot[h, aw])
        elif tag in ("BR2", "FA2", "SE1"):
            teams = set(c["teams"])
        out.append((tag, sorted(teams), sorted(slots)))
    return out


def write_solution(path, inst_path, games, label):
    tmp = path + ".tmp"
    with open(tmp, "w") as f:
        f.write('<?xml version="1.0" encoding="UTF-8"?>\n<Solution>\n  <MetaData>\n')
        f.write(f"    <InstanceName>{os.path.basename(inst_path)}</InstanceName>\n")
        f.write(f"    <SolutionName>{label}</SolutionName>\n")
        f.write('    <ObjectiveValue infeasibility="0" objective="0"/>\n  </MetaData>\n  <Games>\n')
        for hh, aw, s in sorted(games, key=lambda g: (g[2], g[0])):
            f.write(f'    <ScheduledMatch home="{hh}" away="{aw}" slot="{s}"/>\n')
        f.write("  </Games>\n</Solution>\n")
    os.replace(tmp, path)


class HybridSearch:
    """Pattern-preserving CP-SAT LNS on one instance (model built once)."""

    def __init__(self, instance, workers, seed, log=sys.stderr, soft=False):
        """soft=False: minimise the violation of the hard constraints (feasibility);
        soft=True: hard constraints enforced, minimise the soft penalty (optimisation)."""
        self.path = instance
        self.soft = soft
        self.name, self.n, self.S, self.phased, cons = read_instance(instance)
        if soft:
            self.model, self.x = build(self.n, self.S, self.phased, cons, True)
        else:
            self.model, self.x = build(self.n, self.S, self.phased, cons, False, relax_hard=True)
        self.base = self.model.Proto()
        self.inst = Inst(instance)
        self.workers = workers
        self.rnd = random.Random(seed)
        self.log = log
        # neighbourhood sizes
        self.k_teams, self.window, self.wgames, self.k_tgames, self.p_target = 3, 6, 8, 6, 0.7
        self.k_perm = 8
        self.adaptive = False

    def solve_sub(self, games, free, fixed_games, time_limit, perm=None, pairs_fixed=False):
        """Re-solve with the HAP of the cells not in `free` fixed and the games satisfying
        `fixed_games` fixed; returns (status name, value, games) or (status, None, None).
        With `perm` (a set of teams), the teams of `perm` may exchange their whole HAPs (each
        gets the current HAP of one of them), with all their games free.
        With `pairs_fixed`, who meets whom in every slot is fixed and only the venues are free."""
        home = {(hh, s) for hh, aw, s in games}
        cur_set = set(games)
        if pairs_fixed:
            meets = {(min(hh, aw), max(hh, aw), s) for hh, aw, s in games}
        m = cp_model.CpModel()
        m.Proto().CopyFrom(self.base)
        if perm:
            free = set(free) | {(t, s) for t in perm for s in range(self.S)}
            P = sorted(perm)
            p = {(t, q): m.NewBoolVar("") for t in P for q in P}
            for t in P:
                m.Add(sum(p[t, q] for q in P) == 1)
                m.Add(sum(p[q, t] for q in P) == 1)
                m.AddHint(p[t, t], 1)
                for q in P:
                    if q != t:
                        m.AddHint(p[t, q], 0)
            for t in P:
                for s in range(self.S):
                    hs = sum(self.x[t, o, s] for o in range(self.n) if o != t)
                    m.Add(hs == sum(p[t, q] for q in P if (q, s) in home))
        for (hh, aw, s), v in self.x.items():
            if pairs_fixed:
                if (min(hh, aw), max(hh, aw), s) in meets:
                    m.AddHint(v, 1 if (hh, aw, s) in cur_set else 0)
                else:
                    m.Add(v == 0)
            elif fixed_games is not None and fixed_games(hh, aw, s):
                m.Add(v == (1 if (hh, aw, s) in cur_set else 0))
            elif ((hh, s) not in free and (hh, s) not in home) or ((aw, s) not in free and (aw, s) in home):
                m.Add(v == 0)
            else:
                m.AddHint(v, 1 if (hh, aw, s) in cur_set else 0)
        solver = cp_model.CpSolver()
        solver.parameters.max_time_in_seconds = max(1.0, time_limit)
        solver.parameters.num_search_workers = self.workers
        solver.parameters.random_seed = self.rnd.randrange(1 << 30)
        st = solver.Solve(m)
        if st in (cp_model.OPTIMAL, cp_model.FEASIBLE):
            val = int(round(solver.ObjectiveValue()))
            return solver.StatusName(st), val, [(hh, aw, s) for (hh, aw, s), v in self.x.items() if solver.Value(v)], \
                solver.WallTime()
        return solver.StatusName(st), None, None, solver.WallTime()

    def opp(self, games, time_limit):
        return self.solve_sub(games, set(), None, time_limit)

    def neighbourhood(self, kind, games):
        n, S, rnd = self.n, self.S, self.rnd
        viol = violated_hard(self.inst, Timetable(self.inst, games)) if not self.soft else []
        target = viol[rnd.randrange(len(viol))] if viol and rnd.random() < self.p_target else None
        free = set()
        fixed_games = None

        def pick_teams(k):
            pool = list(target[1]) if target else []
            rnd.shuffle(pool)
            chosen = pool[:k]
            while len(chosen) < k:
                t = rnd.randrange(n)
                if t not in chosen:
                    chosen.append(t)
            return chosen

        def pick_window(w):
            if target and target[2]:
                c = rnd.choice(target[2])
                f = min(max(0, c - rnd.randrange(w)), S - w)
            else:
                f = rnd.randrange(S - w + 1)
            return f

        if kind == "teams":
            for t in pick_teams(self.k_teams):
                free.update((t, s) for s in range(S))
        elif kind == "wgames":
            # all cells of a window of slots free, games outside the window fixed
            w = self.wgames
            f = pick_window(w)
            if self.phased and f < S // 2 < f + w:  # keep the window inside one half
                f = S // 2 - w if rnd.random() < 0.5 else S // 2
            free.update((t, s) for t in range(n) for s in range(f, f + w))
            fixed_games = lambda hh, aw, s, f=f, w=w: not (f <= s < f + w)  # noqa: E731
        elif kind == "tgames":
            # every cell of k teams free, games between the other teams fixed
            cs = set(pick_teams(self.k_tgames))
            for t in cs:
                free.update((t, s) for s in range(S))
            fixed_games = lambda hh, aw, s, cs=cs: hh not in cs and aw not in cs  # noqa: E731
        elif kind == "venue":
            return target, None, None, None
        elif kind == "perm":
            return target, set(), None, set(pick_teams(self.k_perm))
        elif kind == "window":
            f = pick_window(self.window)
            free.update((t, s) for t in range(n) for s in range(f, f + self.window))
        return target, free, fixed_games, None

    def adapt_size(self, kind, status, wall, budget, improved):
        """Adaptive neighbourhood size: larger after a sub-problem solved to optimality in less
        than a quarter of its time without improvement, smaller after a time-out without
        improvement (sizes within [lo, hi])."""
        attr = {"wgames": ("wgames", 4, self.S // (2 if self.phased else 1)),
                "tgames": ("k_tgames", 3, self.n), "teams": ("k_teams", 1, self.n // 2)}.get(kind)
        if not attr or not self.adaptive:
            return
        name, lo, hi = attr
        v = getattr(self, name)
        if status == "OPTIMAL" and wall < budget / 4 and not improved:
            v = min(hi, v + 1)
        elif status != "OPTIMAL" and not improved:
            v = max(lo, v - 1)
        setattr(self, name, v)

    def search(self, games, cur, time_limit, kinds, sub_time, opp_time, out=None, label="hybrid"):
        """LNS from `games` (value `cur`, or None to start with an opp solve)."""
        t0 = time.time()
        # opp (venue) is skipped while it has been solved to optimality on the current HAP
        # (pairings) and nothing has changed them since
        hap_changed = pairs_changed = True
        it = 0
        while time.time() - t0 < time_limit and cur != 0:
            it += 1
            choices = [k for k in kinds if (k != "opp" or hap_changed) and (k != "venue" or pairs_changed)]
            if not choices:
                break
            kind = "opp" if cur is None and not self.soft else self.rnd.choice(choices)
            if kind == "opp":
                target, free, fixed, perm = None, set(), None, None
            else:
                target, free, fixed, perm = self.neighbourhood(kind, games)
            sub = opp_time if kind == "opp" else sub_time
            budget = min(sub, time_limit - (time.time() - t0))
            st, val, new, wall = self.solve_sub(games, free if free is not None else set(), fixed, budget, perm,
                                                pairs_fixed=kind == "venue")
            self.adapt_size(kind, st, wall, budget, val is not None and cur is not None and val < cur)
            tg = f" [{target[0]}]" if target else ""
            if kind == "opp" and st == "OPTIMAL":
                hap_changed = False
            if kind == "venue" and st == "OPTIMAL":
                pairs_changed = False
            if val is not None and (cur is None or val <= cur):
                improved = cur is None or val < cur
                old_home = {(hh, s) for hh, aw, s in games}
                old_pairs = {(min(hh, aw), max(hh, aw), s) for hh, aw, s in games}
                cur, games = val, new
                if {(hh, s) for hh, aw, s in games} != old_home:
                    hap_changed = True
                if {(min(hh, aw), max(hh, aw), s) for hh, aw, s in games} != old_pairs:
                    pairs_changed = True
                if improved and out:
                    write_solution(out, self.path, games, label)
                size = {"wgames": self.wgames, "tgames": self.k_tgames, "teams": self.k_teams}.get(kind, "")
                print(f"  it {it} {kind:6s}{size!s:>3}{tg:6s} {st:8s} {val:4d} * cur {cur}  ({wall:.1f}s, "
                      f"{time.time() - t0:.0f}s)", file=self.log, flush=True)
        return cur, games


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("instance")
    ap.add_argument("--init", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--time", type=float, default=600)
    ap.add_argument("--sub-time", type=float, default=20)
    ap.add_argument("--workers", type=int, default=os.cpu_count())
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--k-teams", type=int, default=3)
    ap.add_argument("--window", type=int, default=6)
    ap.add_argument("--wgames", type=int, default=8, help="window of the wgames neighbourhood")
    ap.add_argument("--k-tgames", type=int, default=6, help="teams of the tgames neighbourhood")
    ap.add_argument("--k-perm", type=int, default=8, help="teams of the perm neighbourhood")
    ap.add_argument("--kinds", default="opp,wgames,tgames")
    ap.add_argument("--p-target", type=float, default=0.7, help="probability of a neighbourhood around a violation")
    ap.add_argument("--opp-time", type=float, default=60, help="time of the opp subproblem")
    ap.add_argument("--soft", action="store_true", help="optimise the soft penalty of a feasible timetable")
    ap.add_argument("--adaptive", type=int, default=1, help="adapt the neighbourhood sizes (1) or not (0)")
    a = ap.parse_args()
    t0 = time.time()
    hs = HybridSearch(a.instance, a.workers, a.seed, soft=a.soft)
    hs.k_teams, hs.window, hs.wgames, hs.k_tgames, hs.p_target = a.k_teams, a.window, a.wgames, a.k_tgames, a.p_target
    hs.k_perm = a.k_perm
    hs.adaptive = bool(a.adaptive)
    print(f"model built in {time.time() - t0:.1f}s", file=sys.stderr, flush=True)
    cur, games = hs.search(read_solution(a.init), None, a.time - (time.time() - t0), a.kinds.split(","),
                           a.sub_time, a.opp_time, a.out, f"hybrid seed {a.seed}")
    res = {"instance": hs.name, "file": a.instance, "init": a.init, "out": a.out, "infeasibility_cp": cur,
           "wall": time.time() - t0, "time_limit": a.time, "sub_time": a.sub_time, "opp_time": a.opp_time,
           "workers": a.workers, "seed": a.seed, "k_teams": a.k_teams, "window": a.window, "wgames": a.wgames,
           "k_tgames": a.k_tgames, "kinds": a.kinds, "adaptive": a.adaptive, "ortools": __import__("ortools").__version__,
           "host": platform.node()}
    print(json.dumps(res), flush=True)


if __name__ == "__main__":
    main()
