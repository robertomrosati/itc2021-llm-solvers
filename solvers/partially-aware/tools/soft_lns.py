#!/usr/bin/env python3
"""Soft-constraint optimisation by large neighbourhood search with CP-SAT subproblems.

The C++ solver first runs for a fraction --ls-frac of the budget (or --ls-time seconds), from
--init or from scratch. By default the fraction follows the number of teams n (ls_frac_auto: 0.5
up to 16 teams, 0.25 with 18, 0.1 from 20 on, linear in between), since the LNS gains more per
second on the larger instances (campaign cluster-2, experiments/2026-10-28-cluster-2/ANALISI-SOFT.md); if its timetable is still infeasible, it keeps the whole budget, since
the LNS needs a feasible start. From there each iteration frees part of the timetable, keeps
the rest fixed and lets CP-SAT minimise the soft cost of tools/cpsat_model.py with the hard
constraints posted as constraints, hinted with the current timetable. Every subproblem solution is therefore feasible, and one that is no worse replaces
the current timetable. Destroy operators:
  slots     k random slots (in the same half on phased instances): their games are free
  window    k consecutive slots: their games are free
  teams     k random teams: the games among them are free
  hotspot   a violated soft constraint, drawn with probability proportional to its cost: the
            games of its teams in (at most k of) its slots, plus k/2 random slots
  venues    every pair keeps its meeting slots, the venues of k random teams' games are free
  pairings  every team keeps its home/away pattern, the games of k random slots are free
Operators are chosen by roulette on scores that decay towards their recent improvements per
second of solving. Each operator's size k grows when its subproblem is solved to optimality
without improvement and shrinks when the subproblem times out. With probability --plateau the
subproblem also penalises, below one unit of soft cost, the free games that keep their slot,
so that a subproblem without a better timetable still moves to a different one of equal cost.
Whenever --stall seconds of LNS bring no improvement, the C++ solver runs for --polish seconds
from the current timetable (with a low starting temperature, --polish-args) and the LNS goes on
from its result if it is no worse; --polish 0 switches this off. With --anneal-frac F > 0 the
phase after the first C++ search instead chooses among three arms, LNS until a stall, a polish
and a full C++ anneal of F * --time seconds, giving each a share of the time that follows its
recent gain per second (arms_loop). With --portfolio K, K independent copies run in parallel
with different seeds, one thread each, and the best timetable is kept (portfolio). The JSON
record gives the peak memory (max_rss_mb, of this process; children_max_rss_mb, of its largest
child) and max_rss_mb_sum, the sum of the peaks of this process and of every process it ran
(with --portfolio, the copies and their C++ children): an upper bound on the memory in use at
any moment, since the peaks need not coincide. --time is wall-clock time from the start of the
process (Python start-up and imports included), END_MARGIN seconds of it kept for the end; with
--portfolio, the copies end PORTFOLIO_MARGIN seconds before it. The defaults are those of the
best variant on the development set (LOG.md, 2026-10-21), with the split of the budget by team
count (cluster-2) and linearization_level=2 in the CP-SAT subproblems (SAT_PARAMS, cluster-3:
experiments/2026-10-31-cluster-3/ANALISI-SOFT.md); --sat-params "" gives the defaults of CP-SAT.
The design follows tools/feas_lns.py, which does the same for the hard constraints.

Usage:
    soft_lns.py INSTANCE.xml --out SOL.xml [--init SOL.xml] [--time 60] [--workers 1] [--seed 1]
                [--iter-time 2] [--ls-frac auto | --ls-time S] [--ls-args ARGS] [--ops slots,window,...]
                [--polish 3] [--stall 5] [--polish-args "--set t_start_factor=0.1"]
                [--anneal-frac 0 [--anneal-args ARGS] [--arms-power 1]]
                [--plateau 0.3] [--redundant none|all|...] [--sat-params linearization_level=2] [--log]
                [--portfolio K]
"""
import argparse
import json
import os
import random
import resource
import shlex
import shutil
import signal
import subprocess
import sys
import tempfile
import time

T_IMPORT = time.time()  # fallback for the start of the process where /proc is missing

from ortools.sat.python import cp_model

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import check  # noqa: E402
import cpsat_model  # noqa: E402
from feas_lns import SOLVER, scope  # noqa: E402

OPS = ("slots", "window", "teams", "hotspot", "venues", "pairings")
SAT_PARAMS = "linearization_level=2"  # CP-SAT parameters of the subproblems (cluster-3)
END_MARGIN = 1.0        # seconds of --time kept for the final check, writing and exit
PORTFOLIO_MARGIN = 2.0  # seconds of --time kept by --portfolio to compare the copies and write the best


def process_start():
    """Wall-clock time at which this process started: --time counts from there, so that the
    start-up of Python and the imports (seconds when many runs start together on a node) are
    part of the budget."""
    try:
        with open("/proc/self/stat") as f:
            ticks = int(f.read().rsplit(")", 1)[1].split()[19])  # field 22, starttime
        with open("/proc/uptime") as f:
            age = float(f.read().split()[0]) - ticks / os.sysconf("SC_CLK_TCK")
        return time.time() - max(0.0, age)
    except (OSError, ValueError, IndexError):
        return T_IMPORT
START = {"slots": 3, "window": 4, "teams": 6, "hotspot": 3, "venues": 4, "pairings": 3}


class SoftLNS:
    def __init__(self, inst, M, games, rng, a):
        self.inst, self.M, self.rng, self.a = inst, M, rng, a
        self.n, self.S = inst["n"], inst["S"]
        self.ops = a.ops
        self.score = {o: 1.0 for o in self.ops}
        self.k = {o: START[o] for o in self.ops}
        half = self.S // 2 if inst["phased"] else self.S
        self.kmax = {"slots": half, "window": self.S, "teams": self.n, "hotspot": self.S, "venues": self.n,
                     "pairings": self.S}
        self.kmin = {"teams": 3}
        self.stats = {o: {"tried": 0, "improved": 0, "equal": 0, "optimal": 0, "seconds": 0.0} for o in self.ops}
        self.soft_terms = [(k, w, d) for k, hard, w, d in M.terms if not hard]
        self.xkeys = list(M.x)
        self.xidx = [M.x[key].index for key in self.xkeys]
        self.slot_idx = {}  # game -> proto indices of its slot variables
        for (i, j, s) in self.xkeys:
            self.slot_idx.setdefault((i, j), [None] * self.S)[s] = M.x[i, j, s].index
        self.base = M.m.clone()  # the model with every game fixed in its current slot
        self.games = []
        self.reset(games)

    def reset(self, games):
        """Makes `games`, a feasible timetable, the current one."""
        res = check.evaluate(self.inst, games)
        assert res["infeasibility"] == 0, "soft_lns needs a feasible timetable"
        old = self.at()
        self.games, self.cost = games, res["objective"]
        self.violated = [(k, pc["cost"]) for k, pc in enumerate(res["per_constraint"])
                         if not pc["hard"] and pc["cost"] > 0]
        self.fix_base(old, self.at())

    def violated_in(self, solver):
        """Soft constraints with a positive cost in the solver's solution, with their costs."""
        cost = {}
        for k, w, d in self.soft_terms:
            v = solver.value(d)
            if v:
                cost[k] = cost.get(k, 0) + w * v
        return sorted(cost.items())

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
        at, n, S, rng = self.at(), self.n, self.S, self.rng
        if op == "slots":
            sl = self.rand_slots(k)
            return {g for g, s in at.items() if s in sl}, []
        if op == "window":
            k = min(k, S)
            w = rng.randrange(S - k + 1)
            return {g for g, s in at.items() if w <= s < w + k}, []
        if op == "teams":
            T = set(rng.sample(range(n), min(max(k, 2), n)))
            return {g for g in at if g[0] in T and g[1] in T}, []
        if op == "hotspot":
            if not self.violated:
                return self.neighbourhood("slots", k)
            ks, ws = zip(*self.violated)
            el = self.inst["cons"][rng.choices(ks, weights=ws)[0]]
            T, sl = scope(el, S)
            if len(sl) > k:
                sl = set(rng.sample(sorted(sl), k))
            extra = self.rand_slots(max(1, k // 2))
            return {g for g, s in at.items() if (s in sl and (g[0] in T or g[1] in T)) or s in extra}, []
        if op == "venues":
            T = set(rng.sample(range(n), min(k, n)))
            free = {g for g in at if g[0] in T or g[1] in T}
            fix = [(self.M.pair(i, j, s).index, 1 if at.get((i, j)) == s or at.get((j, i)) == s else 0)
                   for (i, j) in free if i < j for s in range(S)]
            return free, fix
        if op == "pairings":
            sl = self.rand_slots(k)
            home = {}
            for (i, j), s in at.items():
                home[i, s], home[j, s] = 1, 0
            fix = [(self.M.h[t, s].index, home[t, s]) for t in range(n) for s in sl]
            return {g for g, s in at.items() if s in sl}, fix
        raise ValueError(op)

    def fix_base(self, old, new):
        """Moves the fixed games of the base model from the slots in `old` to those in `new`."""
        V = self.base.proto.variables
        for g, s in new.items():
            if old.get(g) == s:
                continue
            for t, k in enumerate(self.slot_idx[g]):
                d = V[k].domain
                d[0] = d[1] = 1 if t == s else 0

    def subproblem(self, free, fix):
        """Copy of the model with the games outside `free` fixed and the current timetable as hint.

        Does what cpsat_model.Model.fixed_copy and hint do, from a copy of a base model in
        which every game is already fixed, so that only the free games are written: the Python
        loops over all the games would cost more than solving a small subproblem."""
        c = self.base.clone()
        V = c.proto.variables
        at = self.at()
        for g in free:
            for k in self.slot_idx[g]:
                d = V[k].domain
                d[0], d[1] = 0, 1
        for idx, v in fix:
            d = V[idx].domain
            d[0] = d[1] = v
        h = c.proto.solution_hint
        h.vars.extend(self.xidx)
        h.values.extend([1 if at[i, j] == s else 0 for (i, j, s) in self.xkeys])
        return c, at

    def decode(self, solver):
        sol = solver.response_proto.solution
        return [key for key, idx in zip(self.xkeys, self.xidx) if sol[idx]]

    def run(self, deadline, t0, trace, log=None, stall=None):
        """Iterates until the deadline, a zero cost or `stall` seconds without improvement."""
        last = time.time()
        while self.cost > 0 and time.time() < deadline - 0.2 and (stall is None or time.time() - last < stall):
            before = self.cost
            it = self.step(deadline)
            if log is not None:
                log.append((round(time.time() - t0, 3),) + it + (self.cost,))
            if self.cost < before:
                trace.append((round(time.time() - t0, 3), self.cost))
                last = time.time()

    def step(self, deadline):
        ops = self.ops
        op = self.rng.choices(ops, weights=[self.score[o] for o in ops])[0]
        k = self.k[op]
        free, fix = self.neighbourhood(op, k)
        c, at = self.subproblem(free, fix)
        if free and self.rng.random() < self.a.plateau:
            keep = [self.M.x[i, j, at[i, j]] for (i, j) in free]
            c.minimize((len(keep) + 1) * self.M.soft_cost + sum(keep))
        solver = cp_model.CpSolver()
        solver.parameters.max_time_in_seconds = max(0.1, min(self.a.iter_time, deadline - time.time()))
        solver.parameters.num_workers = self.a.workers
        solver.parameters.random_seed = self.rng.randrange(1 << 30)
        for key, value in self.a.sat_params:
            setattr(solver.parameters, key, value)
        t = time.time()
        st = solver.solve(c)
        secs = time.time() - t
        s = self.stats[op]
        s["tried"] += 1
        s["seconds"] += secs
        s["optimal"] += st == cp_model.OPTIMAL
        gain = 0.0
        # with the timetable fixed, the soft cost of the model equals that of check.py
        # (tools/test_cpsat_model.py), which main() checks again on the final timetable
        cost = solver.value(self.M.soft_cost) if st in (cp_model.OPTIMAL, cp_model.FEASIBLE) else None
        if cost is not None and cost <= self.cost:
            better = cost < self.cost
            gain = 1.0 if better else 0.1
            s["improved" if better else "equal"] += 1
            old = self.at()
            self.games, self.cost, self.violated = self.decode(solver), cost, self.violated_in(solver)
            self.fix_base(old, self.at())
        if st == cp_model.OPTIMAL and gain < 1:
            self.k[op] = min(self.kmax[op], max(self.k[op] + 1, int(self.k[op] * 1.25)))
        elif st != cp_model.OPTIMAL:
            self.k[op] = max(self.kmin.get(op, 1), int(self.k[op] * 0.8))
        self.score[op] = 0.8 * self.score[op] + 0.2 * max(gain, 0.02) / max(secs, 0.05)
        return op, k, len(free), solver.status_name(st), round(secs, 3)


def arms_loop(a, lns, cpp_block, deadline, t0, trace, log, rng):
    """After the first C++ search, chooses again and again among three arms:
      lns     LNS iterations until --stall seconds without improvement
      polish  the C++ solver for --polish seconds with --polish-args (low starting temperature)
      anneal  the C++ solver for --anneal-frac of --time with --anneal-args (a full anneal)
    each from the current timetable. Every arm is tried once, in this order; then an arm is drawn
    with probability proportional to (score + 5% of the best score) ** --arms-power / its mean
    duration, so that the expected share of time follows the scores (their squares with power 2,
    which favours the best arm more), and the scores decay towards each arm's recent relative gain
    per second. Returns the statistics of the arms."""
    arms = ["lns"] + (["polish"] if a.polish > 0 else []) + ["anneal"]
    score, dur = {}, {}
    stats = {x: {"tried": 0, "improved": 0, "seconds": 0.0, "gain": 0} for x in arms}
    while time.time() < deadline - 0.2 and lns.cost > 0:
        untried = [x for x in arms if x not in score]
        if untried:
            arm = untried[0]
        else:
            top = max(score.values())
            arm = rng.choices(arms, weights=[(score[x] + 0.05 * top + 1e-12) ** a.arms_power / dur[x]
                                             for x in arms])[0]
        t, before = time.time(), lns.cost
        if arm == "lns":
            lns.run(deadline, t0, trace, log, stall=a.stall)
        else:
            secs = min(a.polish if arm == "polish" else a.anneal_frac * a.time, deadline - time.time() - 0.5)
            if secs < 1:
                lns.run(deadline, t0, trace, log)
                continue
            cpp_block(secs, a.polish_args if arm == "polish" else a.anneal_args,
                      a.seed + 1000 * (sum(st["tried"] for st in stats.values()) + 1))
        secs = max(0.1, time.time() - t)
        rate = (before - lns.cost) / max(1, before) / secs
        score[arm] = rate if arm not in score else 0.7 * score[arm] + 0.3 * rate
        dur[arm] = secs if arm not in dur else 0.7 * dur[arm] + 0.3 * secs
        st = stats[arm]
        st["tried"] += 1
        st["improved"] += lns.cost < before
        st["seconds"] = round(st["seconds"] + secs, 3)
        st["gain"] += before - lns.cost
    return stats


def sat_param(name, value):
    """(name, value) of a CP-SAT parameter given as text, with the type of its current value."""
    cur = getattr(cp_model.CpSolver().parameters, name)
    if isinstance(cur, bool):
        return name, value.lower() in ("1", "true")
    if isinstance(cur, float):
        return name, float(value)
    if hasattr(type(cur), "__members__") and not value.lstrip("-").isdigit():
        return name, type(cur).__members__[value]
    return name, type(cur)(int(value))


LS_FRAC = ((16, 0.5), (18, 0.25), (20, 0.1))  # (teams, fraction of the budget for the first C++ search)


def ls_frac_auto(n):
    """Fraction of the budget for the first C++ search on an instance with n teams: the best of
    0.1, 0.25, 0.5 and 0.75 for each team count of the training set, interpolated linearly."""
    if n <= LS_FRAC[0][0]:
        return LS_FRAC[0][1]
    for (n0, f0), (n1, f1) in zip(LS_FRAC, LS_FRAC[1:]):
        if n <= n1:
            return f0 + (f1 - f0) * (n - n0) / (n1 - n0)
    return LS_FRAC[-1][1]


def rss_mb(who):
    """Peak resident memory in MB (getrusage: RUSAGE_SELF for this process, RUSAGE_CHILDREN for
    the largest of its children that have ended)."""
    return round(resource.getrusage(who).ru_maxrss / 1024, 1)


def cpp_stage(a, inst, init, seconds, args, seed):
    """Runs the C++ solver for `seconds` (from the timetable `init` if given) and returns its timetable."""
    with tempfile.TemporaryDirectory(prefix="soft-lns-") as tmp:
        sol = os.path.join(tmp, "ls.xml")
        cmd = [SOLVER, a.instance, "--time", str(seconds), "--seed", str(seed), "--out", sol]
        if init:
            cpsat_model.write_solution(os.path.join(tmp, "init.xml"), inst, init, "init", 0, 0)
            cmd += ["--init", os.path.join(tmp, "init.xml")]
        p = subprocess.run(cmd + shlex.split(args), check=True, capture_output=True, text=True)
        try:
            info = json.loads(p.stdout.strip().splitlines()[-1])
        except (ValueError, IndexError):
            info = {}
        return check.load_solution(sol), info


def portfolio(a):
    """Runs a.portfolio copies of this script in parallel (one thread each), the copy j with seed
    a.seed + 1000 j and the same other options, writes the best timetable (fewest hard violations,
    then lowest soft cost) to a.out and prints that copy's JSON with the results of all copies.
    Each copy gets the time left until PORTFOLIO_MARGIN seconds before the end of --time (counted
    from the start of this process); a copy still running one second before the end is killed."""
    t0 = process_start()
    end = t0 + a.time
    argv, skip = [], False
    for x in sys.argv[1:]:  # the options of this call, without --out, --seed and --portfolio
        if skip:
            skip = False
        elif x in ("--out", "--seed", "--portfolio"):
            skip = True
        elif not x.startswith(("--out=", "--seed=", "--portfolio=")):
            argv.append(x)
    tmp = tempfile.mkdtemp(prefix="soft-portfolio-")
    seeds = [a.seed + 1000 * j for j in range(a.portfolio)]
    procs = []
    for s in seeds:
        secs = max(1.0, end - PORTFOLIO_MARGIN - time.time())  # the copy's clock starts at its own start
        cmd = [sys.executable, os.path.abspath(__file__)] + argv + [
            "--out", os.path.join(tmp, f"s{s}.xml"), "--seed", str(s), "--time", f"{secs:.3f}"]
        with open(os.path.join(tmp, f"s{s}.out"), "w") as fo, open(os.path.join(tmp, f"s{s}.err"), "w") as fe:
            procs.append(subprocess.Popen(cmd, stdout=fo, stderr=fe, start_new_session=True))
    inst = check.load_instance(a.instance)
    waited = {}
    while len(waited) < len(procs):
        for p in procs:
            if p.pid not in waited:
                pid, status, ru = os.wait4(p.pid, os.WNOHANG)
                if pid:
                    waited[p.pid] = (status, ru)
        if len(waited) < len(procs):
            if time.time() > end - 1:  # a copy that overran: it and its C++ child are killed
                for p in procs:
                    if p.pid not in waited:
                        os.killpg(p.pid, signal.SIGKILL)
                        waited[p.pid] = (None, os.wait4(p.pid, 0)[2])
            time.sleep(0.05)
    results, mem = [], []
    for s, p in zip(seeds, procs):
        status, ru = waited[p.pid]
        p.returncode = "killed" if status is None else os.waitstatus_to_exitcode(status)
        with open(os.path.join(tmp, f"s{s}.out")) as f:
            out = f.read()
        with open(os.path.join(tmp, f"s{s}.err"), errors="replace") as f:
            err = f.read()
        try:
            info = json.loads(out.strip().splitlines()[-1])
        except (ValueError, IndexError):
            info = {}
        # the copy's own sum; for a copy that died without its record, the peak of its largest process
        mem.append(info.get("max_rss_mb_sum", round(ru.ru_maxrss / 1024, 1)))
        sol = os.path.join(tmp, f"s{s}.xml")
        if p.returncode != 0 or not os.path.exists(sol):
            results.append((s, None, None, {"returncode": p.returncode, "stderr_tail": err[-2000:]}))
            continue
        res = check.evaluate(inst, check.load_solution(sol))
        results.append((s, res["infeasibility"], res["objective"], info))
    ok = [r for r in results if r[1] is not None]
    if not ok:
        shutil.rmtree(tmp, ignore_errors=True)
        sys.exit("soft_lns --portfolio: no copy ended with a timetable: "
                 + "; ".join(r[3].get("stderr_tail", "")[-300:] for r in results))
    best = min(ok, key=lambda r: (r[1], r[2]))
    games = check.load_solution(os.path.join(tmp, f"s{best[0]}.xml"))
    shutil.rmtree(tmp, ignore_errors=True)
    cpsat_model.write_solution(a.out, inst, games, "soft_lns", best[1], best[2])
    info = dict(best[3])
    info.update({"seed": a.seed, "time_limit": a.time, "elapsed": round(time.time() - t0, 3),
                 "infeasibility": best[1], "objective": best[2], "feasible": best[1] == 0,
                 "portfolio": [{"seed": s, "infeasibility": inf, "objective": obj, "max_rss_mb_sum": m,
                                **({"error": x} if inf is None else {})} for (s, inf, obj, x), m in zip(results, mem)],
                 "portfolio_best_seed": best[0], "max_rss_mb": rss_mb(resource.RUSAGE_SELF),
                 "children_max_rss_mb": rss_mb(resource.RUSAGE_CHILDREN)})
    info["max_rss_mb_sum"] = round(info["max_rss_mb"] + sum(mem), 1)
    print(json.dumps(info))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("instance")
    ap.add_argument("--out", required=True)
    ap.add_argument("--init")
    ap.add_argument("--time", type=float, default=60)
    ap.add_argument("--workers", type=int, default=1)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--iter-time", type=float, default=2)
    ap.add_argument("--ls-frac", default="auto",
                    help="fraction of --time for the C++ search before the LNS, or auto (ls_frac_auto)")
    ap.add_argument("--ls-time", type=float, help="seconds of C++ search before the LNS (instead of --ls-frac)")
    ap.add_argument("--ls-args", default="", help="extra arguments of the C++ solver")
    ap.add_argument("--polish", type=float, default=3,
                    help="if > 0, after --stall seconds of LNS without improvement run the C++ solver for this many "
                         "seconds from the current timetable, with --polish-args, and go on with the LNS")
    ap.add_argument("--stall", type=float, default=5)
    ap.add_argument("--polish-args", default="--set t_start_factor=0.1")
    ap.add_argument("--anneal-frac", type=float, default=0,
                    help="if > 0, after the first C++ search choose among LNS, polishes and C++ anneals of this "
                         "fraction of --time by their recent gain per second (see arms_loop)")
    ap.add_argument("--anneal-args", default="", help="extra arguments of the C++ solver for the anneals")
    ap.add_argument("--arms-power", type=float, default=1.0,
                    help="with --anneal-frac: the shares of time follow the scores to this power")
    ap.add_argument("--redundant", default="none")
    ap.add_argument("--ops", default=",".join(OPS))
    ap.add_argument("--plateau", type=float, default=0.3)
    ap.add_argument("--sat-params", default=SAT_PARAMS,
                    help="CP-SAT parameters of the subproblems, as name=value,...; they replace SAT_PARAMS, "
                         "and \"\" gives the defaults of CP-SAT")
    ap.add_argument("--log", action="store_true",
                    help="also report every iteration: time, operator, size, free games, status, seconds, cost")
    ap.add_argument("--portfolio", type=int, default=1,
                    help="run this many independent copies in parallel, with seeds --seed + 1000 j, and keep the best")
    a = ap.parse_args()
    if a.portfolio > 1:
        return portfolio(a)
    a.ops = [o for o in a.ops.split(",") if o]
    assert set(a.ops) <= set(OPS), a.ops
    sat_text = a.sat_params
    a.sat_params = [sat_param(*kv.split("=", 1)) for kv in sat_text.split(",") if kv]
    t0 = process_start()
    deadline = t0 + a.time - END_MARGIN
    rng = random.Random(a.seed)
    inst = check.load_instance(a.instance)
    red = {"none": (), "all": cpsat_model.REDUNDANT}.get(a.redundant)
    if red is None:
        red = tuple(r for r in a.redundant.split(",") if r)
    games = check.load_solution(a.init) if a.init else None
    ls_frac = ls_frac_auto(inst["n"]) if a.ls_frac == "auto" else float(a.ls_frac)
    ls_time = a.ls_time if a.ls_time is not None else ls_frac * a.time
    out = {"instance": inst["name"], "file": a.instance, "method": "soft_lns", "seed": a.seed, "time_limit": a.time,
           "workers": a.workers, "iter_time": a.iter_time, "ops": a.ops, "plateau": a.plateau,
           "redundant": list(red), "init": a.init, "ls_time": ls_time, "ls_args": a.ls_args,
           "polish": a.polish, "stall": a.stall, "polish_args": a.polish_args,
           "anneal_frac": a.anneal_frac, "anneal_args": a.anneal_args, "arms_power": a.arms_power,
           "sat_params": sat_text}
    ttff = 0.0 if games and check.evaluate(inst, games)["infeasibility"] == 0 else -1
    if ls_time > 0 or not a.init:
        # without an --init and without a C++ stage, the C++ solver stops at the first feasible timetable
        args = a.ls_args if ls_time > 0 else a.ls_args + " --stop-feasible"
        left = max(0.1, deadline - time.time())
        t1 = time.time() - t0
        games, info = cpp_stage(a, inst, games, min(ls_time, left) if ls_time > 0 else left, args, a.seed)
        if ttff < 0 and info.get("time_to_feasible", -1) >= 0:
            ttff = t1 + info["time_to_feasible"]
    if check.evaluate(inst, games)["infeasibility"] > 0 and time.time() < deadline - 1:
        # still infeasible: the rest of the budget goes to the C++ search (the LNS needs a feasible start)
        t1 = time.time() - t0
        games, info = cpp_stage(a, inst, games, deadline - time.time(), a.ls_args, a.seed + 1)
        if info.get("time_to_feasible", -1) >= 0:
            ttff = t1 + info["time_to_feasible"]
    start = check.evaluate(inst, games)
    out["start_objective"] = start["objective"] if start["infeasibility"] == 0 else None
    out["time_to_feasible"] = ttff
    trace, lns = [], None
    if start["infeasibility"] == 0 and time.time() < deadline - 1:
        M = cpsat_model.Model(inst, hard="constraint", soft=True, redundant=red)
        M.minimize()
        out["build_seconds"] = round(time.time() - t0, 3)
        lns = SoftLNS(inst, M, games, rng, a)
        trace.append((round(time.time() - t0, 3), lns.cost))
        log = [] if a.log else None
        polishes = []

        def cpp_block(secs, args, seed):
            """C++ search from the current timetable; the LNS goes on from its result if no worse."""
            new, _ = cpp_stage(a, inst, lns.games, secs, args, seed)
            before = lns.cost
            res = check.evaluate(inst, new)
            if res["infeasibility"] == 0 and res["objective"] <= before:
                lns.reset(new)
            if lns.cost < before:
                trace.append((round(time.time() - t0, 3), lns.cost))
            return before

        if a.anneal_frac > 0:
            out["arms"] = arms_loop(a, lns, cpp_block, deadline, t0, trace, log, rng)
        while a.anneal_frac <= 0 and time.time() < deadline - 0.2 and lns.cost > 0:
            if a.polish <= 0:
                lns.run(deadline, t0, trace, log)
                break
            lns.run(deadline, t0, trace, log, stall=a.stall)
            secs = min(a.polish, deadline - time.time() - 0.5)
            if secs < 1:
                continue
            before = cpp_block(secs, a.polish_args, a.seed + 1000 * (len(polishes) + 1))
            polishes.append((round(time.time() - t0, 3), before, lns.cost))
        out["polishes"] = polishes
        if log is not None:
            out["log"] = log
        games = lns.games
    res = check.evaluate(inst, games)
    if lns:
        assert res["infeasibility"] == 0 and res["objective"] == lns.cost, (res["infeasibility"], res["objective"], lns.cost)
    cpsat_model.write_solution(a.out, inst, games, "soft_lns", res["infeasibility"], res["objective"])
    out.update({"iterations": sum(s["tried"] for s in lns.stats.values()) if lns else 0,
                "elapsed": round(time.time() - t0, 3), "feasible": res["infeasibility"] == 0,
                "infeasibility": res["infeasibility"], "objective": res["objective"],
                "time_to_best": trace[-1][0] if trace else None, "trace": trace,
                "op_stats": lns.stats if lns else {}, "op_size": lns.k if lns else {},
                "max_rss_mb": rss_mb(resource.RUSAGE_SELF), "children_max_rss_mb": rss_mb(resource.RUSAGE_CHILDREN)})
    out["max_rss_mb_sum"] = round(out["max_rss_mb"] + out["children_max_rss_mb"], 1)
    print(json.dumps(out))


if __name__ == "__main__":
    main()
