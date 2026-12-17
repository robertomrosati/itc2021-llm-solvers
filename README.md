# Two ITC2021 solvers written by an LLM agent

[![DOI](https://zenodo.org/badge/DOI/10.5281/zenodo.25310698.svg)](https://doi.org/10.5281/zenodo.25310698)

This repository accompanies the preprint *Could an LLM with limited human supervision have reached
the podium in the ITC2021 sports timetabling competition?* (in preparation; the reference will be
added when it appears). It holds the code of the two solvers studied in the paper, the best
solution that each of them found on the instances of the paper, and the rules and prompts of the
two experiments.

Both solvers were designed, written and tested by an LLM coding agent (Claude Code) with minimal
human supervision, for the problem of the International Timetabling Competition 2021 (ITC2021,
sports timetabling, RobinX format):

- **Fully blind.** The agent worked under the conditions of the competitors of 2021: only what was
  published by 30 October 2020, no web search, the instances released in the three phases of the
  competition, and one algorithm with one configuration for all instances. This is the main
  solver of the paper.
- **Partially aware.** The agent could read the literature on the problem, including the papers
  published after the competition (papers and official documentation, never the code of other
  solvers), and developed the solver on the training instances of the 2024 study of Van Bulck et
  al. before freezing it. The paper uses it to ask how much more information and access to the
  literature help.

## Contents

```
solvers/
  fully-blind/       code of the fully blind solver (itc2021-restart-llm, commit ab88a98)
  partially-aware/   code of the partially aware solver (itc2021-llm, tag v0.1 = commit 878feab)
solutions/
  itc2021/           the 45 ITC2021 instances
  test-52/           the 52 test instances of the 2024 study
  unsolved-2024/     instances that no solver of the 2024 study made feasible
  summary.csv        one row per solution: values, run, seed, budget, source
  instances.csv      SHA-256 of the instance files
supplementary/       rules and prompts of the two experiments, in Italian
scripts/
  build_robinx.sh    builds the official RobinX validator at the pinned commit
  validate.py        checks every solution in summary.csv with RobinX
  collect_solutions.py  how solutions/ was selected from the development repositories
```

The two experiments were developed in two private repositories (`itc2021-restart-llm` and
`itc2021-llm`), which hold the full history, all the runs and the scripts that produce the numbers
of the paper. This repository keeps what is needed to use the two solvers and to check their
solutions; the column `source` of `solutions/summary.csv` and `scripts/collect_solutions.py` refer
to paths in those repositories.

## Solvers

Each folder has a README with requirements, build and run commands:
[fully blind](solvers/fully-blind/README.md) and
[partially aware](solvers/partially-aware/README.md). In short:

```sh
# fully blind (C++20 and Python; CP-SAT steps with OR-Tools 8.2 under Python 3.8)
cd solvers/fully-blind && tools/build.sh
ITC_CP_PYTHON=/path/to/python3.8 python3 solver/solve.py INSTANCE.xml --out SOL.xml --seed 1 --time 3600 --workers 4

# partially aware (C++20 and Python 3.12 with OR-Tools 9.15)
cd solvers/partially-aware
cmake -S solver -B solver/build -DCMAKE_BUILD_TYPE=Release && cmake --build solver/build
python3 tools/solve.py INSTANCE.xml --out SOL.xml --time 3600 --workers 8 --seed 1
```

The code is copied unchanged from the frozen versions used in the paper. Both solvers stop on a
wall-clock time limit and run parallel processes or threads, so a new run, above all on another
machine, gives different values from the archived ones.

## Solutions

For every solver and instance, `solutions/` holds the best solution of all the runs reported in the
paper: the feasible solution with the lowest objective or, if no run was feasible, the one with the
fewest hard violations. Each solution `NAME.xml` comes with the output of the RobinX validator,
`NAME.robinx.txt`; the partially aware solution of Middle 12 also has the answer of the online
validator of the competition site (`ITC2021_Middle_12.online-validator.txt`, 7 November 2026). The
folder `itc2021/fully-blind-delivered/` also holds the 45 solutions that the
fully blind experiment delivered at its end (campaigns C0 and C1 below).

| Folder | Solver | Instances | Feasible |
| --- | --- | --- | --- |
| `itc2021/fully-blind/` | fully blind, best of all runs | 45 | 42 |
| `itc2021/fully-blind-delivered/` | fully blind, delivered solutions | 45 | 40 |
| `itc2021/partially-aware/` | partially aware | 45 | 41 |
| `test-52/fully-blind/` | fully blind | 52 | 42 |
| `test-52/partially-aware/` | partially aware | 52 | 42 |
| `unsolved-2024/fully-blind/` | fully blind | 2 | 2 |
| `unsolved-2024/partially-aware/` | partially aware | 12 | 12 |

`unsolved-2024/` holds the feasible solutions found for the 55 instances that none of the eight
solvers of the 2024 study made feasible (51 additional instances, 47 of which are the Large
instances of QOBLIB, and the ITC2021 instances Early 5, Early 10, Late 5 and Middle 2, which some
competitors made feasible in 2021). Its files are copies of solutions that are also in the other
folders, except the 10 partially aware solutions of training instances. The column `qoblib_large`
of `summary.csv` gives the QOBLIB name.

The runs behind these solutions, all on Intel Xeon Platinum 8358 nodes of a SLURM cluster:

| Campaign (`summary.csv`) | Solver | Instances | Runs per instance | Time limit | CPUs per run | Seeds |
| --- | --- | --- | --- | --- | --- | --- |
| `fb-delivery-C0` | fully blind | 45 ITC2021 | 2 | 1 h | 4 logical (2 cores) | 1–2 |
| `fb-delivery-C1` | fully blind | 45 ITC2021 | 8 | 3 h | 4 logical (2 cores) | 3–10 |
| `fb-equal-1h` | fully blind | 45 ITC2021 | 10 | 1 h | 8 logical (4 cores) | 21–30 |
| `fb-equal-10h` | fully blind | 45 ITC2021 | 5 | 10 h | 8 logical (4 cores) | 31–35 |
| `fb-equal-24h` | fully blind | 45 ITC2021 | 5 | 24 h | 8 logical (4 cores) | 36–40 |
| `fb-test-1h` | fully blind | 52 test | 10 | 1 h | 8 logical (4 cores) | 1–10 |
| `pa-1h` | partially aware | 45 ITC2021 and 52 test | 10 | 1 h | 8 logical (4 cores) | 1–10 |
| `pa-10h` | partially aware | 45 ITC2021 | 5 | 10 h | 8 logical (4 cores) | 1–5 |
| `pa-24h` | partially aware | 45 ITC2021 | 5 | 24 h | 8 logical (4 cores) | 6–10 |
| `pa-train-1h` | partially aware | 466 training (here only the unsolved ones) | 10 | 1 h | 8 logical (4 cores) | 1–10 |

The delivered fully blind solutions are the best of campaigns C0 and C1. The `fb-equal-*`
campaigns give the fully blind solver the budget of the partially aware one. Ties between
solutions of equal value go to the delivered solution, then to the shorter time limit, then to the
lower seed.

Columns of `solutions/summary.csv`: `set`, `instance`, `qoblib_large`, `solver`, `selection`
(`best` or `delivered`), `feasible`, `infeasibility` and `objective` (the two numbers of the RobinX
validator: total hard violation and soft penalty), `campaign`, `budget_s`, `workers` (the
`--workers` option of the solver), `seed`, `solver_commit` (the commit of the development
repository from which the run was built), `file`, `sha256`, and `source` (the path of the
solution in the development repository, with its commit).

## Checking the solutions

All values in this repository come from the official RobinX validator, compiled at commit
`636951e` of its public repository. Apart from the partially aware solution of Middle 12, they
have not been submitted to the online validator. To check them:

```sh
scripts/build_robinx.sh                     # needs git, make, a C++ compiler and Boost headers
curl -LO https://robinxval.ugent.be/Docs/MetaData_ITC2021.zip
sha256sum MetaData_ITC2021.zip              # f3ae3286bc835fccc5d0e155af664e366593b5ea0017de3c1763cef26b9ce96a
unzip -q MetaData_ITC2021.zip
python3 scripts/validate.py --robinx validator/bin/RobinX --instances MetaData_ITC2021/Instances
```

The instances are not copied here. `MetaData_ITC2021.zip`, published with the 2024 study, holds
all 563 instances (the 45 of ITC2021 in `Instances/Official` and the 518 additional ones in
`Instances/Additional`); the 45 ITC2021 instances are also on the competition site,
https://robinxval.ugent.be/ITC2021/instances.php. `solutions/instances.csv` gives the SHA-256 of
the files used in the runs and of the copies in the archive: for 76 of the 107 instances the two
files differ in their metadata (name, description, date) and in their formatting, such as empty
elements. On 2 December 2026 `scripts/validate.py` gave the values of `summary.csv` for all 253
solutions with both sets of instance files.

## Supplementary materials

[`supplementary/`](supplementary/) holds, for each experiment, the rules that the agent followed
(`RULES.md`, the `CLAUDE.md` file of the development repository) and, in `prompts/`, the messages
of the author to the agent that set the task and that were sent while the solver was developed and
while the campaigns behind the solutions of this repository were run. Each message has a `.txt`
file with its text and a `.md` file with its date, its SHA-256 and its context. The other messages
(on writing the paper, among them the request for the campaign `fb-test-1h`, on the comparisons
made for it and on the delivery of the results), the agent's diary and the list of its sessions are
in the development repositories. These records are in Italian, the language in which they were
written, and are not translated.

The texts are verbatim, with these exceptions: links to sessions and documents are replaced by
labels such as `[S01]` and `[documento]`, which only tell sessions apart; the cluster user name,
account and name are replaced by `<user>`, `<slurm-account>` and `<cluster>`; a few passages
unrelated to the solvers and the campaigns are left out, marked `[…]` in the texts of the messages.
Where a text was changed, the SHA-256 in its `.md` file is that of the original.

## Licences

The code in `solvers/` and `scripts/` is under the MIT licence ([LICENSE](LICENSE)). The solutions,
the validator outputs and the materials in `supplementary/` are under the Creative Commons
Attribution 4.0 International licence ([LICENSE-DATA](LICENSE-DATA)). The RobinX validator, which
`scripts/build_robinx.sh` downloads and builds, is GPL v3 software of the ITC2021 organisers and is
not part of this repository. The instances belong to their authors and are not part of this
repository.

## Citation

Version 1.0 is archived on Zenodo with the DOI [10.5281/zenodo.25310698](https://doi.org/10.5281/zenodo.25310698). See [CITATION.cff](CITATION.cff). The reference of the preprint will be added when it appears.
