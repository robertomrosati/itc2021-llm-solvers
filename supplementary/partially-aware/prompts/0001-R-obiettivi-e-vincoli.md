# Prompt 0001 — obiettivi e vincoli del progetto

| Campo | Valore |
| --- | --- |
| Autore | R (umano) |
| Data | 2026-10-19 13:57:19 UTC |
| Dove | Progetto Claude "ITC2021-LLM", messaggio che apre il thread di pianificazione |
| Ricevuto da | sessione di pianificazione [S03] |
| Testo esatto | `0001-R-obiettivi-e-vincoli.txt` (SHA-256 `056b30a03b2a675ebce76ec067bbc46ccad6e8f3433e94173e0180a78c8ed87d`) |

Il blocco qui sotto riproduce il file `.txt`, che è la copia di riferimento (spazi e a capo inclusi).

````text
Voglio sviluppare, insieme a te come agente, un metodo euristico per ITC 2021
(sports timetabling, formato RobinX). 


Pubblicazioni di riferimento:

The international timetabling competition on sports timetabling (ITC2021)
D Van Bulck, D Goossens
European Journal of Operational Research 308 (3), 1249-1267

Which algorithm to select in sports timetabling?
D Van Bulck, D Goossens, JP Clarner, A Dimitsas, GHG Fonseca, ...
European Journal of Operational Research 318 (2), 575-591

Lavoriamo in questo repository nuovo.

Obiettivo 1: un metodo che trovi soluzioni feasible (zero violazioni
hard) con facilità e in modo affidabile su tutte le 45
istanze ufficiali della competizione + le istanze estese del lavoro di Van Bulck et al. (2024), che hanno mostrato che proprio la
feasibility è estremamente difficile su molte istanze. Obiettivo 2: riuscire a ridurre i vincoli soft e trovare soluzioni che migliorino i solver esistenti sia sulle 45 istanze di ITC2021 sia sulle istanze estese di Van Bulck et al. (2024).

È vietato imbrogliare, quindi si possono analizzare le feature delle istanze e usarle in modo feature based, ma non si può barare, il solver deve funzionare su istanze nuove sconosciute.

Vincoli di lavoro:
- Usa le istanze e il validatore ufficiali di ITC 2021 + quelle estese del lavoro di Van Bulck et al. (2024) su algorithm selection. Ogni risultato va  verificato col validatore, non col tuo calcolo interno.
- Prima di scrivere codice, proponimi un piano: rappresentazione, come  attaccare la feasibility (es. riparazione, rilassamento progressivo dei  vincoli hard, decomposizione per fasi, CP/MIP per sotto-problemi), e cosa
  misurare.

Per ogni istanza riporta: feasible sì/no, tempo alla prima soluzione feasible,
valore obiettivo, confronto con i migliori risultati noti. Tieni un diario
(LOG.md) di come è nato il metodo: idee provate, cosa ha funzionato e cosa no,
quanto intervento umano è servito. 

Il lavoro deve essere un lavoro cutting-edge di ricerca riproducibile, quindi dobbiamo documentare il tutto, incluso modelli e effort. Teniamo un thread per noi in cui mi aiuti a pianificare e organizzare il lavoro, che resta tra noi. Per la scrittura del codice, dobbiamo farlo in modo che sia riproducibile, alla fine dovrò pubblicare anche i prompt.

Partiamo solo con del brainstorming, dimmi cosa bisogna fare per arrivare
````
