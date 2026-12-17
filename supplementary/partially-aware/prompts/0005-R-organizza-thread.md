# Prompt 0005 — organizzare il lavoro in thread con compiti specifici

| Campo | Valore |
| --- | --- |
| Autore | R (umano) |
| Data | 2026-10-20 21:38:11 UTC |
| Dove | Progetto Claude "ITC2021-LLM", chat del progetto (app) |
| Ricevuto da | sessione coordinatrice [S19], che ha aperto i thread "Feasibility sulle istanze difficili" e "Ottimizzazione vincoli soft" e ha inoltrato il messaggio al thread di pianificazione (sessione [S03]) |
| Testo esatto | `0005-R-organizza-thread.txt` (SHA-256 `8aeae01474b35890f280a1e635530cf2f66034e62a665d93318b88f9514976ad`) |
| Contesto | Dopo il merge delle PR #2, #3 e #4: istanze di R controllate, split congelato, 112 soluzioni del prototipo validate col validatore ufficiale |

````text
ok, allora intanto organizza i thread con compiti specifici, Poi concordiamo sul piano e procedi in autonomia. Per ora va bene se procedi tu senza test sistematici, poi appena ho tempo (diciamo tra qualche giorno) posso lanciare io i test sul cluster
````

## Decisione successiva: uso delle istanze reduced

Scheda di decisione scritta da Claude nel thread di pianificazione (2026-10-20 21:39:13 UTC); R ha
scelto l'opzione raccomandata "Solo debug" alle 21:39:18 UTC. Paternità: scritta da Claude,
scelta da R. Testo della scheda:

````text
Domanda: Decidere come usare le istanze reduced durante lo sviluppo
Contesto: Le 2.610 istanze reduced derivano dalle 45 ITC2021, che nel piano fanno parte del test set. Le versioni Medium, Small e Tiny di QOBLIB derivano in parte dalle stesse istanze. Intanto la regola provvisoria è "solo debug", e la passo ai nuovi thread di sviluppo. Le 110 istanze size_* con FA2 su squadre inesistenti vanno corrette nel generatore comunque.
Opzione 1 (raccomandata, scelta): Solo debug — Servono per test di correttezza e debug; metodi e parametri si scelgono solo sul training delle 518.
Opzione 2: Anche sviluppo — I thread le usano anche per scegliere metodi e parametri; le 45 ITC2021 non contano più come test pulito.
Motivo della raccomandazione: Tiene le 45 come test non contaminato, come nel protocollo del paper, e il training delle 518 basta per sviluppare.
````
