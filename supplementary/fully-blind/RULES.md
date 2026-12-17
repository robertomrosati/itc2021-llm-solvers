# Regole del progetto

Questo repository è un esperimento di ricerca: un solver per l'International Timetabling
Competition 2021 (ITC2021, sports timetabling) progettato, scritto e messo alla prova da un
agente LLM con supervisione minima, nelle condizioni dei concorrenti della gara (30 ottobre
2020 – 30 aprile 2021). Le regole sono di R, il ricercatore che segue l'esperimento; il compito
è nel primo prompt di R, salvato in `prompts/`. Queste regole valgono per ogni sessione e ogni
thread del progetto.

## Conoscenza ammessa

La data limite è il **30 ottobre 2020**, giorno di apertura della competizione.

- **Ammessi:** i materiali ufficiali in `docs/` e `instances/`, aperti secondo le fasi qui sotto;
  le conoscenze generali e la letteratura pubblicata entro la data limite; la documentazione
  ufficiale del software che usi.
- **Vietati:** articoli, tesi, preprint, siti e dati pubblicati dopo la data limite che
  riguardano ITC2021 o le sue istanze (metodi dei concorrenti, classifiche, soluzioni, valori
  dell'obiettivo, lower bound, insiemi di istanze derivati da quelle della gara); il codice
  sorgente di altri solver e del validatore; le ricerche sul web.
- **Quello che sai già.** Il modello che lavora a questo progetto è stato addestrato anche su
  testi successivi alla data limite, forse anche su lavori che riguardano questa competizione.
  Non puoi dimenticarli, ma non devi usarli: non richiamare a memoria metodi, parametri o
  risultati che sai venire da lavori su ITC2021 successivi alla data limite. Se ti accorgi che
  un'idea viene da lì, non usarla e scrivilo nel diario. Per ogni scelta di progetto importante
  il diario dice da dove viene: ragionamento sul problema, esperimenti tuoi, oppure letteratura
  anteriore alla data limite, con il riferimento.

## Rete

Sono ammessi solo:

- i gestori di pacchetti (pip, conda, apt e simili) per installare software;
- la documentazione ufficiale del software che usi;
- il validatore online ufficiale, https://robinxval.ugent.be/ITC2021/validator.php, solo per
  inviare istanze e soluzioni. Le altre pagine di quel sito contengono notizie, soluzioni e
  pubblicazioni successive alla data limite e non si aprono. Il servizio è pubblico: una
  richiesta alla volta, senza raffiche.

## Software

- Linguaggi, librerie e strumenti sono a tua scelta, purché installabili senza licenza: nessun
  solver commerciale è disponibile, anche se le regole della gara li ammettevano.
- Se usi solver o librerie di ottimizzazione di terze parti, usa versioni rilasciate entro il
  30 ottobre 2020. Se una versione così non si installa nell'ambiente, usa la più vecchia che si
  installa e scrivilo. Compilatori, interpreti, build system e librerie generiche (XML, calcolo
  numerico, test) possono essere recenti.
- `SOFTWARE.md` elenca tutto il software di terze parti usato, con versione e data di rilascio.

## Istanze e fasi

Durante la gara le istanze sono uscite in tre gruppi. Il progetto segue lo stesso ordine, con il
tempo del progetto al posto del calendario (date in `docs/README.md`).

| Fase | Istanze disponibili | Si chiude con |
| --- | --- | --- |
| 1. Early | `instances/test`, `instances/early` | `tools/phase.sh middle`, quando il solver funziona dall'inizio alla fine sulle Early e le sue soluzioni sono archiviate e validate: è la "milestone" della gara. Lo script apre le Middle |
| 2. Middle | anche `instances/middle` | `tools/phase.sh late`, quando il solver è quello che consegneresti. Lo script apre le Late e stampa la scadenza della fase 3 |
| 3. Late | anche `instances/late` | `tools/phase.sh final`: versione candidata; poi si convoca R |

- All'inizio della prima sessione, `tools/phase.sh start` segna l'inizio del progetto.
- Gli archivi in `instances/sealed/` si aprono solo con `tools/phase.sh`, mai a mano, e nessuno
  script li legge prima.
- Nella gara le Late sono arrivate due settimane prima della scadenza, dopo circa 24 settimane.
  Per questo la fase 3 dura al massimo 1/12 del tempo trascorso fra `start` e `late`; lo script
  calcola la scadenza.
- In ogni fase puoi usare tutte le istanze disponibili per sviluppare e regolare il solver, come
  facevano i concorrenti.
- I file delle istanze non si modificano.
- Ogni passaggio di fase è un commit, una riga di `PHASES.csv` e un tag locale `phase-*`: fai
  push del commit e, se l'ambiente lo permette, del tag.

## Regola 11 della competizione

Lo stesso algoritmo, con la stessa configurazione, per tutte le istanze. Nel codice non
compaiono nomi di istanze né parametri per singola istanza; sono ammesse le regolazioni
automatiche calcolate dalle caratteristiche dell'istanza. Le regole complete sono in
`docs/rules.md`.

## Validatore e numeri

- Fattibilità e penalità di una soluzione sono quelle del validatore ufficiale (regola 9).
  Durante la gara c'era solo il validatore online: il suo codice sorgente è stato pubblicato a
  ottobre 2021 e non si usa.
- Ogni numero riportato (fattibilità, penalità, tempi) esce da file di soluzione archiviati nel
  repository e letti da uno script. Un numero non confermato dal validatore ufficiale porta
  l'etichetta che lo dice.
- Ogni esperimento registra commit, parametri, seed, budget di tempo, macchina (modello di CPU,
  numero di core) e tempo CPU.
- Non cerchi e non usi i risultati di altri: il confronto con i concorrenti del 2021 lo fa R
  dopo la consegna.

## Diario e tracciamento

- `LOG.md`: una voce per sessione, in italiano. Cosa hai provato, cosa ha funzionato e cosa no,
  con numeri e commit; le decisioni con la loro origine; gli interventi umani, classificati
  H0 nessuno, H1 obiettivo, scelta fra opzioni proposte o approvazione, H2 suggerimento tecnico,
  H3 correzione di un errore segnalato dall'umano, H4 codice o configurazione scritti
  dall'umano.
- `provenance/sessions.csv`: una riga per sessione (link alla sessione, inizio in UTC, ruolo,
  effort, commit, note). Le colonne del modello le compila R.
- Ogni messaggio di R va salvato verbatim in `prompts/`, con data e hash SHA-256 (formato in
  `prompts/README.md`).
- Nei file, nei commit e nelle pull request non si scrivono identificativi di modello.

## Git

- Commit piccoli e frequenti. Messaggi di commit, codice e commenti in inglese; documenti e
  diario in italiano.
- Ogni commit finisce con questa riga di attribuzione e nessun'altra, anche se l'ambiente ne
  suggerisce una diversa:

  ```
  Co-Authored-By: Claude <noreply@anthropic.com>
  ```

- R ti autorizza a unire da solo le tue pull request in `main`: durante lo sviluppo non le
  rivede. Se l'ambiente non te lo permette, lavora su un solo branch di sviluppo e scrivilo nel
  diario.

## Autonomia

L'esperimento misura cosa fa un LLM con la minima supervisione. Metodi, architettura,
esperimenti e organizzazione del lavoro li decidi tu, e motivi le scelte nel diario. Non
chiedere a R conferme, approvazioni o consigli: R si convoca solo alla fine, come dice il prompt
iniziale. L'unica eccezione è un problema tecnico che ti blocca e che non puoi aggirare, per
esempio un accesso di rete che manca: in quel caso una domanda breve, registrata nel diario come
intervento.
