# 0010 – Guida al cluster (da un progetto precedente)

- Autore: R
- Data e ora: 2026-11-09T10:28:54Z (UTC)
- Dove: progetto Claude "ITC2021-restart-LM", chat del progetto; inoltrato dal coordinatore al
  thread "Build the ITC2021 solver", sessione [S01]
- SHA-256 di `0010-R-guida-cluster.txt`:
  `29e33a736ad09bc6299aaa7ae46cccd0c8411f0fee17bfb51781fc398845297f`

````text
non so se può aituare:

# Come usare il cluster di R: SLURM e irace

Questo testo spiega come usare il cluster di calcolo di R. Viene dal progetto ITC2021-LLM
(ottobre-novembre 2026), che ci ha fatto girare una decina di campagne, fino a circa 10.000 run
ciascuna. Ogni dato sul cluster viene da output di SLURM incollati da R o dai log dei job. Dove
un'informazione manca c'è un segnaposto `<<...>>`: chiedila a R prima di usarla, non indovinarla.

irace in quel progetto non è mai stato usato. La sezione 7 viene dal manuale ufficiale di irace
3.5 ed è stata provata solo in locale, su uno scenario giocattolo, non sul cluster.

## 1. Chi fa cosa

- Tu non hai accesso al cluster. Prepari script e comandi, R li lancia dal nodo di login e ti
  incolla l'output.
- Dai a R blocchi di comandi brevi da copiare così come sono, da lanciare nella cartella del
  repository. Scrivi sempre cosa deve vedere se va tutto bene (per esempio "deve dire
  `Submitted batch job ...`") e cosa incollarti se va male.
- Prima di sottomettere, chiedi a SLURM se accetterebbe il job (`sbatch --test-only`, sezione 6).
  Fai stampare sempre l'errore di `sbatch`: al primo lancio del progetto precedente uno script lo
  nascondeva, e si è perso un giro.
- R lancia e raccoglie quando glielo chiedi, ma non sorveglia i job. Proponi tu quando
  controllare (per esempio uno `squeue` dopo un'ora) e cosa guardare.
- I risultati tornano a te via git: R fa commit e push su un branch `results/<campagna>` dal
  cluster, e tu controlli e apri la PR (sezione 8). Se il push non va, R carica nel thread un
  archivio `.tar.gz`.
- Prima di proporre un esperimento, scrivi a R le ore-core (run × tempo × thread) e la durata
  prevista con i limiti della sezione 3.

## 2. Accesso

- Nodo di login: `clusterlogin01` (dal prompt della shell). Indirizzo SSH ed eventuale VPN:
  `<<HOST_SSH_DEL_NODO_DI_LOGIN>>`, `<<VPN_SE_SERVE>>`.
- Utente `<user>`, home `/home/<user>`. I nodi di calcolo vedono la home, quindi repository,
  ambiente e risultati stanno lì e i job li leggono direttamente.
- Cartella del repository sul cluster: `<<CARTELLA_REPO>>`. Il progetto precedente usava
  `/home/<user>/programmazione/itc2021-llm`.
- Dal cluster R ha fatto `git pull` e `git push` su GitHub. Per un repository nuovo il push è da
  verificare: `<<PUSH_DAL_CLUSTER_SUL_REPO_NUOVO>>`.
- Account SLURM: `<slurm-account>`, che non è il nome utente. Con `--account=<user>` SLURM
  rifiuta ogni job con "Invalid account or account/partition combination specified".
- Sul nodo di login sono state fatte senza problemi le operazioni leggere: clone, creazione
  dell'ambiente conda, compilazione, raccolta e validazione dei risultati (qualche minuto). I run
  veri vanno sempre in SLURM.

## 3. Hardware e partizioni

Tutti i nodi hanno 128 CPU, di cui 120 allocabili: SLURM riporta `CPUTot=128` e `CPUEfctv=120`.
Non chiedere più di 120 CPU per task.

- `clustercompute[01-18]`: 500 GB di RAM.
- `clustergpu[01-04]`: 500 GB, 8 GPU in tutto.
- `clusterhighmem[01-04]`: 1 TB.

La CPU osservata su compute, highmem e gpu01 è una Intel Xeon Platinum 8358 a 2,60 GHz (3,4 GHz al
massimo). Su `clustercompute11` `lscpu` non stampa la frequenza.

| Partizione | Nodi | Tempo massimo | Core condivisi | Limite per utente (QOS) | PriorityTier |
| --- | --- | --- | --- | --- | --- |
| `short` | compute 01-18 | 24 h | sì, `OverSubscribe=FORCE:4` | 750 CPU, 750 GB, 750 job | 100 |
| `hicpu` | compute 01-18 | 14 giorni | no | 3 job | 75 |
| `medium` (default) | compute, gpu, highmem | 14 giorni | no | 6 job | 50 |
| `long` | compute, gpu, highmem | 28 giorni | no | 3 job | 25 |
| `test` | gpu 01-04 | 1 h | no | 3 job | 200 |
| `gpu` | gpu 01-04 | 14 giorni | no | 3 job | 75 |

- La memoria di default è 4 GB per CPU in tutte le partizioni (`DefMemPerCPU=4096`). Su `short`,
  con il limite di 750 GB, il default permette solo 187 CPU alla volta. Se i run usano meno di
  1 GB per core, chiedi `--mem-per-cpu=1G`: così su `short` girano 6 task da 120 core insieme.
- Non c'è preemption (`PreemptMode=OFF`): un job partito non viene sospeso né rimesso in coda.
- Ogni task di un job array conta come un job per i limiti della QOS. I limiti sono condivisi con
  gli altri job di R, che per esempio ne tiene alcuni su `long`.
- All'inizio R aveva parlato di 7 e 31 giorni per le partizioni lunghe; `scontrol` dice 14 e 28.
  Vale `scontrol`.
- La partizione `test` non è mai stata usata.

## 4. Quale partizione scegliere

- **`short`** va bene solo per prove brevi e per run in cui il tempo non conta. Con
  `OverSubscribe=FORCE:4` SLURM può dare lo stesso core fino a quattro job, e `--exclusive` non lo
  impedisce. È successo due volte. Un job da 116 core di un altro utente è finito sopra i nostri, e
  89 run hanno avuto circa due terzi di un core: sono stati rifatti. Poi due nostri task da 120
  core sono finiti sullo stesso nodo da 128, e la valutazione finale è stata rifatta tutta su
  `hicpu`.
- **`hicpu`, `medium` e `long` con `--exclusive`** servono per tutto ciò che misura il tempo: run a
  tempo fisso, tuning, confronti. Con 3-6 job per utente conviene avere pochi task lunghi, ognuno
  su un nodo intero da 120 core, che fanno girare molti run in parallelo dentro di sé.
- `medium` e `long` usano anche i nodi gpu e highmem. Hanno la stessa CPU, ma registra comunque
  nodo e CPU di ogni run.
- Ordine di grandezza misurato: un task da 120 core con 15 run da 8 thread in parallelo ha avuto
  un picco di 49-72 GB, contro 104-120 GB assegnati con `--mem-per-cpu=1G`.

## 5. Ambiente

- Sul nodo di login c'è conda: la miniconda di R in `/home/<user>/miniconda3`, con l'ambiente
  base (Python 3.12) attivo al login. Moduli d'ambiente (`module load`): `<<NON_USATI_DA_VERIFICARE>>`.
- Secondo R il compilatore C++ di sistema potrebbe non avere il C++20 (non verificato). Il
  progetto precedente ha evitato il problema con un ambiente conda-forge dentro il repository, che
  non dipende dal compilatore del cluster:

  ```yaml
  # environment.yml
  name: progetto
  channels:
    - conda-forge
  dependencies:
    - python=3.12
    - cmake>=3.16
    - make
    - cxx-compiler
    - git
    - pip
  ```

  ```bash
  conda env create -p "$PWD/.env" -f environment.yml
  ```

- Nei job l'ambiente si attiva con lo script di conda indicato per percorso assoluto, perché il
  PATH di un job batch può essere diverso. Conviene scriverlo una volta in un file `env.sh` del
  repository, da caricare in ogni job con `source env.sh`. Il percorso esatto di `conda.sh` lo dà
  `conda info --base`, seguito da `/etc/profile.d/conda.sh`; con la miniconda di R dovrebbe essere
  questo:

  ```bash
  # env.sh
  source /home/<user>/miniconda3/etc/profile.d/conda.sh
  conda activate <<CARTELLA_REPO>>/.env
  ```

- Gli script di attivazione di conda leggono variabili non definite: nei job `set -u` va messo
  dopo l'attivazione, altrimenti il job si ferma subito.

## 6. Job SLURM

Lo schema che ha funzionato è un job array in cui ogni task prende un nodo e fa girare in parallelo
una parte dei run indipendenti (una coppia istanza e seed per run). Questo è lo script di un job
vero del progetto precedente, reso generico:

```bash
#!/bin/bash
#SBATCH --job-name=<progetto>-<esperimento>
#SBATCH --account=<slurm-account>
#SBATCH --partition=hicpu
#SBATCH --array=0-2
#SBATCH --cpus-per-task=120
#SBATCH --mem-per-cpu=1G
#SBATCH --exclusive
#SBATCH --time=13:50:00
#SBATCH --output=<<CARTELLA_REPO>>/experiments/<esperimento>/logs/slurm-%A_%a.out
set -eo pipefail
cd <<CARTELLA_REPO>>
source env.sh
set -u
node_state() { echo "== $1: node ${SLURMD_NODENAME:-?}"; scontrol show node "${SLURMD_NODENAME:-none}" | grep CPUAlloc; squeue -h -w "${SLURMD_NODENAME:-none}" -o '%A %u %C %T'; }
node_state start || true
lscpu | grep -E 'Model name|MHz|^CPU\(s\)' || true
# Qui il comando che esegue la parte di run del task ${SLURM_ARRAY_TASK_ID}, al massimo
# 120 / (thread per run) alla volta. Il progetto precedente usava un suo runner Python.
node_state end || true
```

Se non hai un runner, un modo semplice è un file `jobs.txt` con un comando per riga, diviso fra i
task in questo modo (provato solo in locale):

```bash
awk -v n="$SLURM_ARRAY_TASK_COUNT" -v i="$SLURM_ARRAY_TASK_ID" '(NR-1) % n == i' jobs.txt | xargs -P 15 -I{} bash -c '{}'
```

Le regole che il progetto precedente ha imparato:

1. Ogni run scrive solo i suoi file di risultato, e il runner salta i run già fatti. Così, se un
   task viene ucciso, basta rilanciare lo stesso `sbatch`.
2. Compila il codice di un commit fisso in una cartella a parte (per esempio
   `git archive <sha> | tar -x -C .build/<sha>`) e fai usare quella ai job. Così un `git pull` sul
   nodo di login non cambia i job in corso. Se invece i job leggono file dal working tree, non
   cambiare branch finché girano.
3. Fissa i thread di ogni run (`OMP_NUM_THREADS` e l'opzione del solver), in modo che run in
   parallelo × thread = core del task.
4. Dai a ogni run un limite di uccisione un po' sopra il suo tempo (`timeout`), così un run
   bloccato non tiene occupato il task fino al limite di SLURM.
5. Il `--time` del task è la stima con tutti i run al limite di uccisione, più 15 minuti, e deve
   stare sotto il massimo della partizione. Su `short` i task brevi, di circa 4 ore, passano prima
   in coda. Su `hicpu` e `medium` conviene un task lungo a nodo intero.
6. Ogni run registra tempo reale, tempo CPU, memoria massima, nodo, modello della CPU e ID SLURM.
   Un run a un thread con il tempo CPU sotto il 90% del tempo reale ha diviso il core e va
   rifatto. Le fotografie del nodo a inizio e fine task (`node_state` nello script) dicono chi
   c'era sul nodo.
7. Dai ai job un nome riconoscibile. Prima di sottomettere controlla con
   `squeue -u $USER -h -n <nome>` che lo stesso job non sia già in coda, così non esegui due volte
   gli stessi run.

Comandi usati nel progetto precedente:

```bash
sinfo -o '%P %a %l %D %c %m %f'                 # partizioni, tempo massimo, CPU e memoria
scontrol show partition hicpu                   # limiti, OverSubscribe, memoria di default
sacctmgr -nP show assoc where user=$USER format=cluster,account,partition,qos,maxtres,maxjobs,maxsubmit,maxwall
sacctmgr -nP show qos format=name,maxwall,maxtres,maxtrespu,maxjobspu,maxsubmitpu
sbatch --test-only --cpus-per-task=120 --time=4:15:00 --partition=hicpu --account=<slurm-account> --mem-per-cpu=1G --exclusive --wrap=true
sbatch --parsable job.sbatch                    # stampa solo l'ID del job
squeue -u $USER -o '%i %P %j %T %M %C %R'       # stato; l'ultima colonna dice perché un job aspetta
sstat -j <JOBID>_<TASK>.batch -o JobID,MaxRSS,AveRSS            # memoria di un job in corso
sacct -j <JOBID> --format=JobID,Elapsed,MaxRSS,ReqMem,State     # a job finito, task per task
scancel <JOBID>
```

- In `squeue` i motivi d'attesa `Resources`, `Priority`, `QOSMaxJobsPerUserLimit` e
  `QOSMaxCpuPerUserLimit` sono normali.
- `scancel` impiega qualche secondo: se risottometti subito, i job vecchi risultano ancora in coda.
- `sstat` sui task di un array ha restituito cinque volte lo stesso task. A job finito `sacct` dà
  i valori giusti per ogni task.
- Due log SLURM sono rimasti vuoti, per una causa mai trovata. Nei log metti solo informazioni che
  stanno anche nei file di risultato.

## 7. irace

**Versione.** Tutto quello che segue è stato verificato sul manuale di irace 3.5 e provato in
locale con irace 3.5: `--check`, `--parallel 4`, un target-runner che fallisce, la ripresa e la
lettura dei risultati. Su CRAN la versione può essere più recente, quindi controlla nomi e default
delle opzioni con `irace --help` sulla versione installata.

**Installazione, da verificare sul cluster.** Non sappiamo se sul cluster ci sia R:
`<<R_SUL_CLUSTER: which R Rscript>>`. Si può aggiungere `r-base` all'ambiente conda e installare
irace da CRAN:

```bash
Rscript -e 'install.packages("irace", repos = "https://cloud.r-project.org")'
```

Forse esiste anche un pacchetto conda-forge `r-irace`: controllalo con
`conda search -c conda-forge r-irace`. Poi metti l'eseguibile nel PATH. Scrivi la riga in
`env.sh`, così vale anche nei job:

```bash
export PATH="$(Rscript -e 'cat(system.file(package="irace", "bin", mustWork=TRUE))'):$PATH"
irace --version
```

**Modo consigliato: irace dentro un solo job a nodo intero.** irace gira come processo R dentro il
job e lancia fino a N run in parallelo sul nodo con `--parallel N`. Per la QOS è un job solo, su
`hicpu` o `medium` con `--exclusive` i run non dividono i core con nessuno, e i tempi misurati sono
affidabili. Il pacchetto contiene anche lo script `parallel-irace-slurm` (nella cartella `bin` di
irace), che sottomette così più ripetizioni indipendenti di irace, ognuna con la sua cartella e il
suo seed: account, partizione e memoria vanno adattati a questo cluster.

**Da non usare: `batchmode = "slurm"`.** In questo modo ogni run diventa un job SLURM, e irace deve
restare acceso sul nodo di login per tutto il tuning: il manuale dice di non sottometterlo come
job. Su `hicpu` e `medium` il limite di 3-6 job lo renderebbe lentissimo, mentre su `short` i core
sono condivisi e i tempi non sono affidabili.

**I file**, tutti in una cartella `tuning/<nome>/`:

`scenario.txt`

```
parameterFile = "./parameters.txt"
trainInstancesDir = "./instances"
## oppure: trainInstancesFile = "./train.txt"  (righe relative a trainInstancesDir)
targetRunner = "./target-runner"
execDir = "./exec"
logFile = "./irace.Rdata"
maxExperiments = 5000
seed = 1
## deterministic = 1   se il solver è deterministico
## maxTime = ...       in alternativa a maxExperiments; allora il target-runner stampa costo e tempo
```

`parameters.txt`: nome, switch, tipo, dominio e, dopo `|`, una condizione in R.

```
alpha   "--alpha "   r      (0.0, 1.0)
moves   "--moves "   i      (1, 50)
mode    "--mode "    c      (a, b)
temp    "--temp "    r,log  (0.01, 100)  | mode == "b"
```

I tipi sono `i` (intero), `r` (reale), `c` (categorico) e `o` (ordinale); `i,log` e `r,log`
campionano in scala logaritmica. Le combinazioni vietate vanno in un file a parte, indicato con
`forbiddenFile`, con un'espressione R per riga, per esempio `moves > 40 & mode == "a"`.

`target-runner`, da rendere eseguibile con `chmod +x`. irace lo chiama dentro `execDir` con gli
argomenti `<id configurazione> <id istanza> <seed> <istanza> [bound] <parametri...>` e legge da
stdout un solo numero, il costo da minimizzare. Se usi `maxTime` o il capping, i numeri sono due:
costo e tempo.

```bash
#!/bin/bash
CONFIG_ID=$1; INSTANCE_ID=$2; SEED=$3; INSTANCE=$4; shift 4
export OMP_NUM_THREADS=<<THREAD_PER_RUN>>
out=$(timeout <<SECONDI_MAX>> <<COMANDO_CHE_STAMPA_IL_COSTO>> "$INSTANCE" --seed "$SEED" "$@") \
  || { echo "run failed: config $CONFIG_ID instance $INSTANCE seed $SEED" >&2; exit 1; }
echo "$out"
```

**Controllo dello scenario.** `irace --check` verifica scenario e parametri ed esegue davvero
qualche run del target-runner. Con run lunghi conviene lanciarlo con un tempo per run ridotto,
oppure dentro un job breve.

```bash
cd tuning/<nome> && mkdir -p exec
irace --scenario scenario.txt --check
```

**Il job di irace:**

```bash
#!/bin/bash
#SBATCH --job-name=<progetto>-irace-<nome>
#SBATCH --account=<slurm-account>
#SBATCH --partition=hicpu
#SBATCH --nodes=1
#SBATCH --cpus-per-task=120
#SBATCH --mem-per-cpu=1G
#SBATCH --exclusive
#SBATCH --time=<<STIMA_PIU_MARGINE>>
#SBATCH --output=<<CARTELLA_REPO>>/tuning/<nome>/slurm-%j.out
set -eo pipefail
cd <<CARTELLA_REPO>>
source env.sh
set -u
cd tuning/<nome>
lscpu | grep -E 'Model name|MHz' || true
irace --scenario scenario.txt --parallel $(( SLURM_CPUS_PER_TASK / <<THREAD_PER_RUN>> ))
```

**Budget.** La durata è circa `maxExperiments` × tempo per run / run in parallelo. Per esempio,
5.000 run da 600 s con 15 run da 8 thread in parallelo fanno circa 56 ore: serve `hicpu` o
`medium`, che arrivano a 14 giorni.

**Ripresa.** irace salva il suo stato in `logFile` alla fine di ogni iterazione. Se il job si
ferma al limite di tempo, si rinomina il file e si riparte da lì. `logFile` e il file di ripresa
devono avere nomi diversi:

```bash
mv exec/irace.Rdata exec/irace-backup.Rdata
irace --scenario scenario.txt --recovery-file exec/irace-backup.Rdata --parallel 15
```

**Risultati.** Alla fine irace stampa le configurazioni migliori come righe di comando ("Best
configurations as commandlines"). Dal file si leggono così:

```bash
Rscript -e 'library(irace); r <- read_logfile("exec/irace.Rdata"); print(getFinalElites(r, n = 3))'
```

Poi la configurazione scelta va valutata con un esperimento SLURM normale (sezione 6), su istanze
non usate per il tuning. In alternativa lo fa irace stesso, con `testInstancesDir` o
`testInstancesFile`.

**Insidie di irace:**

- Un target-runner che esce con un codice diverso da 0 ferma tutto irace (provato).
  `targetRunnerRetries` ripete le chiamate fallite. Un target-runner che non termina blocca irace
  per sempre: usa sempre `timeout`.
- Un costo `Inf` scarta subito la configurazione. Se un run non trova una soluzione accettabile e
  non vuoi scartare la configurazione, stampa un costo finito e grande.
- Percorsi relativi: nel file di scenario sono relativi alla cartella dello scenario, dentro il
  target-runner e per `logFile` sono relativi a `execDir`, e le righe di `trainInstancesFile` sono
  relative a `trainInstancesDir`. Crea `execDir` prima di lanciare.
- Ripetizioni indipendenti di irace vogliono `execDir` diversi, altrimenti si sovrascrivono.
- `--parallel` × thread per run non deve superare i core del job, al massimo 120. Con `maxTime` o
  con il capping servono nodi interi su `hicpu` o `medium`.
- Per la ripetibilità fissa `seed` nello scenario e passa al solver il seed che riceve da irace.
- Le regole del tuo progetto su quali istanze si possono usare per il tuning valgono anche qui.

## 8. Riportare i risultati

R pubblica i risultati su un branch a parte, da cui tu apri la PR con i controlli:

```bash
git checkout -b results/<campagna>
git add <cartella della campagna>
git add -f <cartella della campagna>/*/logs/slurm-*.out    # i log SLURM, se il .gitignore li esclude
git commit -m "Results of campaign <campagna>" && git push -u origin results/<campagna>
git checkout main
```

- Si archiviano risultati, soluzioni, output del validatore, metadati dei run e log SLURM dei task.
  I log dei singoli run restano fuori, ma la fine dello stderr di un run fallito va nel suo record.
- Ordine di grandezza: per 4.660 run, circa 80 MB di soluzioni XML e 30 MB di output del
  validatore.
- Per ripetere dei run dopo il push si lavora sul branch dei risultati, e ci si resta finché i job
  girano.

## 9. Da chiedere a R

- `<<HOST_SSH_DEL_NODO_DI_LOGIN>>` e `<<VPN_SE_SERVE>>`: come si entra nel cluster.
- `<<CARTELLA_REPO>>`: dove clonare il repository nuovo.
- `<<PUSH_DAL_CLUSTER_SUL_REPO_NUOVO>>`: se dal cluster si può fare push sul repository nuovo.
- `<<NON_USATI_DA_VERIFICARE>>`: se ci sono moduli d'ambiente utili (`module avail`).
- `<<R_SUL_CLUSTER>>`: se R è installato; altrimenti va messo nell'ambiente conda.
- Se i limiti delle QOS sono cambiati: chiedi a R l'output di `sacctmgr -nP show qos ...` e di
  `scontrol show partition` (sezione 6) prima di pianificare una campagna grande.
````
