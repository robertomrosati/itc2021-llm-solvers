#!/usr/bin/env python3
"""The solver as one command: feasibility first, then the soft constraints.

Phase 1 runs tools/feas_decomp.py with FEAS_ARGS for at most --feas-time seconds (default: all
of --time), and stops at the first feasible timetable: the C++ local search for up to 10 s, LNS
on the whole timetable until a tenth of the phase, then the decomposition on the venue patterns
(the choices and the campaigns behind them are in LOG.md, experiments/2026-10-31-feas-cluster2/ and
experiments/2026-11-01-feas-cluster3/).
Phase 2, if at least MIN_SOFT seconds are left, runs tools/soft_lns.py with SOFT_ARGS for that
time: --init from the timetable of phase 1 if it is feasible, otherwise from scratch (phase 1
failed, or stopped early, or --feas-time left time over), since the C++ search of soft_lns also
looks for feasibility. The output file holds the best timetable of the two phases according to
tools/check.py: feasible first, then lower objective.

For tools/bench.py (method "command"): --time counts from the start of this process, and each
phase gets the time left minus MARGIN seconds (both
children also count their --time from their own start), and a phase is killed, with all its
descendants, only KILL_GRACE seconds after its own limit, so that a late child still writes its
timetable; the children run in this process group and are waited
for (their output is captured, their stderr passed on); the last line of stdout is one JSON
record with time_to_feasible, infeasibility and objective (tools/check.py) and the two phases'
own records; the exit code is 0 when a timetable is written, and otherwise 1 only if a phase
failed (exit code or kill). The soft phase uses SOFT_WORKERS threads; SOFT_ARGS can give more
(the portfolio of soft_lns copies, one per --workers; the sum of their peak memory is
soft_max_rss_mb_sum in the JSON record).

Usage:
    solve.py INSTANCE.xml --out SOL.xml [--time 1800] [--workers 8] [--seed 1] [--feas-time T]
"""
import argparse
import json
import os
import resource
import shutil
import signal
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import check  # noqa: E402

T_IMPORT = time.time()

# phase 1: the options of feas-decomp-lns-sub300-norepair-1800, the best of cluster-3 on the hard instances
# (subproblem of 300 s, no repair; experiments/2026-11-01-feas-cluster3/)
FEAS_ARGS = ["--mode", "patterns", "--sub-time", "300", "--repair", "0", "--iter-time", "10", "--core-skip", "3",
             "--lns-first", "0.1", "--ls-time", "10", "--sub-redundant", "slot_home,team_home"]
# phase 2: the defaults of tools/soft_lns.py, one independent copy per thread ("{workers}" is --workers)
SOFT_ARGS = ["--portfolio", "{workers}"]
SOFT_WORKERS = 1
MARGIN = 5.0       # seconds kept back from each phase for start-up and writing
KILL_GRACE = 60.0  # a phase is killed this many seconds after its own limit
MIN_SOFT = 10.0    # phase 2 runs only with at least this many seconds left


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


def descendants(pid):
    """The pids of the live descendants of `pid` (Linux: the parent pids in /proc/*/stat)."""
    parent = {}
    for d in os.listdir("/proc"):
        if d.isdigit():
            try:
                with open(f"/proc/{d}/stat") as f:
                    parent[int(d)] = int(f.read().rsplit(")", 1)[1].split()[1])
            except (OSError, ValueError, IndexError):
                pass
    found, todo = [], [pid]
    while todo:
        kids = [c for c, pp in parent.items() if pp == todo[-1]]
        todo.pop()
        found += kids
        todo += kids
    return found


def run(cmd, seconds):
    """Runs a child for at most `seconds` (then it and its descendants get SIGKILL): exit code,
    seconds, its JSON record or None, and the CPU seconds and peak memory of the children so far
    (getrusage: the peak is that of the largest single process, not a sum over processes running
    together)."""
    t = time.time()
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, text=True)
    try:
        out, _ = p.communicate(timeout=max(1.0, seconds))
        code = p.returncode
    except subprocess.TimeoutExpired:
        for q in [p.pid] + descendants(p.pid):
            try:
                os.kill(q, signal.SIGKILL)
            except ProcessLookupError:
                pass
        out, _ = p.communicate()
        code = "killed"
    rec = None
    for line in reversed(out.strip().splitlines()):
        try:
            rec = json.loads(line)
            break
        except ValueError:
            continue
    ru = resource.getrusage(resource.RUSAGE_CHILDREN)
    return {"returncode": code, "seconds": round(time.time() - t, 3), "output": rec,
            "children_cpu": round(ru.ru_utime + ru.ru_stime, 1), "children_max_rss_mb": round(ru.ru_maxrss / 1024, 1)}


def evaluate(inst, path):
    """(infeasibility, objective) of the timetable in `path`, or None if there is none."""
    if not os.path.exists(path):
        return None
    try:
        res = check.evaluate(inst, check.load_solution(path))
    except Exception:  # an unreadable or partial file counts as no timetable
        return None
    return res["infeasibility"], res["objective"]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("instance")
    ap.add_argument("--out", required=True)
    ap.add_argument("--time", type=float, default=1800)
    ap.add_argument("--workers", type=int, default=8)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--feas-time", type=float, help="limit of phase 1 (default: --time)")
    a = ap.parse_args()
    t0 = process_start()
    deadline = t0 + a.time
    inst = check.load_instance(a.instance)
    tmp = tempfile.mkdtemp(prefix="solve-")
    py = sys.executable
    out = {"instance": inst["name"], "file": a.instance, "method": "solve", "seed": a.seed, "time_limit": a.time,
           "workers": a.workers, "feas_time": a.feas_time, "feas_args": FEAS_ARGS, "soft_args": SOFT_ARGS,
           "soft_workers": SOFT_WORKERS, "margin": MARGIN, "min_soft": MIN_SOFT}
    best, best_val, ttff = None, None, -1

    def offer(path, start, rec):
        """Keeps the timetable in `path` if it is better: feasible first, then lower objective."""
        nonlocal best, best_val, ttff
        val = evaluate(inst, path)
        if val is None:
            return None
        if best_val is None or (val[0], val[1]) < best_val:
            best, best_val = path, val
        if val[0] == 0 and ttff < 0:
            t = (rec or {}).get("time_to_feasible")
            ttff = round(start - t0 + t, 3) if isinstance(t, (int, float)) and t >= 0 else round(time.time() - t0, 3)
        return val

    # phase 1: feasibility
    f_time = min(a.feas_time or a.time, a.time) - MARGIN - (time.time() - t0)
    if f_time >= 1:
        p1 = os.path.join(tmp, "feas.xml")
        start = time.time()
        r1 = run([py, os.path.join(HERE, "feas_decomp.py"), a.instance, "--out", p1, "--time", f"{f_time:.1f}",
                  "--workers", str(a.workers), "--seed", str(a.seed)] + FEAS_ARGS, f_time + KILL_GRACE)
        r1["result"] = offer(p1, start, r1["output"])
        out["feasibility"] = r1

    # phase 2: soft constraints, from the feasible timetable or, without one, from scratch
    left = deadline - time.time() - MARGIN
    if left >= MIN_SOFT:
        init = best if best_val is not None and best_val[0] == 0 else None
        p2 = os.path.join(tmp, "soft.xml")
        cmd = [py, os.path.join(HERE, "soft_lns.py"), a.instance, "--out", p2, "--time", f"{left:.1f}",
               "--workers", str(SOFT_WORKERS), "--seed", str(a.seed)]
        cmd += [x.replace("{workers}", str(a.workers)) for x in SOFT_ARGS]
        if init is not None:
            cmd += ["--init", init]
        start = time.time()
        r2 = run(cmd, left + KILL_GRACE)
        r2["from_scratch"] = init is None
        r2["result"] = offer(p2, start, r2["output"])
        out["soft"] = r2
        out["soft_max_rss_mb_sum"] = (r2["output"] or {}).get("max_rss_mb_sum")

    if best is not None:
        shutil.copyfile(best, a.out)
    shutil.rmtree(tmp, ignore_errors=True)
    out.update({"elapsed": round(time.time() - t0, 3), "time_to_feasible": ttff,
                "feasible": best_val is not None and best_val[0] == 0,
                "infeasibility": best_val[0] if best_val else None, "objective": best_val[1] if best_val else None})
    print(json.dumps(out))
    failed = any(out[k]["returncode"] != 0 for k in ("feasibility", "soft") if k in out)
    sys.exit(0 if best is not None or not failed else 1)


if __name__ == "__main__":
    main()
