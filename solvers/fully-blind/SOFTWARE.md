# Software di terze parti

| Software | Versione | Rilascio | Uso | Note |
| --- | --- | --- | --- | --- |
| GCC (g++) | 13.3.0 | 2024 | compilatore del solver C++ | strumento generico, ammesso recente |
| CMake | 3.28.3 | 2024 | build del solver | strumento generico |
| Python | 3.13 (sistema) | 2025 | script di contorno, `tools/validate.py` | solo libreria standard |
| Python | 3.8.20 (conda-forge) | 2024 (serie 3.8 del 2019) | ambiente per OR-Tools | serve una versione di Python per cui esiste la ruota di OR-Tools 8.2 |
| micromamba | 1.5.10 (conda-forge) | 2024 | installa Python 3.8 | gestore di pacchetti |
| **OR-Tools (CP-SAT)** | **8.2.8710** | **4/3/2021** (caricamento su PyPI) | modelli CP-SAT in `solver/cp/` | **Successivo alla data limite.** Le versioni uscite entro il 30/10/2020 (7.x, 8.0) non si installano: non sono più su PyPI (la più vecchia è 8.2.8710), conda-forge ha solo dalla 9.1 (2021), GitHub non è raggiungibile dalla rete dell'ambiente. Come prevede `CLAUDE.md` uso la più vecchia installabile. Era comunque disponibile durante la gara (scadenza 30/4/2021). |
| protobuf (Python) | 3.14.0 | 13/11/2020 | dipendenza di OR-Tools 8.2 | la versione recente non è compatibile con OR-Tools 8.2 |
| absl-py, six | 2.3.1, 1.17.0 | 2025, 2024 | dipendenze di OR-Tools | librerie generiche |

Installazione dell'ambiente Python per OR-Tools (non persiste tra un container e l'altro):

```sh
mkdir -p /opt/mm && cd /opt/mm
curl -sSL https://conda.anaconda.org/conda-forge/linux-64/micromamba-1.5.10-0.tar.bz2 | tar -xj bin/micromamba
MAMBA_ROOT_PREFIX=/opt/mm/root ./bin/micromamba create -y -p /opt/py38 -c conda-forge python=3.8 pip
/opt/py38/bin/pip install ortools==8.2.8710 protobuf==3.14.0
```
