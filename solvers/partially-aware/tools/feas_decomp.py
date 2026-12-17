#!/usr/bin/env python3
"""Feasibility by decomposition with no-goods from assumption cores (logic-based Benders).

A master proposes part of a timetable and the complete model of tools/cpsat_model.py completes
it. If the completion is infeasible, the master gets the no-good "not all of these together" on
a subset of the proposal that is already infeasible (a core). Two projections (--mode):
  patterns  master: the venue variables h[t, s] alone (Model(venues_only=True)): the hard
            constraints that depend only on the venue patterns and conditions that the venues
            of every feasible timetable satisfy; after each master solution, the subsets of up
            to --subsets teams with too few slots for their internal games in a period are
            added as cuts and the master is solved again. The complete model gets the venues
            fixed in the domains (much faster than assumptions, because presolve then removes
            the games they exclude) and chooses the opponents; cores come from deletion over
            the venues of (team, period) groups, within --core-time seconds
  pairings  master: the full round-robin model with the hard constraints that depend only on
            which pairs meet when (and the lower bounds of GA1, which hold for the pair whatever
            the venue); projection: the pairing variables p[i, j, s], given to the complete
            model as assumptions, whose core CP-SAT returns; the complete model then only
            chooses the venues
Classes of constraints as in tools/features.py. Before the loop, the venues (patterns mode) or
pairings that the presolve of the complete model fixes are fixed in the master too, so that
facts such as "GA1 fixes this game" do not cost one iteration each.
A complete model that times out gives a no-good on the whole projection instead of a core;
the master is hinted with its previous solution after a core and runs without hints after a
timeout. With --repair T, in patterns mode a complete model that times out is followed by up to
T seconds of repair with the venues fixed: the hard-slack model of the opponents for
--iter-time seconds, then LNS (tools/feas_lns.py) from its timetable, before the no-good.
With --core-skip N, after N deletion cores in a row that keep at least 3/4 of the venues (a
no-good that excludes little more than the pattern itself, for --core-time seconds each), cores
are computed only every tenth iteration until one is smaller.
With --lns-first F, the first F of the time goes to tools/feas_lns.py on the whole timetable
(--ls-time seconds of the C++ local search, then LNS with --iter-time subproblems); the
decomposition starts only if that leaves hard violations, and its best timetable is the
fallback output. The cluster runs of 2026-10-26 showed the two methods to be complementary.
--sub-redundant chooses the redundant constraints of the complete model (default all, as
before): with the venues fixed, the "groups" counts make CP-SAT much slower (on the venues of
reference solutions of training instances, 1 of 5 completed within 60 s with them and 5 of 5
without), so the configurations since 2026-10-28 use slot_home,team_home.
--time counts from the start of the process (process_start), imports included.

Usage:
    feas_decomp.py INSTANCE.xml --out SOL.xml [--mode patterns|pairings] [--time 60]
                   [--workers 4] [--seed 1] [--sub-time 10] [--repair 0] [--iter-time 5]
                   [--subsets 5] [--core-time 10] [--core-skip 0] [--lns-first 0] [--ls-time 10]
                   [--sub-redundant all|none|slot_home,team_home,groups]
"""
import argparse
import itertools
import json
import os
import random
import sys
import time

import numpy as np
from ortools.sat.python import cp_model

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check  # noqa: E402
import cpsat_model  # noqa: E402
import feas_lns  # noqa: E402
import features  # noqa: E402

T_IMPORT = time.time()


def process_start():
    """Wall-clock time at which this process started (from /proc): --time counts from there, so
    that the start-up of Python and the imports, seconds when many runs start together on a
    node, are part of the budget."""
    try:
        with open("/proc/self/stat") as f:
            ticks = int(f.read().rsplit(")", 1)[1].split()[19])  # field 22, starttime
        with open("/proc/uptime") as f:
            age = float(f.read().split()[0]) - ticks / os.sysconf("SC_CLK_TCK")
        return time.time() - max(0.0, age)
    except (OSError, ValueError, IndexError):
        return T_IMPORT


def solver_for(seconds, workers, seed):
    s = cp_model.CpSolver()
    s.parameters.max_time_in_seconds = max(0.1, seconds)
    s.parameters.num_workers = workers
    s.parameters.random_seed = seed
    return s


def root_fixings(model, variables, seconds):
    """Values of the 0/1 variables (a dict) that the presolve of `model` fixes."""
    s = cp_model.CpSolver()
    s.parameters.stop_after_presolve = True
    s.parameters.fill_tightened_domains_in_response = True
    s.parameters.max_time_in_seconds = seconds
    s.parameters.num_workers = 1
    st = s.solve(model)
    dom = s.response_proto.tightened_variables
    if st == cp_model.INFEASIBLE or len(dom) == 0:
        return {}
    out = {}
    for k, v in variables.items():
        d = list(dom[v.index].domain)
        if d[0] == d[-1]:
            out[k] = d[0]
    return out


def fixed_venues(M, keys, val):
    """Copy of M's model with the venues h[k] of `keys` fixed to val[k] in the domains."""
    c = M.m.clone()
    for k in keys:
        d = c.proto.variables[M.h[k].index].domain
        d[0] = d[1] = int(val[k])
    return c


def deletion_core(M, val, stop, workers, rng, check_time=1.0):
    """A subset of the venues in `val` that is already infeasible for M, as (key, value) pairs.

    The venues are grouped by team and period (half or season); a group is dropped when the
    rest, fixed in the domains, is still proved infeasible within check_time. Groups whose check
    times out stay, so the result is always a core, minimal only if every check is decided.
    """
    periods, _ = M.periods()
    groups = {(t, p): [(t, s) for s in sl] for t in range(M.n) for p, sl in enumerate(periods)}
    keep = list(groups)
    order = list(groups)
    rng.shuffle(order)
    for g in order:
        if time.time() > stop - check_time:
            break
        trial = [x for x in keep if x != g]
        s = solver_for(check_time, workers, rng.randrange(1 << 30))
        if s.solve(fixed_venues(M, [k for x in trial for k in groups[x]], val)) == cp_model.INFEASIBLE:
            keep = trial
    return [(k, val[k]) for x in keep for k in groups[x]]


def violated_subsets(M, val, kmax, limit):
    """Subsets T of 3..kmax teams whose venues in `val` leave fewer slots for their internal
    games than they need in some period (Miyashiro et al. 2003), most violated first."""
    n, S = M.n, M.S
    H = np.zeros((n, S), dtype=np.int16)
    for (t, s), b in val.items():
        H[t, s] = int(b)
    periods, per = M.periods()
    cuts = []
    for k in range(3, kmax + 1):
        C = np.array(list(itertools.combinations(range(n), k)))
        cnt = H[C].sum(axis=1)
        mn = np.minimum(cnt, k - cnt)
        need = per * k * (k - 1) // 2
        for sl in periods:
            tot = mn[:, list(sl)].sum(axis=1)
            for b in np.nonzero(tot < need)[0]:
                cuts.append((int(need - tot[b]), tuple(int(x) for x in C[b]), sl, need))
    cuts.sort(key=lambda c: -c[0])
    return cuts[:limit]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("instance")
    ap.add_argument("--out", required=True)
    ap.add_argument("--mode", choices=["patterns", "pairings"], default="patterns")
    ap.add_argument("--time", type=float, default=60)
    ap.add_argument("--workers", type=int, default=4)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--sub-time", type=float, default=10)
    ap.add_argument("--repair", type=float, default=0)
    ap.add_argument("--iter-time", type=float, default=5)
    ap.add_argument("--subsets", type=int, default=5, help="patterns mode: largest team subset separated")
    ap.add_argument("--core-time", type=float, default=10, help="patterns mode: time for each deletion core")
    ap.add_argument("--core-skip", type=int, default=0, help="patterns mode: large cores in a row before skipping")
    ap.add_argument("--lns-first", type=float, default=0, help="fraction of the time for LNS on the whole timetable")
    ap.add_argument("--ls-time", type=float, default=10, help="with --lns-first: C++ local search before the LNS")
    ap.add_argument("--sub-redundant", default="all",
                    help="redundant constraints of the complete model: all, none or a list such as slot_home,team_home")
    a = ap.parse_args()
    t0 = process_start()
    deadline = t0 + a.time
    inst = check.load_instance(a.instance)
    n = inst["n"]
    first = lns_first(a, inst, t0) if a.lns_first > 0 else None
    if first is not None and first["cost"] == 0:
        finish(a, inst, t0, first["games"], first["ttff"], {"phase": "lns", "lns": first["stats"]})
        return
    keep = "pairing" if a.mode == "pairings" else "pattern"
    master_cons = [el for el in inst["cons"] if el.get("type") == "HARD" and features.dependency(el, n) == keep]
    if a.mode == "patterns":
        Mm = cpsat_model.Model(inst, venues_only=True)
    else:
        Mm = cpsat_model.Model(dict(inst, cons=master_cons), redundant=cpsat_model.REDUNDANT)
        for el in inst["cons"]:
            if el.tag == "GA1" and el.get("type") == "HARD" and int(el.get("min")) > 0:
                slots = check.ints(el.get("slots"))
                Mm.m.add(sum(Mm.pair(i, j, s) for (i, j) in check.meetings(el.get("meetings")) for s in slots)
                         >= int(el.get("min")))
    sub_red = {"none": (), "all": cpsat_model.REDUNDANT}.get(a.sub_redundant)
    if sub_red is None:
        sub_red = tuple(r for r in a.sub_redundant.split(",") if r)
    Ms = cpsat_model.Model(inst, redundant=sub_red, orient=inst["phased"])
    if Mm.unsupported or Ms.unsupported:
        print(json.dumps({"instance": inst["name"], "error": "unsupported", "which": sorted(Ms.unsupported)}))
        sys.exit(1)
    proj_m = Mm.p if a.mode == "pairings" else Mm.h
    proj_s = Ms.p if a.mode == "pairings" else Ms.h
    by_index = {v.index: k for k, v in proj_s.items()}
    fixed = root_fixings(Ms.m, proj_s, max(1.0, 0.1 * a.time))
    for k, b in fixed.items():
        Mm.m.add(proj_m[k] == b)
    Mr = None
    if a.repair > 0 and a.mode == "patterns":
        Mr = cpsat_model.Model(inst, hard="slack")
        Mr.minimize()
        lns_args = argparse.Namespace(iter_time=a.iter_time, workers=a.workers, plateau=0.5,
                                      ops=["slots", "teams", "violated", "pairings"])
        rng = random.Random(a.seed)
    rng_core = random.Random(a.seed)
    log, games, found, it, best, n_cuts = [], None, False, 0, None, 0
    if first is not None:
        best = (first["cost"], first["games"])
    subs, full_cores, cores_tried = {}, 0, 0
    while time.time() < deadline - 0.2:
        it += 1
        rec = {"it": it}
        while True:
            sm = solver_for(deadline - time.time(), a.workers, a.seed + it)
            st = sm.solve(Mm.m)
            if st not in (cp_model.OPTIMAL, cp_model.FEASIBLE) or a.mode != "patterns" or a.subsets < 3:
                break
            cuts = violated_subsets(Mm, {k: sm.boolean_value(v) for k, v in Mm.h.items()}, a.subsets, 500)
            if not cuts:
                break
            for _, T, sl, need in cuts:
                Mm.subset_cut(T, sl, need)
            n_cuts += len(cuts)
            rec["cuts"] = rec.get("cuts", 0) + len(cuts)
        rec.update({"t": round(time.time() - t0, 2), "master": sm.status_name(st)})
        if st not in (cp_model.OPTIMAL, cp_model.FEASIBLE):
            log.append(rec)
            break
        if a.mode == "pairings":
            games = Mm.decode(sm)
        val = {k: sm.boolean_value(v) for k, v in proj_m.items()}
        # pairings: the true literals fix the rest; patterns: every venue is assumed
        lits = [(k, b) for k, b in val.items() if b or a.mode == "patterns"]
        if a.mode == "pairings":
            c = Ms.m.clone()
            Ms.hint(games, model=c)
            c.add_assumptions([proj_s[k] if b else proj_s[k].negated() for k, b in lits])
        else:
            # venues fixed in the domains: presolve then drops the games they exclude, which
            # refutes or solves far faster than assumptions; cores come from deletion_core
            c = fixed_venues(Ms, val, val)
        ss = solver_for(min(a.sub_time, deadline - time.time()), a.workers, a.seed + it)
        st2 = ss.solve(c)
        rec["sub"], rec["t_sub"] = ss.status_name(st2), round(time.time() - t0, 2)
        subs[rec["sub"]] = subs.get(rec["sub"], 0) + 1
        if st2 in (cp_model.OPTIMAL, cp_model.FEASIBLE):
            games = Ms.decode(ss)
            found = True
            log.append(rec)
            break
        if st2 == cp_model.UNKNOWN and Mr is not None and time.time() < deadline - 1:
            stop = min(deadline, time.time() + a.repair)
            cr = Mr.m.clone()
            for k, b in val.items():
                d = cr.proto.variables[Mr.h[k].index].domain
                d[0] = d[1] = int(b)
            sr = solver_for(min(a.iter_time, stop - time.time()), a.workers, a.seed + it)
            if sr.solve(cr) in (cp_model.OPTIMAL, cp_model.FEASIBLE):
                lns = feas_lns.LNS(inst, Mr, Mr.decode(sr), rng, lns_args,
                                   fixed=[(Mr.h[k].index, int(b)) for k, b in val.items()])
                lns.run(stop)
                rec["repair"] = lns.cost
                if best is None or lns.cost < best[0]:
                    best = (lns.cost, lns.games)
                if lns.cost == 0:
                    games, found = lns.games, True
                    rec["t_sub"] = round(time.time() - t0, 2)
                    log.append(rec)
                    break
        skip = a.core_skip > 0 and full_cores >= a.core_skip and it % 10
        if st2 == cp_model.INFEASIBLE and a.mode == "patterns" and not skip:
            core = deletion_core(Ms, val, min(deadline, time.time() + a.core_time), a.workers, rng_core)
            cores_tried += 1
            full_cores = full_cores + 1 if 4 * len(core) >= 3 * len(val) else 0
        elif st2 == cp_model.INFEASIBLE and a.mode == "pairings":
            core = []
            for lit in ss.sufficient_assumptions_for_infeasibility():
                k = by_index[lit if lit >= 0 else -lit - 1]
                core.append((k, lit >= 0))
        else:
            core = lits
        rec["core"] = len(core)
        Mm.m.add_bool_or([proj_m[k].negated() if b else proj_m[k] for k, b in core])
        Mm.m.clear_hints()
        if st2 == cp_model.INFEASIBLE:  # stay close to this solution
            for k, v in proj_m.items():
                Mm.m.add_hint(v, val[k])
        log.append(rec)
    if not found and best is not None:
        games = best[1]
    extra = {"phase": "decomp", "master_constraints": len(master_cons), "root_fixed": len(fixed), "subset_cuts": n_cuts,
             "iterations": it, "subs": subs, "cores": cores_tried, "log": log[-50:]}
    if first is not None:
        extra["lns"] = first["stats"]
    finish(a, inst, t0, games, log[-1]["t_sub"] if found else -1, extra)


def lns_first(a, inst, t0):
    """tools/feas_lns.py on the whole timetable for the first --lns-first of the time."""
    la = argparse.Namespace(instance=a.instance, init=None, ls_time=min(a.ls_time, a.lns_first * a.time), seed=a.seed,
                            iter_time=a.iter_time, workers=a.workers, plateau=0.5, ops=list(feas_lns.OPS))
    games = feas_lns.initial(la, inst)
    M = cpsat_model.Model(inst, hard="slack")
    M.minimize()
    lns = feas_lns.LNS(inst, M, games, random.Random(a.seed), la)
    lns.run(t0 + a.lns_first * a.time)
    return {"cost": lns.cost, "games": lns.games, "ttff": round(time.time() - t0, 3) if lns.cost == 0 else -1,
            "stats": {"cost": lns.cost, "iterations": sum(st["tried"] for st in lns.stats.values()),
                      "elapsed": round(time.time() - t0, 3)}}


def finish(a, inst, t0, games, ttff, extra):
    out = {"instance": inst["name"], "file": a.instance, "method": "feas_decomp", "mode": a.mode, "seed": a.seed,
           "time_limit": a.time, "workers": a.workers, "sub_time": a.sub_time, "repair": a.repair,
           "iter_time": a.iter_time, "subsets": a.subsets, "core_time": a.core_time, "core_skip": a.core_skip,
           "lns_first": a.lns_first, "ls_time": a.ls_time, "sub_redundant": a.sub_redundant}
    out.update(extra)
    out["elapsed"] = round(time.time() - t0, 3)
    if games is not None:
        res = check.evaluate(inst, games)
        cpsat_model.write_solution(a.out, inst, games, f"feas_decomp_{a.mode}", res["infeasibility"], res["objective"])
        out.update({"feasible": res["infeasibility"] == 0, "infeasibility": res["infeasibility"],
                    "objective": res["objective"], "time_to_feasible": ttff if res["infeasibility"] == 0 else -1})
    else:
        out.update({"feasible": False, "time_to_feasible": -1})
    print(json.dumps(out))


if __name__ == "__main__":
    main()
