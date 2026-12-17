# Fully blind solver

The solver of the fully blind experiment: written by the agent under the conditions of the
competitors of ITC2021 (knowledge limited to what was published by 30 October 2020, no web search,
instances released in the three phases of the competition, same algorithm and configuration for
every instance). The rules of the experiment are in
[`../../supplementary/fully-blind/RULES.md`](../../supplementary/fully-blind/RULES.md), in Italian.

## Source

The files are copied unchanged from the development repository `itc2021-restart-llm` at commit
`ab88a98` (11 November 2026), the version described in the paper. The directory `solver/` is the
same at commits `be7cd71` (candidate version, end of phase 3), `1434639` (last change to `solver/`)
and `2b7cd3f` (the commit from which the delivered runs were compiled). `SOFTWARE.md` is the list of
third-party software kept by the agent, in Italian.

| Path | Content |
| --- | --- |
| `solver/src/` | C++20 core (`itc`): parser, incremental evaluator, moves, feasibility search with dynamic constraint weights, simulated annealing |
| `solver/cp/` | CP-SAT (OR-Tools): model of the problem (`cpsat_model.py`), first-break-then-schedule for the instances where the local search finds no feasible timetable (`hard.py`, `hap.py`), pattern-preserving large neighbourhood search, also used on the soft objective (`hybrid.py`, `lns.py`) |
| `solver/solve.py` | The complete solver: one run on one instance with one seed and a time budget |
| `tools/build.sh` | Release build into `solver/build/itc` |

## Requirements

- A C++20 compiler and CMake 3.16 or later (the agent developed with GCC 13.3 and CMake 3.28, see `SOFTWARE.md`).
- Python 3 (standard library only) for `solver/solve.py`.
- For the CP-SAT steps, a Python interpreter with OR-Tools, passed in `ITC_CP_PYTHON` (default
  `/opt/py38/bin/python`). The runs used Python 3.8 with OR-Tools 8.2.8710 and protobuf 3.14.0
  (`requirements.txt`). On 2 December 2026 OR-Tools 8.2.8710 was no longer on PyPI, whose oldest
  release was 9.5.2237; with Python 3.8 and OR-Tools 9.5.2237 the solver builds and runs (checked on
  the ITC2021 test instances), but it is not the environment of the runs in the paper.

## Build and run

From this directory:

```sh
tools/build.sh                                   # writes solver/build/itc
ITC_CP_PYTHON=/path/to/python3.8 python3 solver/solve.py INSTANCE.xml --out SOL.xml \
    --seed 1 --time 3600 --workers 4 --log run.log
```

`solve.py` prints one JSON line with the values of the solver's own evaluator; the values reported
in this repository are those of the RobinX validator.

## Runs in the paper

Every run used `--workers 4` (four parallel processes) and only changed `--seed` and `--time`. The
delivered solutions ran on 4 logical CPUs (2 physical cores) per run, the equal-budget and test
campaigns on 8 logical CPUs (4 physical cores), all on Intel Xeon Platinum 8358 nodes. The
campaigns are listed in the main [README](../../README.md#solutions).
