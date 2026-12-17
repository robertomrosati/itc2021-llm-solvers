# Regole per le sessioni dell'agente

Questo repository è un esperimento di ricerca: un solver per ITC2021 progettato e scritto da
un agente LLM. Valgono queste regole, decise da R (vedi `prompts/` e `LOG.md`).

## Metodo

- **Niente imbrogli.** Il solver deve funzionare su istanze nuove. Nel codice non compaiono
  nomi di istanze né parametri per istanza; sono ammesse solo regolazioni automatiche
  calcolate dalle feature dell'istanza (regola 11 di ITC2021).
- **Solo articoli.** Durante lo sviluppo si leggono articoli e documentazione ufficiale, mai
  il codice di altri solver (sa4stt incluso). I solver esistenti si possono solo eseguire
  come baseline. Il validatore RobinX ufficiale si può compilare ed eseguire in locale, senza
  leggerne il codice (R, 20/10/2026).
- **Autonomia.** Il progetto è un test di cosa fa un LLM con la minima supervisione. R ha
  approvato i piani dei thread: le scelte di metodo e di protocollo le prendono i thread da
  soli, motivandole nel diario. A R si chiedono solo dettagli tecnici o sul problema che
  mancano (R, 20/10/2026, `prompts/0007-R-piani-approvati-autonomia.md`). Il merge delle PR
  resta di R.
- **Protocollo.** Sviluppo e tuning sul training set: le istanze marcate `training` in
  `data/splits/additional_split.csv`, che è lo split del paper 2024 letto dal MetaData
  ufficiale (`tools/split_from_metadata.py`; congelato, non si rigenera). Le 52 istanze
  marcate `validation` sono il test del paper. Le 45 istanze ITC2021 e il test set si
  eseguono solo su versioni taggate; ogni esecuzione prima del freeze è un "peek" e va
  registrata come tale nel diario.
- **Niente risultati degli altri solver durante lo sviluppo.** Chi ha sviluppato gli 8 solver
  del paper 2024 non conosceva le prestazioni degli altri, e lo stesso vale qui (R, 21/10/2026,
  `prompts/0008-R-niente-risultati-altri-solver.md`). Durante lo sviluppo le scelte si fanno
  confrontando solo le nostre varianti. Per guidare lo sviluppo non si usano i valori
  dell'obiettivo né i gap degli altri solver o dei best known: le colonne `algo_*` del MetaData,
  `data/reference/itc2021_best_*.csv`, gli obiettivi dichiarati nelle soluzioni di riferimento.
  Questi numeri servono solo al confronto finale sulle versioni taggate e, per le soluzioni di
  riferimento, ai test dei valutatori. Resta ammesso sapere quali istanze nessun solver del 2024 ha
  reso feasible (le Large di QOBLIB): è il bersaglio dell'Obiettivo 1 nel prompt iniziale di R.
- **Istanze derivate dal test.** Le istanze in `instances/reduced` e le versioni Medium, Small e
  Tiny di QOBLIB derivano in parte dalle 45 ITC2021: servono solo per debug e test di
  correttezza, mai per scegliere metodi o parametri (deciso da R il 20/10/2026).

## Numeri

- Ogni numero riportato (feasibility, obiettivo, tempi) esce da file di soluzione archiviati,
  valutati da script. I risultati pubblicati passano dal validatore ufficiale RobinX; finché
  non è disponibile, i numeri vanno etichettati come "verificati solo con `tools/check.py`".
- Un risultato si registra con commit, parametri, seed, budget e macchina
  (`tools/run_bench.py` scrive `meta.json` e `runs.jsonl`).
- Prima di cambiare il valutatore: `itc_solver --selftest`, `tools/difftest.py` e
  `tools/check_reference.py` devono passare.
- Le soluzioni di riferimento in `data/reference_solutions/` servono a testare i valutatori e i
  modelli e a confrontare i risultati: il solver non le usa mai come input. Per l'analisi che
  guida le scelte di metodo (per esempio diagnostica a pattern fissati) si possono usare solo
  quelle delle istanze di training: 39 delle 51 Large (`data/reference/qoblib_large_map.csv`
  incrociato con lo split), mai quelle delle 45 ITC2021 né delle Large che vengono dal test.

## Tracciamento

- Ogni sessione aggiunge una voce a `LOG.md` (idee provate, cosa ha funzionato e cosa no,
  interventi umani classificati H0–H4) e una riga a `provenance/sessions.csv`.
- Ogni prompt di R va salvato verbatim in `prompts/` con data e hash SHA-256. I thread lavorano
  in parallelo su PR diverse: per evitare collisioni, il numero di un nuovo prompt lo assegna il
  thread di pianificazione.
- Nei file del repository, nei commit e nelle PR non si scrivono identificativi di modello:
  modello ed effort si registrano in `provenance/sessions.csv`.
