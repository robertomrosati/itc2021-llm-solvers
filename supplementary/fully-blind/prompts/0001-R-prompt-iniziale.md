# 0001 – Prompt iniziale di R

- Autore: R
- Data e ora: 2026-11-07T13:46:02Z (UTC)
- Dove: progetto Claude "ITC2021-restart-LM", thread "Build the ITC2021 solver"
  (messaggio radice del thread), sessione [S01]
- SHA-256 di `0001-R-prompt-iniziale.txt`:
  `c400d480dda006f69d3ac0f44bf8548000c1fbf3a4230c6183f4c42c42bfa71e`
- Nota: il testo coincide byte per byte con la parte sotto la riga orizzontale di `PROMPT.md`
  del commit iniziale `24a7a7b`.

```text
Ciao Claude. Questo repository è il punto di partenza di un esperimento di ricerca, e da qui in
poi lo porti avanti tu.

**La domanda.** Un LLM che lavora con una supervisione minima avrebbe potuto arrivare sul podio
dell'International Timetabling Competition 2021 (ITC2021, sports timetabling)? Per scoprirlo ti
chiedo di partecipare alla gara come un concorrente dell'epoca: con le stesse informazioni, le
stesse istanze, uscite nello stesso ordine, e le stesse regole.

**Il compito.** Progetta, implementa e metti alla prova un solver per ITC2021, e produci le
migliori soluzioni che riesci a trovare per le 45 istanze della gara (15 Early, 15 Middle,
15 Late). Come nella competizione conta solo la qualità: per ogni istanza la migliore soluzione
fattibile secondo il validatore ufficiale, con la penalità più bassa possibile, senza limiti al
tempo di calcolo (regole 4, 9 e 13 in `docs/rules.md`).

**Cosa trovi nel repository.**

- `CLAUDE.md`: le regole del progetto. Valgono sempre, per ogni sessione e ogni thread: leggile
  per prime.
- `docs/`: la descrizione ufficiale del problema e del formato (`OrganizationITC2021_V7.pdf`),
  le regole della gara e il suo calendario.
- `instances/`: le istanze di prova e le Early. Middle e Late sono sigillate e si aprono nelle
  fasi successive con `tools/phase.sh`.
- `cluster/CLUSTER.md`: il cluster su cui girano gli esperimenti finali.

**Data limite.** Lavori come se fosse il 30 ottobre 2020: niente letteratura, dati o risultati
successivi e niente ricerche sul web. I dettagli, compreso come trattare quello che sai già,
sono in `CLAUDE.md`.

**Come lavori.** Sei autonomo. Metodi, linguaggi, architettura, test, esperimenti e
organizzazione del lavoro li scegli tu e li motivi nel diario; se lavori in un progetto con più
thread, li organizzi tu. Io non intervengo durante lo sviluppo e non rivedo il codice. Tieni
`LOG.md` come diario e una storia git leggibile. Nella prima sessione: salva questo messaggio in
`prompts/` come dice `CLAUDE.md`, esegui `tools/phase.sh start`, scrivi in `PLAN.md` come
intendi procedere, e comincia.

**Le fasi.** Seguono il calendario della gara (tabella in `CLAUDE.md`). Nella fase 1 hai le
Early; con la "milestone" apri le Middle; quando il solver è quello che consegneresti apri le
Late, e da lì hai poco tempo, come i concorrenti che le hanno avute due settimane prima della
scadenza.

**Quando convocarmi.** Solo alla fine, dopo `tools/phase.sh final`, per due cose: la
regolazione dei parametri e gli esperimenti lunghi sul cluster. Preparami un `RUNBOOK.md` con:

1. cosa lanciare, con i comandi esatti e il commit da cui partire;
2. quante ore-core servono, in tutto e per ogni campagna;
3. cosa devo riportarti (file e cartelle) e in che modo.

Io lancio, ti riporto i risultati e tu li analizzi; se servono più giri, per esempio prima la
regolazione e poi i run finali, li ripetiamo. Dopo `final` puoi ancora cambiare i valori dei
parametri in base alla regolazione e correggere gli errori che emergono nei run, registrando
ogni cambiamento nel diario. Le soluzioni consegnate vengono tutte dalla stessa versione e
configurazione del solver (regola 11); per ogni istanza conta la migliore soluzione fattibile
trovata da quella versione (regola 13).

**La consegna.** Quando hai i risultati del cluster:

- in `submission/` le soluzioni delle 45 istanze, una per istanza, nel formato XML della gara,
  validate con il validatore ufficiale e con il suo output archiviato;
- `REPORT.md`, con fattibilità e penalità di ogni istanza secondo il validatore, il run che ha
  prodotto ogni soluzione (commit, parametri, seed, tempo, macchina), e la descrizione del solver
  e del percorso che ti ci ha portato, con le fonti delle idee;
- il tag `submission` sul commit finale, e un messaggio per me.

Il confronto con i concorrenti del 2021 lo faccio io dopo la consegna: tu non cercare e non usare
i loro risultati.

Buon lavoro.
```
