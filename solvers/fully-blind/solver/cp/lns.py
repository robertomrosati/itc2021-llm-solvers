#!/usr/bin/env python3
"""Large neighbourhood search with CP-SAT subproblems (Shaw 1998) for ITC2021.

Starting from a complete timetable, repeatedly frees a part of it and re-solves that part
exactly with CP-SAT, keeping the rest fixed:

  - slots neighbourhood: all games currently in a set K of slots may be rescheduled among
    the slots of K (and pairs whose two games are both in K may also exchange venues);
  - teams neighbourhood: all games among a set F of teams may be rescheduled among the
    slots in which they are currently played (each team keeps the slots in which it plays
    against teams of F), venues of pairs inside F included.

Both are instances of one general subproblem: a set of free games (ordered pairs) and the
set of free cells (team, slot) they currently occupy; every free game goes to a slot in
which both of its teams have a free cell, every free cell gets exactly one game, phases
are respected. The objective is BIG * (hard cost) + (soft cost), computed exactly on the
whole timetable (fixed parts as constants); with --hard-only, the soft cost is ignored.

Usage:
  lns.py INSTANCE.xml --init SOL.xml --out SOL.xml [--time SEC] [--sub-time SEC]
         [--workers N] [--seed N] [--hard-only] [--stop-feasible] [--k-slots N] [--k-teams N]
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
from cpsat_model import ids, meetings, read_instance, read_solution  # noqa: E402

BIG = 1000


class Inst:
    def __init__(self, path):
        self.name, self.n, self.S, self.phased, els = read_instance(path)
        self.half = self.S // 2
        self.cons = []
        for el in els:
            g = el.get
            c = {"tag": el.tag, "hard": g("type") == "HARD", "w": int(g("penalty") or 1),
                 "min": int(g("min") or 0)}
            tag = el.tag
            if tag == "CA1":
                c.update(teams=ids(g("teams")), slots=ids(g("slots")), max=int(g("max")), mode=g("mode"))
            elif tag in ("CA2", "CA4"):
                c.update(teams1=ids(g("teams1")), teams2=set(ids(g("teams2"))), slots=ids(g("slots")),
                         max=int(g("max")), mode=g("mode1"), every=g("mode2") == "EVERY")
            elif tag == "CA3":
                c.update(teams1=ids(g("teams1")), teams2=set(ids(g("teams2"))), intp=int(g("intp")),
                         max=int(g("max")), mode=g("mode1"))
            elif tag == "GA1":
                c.update(meetings=meetings(g("meetings")), slots=set(ids(g("slots"))), max=int(g("max")))
            elif tag == "BR1":
                c.update(teams=ids(g("teams")), slots=ids(g("slots")), intp=int(g("intp")),
                         mode=g("mode2") or g("homeMode") or "HA")
            elif tag == "BR2":
                c.update(teams=ids(g("teams")), slots=ids(g("slots")), intp=int(g("intp")))
            elif tag == "FA2":
                c.update(teams=ids(g("teams")), slots=ids(g("slots")), intp=int(g("intp")))
            elif tag == "SE1":
                c.update(teams=ids(g("teams")), k=int(g("min")))
            self.cons.append(c)


class Timetable:
    def __init__(self, inst, games):
        self.inst = inst
        n, S = inst.n, inst.S
        self.slot = {}
        self.opp = [[-1] * S for _ in range(n)]
        self.home = [[0] * S for _ in range(n)]
        for h, a, s in games:
            self.slot[h, a] = s
            self.opp[h][s] = a
            self.opp[a][s] = h
            self.home[h][s] = 1

    def games(self):
        return [(h, a, s) for (h, a), s in self.slot.items()]


def structure_ok(inst, games):
    n, S = inst.n, inst.S
    seen = set()
    cells = set()
    for h, a, s in games:
        if (h, a) in seen or (h, s) in cells or (a, s) in cells or h == a:
            return False
        seen.add((h, a))
        cells.add((h, s))
        cells.add((a, s))
    if len(seen) != n * (n - 1) or len(cells) != n * S:
        return False
    if inst.phased:
        sl = {(h, a): s for h, a, s in games}
        for (h, a), s in sl.items():
            if (s < inst.half) == (sl[a, h] < inst.half):
                return False
    return True


def pos(x):
    return x if x > 0 else 0


def evaluate(inst, tt, per=None):
    """Exact hard and soft cost (same definitions as tools/validate.py). If `per` is a list,
    the cost of each constraint is appended to it."""
    n, S = inst.n, inst.S
    home, opp, slot = tt.home, tt.opp, tt.slot
    hard = soft = 0

    def ok(t, s, mode):
        return mode == "HA" or (mode == "H") == bool(home[t][s])

    def brk(t, s, mode):
        return s >= 1 and home[t][s] == home[t][s - 1] and ok(t, s, mode)

    for c in inst.cons:
        tag, lo, d = c["tag"], c["min"], 0
        if tag == "CA1":
            for t in c["teams"]:
                cnt = sum(1 for s in c["slots"] if ok(t, s, c["mode"]))
                d += pos(lo - cnt) + pos(cnt - c["max"])
        elif tag == "CA2":
            for t in c["teams1"]:
                cnt = sum(1 for s in c["slots"] if opp[t][s] in c["teams2"] and ok(t, s, c["mode"]))
                d += pos(lo - cnt) + pos(cnt - c["max"])
        elif tag == "CA3":
            k = c["intp"]
            for t in c["teams1"]:
                x = [1 if (opp[t][s] in c["teams2"] and ok(t, s, c["mode"])) else 0 for s in range(S)]
                for f in range(S - k + 1):
                    cnt = sum(x[f:f + k])
                    d += pos(lo - cnt) + pos(cnt - c["max"])
        elif tag == "CA4":
            t1, t2, mode = c["teams1"], c["teams2"], c["mode"]

            def cnt_slot(s):
                r = 0
                for i in t1:
                    o = opp[i][s]
                    if o in t2 and ((mode in ("H", "HA") and home[i][s]) or (mode in ("A", "HA") and not home[i][s])):
                        r += 1
                return r

            if c["every"]:
                for s in c["slots"]:
                    cnt = cnt_slot(s)
                    d += pos(lo - cnt) + pos(cnt - c["max"])
            else:
                cnt = sum(cnt_slot(s) for s in c["slots"])
                d += pos(lo - cnt) + pos(cnt - c["max"])
        elif tag == "GA1":
            cnt = sum(1 for m in c["meetings"] if slot[m] in c["slots"])
            d += pos(lo - cnt) + pos(cnt - c["max"])
        elif tag == "BR1":
            for t in c["teams"]:
                d += pos(sum(1 for s in c["slots"] if brk(t, s, c["mode"])) - c["intp"])
        elif tag == "BR2":
            d += pos(sum(1 for t in c["teams"] for s in c["slots"] if brk(t, s, "HA")) - c["intp"])
        elif tag == "FA2":
            T = c["teams"]
            cum = {}
            for t in T:
                acc, row = 0, []
                for s in range(S):
                    acc += home[t][s]
                    row.append(acc)
                cum[t] = row
            for a in range(len(T)):
                for b in range(a + 1, len(T)):
                    worst = max([abs(cum[T[a]][s] - cum[T[b]][s]) for s in c["slots"]] or [0])
                    d += pos(worst - c["intp"])
        elif tag == "SE1":
            T = c["teams"]
            for a in range(len(T)):
                for b in range(a + 1, len(T)):
                    i, j = T[a], T[b]
                    d += pos(c["k"] - (abs(slot[i, j] - slot[j, i]) - 1))
        if per is not None:
            per.append(d * c["w"])
        if c["hard"]:
            hard += d * c["w"]
        else:
            soft += d * c["w"]
    return hard, soft


def solve_sub(inst, tt, free_games, free_cells, hard_only, time_limit, workers, seed, cur_value, flip=()):
    """Builds and solves the subproblem. Returns (new list of games, status) or None.

    free_games: ordered games that may move to any slot where both teams have a free cell.
    flip: subset of free_games whose reverse game lies outside the free cells; for these
    the orientation may also change, and then the venue of the reverse game (which stays in
    its slot) is inverted accordingly.
    """
    n, S, half = inst.n, inst.S, inst.half
    m = cp_model.CpModel()
    x = {}  # (h, a, s) -> var
    free_set = set(free_games)
    flip = set(flip)
    semi = {}  # (t, s2) -> (opponent, home literal, away literal) for cells whose venue is free
    for (h, a) in free_games:
        cand = [s for s in range(S) if (h, s) in free_cells and (a, s) in free_cells]
        if inst.phased and (a, h) not in free_set:
            other = tt.slot[a, h]
            cand = [s for s in cand if (s < half) != (other < half)]
        if not cand:
            return None
        orients = [(h, a), (a, h)] if (h, a) in flip else [(h, a)]
        for (p, q) in orients:
            for s in cand:
                x[p, q, s] = m.NewBoolVar("")
        m.Add(sum(x[p, q, s] for (p, q) in orients for s in cand) == 1)
        if (h, a) in flip:
            s2 = tt.slot[a, h]
            fl = m.NewBoolVar("")  # 1 if the free game is played as (a, h): then h is at home in s2
            nf = m.NewBoolVar("")
            m.Add(fl == sum(x[a, h, s] for s in cand))
            m.Add(fl + nf == 1)
            semi[h, s2] = (a, fl, nf)
            semi[a, s2] = (h, nf, fl)
    # each free cell exactly once
    by_cell = {}
    for (h, a, s), v in x.items():
        by_cell.setdefault((h, s), []).append(v)
        by_cell.setdefault((a, s), []).append(v)
    for cell in free_cells:
        if cell not in by_cell:
            return None
        m.Add(sum(by_cell[cell]) == 1)
    if inst.phased:
        done = set()
        for (h, a) in free_games:
            if (a, h) in free_set and (a, h) not in done:
                done.add((h, a))
                m.Add(sum(v for (hh, aa, s), v in x.items() if s < half and {hh, aa} == {h, a}) == 1)

    homevar = {}

    def H(t, s):
        """Home indicator of team t in slot s: constant 0/1 or a BoolVar."""
        if (t, s) in semi:
            return semi[t, s][1]
        if (t, s) not in free_cells:
            return tt.home[t][s]
        if (t, s) not in homevar:
            terms = [v for (hh, aa, ss), v in x.items() if hh == t and ss == s]
            if not terms:
                homevar[t, s] = 0
            else:
                b = m.NewBoolVar("")
                m.Add(b == sum(terms))
                homevar[t, s] = b
        return homevar[t, s]

    def A(t, s):
        """Away indicator (constant or BoolVar)."""
        if (t, s) in semi:
            return semi[t, s][2]
        h = H(t, s)
        if is_const(h):
            return 1 - h
        key = ("away", t, s)
        if key not in homevar:
            b = m.NewBoolVar("")
            m.Add(b + h == 1)
            homevar[key] = b
        return homevar[key]

    plays = {}
    for (h, a, s), v in x.items():
        plays.setdefault((h, s), []).append((a, True, v))
        plays.setdefault((a, s), []).append((h, False, v))

    def is_const(e):
        return isinstance(e, int)

    def cell_items(t, s, others, mode):
        """Contribution of cell (t, s) to 'games of t against `others` with venue mode':
        returns (constant, list of literals)."""
        if (t, s) in semi:
            o = semi[t, s][0]
            if o not in others:
                return 0, []
            if mode == "HA":
                return 1, []
            return 0, [semi[t, s][1] if mode == "H" else semi[t, s][2]]
        if (t, s) in free_cells:
            return 0, [v for o, ish, v in plays.get((t, s), []) if o in others and (mode == "HA" or (mode == "H") == ish)]
        o = tt.opp[t][s]
        if o in others and (mode == "HA" or (mode == "H") == bool(tt.home[t][s])):
            return 1, []
        return 0, []

    def games_expr(t, others, slots, mode):
        const, terms = 0, []
        for s in slots:
            c, ts = cell_items(t, s, others, mode)
            const += c
            terms += ts
        return const, terms

    breaklit = {}

    def brk(t, s, mode):
        key = (t, s, mode)
        if key in breaklit:
            return breaklit[key]
        a, b = H(t, s), H(t, s - 1)
        if is_const(a) and is_const(b):
            r = 1 if (a == b and (mode == "HA" or (mode == "H") == bool(a))) else 0
        elif is_const(a) or is_const(b):
            cval, (tt_, ss_) = (a, (t, s - 1)) if is_const(a) else (b, (t, s))
            if mode != "HA" and (mode == "H") != bool(cval):
                r = 0
            else:
                r = H(tt_, ss_) if cval == 1 else A(tt_, ss_)
        else:
            terms = []
            if mode in ("H", "HA"):
                hb = m.NewBoolVar("")
                m.AddBoolAnd([a, b]).OnlyEnforceIf(hb)
                m.AddBoolOr([a.Not(), b.Not()]).OnlyEnforceIf(hb.Not())
                terms.append(hb)
            if mode in ("A", "HA"):
                ab = m.NewBoolVar("")
                m.AddBoolAnd([a.Not(), b.Not()]).OnlyEnforceIf(ab)
                m.AddBoolOr([a, b]).OnlyEnforceIf(ab.Not())
                terms.append(ab)
            r = terms[0] if len(terms) == 1 else sum(terms)
        breaklit[key] = r
        return r

    obj_terms = []
    offset = 0

    def penal(const, terms, lo, hi, weight, ub):
        nonlocal offset
        if not terms:
            offset += weight * (pos(lo - const) + (pos(const - hi) if hi is not None else 0))
            return
        e = const + sum(terms)
        if hi is not None and ub > hi:
            d = m.NewIntVar(0, ub - hi, "")
            m.Add(e - hi <= d)
            obj_terms.append(weight * d)
        if lo:
            d = m.NewIntVar(0, lo, "")
            m.Add(lo - e <= d)
            obj_terms.append(weight * d)

    def split(items):
        const, terms = 0, []
        for it in items:
            if is_const(it):
                const += it
            else:
                terms.append(it)
        return const, terms

    def game_slot(i, j):
        """Slot of game (i home, j away): int or linear expression."""
        terms = [s * v for s in range(S) for v in ([x[i, j, s]] if (i, j, s) in x else [])]
        const = 0
        s2 = tt.slot[i, j]
        if (i, s2) in semi and semi[i, s2][0] == j:
            terms.append(s2 * semi[i, s2][1])  # (i, j) is the outside game iff i is at home in s2
        elif not any((i, j, s) in x for s in range(S)):
            const = s2
        return const if not terms else const + sum(terms)

    touched_teams = {t for (t, s) in free_cells} | {t for (t, s) in semi}
    for c in inst.cons:
        if hard_only and not c["hard"]:
            continue
        w = c["w"] * (BIG if (c["hard"] and not hard_only) else 1)
        tag, lo = c["tag"], c["min"]
        if tag == "CA1":
            for t in c["teams"]:
                items = [H(t, s) if c["mode"] == "H" else A(t, s) for s in c["slots"]] if c["mode"] != "HA" else \
                    [1 for s in c["slots"]]
                const, terms = split(items)
                penal(const, terms, lo, c["max"], w, len(c["slots"]))
        elif tag == "CA2":
            for t in c["teams1"]:
                const, terms = games_expr(t, c["teams2"], c["slots"], c["mode"])
                penal(const, terms, lo, c["max"], w, len(c["slots"]))
        elif tag == "CA3":
            k = c["intp"]
            for t in c["teams1"]:
                per = [cell_items(t, s, c["teams2"], c["mode"]) for s in range(S)]
                for f in range(S - k + 1):
                    const = sum(p[0] for p in per[f:f + k])
                    terms = [v for p in per[f:f + k] for v in p[1]]
                    penal(const, terms, lo, c["max"], w, k)
        elif tag == "CA4":
            t1, t2, mode = c["teams1"], c["teams2"], c["mode"]

            def slot_items(s):
                const, terms = 0, []
                for i in t1:
                    cc, ts = cell_items(i, s, t2, mode)
                    const += cc
                    terms += ts
                return const, terms

            if c["every"]:
                for s in c["slots"]:
                    const, terms = slot_items(s)
                    penal(const, terms, lo, c["max"], w, n // 2)
            else:
                const, terms = 0, []
                for s in c["slots"]:
                    cc, ts = slot_items(s)
                    const += cc
                    terms += ts
                penal(const, terms, lo, c["max"], w, len(c["slots"]) * n // 2)
        elif tag == "GA1":
            const, terms = 0, []
            for (h, a) in c["meetings"]:
                terms += [x[h, a, s] for s in c["slots"] if (h, a, s) in x]
                s2 = tt.slot[h, a]
                if (h, s2) in semi and semi[h, s2][0] == a:
                    if s2 in c["slots"]:
                        terms.append(semi[h, s2][1])
                elif not any((h, a, s) in x for s in range(S)):
                    const += 1 if s2 in c["slots"] else 0
            penal(const, terms, lo, c["max"], w, len(c["meetings"]))
        elif tag == "BR1":
            for t in c["teams"]:
                items = [brk(t, s, c["mode"]) for s in c["slots"] if s >= 1]
                const, terms = split(items)
                penal(const, terms, 0, c["intp"], w, len(items))
        elif tag == "BR2":
            items = [brk(t, s, "HA") for t in c["teams"] for s in c["slots"] if s >= 1]
            const, terms = split(items)
            penal(const, terms, 0, c["intp"], w, len(items))
        elif tag == "FA2":
            T = c["teams"]
            sl = set(c["slots"])
            for a_ in range(len(T)):
                for b_ in range(a_ + 1, len(T)):
                    i, j = T[a_], T[b_]
                    if i not in touched_teams and j not in touched_teams:
                        ci = cj = worst = 0
                        for s in range(S):
                            ci += tt.home[i][s]
                            cj += tt.home[j][s]
                            if s in sl:
                                worst = max(worst, abs(ci - cj))
                        offset += w * pos(worst - c["intp"])
                        continue
                    dev = m.NewIntVar(0, S, "")
                    ci, ti, cj, tj = 0, [], 0, []
                    for s in range(S):
                        hi_, hj_ = H(i, s), H(j, s)
                        if is_const(hi_):
                            ci += hi_
                        else:
                            ti.append(hi_)
                        if is_const(hj_):
                            cj += hj_
                        else:
                            tj.append(hj_)
                        if s in sl:
                            diff = (ci - cj) + sum(ti) - sum(tj)
                            m.Add(diff - c["intp"] <= dev)
                            m.Add(-diff - c["intp"] <= dev)
                    obj_terms.append(w * dev)
        elif tag == "SE1":
            T = c["teams"]
            for a_ in range(len(T)):
                for b_ in range(a_ + 1, len(T)):
                    i, j = T[a_], T[b_]
                    si, sj = game_slot(i, j), game_slot(j, i)
                    if is_const(si) and is_const(sj):
                        offset += w * pos(c["k"] - (abs(si - sj) - 1))
                        continue
                    gap = m.NewIntVar(0, S, "")
                    m.AddAbsEquality(gap, si - sj)
                    dev = m.NewIntVar(0, c["k"], "")
                    m.Add(c["k"] - (gap - 1) <= dev)
                    obj_terms.append(w * dev)
    if obj_terms:
        m.Add(sum(obj_terms) + offset <= cur_value)
        m.Minimize(sum(obj_terms))
    for (h, a, s), v in x.items():
        m.AddHint(v, 1 if tt.slot[h, a] == s else 0)
    solver = cp_model.CpSolver()
    solver.parameters.max_time_in_seconds = time_limit
    solver.parameters.num_search_workers = workers
    solver.parameters.random_seed = seed
    st = solver.Solve(m)
    if st not in (cp_model.OPTIMAL, cp_model.FEASIBLE):
        return None
    new = {}
    for (h, a, s), v in x.items():
        if solver.Value(v):
            new[h, a] = s
    # games whose orientation flipped: the outside game takes the reverse orientation
    games = {}
    for (h, a), s in tt.slot.items():
        games[h, a] = s
    for (h, a) in free_games:
        if (h, a) in new:
            games[h, a] = new[h, a]
        elif (h, a) in flip and (a, h) in new:
            # played as (a, h) in the free slot; (h, a) goes to the old slot of (a, h)
            games[a, h] = new[a, h]
            games[h, a] = tt.slot[a, h]
    return [(h, a, s) for (h, a), s in games.items()], solver.StatusName(st) + f" cp={solver.ObjectiveValue() + offset:.0f}"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("instance")
    ap.add_argument("--init", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--time", type=float, default=600)
    ap.add_argument("--sub-time", type=float, default=10)
    ap.add_argument("--workers", type=int, default=os.cpu_count())
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--hard-only", action="store_true")
    ap.add_argument("--stop-feasible", action="store_true")
    ap.add_argument("--k-slots", type=int, default=6)
    ap.add_argument("--k-teams", type=int, default=8)
    ap.add_argument("--log", action="store_true")
    ap.add_argument("--flip", action="store_true", help="slot neighbourhoods may also invert venues of pairs")
    ap.add_argument("--p-target", type=float, default=0.7, help="probability of a neighbourhood around a violated constraint")
    a = ap.parse_args()
    rng = random.Random(a.seed)
    t0 = time.time()
    inst = Inst(a.instance)
    tt = Timetable(inst, read_solution(a.init))
    hard, soft = evaluate(inst, tt)
    value = lambda h, s: h if a.hard_only else BIG * h + s
    it = improved = 0
    hist = []
    while time.time() - t0 < a.time:
        if a.stop_feasible and hard == 0:
            break
        it += 1
        kind = "slots" if rng.random() < 0.5 else "teams"
        per = []
        evaluate(inst, tt, per)
        viol = [i for i, c in enumerate(inst.cons) if per[i] > 0 and (c["hard"] or (hard == 0 and not a.hard_only))]
        if viol and rng.random() < a.p_target:
            c = inst.cons[rng.choice(viol)]
            cs = set(c.get("slots", []))
            ct = set(c.get("teams", []) or c.get("teams1", []))
            if c["tag"] in ("CA4",):
                ct |= set(c["teams2"]) if len(c["teams2"]) <= a.k_teams else set()
            if c["tag"] == "GA1":
                ct = {t for mt in c["meetings"] for t in mt}
            if kind == "slots" and cs and len(cs) <= a.k_slots:
                K = set(cs)
                rest = [s for s in range(inst.S) if s not in K]
                K |= set(rng.sample(rest, a.k_slots - len(K)))
                kind = "slots*"
            elif ct and len(ct) <= a.k_teams:
                kind = "teams*"
                F = set(ct)
                rest = [t for t in range(inst.n) if t not in F]
                F |= set(rng.sample(rest, a.k_teams - len(F)))
        flips = ()
        if kind == "slots*":
            free_cells = {(t, s) for t in range(inst.n) for s in K}
            free_games = [(h, aw) for (h, aw), s in tt.slot.items() if s in K]
        elif kind == "teams*":
            free_games = [(h, aw) for (h, aw) in tt.slot if h in F and aw in F]
            free_cells = {(h, tt.slot[h, aw]) for (h, aw) in free_games} | {(aw, tt.slot[h, aw]) for (h, aw) in free_games}
        elif kind == "slots":
            if inst.phased and rng.random() < 0.5:
                base = 0 if rng.random() < 0.5 else inst.half
                K = set(rng.sample(range(base, base + inst.half), min(a.k_slots, inst.half)))
            else:
                K = set(rng.sample(range(inst.S), a.k_slots))
            free_cells = {(t, s) for t in range(inst.n) for s in K}
            free_games = [(h, aw) for (h, aw), s in tt.slot.items() if s in K]
        else:
            F = set(rng.sample(range(inst.n), a.k_teams))
            free_games = [(h, aw) for (h, aw) in tt.slot if h in F and aw in F]
            free_cells = {(h, tt.slot[h, aw]) for (h, aw) in free_games} | {(aw, tt.slot[h, aw]) for (h, aw) in free_games}
        if a.flip and kind.startswith("slots"):
            fs = set(free_games)
            flips = [g for g in free_games if (g[1], g[0]) not in fs]
        cur = value(hard, soft)
        res = solve_sub(inst, tt, free_games, free_cells, a.hard_only,
                        min(a.sub_time, max(0.1, a.time - (time.time() - t0))), a.workers, rng.randrange(1 << 30), cur,
                        flips)
        if res is None:
            continue
        games, status = res
        if not structure_ok(inst, games):
            print(f"  WARNING: invalid timetable from subproblem ({kind}), ignored", file=sys.stderr, flush=True)
            continue
        nt = Timetable(inst, games)
        h2, s2 = evaluate(inst, nt)
        if value(h2, s2) <= cur:
            if value(h2, s2) < cur:
                improved += 1
            tt, hard, soft = nt, h2, s2
        if a.log:
            print(f"  it {it} {kind} {status}: hard={hard} soft={soft} ({time.time() - t0:.0f}s)", file=sys.stderr,
                  flush=True)
        hist.append((round(time.time() - t0, 1), hard, soft))
    with open(a.out, "w") as f:
        f.write('<?xml version="1.0" encoding="UTF-8"?>\n<Solution>\n  <MetaData>\n')
        f.write(f"    <InstanceName>{os.path.basename(a.instance)}</InstanceName>\n")
        f.write(f"    <SolutionName>cp-lns seed {a.seed}</SolutionName>\n")
        f.write(f'    <ObjectiveValue infeasibility="{hard}" objective="{soft}"/>\n  </MetaData>\n  <Games>\n')
        for h, aw, s in sorted(tt.games(), key=lambda g: (g[2], g[0])):
            f.write(f'    <ScheduledMatch home="{h}" away="{aw}" slot="{s}"/>\n')
        f.write("  </Games>\n</Solution>\n")
    print(json.dumps({"instance": inst.name, "file": a.instance, "init": a.init, "out": a.out, "seed": a.seed,
                      "iterations": it, "improved": improved, "infeasibility": hard, "objective": soft,
                      "feasible": hard == 0, "wall": time.time() - t0, "workers": a.workers,
                      "params": vars(a), "ortools": __import__("ortools").__version__, "host": platform.node()}))


if __name__ == "__main__":
    main()
