#!/usr/bin/env python3
"""Select the solutions published in this repository from the run records of the two
development repositories (private), and copy them into solutions/.

This script documents how solutions/ was built; it is not needed to use the solvers or to
check the solutions (scripts/validate.py does that). It reads:

  --dev   a checkout of itc2021-llm at main (run records of every campaign,
          including those of the fully blind solver, and its 45 delivered solutions);
  --eq45  a checkout of its branch results/restart-equal45 (solution files of the partially
          aware campaigns and of the equal-budget campaign of the fully blind solver);
  --t52   a checkout of its branch results/restart-test52 (solution files of the fully blind
          solver on the 52 test instances).

Candidates, all scored by the RobinX validator (commit 636951e) when they were archived:

  fully blind      delivery of 10/11/2026 (best of campaigns C1, 3 h, and C0, 1 h, 4 workers),
                   equal-budget campaign (1 h x 10, 10 h x 5, 24 h x 5, 4 workers) on the 45
                   ITC2021 instances; test campaign (1 h x 10) on the 52 test instances.
  partially aware  tag v0.1: 1 h x 10 on the 45 ITC2021 and the 52 test instances, 10 h x 5 and
                   24 h x 5 on the 45 ITC2021, 1 h x 10 on the 466 training instances (used
                   here only for the instances that no solver made feasible in 2024).

Selection: for each solver and instance, the feasible solution with the lowest objective;
if no run is feasible, the one with the lowest infeasibility, then the lowest objective. Ties
go to the delivered fully blind solution, then to the shorter budget, then to the lower seed.

The validator outputs SOLUTION.robinx.txt were then written by `scripts/validate.py
--write-output`; solutions/instances.csv and the answer of the online validator for the partially
aware solution of Middle 12 (experiments/valutazione-v0.1/middle12/ in the development
repository) were added by hand.

Usage:
  scripts/collect_solutions.py --dev DEV --eq45 EQ45 --t52 T52 --out .
"""
import argparse
import csv
import hashlib
import json
import os
import re
import shutil
import subprocess

FB, PA = "fully-blind", "partially-aware"

# Partially aware campaigns: (campaign id, experiment directory, budget in seconds).
PA_DIRS = [
    ("pa-1h", "experiments/2026-11-01-test-v0.1/test-v0.1-s1-5-3600", 3600),
    ("pa-1h", "experiments/2026-11-01-test-v0.1/test-v0.1-s6-10-3600", 3600),
    ("pa-10h", "experiments/2026-11-01-itc2021-v0.1-36000/itc2021-v0.1-s1-5-36000", 36000),
    ("pa-24h", "experiments/2026-11-03-itc2021-v0.1-86400-s6-8/itc2021-v0.1-s6-8-86400", 86400),
    ("pa-24h", "experiments/2026-11-03-itc2021-v0.1-86400-s9-10/itc2021-v0.1-s9-10-86400", 86400),
    ("pa-train-1h", "experiments/2026-11-01-train-v0.1/train-v0.1-s1-5-3600", 3600),
    ("pa-train-1h", "experiments/2026-11-01-train-v0.1/train-v0.1-s6-10-3600", 3600),
]
FB_EQ45 = "experiments/2026-11-29-restart-equal45/runs.jsonl"
FB_T52 = "experiments/2026-11-28-restart-test52/runs.jsonl"
FB_DELIVERY = "experiments/2026-11-10-restart-llm"


def sha256(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def git_head(path):
    return subprocess.run(["git", "-C", path, "rev-parse", "--short", "HEAD"], capture_output=True,
                          text=True).stdout.strip()


def read_jsonl(path):
    with open(path) as f:
        return [json.loads(line) for line in f if line.strip()]


def fb_candidates(a, heads):
    out = []
    # Delivered solutions: best.csv names the run of each one.
    d = os.path.join(a.dev, FB_DELIVERY)
    with open(os.path.join(d, "solutions", "best.csv")) as f:
        for r in csv.DictReader(f):
            inst = "ITC2021_" + r["instance"].replace(" ", "_")
            name = r["instance"].replace(" ", "_") + ".xml"
            camp = {"C1_final": "fb-delivery-C1", "C0_base": "fb-delivery-C0"}[r["campaign"]]
            out.append(dict(solver=FB, instance=inst, campaign=camp, budget_s=int(float(r["time_limit"])),
                            workers=4, seed=int(r["seed"]), commit=r["commit"],
                            infeasibility=int(r["infeasibility"]), objective=int(r["objective"]),
                            path=os.path.join(d, "solutions", name), delivered=True,
                            source=f"itc2021-llm@{heads['dev']}:{FB_DELIVERY}/solutions/{name}"))
    for rel, root, key, tag in ((FB_EQ45, a.eq45, "eq45", "fb-equal-"), (FB_T52, a.t52, "t52", "fb-test-")):
        for r in read_jsonl(os.path.join(a.dev, rel)):
            if r.get("failed") or not r.get("agree", True):
                continue
            budget = int(r["time_limit"])
            out.append(dict(solver=FB, instance=r["instance"], campaign=tag + f"{budget // 3600}h",
                            budget_s=budget, workers=4, seed=int(r["seed"]), commit=r["commit"],
                            infeasibility=int(r["infeasibility"]), objective=int(r["objective"]),
                            path=os.path.join(root, r["solution"]), delivered=False, sha=r["solution_sha256"],
                            source=f"itc2021-llm@{heads[key]}:{r['solution']}"))
    return out


def pa_candidates(a, heads):
    out = []
    for camp, rel, budget in PA_DIRS:
        for r in read_jsonl(os.path.join(a.dev, rel, "validator.jsonl")):
            m = re.match(r"solutions/(.+)\.s(\d+)\.xml$", r["solution"])
            out.append(dict(solver=PA, instance=m.group(1), campaign=camp, budget_s=budget, workers=8,
                            seed=int(m.group(2)), commit="878feab",
                            infeasibility=int(r["infeasibility"]), objective=int(r["objective"]),
                            path=os.path.join(a.eq45, rel, r["solution"]), delivered=False,
                            sha=r["solution_sha256"], source=f"itc2021-llm@{heads['eq45']}:{rel}/{r['solution']}"))
    return out


def key(c):
    feasible = c["infeasibility"] == 0
    return (0 if feasible else 1, 0 if feasible else c["infeasibility"], c["objective"],
            0 if c["delivered"] else 1, c["budget_s"], c["seed"])


def best(cands):
    return min(cands, key=key) if cands else None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dev", required=True)
    ap.add_argument("--eq45", required=True)
    ap.add_argument("--t52", required=True)
    ap.add_argument("--out", default=".")
    a = ap.parse_args()
    heads = {"dev": git_head(a.dev), "eq45": git_head(a.eq45), "t52": git_head(a.t52)}

    with open(os.path.join(a.dev, "data/splits/additional_split.csv")) as f:
        test52 = sorted(r["instance"] for r in csv.DictReader(f) if r["split"] == "validation")
    itc45 = sorted({"ITC2021_" + p + "_" + str(i) for p in ("Early", "Middle", "Late") for i in range(1, 16)})
    with open(os.path.join(a.dev, "data/reference/never_feasible_2024.csv")) as f:
        unsolved = sorted(r["instance"] for r in csv.DictReader(f))
    with open(os.path.join(a.dev, "data/reference/qoblib_large_map.csv")) as f:
        qoblib = {r["original"]: r["qoblib_large"] for r in csv.DictReader(f)}

    cands = fb_candidates(a, heads) + pa_candidates(a, heads)
    by = {}
    for c in cands:
        by.setdefault((c["solver"], c["instance"]), []).append(c)

    picks = []  # (set, selection, candidate)
    for inst in itc45:
        fb = by[(FB, inst)]
        picks.append(("itc2021", FB, "best", best(fb)))
        picks.append(("itc2021", "fully-blind-delivered", "delivered", best([c for c in fb if c["delivered"]])))
        picks.append(("itc2021", PA, "best", best(by[(PA, inst)])))
    for inst in test52:
        picks.append(("test-52", FB, "best", best(by[(FB, inst)])))
        picks.append(("test-52", PA, "best", best(by[(PA, inst)])))
    for inst in unsolved:
        for solver in (FB, PA):
            feas = [c for c in by.get((solver, inst), []) if c["infeasibility"] == 0]
            if feas:
                picks.append(("unsolved-2024", solver, "best", best(feas)))

    rows = []
    for set_, folder, sel, c in picks:
        if c.get("sha") and sha256(c["path"]) != c["sha"]:
            raise SystemExit(f"checksum mismatch: {c['path']}")
        rel = os.path.join("solutions", set_, folder, c["instance"] + ".xml")
        dst = os.path.join(a.out, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(c["path"], dst)
        rows.append({
            "set": set_, "instance": c["instance"], "qoblib_large": qoblib.get(c["instance"], ""),
            "solver": c["solver"], "selection": sel, "feasible": int(c["infeasibility"] == 0),
            "infeasibility": c["infeasibility"], "objective": c["objective"], "campaign": c["campaign"],
            "budget_s": c["budget_s"], "workers": c["workers"], "seed": c["seed"], "solver_commit": c["commit"],
            "file": rel, "sha256": sha256(dst), "source": c["source"]})
    with open(os.path.join(a.out, "solutions", "summary.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0]))
        w.writeheader()
        w.writerows(rows)
    print(f"{len(rows)} solutions; sources {heads}")


if __name__ == "__main__":
    main()
