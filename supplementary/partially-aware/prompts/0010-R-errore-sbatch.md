# Prompt 0010 — errore di campaign.py al primo lancio sul cluster

| Campo | Valore |
| --- | --- |
| Autore | R (umano) |
| Data | 2026-10-26 21:05:38 UTC |
| Dove | Progetto Claude "ITC2021-LLM", chat del progetto (app) |
| Ricevuto da | sessione [S04] (thread "Benchmark e validazione"), inoltrato dalla sessione coordinatrice [S21] |
| Testo esatto | `0010-R-errore-sbatch.txt` (SHA-256 `e1fcdfcf0a4baa5900071dd9f4a64245bf282815028dc3683ff70f962b003a9c`) |
| Contesto | Output di `tools/campaign.py submit experiments/campaigns/cluster-1.json` e poi di `collect` sul cluster di R, con `main` dopo la PR #10. `sbatch` ha rifiutato il primo esperimento senza che campaign.py ne mostrasse il motivo, e `collect` si è fermato perché `campaign.json` non era stato scritto. |

````text
submit with:  sbatch /home/<user>/programmazione/itc2021-llm/experiments/2026-10-26-cluster-1/soft-lns-frac25-600/slurm.sbatch
Traceback (most recent call last):
  File "/home/<user>/programmazione/itc2021-llm/tools/campaign.py", line 296, in <module>
    main()
  File "/home/<user>/programmazione/itc2021-llm/tools/campaign.py", line 292, in main
    {"submit": submit, "status": status, "retry": retry, "collect": collect}[a.cmd](a)
  File "/home/<user>/programmazione/itc2021-llm/tools/campaign.py", line 192, in submit
    out = subprocess.run(["sbatch", "--parsable", os.path.join(exp_dir, "slurm.sbatch")], check=True,
          ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
  File "/home/<user>/miniconda3/lib/python3.12/subprocess.py", line 573, in run
    raise CalledProcessError(retcode, process.args,
subprocess.CalledProcessError: Command '['sbatch', '--parsable', '/home/<user>/programmazione/itc2021-llm/experiments/2026-10-26-cluster-1/soft-lns-frac25-600/slurm.sbatch']' returned non-zero exit status 1.
Traceback (most recent call last):
  File "/home/<user>/programmazione/itc2021-llm/tools/campaign.py", line 296, in <module>
    main()
  File "/home/<user>/programmazione/itc2021-llm/tools/campaign.py", line 292, in main
    {"submit": submit, "status": status, "retry": retry, "collect": collect}[a.cmd](a)
  File "/home/<user>/programmazione/itc2021-llm/tools/campaign.py", line 242, in collect
    for exp_dir in experiments(a.dir):
                   ^^^^^^^^^^^^^^^^^^
  File "/home/<user>/programmazione/itc2021-llm/tools/campaign.py", line 105, in experiments
    return [os.path.join(d, e["name"]) for e in bench.load_json(os.path.join(d, "campaign.json"))["experiments"]]
                                                ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
  File "/home/<user>/programmazione/itc2021-llm/tools/bench.py", line 101, in load_json
    with open(path) as f:
         ^^^^^^^^^^
````
