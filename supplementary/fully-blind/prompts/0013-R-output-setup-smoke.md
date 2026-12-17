# 0013 – Output di setup, test-only e lancio della prova smoke

- Autore: R
- Data e ora: 2026-11-09T11:34:05Z (UTC)
- Dove: progetto Claude "ITC2021-restart-LM", thread "Run the cluster experiments", sessione
  [S02]
- SHA-256 di `0013-R-output-setup-smoke.txt`:
  `6092e86ae21b09e79d0c06f2b7c691904ebbf79f7bd20f0bc54440fcc2ae04be`

````text
output è:

branch 'claude/project-thread-hixppv' set up to track 'origin/claude/project-thread-hixppv'.
Switched to a new branch 'claude/project-thread-hixppv'
[100%] Built target itc
build of 6f30915 ok (solver last changed in 1434639)
test run of the complete solver (15 s on ITC2021_Test1)
feasible True | objective 1066 | wall 15 s | cpu 59 s | steps ['ls-feasibility', 'optimisation']
setup done: environment /home/<user>/programmazione/itc2021-restart-llm/.env, build /home/<user>/programmazione/itc2021-restart-llm/.build/6f30915ab516cf7f925eb05313b05f2741cd2ea5
build of 6f30915 ok (solver last changed in 1434639)
C0: 360 runs (4 configurations x 45 instances x 2 seeds, 3600 s, 4 CPUs each), 360 to do; 3 tasks of 30 runs at a time; core-hours to do 1440
sbatch --test-only --job-name=itc2021-C0 --account=<slurm-account> --partition=hicpu --nodes=1 --ntasks=1 --cpus-per-task=120 --mem-per-cpu=2G --exclusive --time=4:39:00 --array=0-2 --output=/home/<user>/programmazione/itc2021-restart-llm/experiments/results/C0/slurm/slurm-%A_%a.out --wrap=true
sbatch: Job 84832 to start at 2026-11-09T11:33:33 a using 120 processors on nodes clustercompute03 in partition hicpu
Your jobs in the queue now:
JOBID PARTITION NAME STATE TIME CPUS NODELIST(REASON)
build of 6f30915 ok (solver last changed in 1434639)
smoke: 45 runs (1 configurations x 45 instances x 1 seeds, 120 s, 4 CPUs each), 45 to do; 1 tasks of 30 runs at a time; core-hours to do 6
Submitted batch job 84833 (itc2021-smoke: 45 runs on 1 nodes of hicpu, at most 0:31:00 per node)
To see it: squeue -u <user> -n itc2021-smoke -o '%i %P %j %T %M %C %R'
````
