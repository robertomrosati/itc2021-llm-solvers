#!/usr/bin/env python3
"""Repair of hard violations by large neighbourhood search with CP-SAT subproblems.

Starting from a timetable (--init, or a short run of the C++ local search), each iteration
frees part of the timetable, keeps the rest fixed and lets CP-SAT minimise the hard violations
of tools/cpsat_model.py (hard="slack"), hinted with the current timetable. A result that is no
worse replaces the current timetable. Destroy operators:
  slots     k random slots (in the same half on phased instances): their games are free
  teams     k random teams: the games among them are free
  violated  a violated hard constraint: the games of its teams in its slots, plus random slots
  venues    every pair keeps its meeting slots, the venues of k random teams' pairs are free
  pairings  every team keeps its home/away pattern, the games of k random slots are free
Operators are chosen by roulette on scores that decay towards their recent improvements, and
each operator's size k grows by half when its subproblem is solved to optimality without
improvement and shrinks by a fifth when the subproblem times out. With probability --plateau
the subproblem also penalises, below one unit of hard cost, the free games that keep their slot,
so that a subproblem without a better timetable still moves to a different one of equal cost.

Usage:
    feas_lns.py INSTANCE.xml --out SOL.xml [--init SOL.xml] [--time 60] [--workers 4] [--seed 1]
                [--iter-time 5] [--ls-time 5] [--redundant none|all|...] [--ops slots,teams,...]
                [--plateau 0.5]
"""
import argparse
import json
import os
import random
import subprocess
import sys
import tempfile
import time

from ortools.sat.python import cp_model

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import check  # noqa: E402
import cpsat_model  # noqa: E402

SOLVER = os.path.join(os.path.dirname(HERE), "solver", "build", "itc_solver")
OPS = ("slots", "teams", "violated", "venues", "pairings")


def scope(el, S):
    """Teams and slots a constraint is about."""
    ints = check.ints
    teams = set(ints(el.get("teams")) + ints(el.get("teams1")) + ints(el.get("teams2")))
    for i, j in check.meetings(el.get("meetings")):
        teams |= {i, j}
    slots = set(ints(el.get("slots"))) if el.get("slots") else set(range(S))
    if el.tag in ("BR1", "BR2"):
        slots |= {s - 1 for s in slots if s >= 1}
    return teams, slots


class LNS:
    """`fixed` lists (proto index, value) pairs fixed in every subproblem (e.g. all venues)."""

    def __init__(self, inst, M, games, rng, a, fixed=()):
        self.inst, self.M, self.rng, self.a = inst, M, rng, a
        self.fixed = list(fixed)
        self.n, self.S = inst["n"], inst["S"]
        self.games = games
        self.cost = check.evaluate(inst, games)["infeasibility"]
        self.violated = self._violated(games)
        self.ops = a.ops
        self.score = {o: 1.0 for o in self.ops}
        start = {"slots": 4, "teams": 6, "violated": 2, "venues": 6, "pairings": 4}
        self.k = {o: start[o] for o in self.ops}
        self.kmax = {"slots": self.S // (2 if inst["phased"] else 1), "teams": self.n, "violated": self.S,
                     "venues": self.n, "pairings": self.S}
        self.stats = {o: {"tried": 0, "improved": 0, "equal": 0} for o in self.ops}

    def _violated(self, games):
        res = check.evaluate(self.inst, games)
        return [k for k, pc in enumerate(res["per_constraint"]) if pc["hard"] and pc["cost"] > 0]

    def at(self):
        return {(i, j): s for i, j, s in self.games}

    def rand_slots(self, k):
        S = self.S
        if self.inst["phased"]:
            half = S // 2
            base = self.rng.choice([0, half])
            return set(self.rng.sample(range(base, base + half), min(k, half)))
        return set(self.rng.sample(range(S), min(k, S)))

    def neighbourhood(self, op, k):
        """Returns (free games, extra variable fixings as (proto index, value))."""
        at, n, rng = self.at(), self.n, self.rng
        if op == "slots":
            sl = self.rand_slots(k)
            return {g for g, s in at.items() if s in sl}, []
        if op == "teams":
            T = set(rng.sample(range(n), min(max(k, 2), n)))
            return {g for g in at if g[0] in T and g[1] in T}, []
        if op == "violated":
            if not self.violated:
                return self.neighbourhood("slots", k)
            el = self.inst["cons"][rng.choice(self.violated)]
            T, sl = scope(el, self.S)
            sl = set(sl) | self.rand_slots(k)
            return {g for g, s in at.items() if s in sl and (g[0] in T or g[1] in T)}, []
        if op == "venues":
            # pairs keep their slots; the games of the chosen teams' pairs may swap venues
            T = set(rng.sample(range(n), min(k, n)))
            free = {g for g in at if g[0] in T or g[1] in T}
            fix = [(self.M.pair(i, j, s).index, 1 if at.get((i, j)) == s or at.get((j, i)) == s else 0)
                   for (i, j) in free if i < j for s in range(self.S)]
            return free, fix
        if op == "pairings":
            # venues stay; the games of k slots may change opponents
            sl = self.rand_slots(k)
            home = {}
            for (i, j), s in at.items():
                home[i, s], home[j, s] = 1, 0
            fix = [(self.M.h[t, s].index, home[t, s]) for t in range(n) for s in sl]
            return {g for g, s in at.items() if s in sl}, fix
        raise ValueError(op)

    def run(self, deadline):
        """Iterates until no hard violation is left or the deadline; returns the improvements."""
        trace = []
        while self.cost > 0 and time.time() < deadline - 0.2:
            before = self.cost
            self.step(deadline)
            if self.cost < before:
                trace.append((time.time(), self.cost))
        return trace

    def step(self, deadline):
        ops = self.ops
        op = self.rng.choices(ops, weights=[self.score[o] for o in ops])[0]
        k = self.k[op]
        free, fix = self.neighbourhood(op, k)
        c = self.M.fixed_copy(self.games, free)
        for idx, v in self.fixed + fix:
            d = c.proto.variables[idx].domain
            d[0] = d[1] = v
        self.M.hint(self.games, model=c)
        at = self.at()
        if free and self.rng.random() < self.a.plateau:
            keep = [self.M.x[i, j, at[i, j]] for (i, j) in free]
            c.minimize((len(keep) + 1) * self.M.hard_cost + sum(keep))
        solver = cp_model.CpSolver()
        solver.parameters.max_time_in_seconds = max(0.1, min(self.a.iter_time, deadline - time.time()))
        solver.parameters.num_workers = self.a.workers
        solver.parameters.random_seed = self.rng.randrange(1 << 30)
        st = solver.solve(c)
        self.stats[op]["tried"] += 1
        gain = 0.0
        if st in (cp_model.OPTIMAL, cp_model.FEASIBLE):
            games = self.M.decode(solver)
            cost = check.evaluate(self.inst, games)["infeasibility"]
            if cost <= self.cost:
                gain = 1.0 if cost < self.cost else 0.1
                self.stats[op]["improved" if cost < self.cost else "equal"] += 1
                self.games, self.cost = games, cost
                self.violated = self._violated(games)
        if st == cp_model.OPTIMAL and gain < 1:
            self.k[op] = min(self.kmax[op], max(self.k[op] + 1, int(self.k[op] * 1.5)))
        elif st != cp_model.OPTIMAL:
            self.k[op] = max(1, int(self.k[op] * 0.8))
        self.score[op] = 0.8 * self.score[op] + 0.2 * max(gain, 0.05)
        return op, k, solver.status_name(st)


def initial(a, inst):
    if a.init:
        return check.load_solution(a.init)
    sol = os.path.join(tempfile.mkdtemp(prefix="feas-lns-"), "init.xml")
    subprocess.run([SOLVER, a.instance, "--time", str(a.ls_time), "--seed", str(a.seed), "--out", sol], check=True,
                   capture_output=True)
    return check.load_solution(sol)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("instance")
    ap.add_argument("--out", required=True)
    ap.add_argument("--init")
    ap.add_argument("--time", type=float, default=60)
    ap.add_argument("--workers", type=int, default=4)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--iter-time", type=float, default=5)
    ap.add_argument("--ls-time", type=float, default=5)
    ap.add_argument("--redundant", default="none")
    ap.add_argument("--ops", default=",".join(OPS))
    ap.add_argument("--plateau", type=float, default=0.5)
    a = ap.parse_args()
    a.ops = [o for o in a.ops.split(",") if o]
    assert set(a.ops) <= set(OPS), a.ops
    t0 = time.time()
    deadline = t0 + a.time
    rng = random.Random(a.seed)
    inst = check.load_instance(a.instance)
    red = {"none": (), "all": cpsat_model.REDUNDANT}.get(a.redundant)
    if red is None:
        red = tuple(r for r in a.redundant.split(",") if r)
    games = initial(a, inst)
    M = cpsat_model.Model(inst, hard="slack", redundant=red)
    M.minimize()
    lns = LNS(inst, M, games, rng, a)
    trace = [(round(time.time() - t0, 3), lns.cost)] + [(round(t - t0, 3), c) for t, c in lns.run(deadline)]
    it = sum(st["tried"] for st in lns.stats.values())
    res = check.evaluate(inst, lns.games)
    cpsat_model.write_solution(a.out, inst, lns.games, "feas_lns", res["infeasibility"], res["objective"])
    ttff = trace[-1][0] if res["infeasibility"] == 0 else -1
    print(json.dumps({"instance": inst["name"], "file": a.instance, "method": "feas_lns", "seed": a.seed,
                      "time_limit": a.time, "workers": a.workers, "iter_time": a.iter_time, "ops": a.ops,
                      "plateau": a.plateau,
                      "redundant": list(red), "init": a.init, "iterations": it, "elapsed": round(time.time() - t0, 3),
                      "feasible": res["infeasibility"] == 0, "infeasibility": res["infeasibility"],
                      "objective": res["objective"], "time_to_feasible": ttff, "trace": trace,
                      "op_stats": lns.stats, "op_size": lns.k}))


if __name__ == "__main__":
    main()
