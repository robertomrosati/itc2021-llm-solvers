# Partially aware solver

The solver of the partially aware experiment: written by the agent with access to the scientific
literature on the problem (papers and official documentation only, never the code of other
solvers), the official RobinX validator and a cluster, and developed on the training instances of
the 2024 study of Van Bulck et al. The rules of the experiment are in
[`../../supplementary/partially-aware/RULES.md`](../../supplementary/partially-aware/RULES.md),
in Italian.

## Source

The files are copied unchanged from the development repository `itc2021-llm` at tag `v0.1`
(commit `878feab`, 1 November 2026), the frozen version evaluated in the paper. Only the files that
`tools/solve.py` uses are copied: the other scripts of that repository are for benchmarks,
analyses and the paper.

| Path | Content |
| --- | --- |
| `solver/src/` | C++20 core (`itc_solver`): parser, evaluator, moves, local search and simulated annealing with adaptive weights on the hard constraints |
| `tools/solve.py` | The solver as one command: feasibility phase, then the soft constraints |
| `tools/feas_decomp.py`, `tools/feas_lns.py` | Feasibility phase: C++ local search, then CP-SAT large neighbourhood search on the whole timetable, then a decomposition on the venue patterns with no-goods from infeasibility cores (logic-based Benders) |
| `tools/soft_lns.py` | Soft phase: C++ search, then large neighbourhood search with CP-SAT subproblems; one independent copy per thread, keeping the best |
| `tools/cpsat_model.py` | CP-SAT model of the problem (OR-Tools) |
| `tools/check.py` | Independent checker written from the competition manual, used to keep the best timetable |
| `tools/features.py` | Instance features for the automatic adjustments |

## Requirements

- A C++20 compiler and CMake 3.16 or later.
- Python 3.12 with OR-Tools 9.15.6755 (`requirements.txt`; numpy comes with it). The runs used
  Python 3.12.9.

## Build and run

From this directory:

```sh
cmake -S solver -B solver/build -DCMAKE_BUILD_TYPE=Release && cmake --build solver/build
python3 -m pip install -r requirements.txt
python3 tools/solve.py INSTANCE.xml --out SOL.xml --time 3600 --workers 8 --seed 1
```

The scripts expect the binary at `solver/build/itc_solver`. `solve.py` prints one JSON record whose
values come from `tools/check.py`; the values reported in this repository are those of the RobinX
validator.

## Runs in the paper

Every run used `--workers 8` (8 threads on 8 logical CPUs, 4 physical cores, of Intel Xeon
Platinum 8358 nodes) and only changed `--seed` and `--time` (3600, 36000 or 86400). The campaigns
are listed in the main [README](../../README.md#solutions).
