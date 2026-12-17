#!/usr/bin/env python3
"""The complete solver: one run on one instance with one seed and a time budget.

  1. local search (itc solve): feasibility phase with constraint weighting, --sa-procs runs in
     parallel for at most a share of the budget (--feas-share);
  2. if no feasible timetable was found: first-break-then-schedule with CP-SAT
     (solver/cp/hard.py), at most another share of the budget (--hard-share);
  3. optimisation of the soft constraints: --sa-procs simulated annealing runs in parallel
     (itc solve --init, different seeds) from the best timetable for a share --sa-first of the
     remaining time, keeping the best; then, if there is time for rounds of at least
     --min-round s, alternating rounds of large neighbourhood search with CP-SAT on the soft
     objective (solver/cp/hybrid.py --soft, hard constraints imposed) and of parallel annealing
     from the best. An LNS round that does not improve doubles the number of rounds before
     the next LNS round.
The same steps and parameters are used for every instance (rule 11); the only decisions
taken during the run depend on what the run itself has found.

Usage:
  solver/solve.py INSTANCE.xml --out SOL.xml --seed N --time SEC [--workers N] [--log FILE]
Prints one JSON line: instance, commit, seed, budget, machine, times, feasibility and
objective (internal evaluator; the archived numbers come from tools/validate.py).
"""
import argparse
import json
import os
import platform
import resource
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ITC = os.path.join(ROOT, "solver", "build", "itc")
PY_CP = os.environ.get("ITC_CP_PYTHON", "/opt/py38/bin/python")

# Parameters of the optimisation phase (same for every instance).
OPT = ["--cool", "time", "--t0", "auto", "--t1", "auto", "--t0-mult", "10", "--t1-mult", "0.02", "--hw", "100",
       "--adapt", "10000", "--hw-min", "20", "--adapt-up", "1.05", "--restart-after", "300000"]
# Parameters of the feasibility search, a portfolio of two configurations (the parallel runs of
# step 1 alternate between them). Both raise the dynamic weights of the violated constraints
# every 200 iterations and use compound moves (pairing change + venue repair):
#  - FEAS_RESTART: runs of 2e6 iterations, restarted from new initial timetables; the weights
#    grow without bound inside a run, which forces the last violations out (best on most
#    instances);
#  - FEAS_SMOOTH: one long run with the weights smoothed every 5000 iterations; it keeps moving
#    where unbounded weights freeze the search (best on Middle 1-like instances, experiment F009).
COMPOUND = ["--f-compound", "0.1", "--compound-cap", "16", "--compound-steps", "2"]
FEAS_RESTART = ["--f-bump", "200", "--f-iters", "2e6", "--f-t0", "0.5", "--f-t1", "0.05"] + COMPOUND
FEAS_SMOOTH = ["--f-bump", "200", "--f-iters", "1e9", "--f-t0", "0.5", "--f-t1", "0.05", "--f-smooth", "5000",
               "--f-smooth-rho", "0.5"] + COMPOUND
FEAS = [FEAS_RESTART, FEAS_SMOOTH]
# Parameters of the CP-SAT large neighbourhood search on the soft objective.
LNS = ["--kinds", "wgames,tgames,opp,venue", "--sub-time", "20", "--opp-time", "60", "--adaptive", "1"]


def run_itc(args, log):
    p = subprocess.run([ITC, "solve"] + args, stdout=subprocess.PIPE, stderr=log, text=True)
    return parse_last_json(p.stdout)


def parse_last_json(text):
    line = text.strip().splitlines()[-1] if text.strip() else "{}"
    try:
        return json.loads(line)
    except json.JSONDecodeError:
        return {"error": text[-200:]}


def run_parallel_until_feasible(cmds, log):
    """Run the commands in parallel; as soon as one ends with a feasible timetable, stop the
    others. Returns the parsed JSON outputs ({} for the stopped ones)."""
    procs = [subprocess.Popen(c, stdout=subprocess.PIPE, stderr=log, text=True) for c in cmds]
    outs = [None] * len(procs)
    while any(o is None for o in outs):
        for i, p in enumerate(procs):
            if outs[i] is None and p.poll() is not None:
                outs[i] = parse_last_json(p.communicate()[0])
                if outs[i].get("feasible"):
                    for j, q in enumerate(procs):
                        if outs[j] is None:
                            q.kill()
                            q.communicate()
                            outs[j] = {}
        time.sleep(0.2)
    return outs


def run_parallel(cmds, log):
    """Run the commands in parallel; return their parsed JSON outputs (stderr to log)."""
    procs = [subprocess.Popen(c, stdout=subprocess.PIPE, stderr=log, text=True) for c in cmds]
    return [parse_last_json(p.communicate()[0]) for p in procs]


def repo_commit():
    """Commit of the repository the solver runs from (with -dirty if solver/ has changes)."""
    try:
        c = subprocess.run(["git", "-C", ROOT, "rev-parse", "--short", "HEAD"], capture_output=True, text=True).stdout.strip()
        d = subprocess.run(["git", "-C", ROOT, "status", "--porcelain", "--untracked-files=no", "--", "solver"],
                           capture_output=True, text=True).stdout.strip()
        return c + ("-dirty" if d else "") if c else None
    except OSError:
        return None


def solver_commit():
    """Last commit that changed solver/ (the code actually run, whatever HEAD is)."""
    try:
        c = subprocess.run(["git", "-C", ROOT, "log", "-1", "--format=%h", "--", "solver"],
                           capture_output=True, text=True).stdout.strip()
        return c or None
    except OSError:
        return None


def save(src, dst):
    """Copy the current best timetable to the output file (atomically), so that a run killed at
    a time limit still leaves its best solution."""
    if os.path.exists(src) and os.path.abspath(src) != os.path.abspath(dst):
        shutil.copyfile(src, dst + ".tmp")
        os.replace(dst + ".tmp", dst)


def evaluate(instance, sol, log):
    """Internal evaluation of a timetable (zero-iteration run)."""
    return run_itc([instance, "--init", sol, "--f-tries", "0", "--iters", "0", "--log", "0"], log)


def key(r):
    """Order of solutions: feasible first, then hard violations, then soft penalty."""
    if not r or r.get("infeasibility") is None:
        return (2, 0, 0)
    return (0 if r.get("feasible") else 1, r.get("infeasibility") or 0, r.get("objective") or 0)


def feasibility(a, res, tmp, elapsed, log):
    """Steps 1 and 2; returns the starting timetable of the optimisation and its feasibility."""
    # 1. local search feasibility: --sa-procs runs in parallel (different seeds), the first
    # feasible one stops the others, otherwise the least infeasible is kept
    t1 = time.time()
    outs = [os.path.join(tmp, f"feas_{k}.xml") for k in range(a.sa_procs)]
    rs = run_parallel_until_feasible(
        [[ITC, "solve", a.instance, "--seed", str(a.seed + 1000 * k), "--time", str(a.feas_share * a.time),
          "--iters", "1", "--log", "0", "--out", outs[k]] + FEAS[k % len(FEAS)] for k in range(a.sa_procs)], log)
    b = min(range(a.sa_procs), key=lambda k: key(rs[k]))
    r1, f1 = rs[b], outs[b]
    res["steps"].append({"step": "ls-feasibility", "wall": time.time() - t1, "feasible": r1.get("feasible"),
                         "infeasibility": r1.get("infeasibility"),
                         "runs": [r.get("infeasibility") for r in rs]})
    for k in ("instance", "commit", "host", "cpu_model", "cores"):
        res[k] = r1.get(k)
    start, feasible = f1, bool(r1.get("feasible"))
    save(f1, a.out)

    # 2. CP-SAT decomposition if needed
    if not feasible and os.path.exists(f1):
        f2 = os.path.join(tmp, "hard.xml")
        budget = min(a.hard_share * a.time, 0.9 * a.time - elapsed())
        cmd = [PY_CP, os.path.join(ROOT, "solver", "cp", "hard.py"), a.instance, "--out", f2, "--time",
               str(budget), "--workers", str(a.workers), "--seed", str(a.seed), "--init", f1,
               "--init-time", str(min(budget / 3, 900)), "--feas", " ".join(FEAS_RESTART),
               "--feas-full", " ".join(FEAS_SMOOTH)]
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=log, text=True)
        try:
            r2 = json.loads(p.stdout.strip().splitlines()[-1])
        except (json.JSONDecodeError, IndexError):
            r2 = {}
        res["steps"].append({"step": "cp-decomposition", "wall": r2.get("wall"),
                             "infeasibility_cp": r2.get("infeasibility_cp"), "samples": len(r2.get("samples", []))})
        if r2.get("infeasibility_cp") == 0 and os.path.exists(f2):
            start, feasible = f2, True
        elif os.path.exists(f2) and r2.get("infeasibility_cp") is not None and \
                r2["infeasibility_cp"] < (r1.get("infeasibility") or 1 << 30):
            start = f2
        save(start, a.out)

    return start, feasible


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("instance")
    ap.add_argument("--out", required=True)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--time", type=float, required=True)
    ap.add_argument("--workers", type=int, default=4, help="CP-SAT workers (step 2; fewer than 4 work badly)")
    ap.add_argument("--feas-share", type=float, default=0.2)
    # hard.py stops as soon as it finds a feasible timetable, so a large share costs time only on
    # the instances where it is needed
    ap.add_argument("--hard-share", type=float, default=0.7)
    ap.add_argument("--sa-first", type=float, default=0.75, help="share of the optimisation time of the first SA round")
    ap.add_argument("--min-round", type=float, default=120, help="minimum time of a tail round (LNS or SA)")
    ap.add_argument("--lns", type=int, default=1, help="CP-SAT LNS rounds on (1) or off (0)")
    ap.add_argument("--sa-procs", type=int, default=4, help="parallel SA runs")
    ap.add_argument("--o-compound", type=float, default=0, help="compound moves in the optimisation SA (probability)")
    ap.add_argument("--init", help="skip steps 1-2 and optimise from this timetable")
    ap.add_argument("--log")
    a = ap.parse_args()
    t0 = time.time()
    elapsed = lambda: time.time() - t0  # noqa: E731
    log = open(a.log, "w") if a.log else subprocess.DEVNULL
    tmp = tempfile.mkdtemp(prefix="solve_")
    res = {"file": a.instance, "seed": a.seed, "time_limit": a.time, "workers": a.workers, "steps": [],
           "repo_commit": repo_commit(), "solver_commit": solver_commit()}

    if a.init:  # optimisation only, from a given timetable
        r0 = evaluate(a.instance, a.init, log)
        for k in ("instance", "commit", "host", "cpu_model", "cores"):
            res[k] = r0.get(k)
        res["init"] = a.init
        start, feasible = a.init, bool(r0.get("feasible"))
    else:
        start, feasible = feasibility(a, res, tmp, elapsed, log)

    # 3-4. optimisation. First round: sa_procs annealing runs in parallel from the starting
    # timetable (different seeds; the best one is kept) for a share sa_first of the time (a long
    # single descent is better than several short ones, tuning bench T001-T010). Then, if each
    # round can last at least min_round seconds, tail rounds on the rest: a CP-SAT LNS round on
    # the soft objective (from a feasible timetable) followed by an annealing round from the
    # best. An LNS round that does not improve doubles the number of rounds to wait before the
    # next one (the LNS helps on tightly constrained instances and wastes time on the others;
    # the run decides from its own results).
    t_opt = max(1.0, a.time - elapsed())
    tail = (1 - a.sa_first) * t_opt
    n_tail = int(tail // (2 * a.min_round))
    first_time = t_opt if n_tail == 0 else a.sa_first * t_opt
    round_time = tail / (2 * n_tail) if n_tail else 0
    cur, cur_r = start, evaluate(a.instance, start, log)
    save(cur, a.out)
    lns_wait, lns_skip, rnd = 1, 0, 0
    sa_log, lns_log = [], []
    while a.time - elapsed() > 1:
        rnd += 1
        if rnd > 1 and n_tail == 0:
            break
        t_sa = max(1.0, min(first_time if rnd == 1 else round_time, a.time - elapsed()))
        cmds, outs = [], []
        for k in range(a.sa_procs):
            o = os.path.join(tmp, f"sa_{rnd}_{k}.xml")
            outs.append(o)
            cmds.append([ITC, "solve", a.instance, "--seed", str(a.seed * 1000 + rnd * 10 + k), "--time", str(t_sa),
                         "--init", cur, "--f-tries", "1000" if not cur_r.get("feasible") else "0", "--log", "0",
                         "--out", o] + FEAS_RESTART + OPT + ["--o-compound", str(a.o_compound)])
        rs = run_parallel(cmds, log)
        bk = min(range(len(rs)), key=lambda k: key(rs[k]))
        sa_log.append([r.get("objective") if r.get("feasible") else None for r in rs])
        if os.path.exists(outs[bk]) and key(rs[bk]) <= key(cur_r):
            cur, cur_r = outs[bk], rs[bk]
            save(cur, a.out)
        remaining = a.time - elapsed()
        if not cur_r.get("feasible") or remaining < 10 or a.lns == 0 or n_tail == 0:
            continue
        if lns_skip > 0:
            lns_skip -= 1
            continue
        f4 = os.path.join(tmp, f"lns_{rnd}.xml")
        t_lns = min(round_time, remaining)
        cmd = [PY_CP, os.path.join(ROOT, "solver", "cp", "hybrid.py"), a.instance, "--init", cur, "--out", f4,
               "--soft", "--time", str(t_lns), "--workers", str(a.workers), "--seed", str(a.seed * 1000 + rnd)] + LNS
        subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=log, text=True)
        r4 = evaluate(a.instance, f4, log) if os.path.exists(f4) else {}
        improved = bool(r4) and key(r4) < key(cur_r)
        lns_log.append([cur_r.get("objective"), r4.get("objective")])
        if improved:
            cur, cur_r = f4, r4
            save(cur, a.out)
            lns_wait = 1
        else:
            lns_skip = lns_wait
            lns_wait *= 2
    res["steps"].append({"step": "optimisation", "rounds": rnd, "first_time": first_time, "round_time": round_time,
                         "sa": sa_log,
                         "lns": lns_log})
    final, final_r = cur, cur_r
    save(final, a.out)
    res.update({"feasible": final_r.get("feasible"), "infeasibility": final_r.get("infeasibility"),
                "objective": final_r.get("objective"), "out": a.out, "wall": elapsed(),
                "cpu": resource.getrusage(resource.RUSAGE_CHILDREN).ru_utime
                + resource.getrusage(resource.RUSAGE_CHILDREN).ru_stime,
                "params": {"feas_share": a.feas_share, "hard_share": a.hard_share, "sa_first": a.sa_first,
                           "min_round": a.min_round, "sa_procs": a.sa_procs, "lns_on": a.lns, "opt": " ".join(OPT), "o_compound": a.o_compound, "feas": [" ".join(f) for f in FEAS], "lns": " ".join(LNS)}})
    print(json.dumps(res), flush=True)


if __name__ == "__main__":
    main()
