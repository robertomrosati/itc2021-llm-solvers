# Prompt 0009 — partizione, account e filesystem del cluster

| Campo | Valore |
| --- | --- |
| Autore | R (umano) |
| Data | 2026-10-24 19:27:37 UTC |
| Dove | Progetto Claude "ITC2021-LLM", chat del progetto (app) |
| Ricevuto da | sessione [S04] (thread "Benchmark e validazione"), inoltrato dalla sessione coordinatrice [S20] |
| Testo esatto | `0009-R-dati-cluster.txt` (SHA-256 `5f5d037cba1c9654e3aacfaf225bcdb63d4e9ed7d5657857191162f8f1f48cee`) |
| Contesto | Risposta alle tre domande tecniche con cui Claude ha chiuso la sessione del 20/10 nel thread "Benchmark e validazione": "Per il primo run mi servono il nome della partizione da 24 h, l'eventuale account SLURM e se i nodi di calcolo vedono la tua home." |

````text
La partizione slurm da 24 ore si chiama short.  L'account slarm è uguale al mio nome utente, cioè puoi usare $USER e sì, vedono la home.
````

I dati sono in `cluster/site.json` e `cluster/README.md`.
